// The HD texture pack of the Extras page (launcher/texture_pack_download.h):
// the server's offer read, and its file downloaded, continued, checked and put
// in its folder, with answers made here for the servers.

#include "launcher/texture_pack_download.h"

#include "platform/sha256.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace mscharged::launcher;
using namespace std::chrono_literals;
using mscharged::platform::HttpError;
using mscharged::platform::HttpRequest;
using mscharged::platform::HttpResponse;
using mscharged::platform::HttpSink;
namespace fs = std::filesystem;
using Goal = TexturePackDownload::Goal;
using State = TexturePackDownload::State;

namespace
{
void Require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string Read(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void Write(const fs::path& file, const std::string& text)
{
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::vector<std::string> Names(const fs::path& folder)
{
    std::vector<std::string> names;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(folder, error)) names.push_back(entry.path().filename().string());
    std::sort(names.begin(), names.end());
    return names;
}

// "PK" and what a .zip file could hold: 300,000 bytes that never repeat soon.
std::string PackFile()
{
    std::string file = "PK\x03\x04";
    for (unsigned n = 1; file.size() < 300000; n = n * 1103515245u + 12345u) file.push_back(char(n >> 16));
    return file;
}

std::string OfferJson(const std::string& file, const std::string& name = "R4Q.zip")
{
    return R"({"pack": {"id": 3, "name": "HD textures", "author": "Someone", "file_name": ")" + name +
           R"(", "url": "https://files.example.org/R4Q.zip", "page": "https://example.org/pack", "bytes": )" +
           std::to_string(file.size()) + R"(, "sha256": ")" + mscharged::platform::Sha256Hex(file) + R"("}})";
}

// A file server with faults: answers in parts of 1000 bytes.
struct Site
{
    std::string file;
    bool ranges = true;
    std::vector<std::size_t> drops; // the next answers break off after so many bytes
    std::vector<std::pair<long, std::string>> answers; // the next answers instead of the file
    std::chrono::milliseconds pause{0}; // before every part
    std::mutex mutex;
    std::vector<std::string> asked; // each request's Range, or ""

    long operator()(const HttpRequest& request, const HttpSink& sink)
    {
        std::size_t from = 0, most = std::string::npos;
        std::pair<long, std::string> answer{0, {}};
        {
            std::lock_guard lock(mutex);
            Require(request.url == "https://files.example.org/R4Q.zip" && !request.compressed && !request.allow_http,
                    "the file's request");
            std::string range;
            for (const auto& header : request.headers)
                if (header.rfind("Range: ", 0) == 0) range = header.substr(7);
            asked.push_back(range);
            if (ranges && !range.empty()) from = std::stoul(range.substr(6));
            if (!drops.empty())
            {
                most = drops.front();
                drops.erase(drops.begin());
            }
            if (!answers.empty())
            {
                answer = answers.front();
                answers.erase(answers.begin());
            }
        }
        if (answer.first)
        {
            if (!answer.second.empty()) sink(answer.first, answer.second.data(), answer.second.size());
            return answer.first;
        }
        if (from >= file.size()) return 416;
        const long status = from ? 206 : 200;
        std::size_t sent = 0;
        while (from + sent < file.size())
        {
            const auto part = std::min({std::size_t(1000), file.size() - from - sent, most - sent});
            if (!part) throw HttpError("The connection was lost");
            if (pause.count()) std::this_thread::sleep_for(pause);
            if (request.cancel->Cancelled()) throw HttpError("Cancelled", true);
            sink(status, file.data() + from + sent, part);
            sent += part;
        }
        return status;
    }
};

struct Test
{
    explicit Test(const fs::path& where) : folder(where)
    {
        fs::remove_all(folder);
        site.file = PackFile();
        json = OfferJson(site.file);
    }

    std::unique_ptr<TexturePackDownload> Open()
    {
        auto download = std::make_unique<TexturePackDownload>(
            [this](const std::string& line) {
                std::lock_guard lock(site.mutex);
                log += line + "\n";
            },
            [this](const HttpRequest& request) {
                Require(request.url == "https://wfc.example.org/api/v1/texture-pack", "the server's address");
                return HttpResponse{200, json};
            },
            [this](const HttpRequest& request, const HttpSink& sink) { return site(request, sink); });
        download->retry_wait = 1ms;
        download->Ask("https://wfc.example.org");
        for (int n = 0; n < 2000 && download->Asking(); ++n) std::this_thread::sleep_for(1ms);
        Require(download->Offer().has_value(), "the offer arrived");
        return download;
    }

