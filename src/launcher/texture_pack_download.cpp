#include "launcher/texture_pack_download.h"

#include "bootstrap/texts.h"
#include "platform/json.h"
#include "platform/path.h"
#include "platform/sha256.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace mscharged::launcher
{
namespace fs = std::filesystem;
using platform::HttpError;

namespace
{
constexpr const char* kPath = "/api/v1/texture-pack";
constexpr std::uint64_t kMostBytes = 8ull << 30;
// Room that stays free on the disk beside the file.
constexpr std::uint64_t kSpareBytes = 64ull << 20;
// Requests in a row that bring nothing before the download fails.
constexpr int kTries = 3;
constexpr std::string_view kPartEnd = ".part";
constexpr std::size_t kPartHash = 12;

// Ends the download with a text for the player.
struct Failure
{
    std::string text;
    std::string log; // the same for the session log, in English
    bool browser_may_help = false;
    bool remove_partial = false;
};

bool Hex(std::string_view text)
{
    return std::all_of(text.begin(), text.end(),
                       [](unsigned char c) { return std::isdigit(c) || (c >= 'a' && c <= 'f'); });
}

bool PlainText(const std::string& text, std::size_t most)
{
    return text.size() <= most && text.find_first_not_of(' ') != std::string::npos &&
           std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}

bool HttpsAddress(const std::string& text)
{
    return text.rfind("https://", 0) == 0 && text.size() > 8 && text.size() <= 2000 &&
           std::all_of(text.begin(), text.end(), [](unsigned char c) { return c > 0x20 && c < 0x7f; });
}

// The unfinished file: named after the file it becomes and its contents, so
// that a newer pack never goes on from an older one's part. In the packs
// folder its name starts with a dot, as packs being copied do.
std::string PartialStart(const TexturePackOffer& offer, TexturePackDownload::Goal goal)
{
    return (goal == TexturePackDownload::Goal::Install ? "." : "") + offer.file_name + ".";
}

fs::path PartialFile(const TexturePackOffer& offer, TexturePackDownload::Goal goal, const fs::path& folder)
{
    return folder / PathFromUtf8(PartialStart(offer, goal) + offer.sha256.substr(0, kPartHash) + std::string(kPartEnd));
}

// Parts of other versions of the file are of no use any more.
void RemoveOlderPartials(const TexturePackOffer& offer, TexturePackDownload::Goal goal, const fs::path& folder)
{
    const auto start = PartialStart(offer, goal);
    const auto current = PartialFile(offer, goal, folder).filename();
    std::vector<fs::path> old;
    std::error_code error;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error))
    {
        const auto name = PathUtf8(it->path().filename());
        if (name.size() != start.size() + kPartHash + kPartEnd.size() || name.compare(0, start.size(), start) != 0 ||
            name.compare(start.size() + kPartHash, kPartEnd.size(), kPartEnd) != 0 ||
            !Hex(std::string_view(name).substr(start.size(), kPartHash)) || it->path().filename() == current)
            continue;
        old.push_back(it->path());
    }
    for (const auto& file : old) fs::remove(file, error);
}

// "R4Q.zip", or "R4Q (1).zip" and so on when that is taken.
fs::path FreeName(const fs::path& folder, const std::string& file_name)
{
    std::error_code error;
    fs::path file = folder / PathFromUtf8(file_name);
    const auto stem = file_name.substr(0, file_name.size() - 4), end = file_name.substr(file_name.size() - 4);
    for (int n = 1; fs::exists(fs::symlink_status(file, error)); ++n)
        file = folder / PathFromUtf8(stem + " (" + std::to_string(n) + ")" + end);
    return file;
}

std::string Megabytes(std::uint64_t bytes) { return std::to_string((bytes + (1u << 19)) >> 20) + " MB"; }

Failure WriteFailure(const fs::path& file, const std::error_code& error)
{
    const auto reason = error ? error.message() : std::string("?");
    return {texts::T("settings.gameplay.mods.download.cannot_write", {{"path", PathUtf8(file)}, {"error", reason}}),
            "cannot write the file: " + reason};
}
} // namespace

