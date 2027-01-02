#include "runtime/console_profile.h"

#include "bootstrap/config.h"
#include "bootstrap/texts.h"
#include "platform/base64.h"
#include "platform/mii_head.h"
#include "platform/mii_maker.h"
#include "platform/name_glyphs.h"
#include "platform/profile_service.h"
#include "platform/utf8.h"

#include <algorithm>
#include <ctime>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>
#include <utility>

namespace mscharged::runtime
{
namespace
{
namespace fs = std::filesystem;
using State = launcher::CompetitiveService::State;
using Stage = overlay::ConsoleProfileModel::Stage;
using texts::T;

constexpr std::size_t kRecord = platform::mii::kMiiRecordBytes;

// What waits for the next start: this word, then the own Mii's record
// (changed here), or the record and the online slot of a profile from
// elsewhere (the slot is missing when the server has none for this version).
constexpr std::string_view kOwn = "RMI1", kOther = "RMI2";

struct Waiting
{
    bool other = false;
    std::string record, slot;
};

fs::path WaitingFile(const fs::path& executable_directory)
{
    return DataFolder(executable_directory) / "own-mii.next";
}

std::optional<Waiting> ReadWaiting(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    const std::string bytes{std::istreambuf_iterator<char>(in), {}};
    const bool other = bytes.compare(0, kOther.size(), kOther) == 0;
    if (!other && bytes.compare(0, kOwn.size(), kOwn) != 0) return std::nullopt;
    const std::size_t slot = bytes.size() < kOwn.size() + kRecord ? 1 : bytes.size() - kOwn.size() - kRecord;
    if (slot != 0 && (!other || slot != platform::kOnlineSlotBytes)) return std::nullopt;
    return Waiting{other, bytes.substr(kOwn.size(), kRecord), bytes.substr(kOwn.size() + kRecord)};
}

void WriteWaiting(const fs::path& file, const Waiting& waiting)
{
    fs::create_directories(file.parent_path());
    fs::path next = file;
    next += ".tmp";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << (waiting.other ? kOther : kOwn) << waiting.record << waiting.slot;
        out.close();
        if (!out) throw std::runtime_error("cannot write " + next.filename().string());
    }
    fs::rename(next, file);
}

platform::SaveTitle TitleOf(const GameRelease& release) { return {release.title_id, 0x1001, release.title_group}; }

fs::path SaveFolderOf(const ResolvedLaunch& launch, const GameRelease& release, const fs::path& executable_directory)
{
    return TitleSaveFolder(ResolveSaveFolder(launch.settings, launch.config.path, executable_directory),
                           release.title_id);
}

std::uint32_t Random()
{
    return std::random_device{}();
}

// What was typed as a profile's name: without what no font shows and the
// spaces around it.
std::string Trimmed(const std::string& typed)
{
    const std::string name = platform::PlainText(typed);
    const auto first = name.find_first_not_of(" \t");
    return first == std::string::npos ? std::string() : name.substr(first, name.find_last_not_of(" \t") - first + 1);
}

// 1 to 32 characters, none a control character (the server says the rest).
bool ValidName(const std::string& trimmed)
{
    std::size_t characters = 0;
    for (std::size_t at = 0; at < trimmed.size(); ++characters)
    {
        const auto c = platform::NextCodepoint(trimmed, at);
        if (!c || *c < 0x20 || (*c >= 0x7F && *c < 0xA0)) return false;
    }
    return characters >= 1 && characters <= 32;
}

// What waits from the last run goes into the save. A profile from elsewhere
// brings its Mii, which becomes the player's own (returned).
std::optional<std::array<unsigned char, 8>> TakeWaiting(const Waiting& waiting, const fs::path& folder,
                                                        const platform::SaveTitle& title, const ConsoleProfileLog& log)
{
    const auto id = platform::MiiRecordCreateId(waiting.record);
    const auto backups = folder / "backups";
    if (!waiting.slot.empty())
        if (const auto slot = platform::ReadOnlineSlot(waiting.slot))
        {
            platform::RestoreOnlineSlot(*slot, waiting.record, folder, title, backups);
            log("Profile: its Mii and friend code are on this console");
            return id;
        }
    try
    {
        platform::ReplaceMii(waiting.record, folder, title, backups);
    }
    catch (const platform::MiiNotFound&)
    {
        platform::AddMii(waiting.record, folder, title, backups);
    }
    log("Profile: your Mii has its new name and face");
    return waiting.other ? std::optional(id) : std::nullopt;
}
} // namespace