    static TexturePackDownload::Status Finish(TexturePackDownload& download)
    {
        for (int n = 0; n < 10000 && download.Busy(); ++n) std::this_thread::sleep_for(1ms);
        Require(!download.Busy(), "the download ended");
        return download.Snapshot();
    }

    TexturePackDownload::Status Run(TexturePackDownload& download, Goal goal = Goal::Install)
    {
        download.Start(goal, folder);
        return Finish(download);
    }

    // The unfinished file as an earlier download of `bytes` left it.
    fs::path Part(Goal goal = Goal::Install) const
    {
        return folder / ((goal == Goal::Install ? ".R4Q.zip." : "R4Q.zip.") +
                         mscharged::platform::Sha256Hex(site.file).substr(0, 12) + ".part");
    }

    fs::path folder;
    Site site;
    std::string json, log;
};

void Offers()
{
    bool readable = false;
    Require(!ParseTexturePackOffer(R"({"pack": null})", &readable) && readable, "no pack");
    const auto json = OfferJson("PK..");
    const auto offer = ParseTexturePackOffer(json, &readable);
    Require(offer && readable, "a pack");
    Require(offer->name == "HD textures" && offer->author == "Someone" && offer->file_name == "R4Q.zip" &&
                offer->url == "https://files.example.org/R4Q.zip" && offer->page == "https://example.org/pack" &&
                offer->bytes == 4 && offer->sha256.size() == 64,
            "its fields");
    const auto with = [&](const std::string& from, const std::string& to) {
        auto text = json;
        text.replace(text.find(from), from.size(), to);
        return text;
    };
    // The author's page is a link and no more: a pack without a usable one is still offered.
    const auto author_page = [&](const std::string& value) {
        const auto linked = ParseTexturePackOffer(with("\"file_name\"", "\"author_page\": " + value + ", \"file_name\""));
        Require(linked && linked->author == "Someone", "offered with the author's page " + value);
        return linked->author_page;
    };
    Require(offer->author_page.empty(), "a server before 1.3.51 names no page");
    Require(author_page("\"https://www.youtube.com/@someone\"") == "https://www.youtube.com/@someone", "the author's page");
    for (const char* none : {"null", "\"\"", "3", "\"http://example.org\"", "\"javascript:alert(1)\"", "\"file:///etc/passwd\""})
        Require(author_page(none).empty(), std::string("no author's page: ") + none);
    for (const auto& bad : {std::string(), std::string("[]"), std::string(R"({"pack": 3})"), std::string(R"({"pack": {}})"),
                            with("HD textures", " "), with("Someone", "Some\\u0007one"), with("R4Q.zip\"", "../R4Q.zip\""),
                            with("https://files", "http://files"), with("https://example", "file://example"),
                            with("\"bytes\": 4", "\"bytes\": 0"), with("\"bytes\": 4", "\"bytes\": 9999999999999"),
                            with("\"sha256\": \"", "\"sha256\": \"f"), with("\"sha256\": \"", "\"hash\": \"")})
        Require(!ParseTexturePackOffer(bad, &readable) && !readable, "unreadable: " + bad);

    for (const char* name : {"R4Q.zip", "HD pack (v2).ZIP", "com.zip", "R4Q_1.0-b.zip"})
        Require(SafePackFileName(name), std::string("a file name: ") + name);
    for (const char* name : {"", ".zip", " .zip", ".R4Q.zip", "R4Q", "R4Q.exe", "../R4Q.zip", "a\\R4Q.zip", "C:R4Q.zip",
                             "a|b.zip", "a\nb.zip", "\xc3\xbc.zip", "con.zip", "LPT1.v2.zip"})
        Require(!SafePackFileName(name), std::string("no file name: ") + name);
}

void Asks()
{
    std::vector<HttpResponse> answers{{500, ""}, {200, "[]"}, {200, R"({"pack": null})"}, {200, OfferJson("PK..")}};
    std::size_t asked = 0;
    std::string log;
    {
        TexturePackDownload download([&](const std::string& line) { log += line + "\n"; },
                                     [&](const HttpRequest&) { return answers.at(asked++); });
        for (int n = 0; n < 6; ++n)
        {
            download.Ask("https://wfc.example.org");
            for (int wait = 0; wait < 2000 && download.Asking(); ++wait) std::this_thread::sleep_for(1ms);
        }
        Require(!download.Offer(), "no offer");
        download.Start(Goal::Install, "nowhere");
        Require(!download.Busy() && download.Snapshot().state == State::None, "nothing to start");
    }
    Require(asked == 3, "a server that failed is asked again, one that answered is not: " + std::to_string(asked));
    Require(log.find("HTTP 500") != std::string::npos && log.find("download: none") != std::string::npos, "the log: " + log);
}