bool SafePackFileName(std::string_view name)
{
    if (name.size() < 5 || name.size() > 100 || name.front() == '.' || name.front() == ' ') return false;
    std::string end(name.substr(name.size() - 4));
    std::transform(end.begin(), end.end(), end.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (end != ".zip") return false;
    if (!std::all_of(name.begin(), name.end(), [](unsigned char c) {
            return c < 0x80 && (std::isalnum(c) || c == ' ' || c == '.' || c == '_' || c == '-' || c == '(' || c == ')');
        }))
        return false;
    // Names Windows keeps for devices, with any ending.
    std::string stem(name.substr(0, name.find('.')));
    std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return false;
    return !(stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0) &&
             std::isdigit(static_cast<unsigned char>(stem[3])));
}

std::optional<TexturePackOffer> ParseTexturePackOffer(std::string_view body, bool* readable)
{
    if (readable) *readable = false;
    try
    {
        const auto json = platform::ParseJson(body);
        if (!json.IsObject()) return std::nullopt;
        const auto& pack = json["pack"];
        if (pack.IsNull())
        {
            if (readable) *readable = true;
            return std::nullopt;
        }
        if (!pack.IsObject()) return std::nullopt;
        TexturePackOffer offer;
        offer.name = pack["name"].Text();
        offer.author = pack["author"].Text();
        // Only a link: the pack is offered without one that is missing or not https.
        if (const auto& page = pack["author_page"].Text(); HttpsAddress(page)) offer.author_page = page;
        offer.file_name = pack["file_name"].Text();
        offer.url = pack["url"].Text();
        offer.page = pack["page"].Text();
        offer.sha256 = pack["sha256"].Text();
        const auto bytes = pack["bytes"].Integer();
        if (!PlainText(offer.name, 400) || !PlainText(offer.author, 400) || !SafePackFileName(offer.file_name) ||
            !HttpsAddress(offer.url) || !HttpsAddress(offer.page) || offer.sha256.size() != 64 || !Hex(offer.sha256) ||
            !bytes || *bytes <= 0 || std::uint64_t(*bytes) > kMostBytes)
            return std::nullopt;
        offer.bytes = std::uint64_t(*bytes);
        if (readable) *readable = true;
        return offer;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

TexturePackDownload::TexturePackDownload(Log log, Get get, Stream stream)
    : log_(log ? std::move(log) : Log([](const std::string&) {})),
      get_(get ? std::move(get) : Get([](const platform::HttpRequest& request) { return platform::HttpGet(request); })),
      stream_(stream ? std::move(stream)
                     : Stream([](const platform::HttpRequest& request, const platform::HttpSink& sink) {
                           return platform::HttpStream(request, sink);
                       }))
{
}

TexturePackDownload::~TexturePackDownload()
{
    if (ask_cancel_) ask_cancel_->Cancel();
    if (cancel_) cancel_->Cancel();
    if (ask_thread_.joinable()) ask_thread_.join();
    if (thread_.joinable()) thread_.join();
}

void TexturePackDownload::Ask(const std::string& server)
{
    {
        std::lock_guard lock(mutex_);
        if (asked_ || server.empty()) return;
        asked_ = asking_ = true;
    }
    if (ask_thread_.joinable()) ask_thread_.join();
    ask_cancel_ = std::make_shared<platform::HttpCancel>();
    ask_thread_ = std::thread([this, server] { RunAsk(server); });
}

bool TexturePackDownload::Asking() const
{
    std::lock_guard lock(mutex_);
    return asking_;
}

std::optional<TexturePackOffer> TexturePackDownload::Offer() const
{
    std::lock_guard lock(mutex_);
    return offer_;
}

void TexturePackDownload::RunAsk(const std::string& server)
{
    platform::HttpRequest http;
    http.url = server + kPath;
    // A test server on this computer or network (ProfileServerAddress allows no other).
    http.allow_http = server.rfind("http://", 0) == 0;
    http.connect_timeout = 10;
    http.stall_timeout = 15;
    http.max_size = 64u << 10;
    http.cancel = ask_cancel_;
    std::optional<TexturePackOffer> offer;
    std::string line;
    bool answered = false; // otherwise the page asks again the next time it opens
    try
    {
        const auto response = get_(http);
        bool readable = false;
        if (response.status == 404 || response.status == 405)
        {
            answered = true;
            line = "none (the server has none, HTTP " + std::to_string(response.status) + ")";
        }
        else if (response.status != 200)
            line = "not available (HTTP " + std::to_string(response.status) + ")";
        else if ((offer = ParseTexturePackOffer(response.body, &readable)))
            line = offer->file_name + ", " + Megabytes(offer->bytes);
        else if (readable)
            line = "none";
        else
            line = "not available (an answer it cannot read)";
        answered = answered || readable;
    }
    catch (const std::exception& error)
    {
        line = std::string("not available (") + error.what() + ")";
    }
    {
        std::lock_guard lock(mutex_);
        offer_ = std::move(offer);
        asking_ = false;
        asked_ = answered;
    }
    if (!ask_cancel_->Cancelled()) log_("Texture pack to download: " + line);
}

bool TexturePackDownload::Busy() const
{
    std::lock_guard lock(mutex_);
    return status_.state == State::Downloading || status_.state == State::Checking;
}

TexturePackDownload::Status TexturePackDownload::Snapshot() const
{
    std::lock_guard lock(mutex_);
    return status_;
}

void TexturePackDownload::Set(const std::function<void(Status&)>& change)
{
    std::lock_guard lock(mutex_);
    change(status_);
}

std::uint64_t TexturePackDownload::Partial(Goal goal, const fs::path& folder) const
{
    const auto offer = Offer();
    return offer && !folder.empty() ? Partial(goal, folder, *offer) : 0;
}

std::uint64_t TexturePackDownload::Partial(Goal goal, const fs::path& folder, const TexturePackOffer& offer)
{
    std::error_code error;
    const auto size = fs::file_size(PartialFile(offer, goal, folder), error);
    return error || size > offer.bytes ? 0 : std::uint64_t(size);
}

void TexturePackDownload::Start(Goal goal, const fs::path& folder)
{
    const auto offer = Offer();
    if (!offer || folder.empty() || Busy()) return;
    if (thread_.joinable()) thread_.join();
    discard_ = false;
    cancel_ = std::make_shared<platform::HttpCancel>();
    Set([&](Status& status) {
        status = {};
        status.state = State::Downloading;
        status.goal = goal;
        status.received = Partial(goal, folder, *offer);
        status.total = offer->bytes;
    });
    speed_since_ = std::chrono::steady_clock::now();
    speed_from_ = Snapshot().received;
    log_("Texture pack download: " + offer->file_name + (goal == Goal::Install ? " into the texture packs" : " as a file") +
         (speed_from_ ? ", goes on at " + Megabytes(speed_from_) : ""));
    thread_ = std::thread([this, offer = *offer, goal, folder] { Run(offer, goal, folder); });
}

void TexturePackDownload::Cancel()
{
    {
        std::lock_guard lock(mutex_);
        if (status_.state != State::Downloading && status_.state != State::Checking) return;
        status_.stopping = true;
    }
    discard_ = true;
    if (cancel_) cancel_->Cancel();
}

void TexturePackDownload::Forget()
{
    std::lock_guard lock(mutex_);
    if (status_.state == State::Done || status_.state == State::Failed) status_ = {};
}

void TexturePackDownload::Received(std::uint64_t have)
{
    using namespace std::chrono;
    const auto now = steady_clock::now();
    const double passed = duration<double>(now - speed_since_).count();
    std::lock_guard lock(mutex_);
    status_.received = have;
    if (passed < 0.5) return;
    const double speed = have > speed_from_ ? double(have - speed_from_) / passed : 0.0;
    status_.speed = status_.speed > 0.0 ? status_.speed * 0.7 + speed * 0.3 : speed;
    speed_since_ = now;
    speed_from_ = have;
}

void TexturePackDownload::WaitToRetry() const
{
    for (auto left = retry_wait; left.count() > 0 && !cancel_->Cancelled(); left -= std::chrono::milliseconds(50))
        std::this_thread::sleep_for(std::min(left, std::chrono::milliseconds(50)));
    if (cancel_->Cancelled()) throw HttpError("Cancelled", true);
}

void TexturePackDownload::Receive(const TexturePackOffer& offer, const fs::path& partial, std::uint64_t& have)
{
    platform::HttpRequest http;
    http.url = offer.url;
    http.compressed = false; // the file as it is, and parts of it
    http.stall_timeout = 60;
    http.cancel = cancel_;
    if (have) http.headers.push_back("Range: bytes=" + std::to_string(have) + "-");

    const auto open = [&](std::ios::openmode mode) {
        errno = 0;
        std::ofstream out(partial, std::ios::binary | mode);
        if (!out) throw WriteFailure(partial, {errno, std::generic_category()});
        return out;
    };
    const Failure changed{texts::T("settings.gameplay.mods.download.changed"), "the file there is another one", true, true};
    const Failure refused{texts::T("settings.gameplay.mods.download.refused"), "the site gave no file", true};
    std::ofstream out;
    std::string start; // the first bytes of a whole file, until they say what it is
    const auto write = [&](const char* data, std::size_t size) {
        if (size > offer.bytes - have) throw changed;
        errno = 0;
        if (!out.write(data, std::streamsize(size))) throw WriteFailure(partial, {errno, std::generic_category()});
        have += size;
        Received(have);
    };
    const auto status = stream_(http, [&](long answer, const char* data, std::size_t size) {
        if (cancel_->Cancelled()) throw HttpError("Cancelled", true);
        if (answer == 206 && have)
        {
            if (!out.is_open()) out = open(std::ios::app);
            write(data, size);
        }
        else if (answer == 200)
        {
            if (out.is_open())
            {
                write(data, size);
                return;
            }
            // The whole file, or a page that says why there is none: only a
            // .zip file replaces what came earlier.
            start.append(data, size);
            if (start.size() < 4) return;
            if (start.compare(0, 4, "PK\x03\x04") != 0) throw refused;
            out = open(std::ios::trunc);
            have = 0;
            write(start.data(), start.size());
        }
    });
    const bool written = out.is_open();
    if (written)
    {
        errno = 0;
        out.close();
        if (!out) throw WriteFailure(partial, {errno, std::generic_category()});
    }
    if (status == 416) throw changed;
    if (status >= 500 || status == 408) throw HttpError("HTTP " + std::to_string(status));
    if (!written && !start.empty()) throw refused;
    if (status != 200 && status != 206)
    {
        auto failure = refused;
        failure.log += " (HTTP " + std::to_string(status) + ")";
        throw failure;
    }
    // The answer ended before the size the server names.
    if (have < offer.bytes) throw changed;
}

void TexturePackDownload::Run(const TexturePackOffer& offer, Goal goal, const fs::path& folder)
{
    const auto partial = PartialFile(offer, goal, folder);
    Status result;
    result.goal = goal;
    result.total = offer.bytes;
    std::string line;
    bool remove_partial = false;
    try
    {
        std::error_code error;
        fs::create_directories(folder, error);
        std::error_code type_error;
        if (!fs::is_directory(folder, type_error))
            throw Failure{texts::T("settings.gameplay.mods.cannot_create",
                                   {{"path", PathUtf8(folder)}, {"error", error ? error.message() : "?"}}),
                          "cannot make the folder: " + error.message()};
        const auto target = folder / PathFromUtf8(offer.file_name);
        const Failure taken{texts::T("settings.gameplay.mods.folder_has_pack", {{"pack", offer.file_name}}),
                            "the folder has this pack"};
        if (goal == Goal::Install && fs::exists(fs::symlink_status(target, error))) throw taken;
        RemoveOlderPartials(offer, goal, folder);

        std::uint64_t have = Partial(goal, folder, offer);
        const auto space = fs::space(folder, error);
        const auto needed = offer.bytes - have;
        if (!error && space.available < needed + kSpareBytes)
            throw Failure{texts::T("settings.gameplay.mods.download.no_space",
                                   {{"needed", Megabytes(needed + kSpareBytes)}, {"free", Megabytes(space.available)}}),
                          "not enough space"};

        for (int failed = 0; have < offer.bytes;)
        {
            const auto before = have;
            try
            {
                Receive(offer, partial, have);
            }
            catch (const HttpError& network)
            {
                if (network.Cancelled() || cancel_->Cancelled()) throw;
                have = Partial(goal, folder, offer); // what reached the file
                failed = have > before ? 0 : failed + 1;
                if (failed >= kTries)
                    throw Failure{texts::T("settings.gameplay.mods.download.stopped", {{"error", network.what()}}),
                                  std::string(network.what()) + " at " + Megabytes(have)};
                log_("Texture pack download: tries again at " + Megabytes(have) + " (" + network.what() + ")");
                WaitToRetry();
            }
        }

        Set([](Status& status) {
            status.state = State::Checking;
            status.received = 0;
            status.speed = 0.0;
        });
        platform::Sha256 hash;
        {
            std::ifstream in(partial, std::ios::binary);
            std::vector<char> buffer(1u << 20);
            for (std::uint64_t read = 0; read < offer.bytes;)
            {
                if (cancel_->Cancelled()) throw HttpError("Cancelled", true);
                in.read(buffer.data(), std::streamsize(buffer.size()));
                const auto size = std::size_t(in.gcount());
                if (!size) break;
                hash.Update(buffer.data(), size);
                read += size;
                Set([read](Status& status) { status.received = read; });
            }
        }
        if (hash.FinishHex() != offer.sha256)
            throw Failure{texts::T("settings.gameplay.mods.download.damaged"), "its SHA-256 is another one", true, true};

        const auto file = goal == Goal::Install ? target : FreeName(folder, offer.file_name);
        // A virus scanner may still hold the new file on Windows.
        for (int tries = 0;; ++tries)
        {
            if (goal == Goal::Install && fs::exists(fs::symlink_status(file, error))) throw taken;
            fs::rename(partial, file, error);
            if (!error) break;
            if (tries >= 20) throw WriteFailure(file, error);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        result.state = State::Done;
        result.received = offer.bytes;
        result.file = file;
        line = "complete";
    }
    catch (const Failure& failure)
    {
        result.state = State::Failed;
        result.error = failure.text;
        result.browser_may_help = failure.browser_may_help;
        remove_partial = failure.remove_partial;
        line = "failed: " + failure.log;
    }
    catch (const HttpError&)
    {
        line = discard_ ? "cancelled" : "stopped, goes on the next time";
    }
    catch (const std::exception& error)
    {
        result.state = State::Failed;
        result.error = texts::T("settings.gameplay.mods.download.stopped", {{"error", error.what()}});
        line = std::string("failed: ") + error.what();
    }
    // Cancelled just as it failed: nothing to report, and nothing stays.
    if (discard_ && result.state != State::Done)
    {
        result = {};
        remove_partial = true;
    }
    if (remove_partial)
    {
        std::error_code error;
        fs::remove(partial, error);
    }
    log_("Texture pack download: " + line);
    Set([&](Status& status) { status = result; });
}

void TexturePackDownload::Preview(std::string_view state)
{
    std::lock_guard lock(mutex_);
    asked_ = true;
    offer_ = TexturePackOffer{"HD texture pack", "Example Author", "https://example.com/author", "R4Q.zip", "https://example.com/R4Q.zip",
                              "https://example.com/", std::string(64, '0'), 576'091'163};
    status_ = {};
    status_.total = offer_->bytes;
    if (state == "downloading")
    {
        status_.state = State::Downloading;
        status_.received = 243'000'000;
        status_.speed = 3'400'000.0;
    }
    else if (state == "checking")
    {
        status_.state = State::Checking;
        status_.received = 400'000'000;
    }
    else if (state == "refused")
    {
        status_.state = State::Failed;
        status_.error = texts::T("settings.gameplay.mods.download.refused");
        status_.browser_may_help = true;
    }
    else if (state == "installed" || state == "saved")
    {
        status_.state = State::Done;
        status_.goal = state == "saved" ? Goal::Save : Goal::Install;
        status_.received = status_.total;
        status_.file = fs::path("Downloads") / "R4Q.zip";
    }
}
} // namespace mscharged::launcher