void PrepareConsoleProfile(ResolvedLaunch& launch, const GameRelease& release,
                           const fs::path& executable_directory, const std::string& user_name,
                           const ConsoleProfileLog& log)
{
    try
    {
        const auto folder = SaveFolderOf(launch, release, executable_directory);
        const auto title = TitleOf(release);
        auto own = platform::ParseMiiCreateId(launch.settings.online_mii);
        const auto file = WaitingFile(executable_directory);
        if (const auto waiting = ReadWaiting(file))
        {
            try
            {
                if (const auto other = TakeWaiting(*waiting, folder, title, log)) own = other;
            }
            catch (const std::exception& error)
            {
                log(std::string("Profile: the Mii that waited is not in the save (") + error.what() + ")");
            }
            std::error_code ignored;
            fs::remove(file, ignored); // tried once: a start never fails on it again
        }
        const auto installed = platform::InstalledMiis(folder, title);
        const auto here = [&](const auto& wanted) {
            return std::any_of(installed.miis.begin(), installed.miis.end(), wanted);
        };
        if (!own || !here([&](const platform::InstalledMii& mii) { return mii.create_id == *own; }))
        {
            own.reset();
            // (Those that have been online come first.)
            if (!installed.miis.empty()) own = installed.miis.front().create_id;
            else if (installed.state == platform::MiiDatabaseState::Missing
                     || installed.state == platform::MiiDatabaseState::Ready)
            {
                const auto record = platform::MakeRandomMii(platform::FitMiiName(user_name), Random(),
                                                            std::int64_t(std::time(nullptr)));
                platform::AddMii(record, folder, title, folder / "backups");
                own = platform::MiiRecordCreateId(record);
                log("Profile: a new Mii for you, " + platform::MiiRecordName(record));
            }
            else
                log("Profile: no own Mii (" + (installed.error.empty() ? "the Mii database is damaged" : installed.error)
                    + ")");
        }
        if (!own) return;
        launch.competitive_mii = *own;
        const auto text = platform::MiiCreateIdText(*own);
        if (launch.settings.online_mii != text)
        {
            launch.settings.online_mii = text;
            SaveSettings(launch.config.path, [&](Settings& settings) { settings.online_mii = text; });
        }
    }
    catch (const std::exception& error)
    {
        log(std::string("Profile: your Mii is not ready (") + error.what() + ")");
    }
}

ConsoleProfile::ConsoleProfile(const ResolvedLaunch& launch, const GameRelease& release,
                               const fs::path& executable_directory, ConsoleProfileLog log)
    : server_(launch.settings.profile_server),
      session_(platform::ProfileSessionFile(DataFolder(executable_directory), launch.config.path)),
      discord_link_(platform::DiscordLinkFile(DataFolder(executable_directory), launch.config.path)),
      waiting_(WaitingFile(executable_directory)), save_folder_(SaveFolderOf(launch, release, executable_directory)),
      title_(TitleOf(release)), game_(release.game_id, 4), own_(launch.competitive_mii), log_(std::move(log))
{
    model_.available = true;
}

// ACCOUNT opens: the own Mii as the save has it, and the server asked.
void ConsoleProfile::Open(Clock::time_point now)
{
    opened_at_ = now;
    if (record_.empty())
        try
        {
            for (const auto& mii : platform::InstalledMiis(save_folder_, title_).miis)
                if (mii.create_id == own_)
                {
                    record_ = saved_ = mii.record;
                    slot_ = platform::ReadOnlineSlot(mii.slot);
                    name_ = mii.name;
                }
        }
        catch (const std::exception& error)
        {
            log_(std::string("Profile: your Mii cannot be read (") + error.what() + ")");
        }
    const auto session = platform::LoadProfileSession(session_);
    const auto server = platform::ProfileServerAddress(server_, nullptr);
    resuming_ = session && server && session->server == *server;
    error_.clear();
    sign_ins_ = 0;
    service_ = std::make_unique<launcher::CompetitiveService>(session_, discord_link_);
    service_->SetServer(server_);
}

// A new face, the Wii's own random one, for the same Mii: who it is online
// (its create ID) and its name stay.
void ConsoleProfile::NewFace()
{
    if (record_.size() != kRecord) return;
    platform::mii::WriteMiiFace(
        platform::mii::ReadMiiFace(platform::MakeRandomMii("Mii", Random(), std::int64_t(std::time(nullptr)))), record_);
}

void ConsoleProfile::KeepMii(const std::string& name)
{
    if (record_.size() != kRecord) return;
    try
    {
        platform::SetMiiRecordName(record_, platform::FitMiiName(name, platform::MiiRecordName(record_)));
        std::error_code ignored;
        if (record_ == saved_) fs::remove(waiting_, ignored);
        else WriteWaiting(waiting_, {false, record_, {}});
    }
    catch (const std::exception& error)
    {
        error_ = T("switch.profile.save_failed", {{"error", error.what()}});
        log_(std::string("Profile: your Mii is not saved (") + error.what() + ")");
    }
    if (service_) service_->ChooseMii(record_);
}