void Installs(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    const auto status = test.Run(*download);
    Require(status.state == State::Done && status.goal == Goal::Install && status.file == test.folder / "R4Q.zip" &&
                status.received == test.site.file.size() && status.error.empty(),
            "installed: " + status.error + test.log);
    Require(Read(status.file) == test.site.file, "the whole file");
    Require(Names(test.folder) == std::vector<std::string>{"R4Q.zip"}, "nothing else in the folder");
    download->Forget();
    Require(download->Snapshot().state == State::None, "seen");

    // A second time: the player's pack stays as it is.
    Write(test.folder / "R4Q.zip", "mine");
    const auto again = test.Run(*download);
    Require(again.state == State::Failed && !again.browser_may_help, "a pack of that name is there");
    Require(Read(test.folder / "R4Q.zip") == "mine" && test.site.asked.size() == 1, "it was left alone");
}

void Saves(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    Write(test.folder / "R4Q.zip", "mine");
    const auto status = test.Run(*download, Goal::Save);
    Require(status.state == State::Done && status.goal == Goal::Save && status.file == test.folder / "R4Q (1).zip",
            "saved beside the other file: " + status.error);
    Require(Read(status.file) == test.site.file && Read(test.folder / "R4Q.zip") == "mine", "both files");
    Require(Names(test.folder).size() == 2, "no part is left");
}

// The connection breaks off: it goes on where it was, without the player.
void GoesOn(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    test.site.drops = {5000, 0, 0, 7000, 0};
    const auto status = test.Run(*download);
    Require(status.state == State::Done && Read(status.file) == test.site.file, "complete: " + status.error);
    Require(test.site.asked == std::vector<std::string>{"", "bytes=5000-", "bytes=5000-", "bytes=5000-", "bytes=12000-",
                                                        "bytes=12000-"},
            "each request goes on where the last one stopped");
}

// No connection: it fails, keeps its part, and the next download goes on.
void KeepsItsPart(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    test.site.drops = {5000, 0, 0, 0};
    auto status = test.Run(*download);
    Require(status.state == State::Failed && !status.error.empty() && !status.browser_may_help, "no connection");
    Require(fs::file_size(test.Part()) == 5000 && download->Partial(Goal::Install, test.folder) == 5000 &&
                download->Partial(Goal::Save, test.folder) == 0,
            "its part stays");
    test.site.asked.clear();
    status = test.Run(*download);
    Require(status.state == State::Done && Read(status.file) == test.site.file, "complete: " + status.error);
    Require(test.site.asked == std::vector<std::string>{"bytes=5000-"}, "it went on");
}

// The launcher closes in the middle (Play): the part stays for the next time.
void ClosesInTheMiddle(const fs::path& folder)
{
    Test test(folder);
    test.site.pause = 1ms;
    {
        auto download = test.Open();
        download->Start(Goal::Install, test.folder);
        for (int n = 0; n < 5000 && download->Snapshot().received < 20000; ++n) std::this_thread::sleep_for(1ms);
        Require(download->Busy(), "still at it");
    }
    const auto part = fs::file_size(test.Part());
    Require(part >= 20000 && part < test.site.file.size(), "a part stays: " + std::to_string(part));
    test.site.pause = 0ms;
    test.site.asked.clear();
    auto download = test.Open();
    const auto status = test.Run(*download);
    Require(status.state == State::Done && Read(status.file) == test.site.file, "complete: " + status.error);
    Require(test.site.asked == std::vector<std::string>{"bytes=" + std::to_string(part) + "-"}, "it went on");
}

void Cancels(const fs::path& folder)
{
    Test test(folder);
    test.site.pause = 1ms;
    auto download = test.Open();
    download->Start(Goal::Install, test.folder);
    for (int n = 0; n < 5000 && download->Snapshot().received < 20000; ++n) std::this_thread::sleep_for(1ms);
    download->Cancel();
    Require(download->Snapshot().stopping, "it is stopping");
    const auto status = Test::Finish(*download);
    Require(status.state == State::None && status.error.empty(), "nothing to report");
    Require(Names(test.folder).empty(), "nothing stays");
    // While it waits for the connection to come back.
    test.site.pause = 0ms;
    test.site.drops = {5000, 0, 0, 0};
    download->retry_wait = 60s;
    download->Start(Goal::Install, test.folder);
    for (int n = 0; n < 5000 && download->Snapshot().received < 5000; ++n) std::this_thread::sleep_for(1ms);
    std::this_thread::sleep_for(20ms);
    Require(download->Busy(), "it waits");
    download->Cancel();
    Require(Test::Finish(*download).state == State::None && Names(test.folder).empty(), "cancelled while waiting");
}

