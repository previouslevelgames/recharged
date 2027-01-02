#pragma once

#include "bootstrap/launch_options.h"
#include "launcher/competitive_service.h"
#include "overlay/console_profile_model.h"
#include "platform/game_release.h"
#include "platform/save_import.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

// The player's online profile where the game has no launcher (a console): the
// Mii they go online with, and the menus' ACCOUNT page, which makes the
// profile, signs in with Discord by a phone and changes the name and face.
// The game reads its Mii database when it starts and keeps it, so nothing is
// written there while it runs: what changes waits in a file of the data
// folder for the next start.
namespace mscharged::runtime
{
using ConsoleProfileLog = std::function<void(const std::string&)>;

// Before the game's save is opened: what waits from the last run goes into it,
// and the player's own Mii is found (online.mii), or a new one made, named
// `user_name`, so that a profile made in this run can play at once. Sets
// ResolvedLaunch::competitive_mii; never throws.
void PrepareConsoleProfile(ResolvedLaunch& launch, const GameRelease& release,
                           const std::filesystem::path& executable_directory, const std::string& user_name,
                           const ConsoleProfileLog& log);

class ConsoleProfile
{
public:
    using Clock = std::chrono::steady_clock;
    // What the running game does about it: its online parts start (again) with
    // the saved session, or stop.
    enum class News { None, Start, Stop };

    ConsoleProfile(const ResolvedLaunch& launch, const GameRelease& release,
                   const std::filesystem::path& executable_directory, ConsoleProfileLog log);

    // Each frame, between the game's: `shown`: ACCOUNT is open (the server is
    // asked only then).
    News Service(bool shown, Clock::time_point now);
    // ACCOUNT's model as of the last Service.
    const overlay::ConsoleProfileModel& Model() const { return model_; }
    void Do(const overlay::ConsoleProfileAction& action, Clock::time_point now);

private:
    using Status = launcher::CompetitiveService::Status;
    void Open(Clock::time_point now);
    void SignedIn(const Status& status);
    void KeepOnlineFace(const std::string& online);
    void FindOwnMii(const Status& status);
    void NewFace();
    // The own Mii as it is now, for the next start; its face for the profile.
    void KeepMii(const std::string& name);
    void Build(const Status& status, Clock::time_point now);

    const std::string server_;
    const std::filesystem::path session_, discord_link_, waiting_, save_folder_;
    const platform::SaveTitle title_;
    const std::string game_; // R4QE, R4QP...
    const std::array<unsigned char, 8> own_;
    const ConsoleProfileLog log_;

    std::unique_ptr<launcher::CompetitiveService> service_;
    Clock::time_point shown_at_{};
    Clock::time_point opened_at_{};
    overlay::ConsoleProfileModel model_;
    std::string record_, saved_;                  // the own Mii (74 bytes), and as the save has it
    std::optional<platform::MiiOnlineSlot> slot_; // its login, when it has been online
    bool known_ = false;                          // it plays for a profile already
    std::string name_, asked_name_;               // Make: as typed, and the one the server was asked about
    Clock::time_point typed_at_{};
    bool creating_ = false, resuming_ = false, was_in_ = false, restart_ = false;
    std::optional<std::string> renaming_; // Account: the new name on its way
    std::uint64_t rename_serial_ = 0;
    std::optional<Clock::time_point> face_at_; // the face changed: sent once it rests
    std::uint64_t sign_ins_ = 0;
    std::string error_, logged_; // the page's, and the server's the log has
    News news_ = News::None;
    std::string qr_url_;
};
} // namespace mscharged::runtime