// Signed in to the profile this console's Mii plays for already: with the face
// it has online (changed on a PC meanwhile), not one only tried out here.
void ConsoleProfile::KeepOnlineFace(const std::string& online)
{
    record_ = online.size() == kRecord && platform::MiiRecordCreateId(online) == own_ ? online : saved_;
    if (record_.size() == kRecord) KeepMii(platform::MiiRecordName(record_));
    news_ = News::Start;
}

// A new sign-in to a profile that may have a Mii of its own (from a PC, or of
// the Discord account).
void ConsoleProfile::FindOwnMii(const Status& status)
{
    const auto& restore = status.restore;
    std::optional<Waiting> other;
    for (const auto& saved : restore.slots)
    {
        if (saved.game != game_) continue;
        const auto slot = platform::ReadOnlineSlot(saved.bytes);
        if (!slot) continue;
        if (slot->create_id == own_)
        {
            KeepOnlineFace(restore.mii);
            return;
        }
        if (other) continue;
        Waiting found{true, {}, slot->bytes};
        found.record = restore.mii.size() == kRecord && platform::MiiRecordCreateId(restore.mii) == slot->create_id
            ? restore.mii
            : slot->bytes.substr(platform::kOnlineSlotMiiOffset, kRecord);
        if (platform::MiiRecordCreateId(found.record) == slot->create_id) other = std::move(found);
    }
    if (!other && restore.mii.size() == kRecord)
    {
        if (platform::MiiRecordCreateId(restore.mii) == own_)
        {
            KeepOnlineFace(restore.mii);
            return;
        }
        other = Waiting{true, restore.mii, {}};
    }
    if (!other)
    {
        // A profile without a Mii yet: this one is its own.
        KeepMii(status.player.name);
        news_ = News::Start;
        return;
    }
    try
    {
        WriteWaiting(waiting_, *other);
        restart_ = true;
        news_ = News::Stop;
        log_("Profile: signed in as " + status.player.name + ", whose Mii comes with the next start");
    }
    catch (const std::exception& error)
    {
        error_ = T("switch.profile.save_failed", {{"error", error.what()}});
        news_ = News::Start;
    }
}

void ConsoleProfile::SignedIn(const Status& status)
{
    // The session this console had already: the game plays with it.
    if (std::exchange(resuming_, false)) return;
    error_.clear();
    if (std::exchange(creating_, false))
    {
        log_("Profile: signed in as " + status.player.name);
        // (A Mii that played already keeps its name.)
        KeepMii(known_ ? platform::MiiRecordName(record_) : status.player.name);
        news_ = News::Start;
    }
    else FindOwnMii(status);
}

ConsoleProfile::News ConsoleProfile::Service(bool shown, Clock::time_point now)
{
    using namespace std::chrono_literals;
    if (shown) shown_at_ = now;
    if (shown && !service_ && !restart_) Open(now);
    if (!service_) return std::exchange(news_, News::None);
    const auto status = service_->Snapshot();
    if (status.state == State::Unavailable && !status.error.empty() && logged_ != status.error)
    {
        logged_ = status.error;
        log_("Profile: the server does not answer (" + status.error + ")");
    }
    if (status.state == State::SignedIn && status.sign_ins != sign_ins_ && !status.busy)
    {
        sign_ins_ = status.sign_ins;
        was_in_ = true;
        SignedIn(status);
    }
    if (status.state == State::SignedOut && !status.busy)
    {
        if (std::exchange(was_in_, false))
        {
            news_ = News::Stop;
            log_("Profile: signed out");
        }
        // (A session the server no longer knows.)
        else if (std::exchange(resuming_, false)) news_ = News::Stop;
        creating_ = false;
        // Whether the save's Mii plays for a profile, which then goes on.
        if (slot_)
        {
            const auto profile = std::uint32_t(slot_->profile_id);
            service_->LookUpMiis({profile});
            known_ = std::any_of(status.known_miis.begin(), status.known_miis.end(),
                                 [&](const auto& known) { return known.first == profile; });
        }
        // Whether the name is free, asked once it rests a moment.
        const auto name = Trimmed(name_);
        if (!known_ && status.info.Profiles() && ValidName(name) && name != asked_name_ && now - typed_at_ >= 400ms)
        {
            asked_name_ = name;
            service_->CheckName(name);
        }
    }
    if (renaming_ && status.profile_serial != rename_serial_ && !status.busy)
    {
        renaming_.reset();
        if (status.profile_error.empty()) KeepMii(status.player.name);
    }
    if (face_at_ && (now - *face_at_ >= 1500ms || !shown) && !status.busy)
    {
        face_at_.reset();
        if (status.state == State::SignedIn) KeepMii(status.player.name);
    }
    Build(status, now);
    // Left: nothing is asked any more once what was under way is done.
    if (restart_ || (!shown && now - shown_at_ > 2s && !service_->Snapshot().busy && !face_at_ && !renaming_))
    {
        service_.reset();
        creating_ = was_in_ = false;
    }
    return std::exchange(news_, News::None);
}