// The site gives a page instead of the file: the part stays, a browser may help.
void Refused(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    for (const std::pair<long, std::string>& answer :
         {std::pair<long, std::string>{200, "<!DOCTYPE html><title>Quota exceeded</title>"}, {200, "no"}, {403, "Forbidden"},
          {404, ""}, {429, "Too many"}})
    {
        Write(test.Part(), test.site.file.substr(0, 9000));
        test.site.answers = {answer};
        const auto status = test.Run(*download);
        Require(status.state == State::Failed && status.browser_may_help && !status.error.empty(),
                "refused: " + answer.second);
        Require(Read(test.Part()) == test.site.file.substr(0, 9000), "its part stays: " + answer.second);
    }
    // A server in trouble is asked again.
    test.site.answers = {{503, "Busy"}, {500, ""}};
    Require(test.Run(*download).state == State::Done, "it came back");
}

// Another file than the server names: nothing of it stays.
void AnotherFile(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    const auto file = test.site.file;
    const auto fails = [&](const std::string& what) {
        const auto status = test.Run(*download);
        Require(status.state == State::Failed && status.browser_may_help && Names(test.folder).empty(), what);
    };
    test.site.file[200000] ^= 1;
    fails("a changed byte");
    test.site.file = file + "x";
    fails("a longer file");
    test.site.file = file.substr(0, 100000);
    fails("a shorter file");
    Write(test.folder / (".R4Q.zip." + mscharged::platform::Sha256Hex(file).substr(0, 12) + ".part"), file.substr(0, 150000));
    fails("shorter than its part");
    test.site.file = file;
    Require(test.Run(*download).state == State::Done, "the right file");
}

// A site without parts sends the whole file again, which replaces the part.
void WithoutRanges(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    test.site.ranges = false;
    test.site.drops = {5000};
    const auto status = test.Run(*download);
    Require(status.state == State::Done && Read(status.file) == test.site.file, "complete: " + status.error);
    Require(test.site.asked == std::vector<std::string>{"", "bytes=5000-"}, "asked for the rest");
}

// Parts of older versions go; the player's own files stay.
void OlderParts(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    Write(test.folder / ".R4Q.zip.0123456789ab.part", "old");
    Write(test.folder / ".R4Q.zip.notes.part", "mine");
    Write(test.folder / ".Other.zip.0123456789ab.part", "another");
    Require(test.Run(*download).state == State::Done, "installed");
    Require(Names(test.folder) == std::vector<std::string>{".Other.zip.0123456789ab.part", ".R4Q.zip.notes.part", "R4Q.zip"},
            "only the older part went");
}

void NoFolder(const fs::path& folder)
{
    Test test(folder);
    auto download = test.Open();
    Write(test.folder, "a file");
    const auto status = test.Run(*download);
    Require(status.state == State::Failed && !status.browser_may_help && test.site.asked.empty(), "no folder there");
}

// Development captures need neither network nor a server.
void Previews()
{
    TexturePackDownload download;
    download.Preview("offer");
    Require(download.Offer() && !download.Busy(), "an offer");
    download.Preview("downloading");
    Require(download.Busy() && download.Snapshot().received > 0, "a download");
    download.Preview("refused");
    Require(download.Snapshot().browser_may_help, "a refusal");
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 2, "usage: launcher_texture_pack_download_tests FOLDER");
        const fs::path root = argv[1];
        Offers();
        Asks();
        const std::pair<const char*, void (*)(const fs::path&)> tests[] = {
            {"installs", Installs},     {"saves", Saves},
            {"goes-on", GoesOn},        {"keeps-part", KeepsItsPart},
            {"closes", ClosesInTheMiddle}, {"cancels", Cancels},
            {"refused", Refused},       {"another-file", AnotherFile},
            {"no-ranges", WithoutRanges}, {"older-parts", OlderParts},
            {"no-folder", NoFolder}};
        for (const auto& [name, test] : tests)
        {
            try
            {
                test(root / name);
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error(std::string(name) + ": " + error.what());
            }
        }
        Previews();
        fs::remove_all(root);
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAILED: %s\n", error.what());
        return 1;
    }
    std::puts("The texture pack's offer and download passed.");
    return 0;
}