void ConsoleProfile::Build(const Status& status, Clock::time_point now)
{
    auto& model = model_;
    const auto said = [](const std::string& text) {
        return text.empty() || text.back() == '.' ? text : text + ".";
    };
    model.working = status.busy || creating_ || renaming_.has_value();
    model.face = record_.size() == kRecord ? "miidata:" + platform::Base64Encode(record_) : std::string();
    model.discord_offered = status.info.discord;
    model.changed = record_ != saved_;
    model.continuing = false;
    model.note.clear();
    model.blocked.clear();
    model.error = error_;
    const auto nameNote = [&](const std::string& name, const std::string& own) {
        if (name.empty() || name == own || status.checked_name != name || !status.name_free) return std::string();
        return std::string(*status.name_free ? T("match_setup.profile_page.create.name_free")
                                             : T("match_setup.profile_page.create.name_taken"));
    };
    if (restart_)
    {
        model.stage = Stage::Restart;
        model.name = status.player.name;
        return;
    }
    switch (status.state)
    {
    case State::NoServer:
    case State::Unavailable: model.stage = Stage::NoAnswer; return;
    case State::Connecting: model.stage = Stage::Connecting; return;
    case State::SigningIn: model.stage = Stage::Scan; break;
    case State::SignedOut:
    {
        model.stage = Stage::Make;
        model.name = name_;
        model.continuing = known_;
        if (model.error.empty()) model.error = said(status.mii_error.empty() ? status.error : status.mii_error);
        const auto name = Trimmed(name_);
        if (known_) break;
        // (Not before the server said whether this Mii plays already, if it does.)
        if (slot_ && now - opened_at_ < std::chrono::seconds(6)
            && std::find(status.known_asked.begin(), status.known_asked.end(), std::uint32_t(slot_->profile_id))
                == status.known_asked.end())
            model.working = true;
        model.note = nameNote(name, {});
        if (record_.empty()) model.blocked = T("switch.profile.no_mii");
        else if (!status.info.mii) model.blocked = T("match_setup.choices.no_mii");
        else if (name.empty()) model.blocked = T("match_setup.profile_page.create.choose_name");
        else if (!ValidName(name)) model.blocked = T("match_setup.profile_page.create.name_rule");
        else if (status.checked_name == name && status.name_free && !*status.name_free)
            model.blocked = T("match_setup.profile_page.create.name_taken");
        break;
    }
    case State::SignedIn:
        model.name = status.player.name;
        model.discord_name = status.player.MiiAccount() ? std::string() : status.player.discord;
        if (status.discord_choice)
        {
            model.stage = Stage::Choice;
            model.other = status.discord_choice->player.name;
            return;
        }
        model.stage = status.connecting_discord ? Stage::Scan : Stage::Account;
        if (model.error.empty())
            model.error = said(status.connect_error.empty() ? status.profile_error : status.connect_error);
        break;
    }
    if (model.stage != Stage::Scan) return;
    model.code = status.code;
    model.url = status.url;
    if (qr_url_ != status.url)
    {
        qr_url_ = status.url;
        const auto qr = overlay::EncodeQr(status.url);
        model.qr = qr ? std::make_shared<const overlay::QrCode>(*qr) : nullptr;
    }
}

void ConsoleProfile::Do(const overlay::ConsoleProfileAction& action, Clock::time_point now)
{
    if (!service_) return;
    const auto status = service_->Snapshot();
    const bool in = status.state == State::SignedIn;
    if (action.name)
    {
        if (!in)
        {
            name_ = *action.name;
            typed_at_ = now;
        }
        else if (const auto name = Trimmed(*action.name); !ValidName(name))
            error_ = T("match_setup.profile_page.create.name_rule");
        else if (name != status.player.name)
        {
            error_.clear();
            renaming_ = name;
            rename_serial_ = status.profile_serial;
            service_->Rename(name);
        }
    }
    if (action.face)
    {
        NewFace();
        if (in) face_at_ = now;
    }
    if (action.create && !in)
    {
        error_.clear();
        creating_ = true;
        if (known_ && slot_) service_->SaveSignIn(slot_->user_id, slot_->gsbrcd);
        else service_->MiiSignIn(Trimmed(name_));
    }
    if (action.discord)
    {
        error_.clear();
        service_->SignIn();
    }
    if (action.stop) service_->StopSignIn();
    if (action.merge)
    {
        if (*action.merge) service_->TakeOver();
        else service_->DropDiscordChoice();
    }
    if (action.sign_out) service_->SignOut();
}
} // namespace mscharged::runtime
