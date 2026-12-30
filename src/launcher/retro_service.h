#pragma once

#include "launcher/background_job.h"
#include "platform/retro_account.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace mscharged::launcher
{
// The Achievements page's side of RetroAchievements: signing in and out, and
// the list of the game's achievements with those the player has. Requests run
// on threads of their own; Poll, called every frame, takes their answers.
class RetroService
{
public:
    enum class Trouble
    {
        None,
        Network,  // the site could not be reached
        Password, // the name or the password is wrong
        Again,    // the saved sign-in is not taken any more: signed out
        Refused,  // anything else the site says (`words`)
        Disc,     // the disc image cannot be read
        File,     // the sign-in cannot be saved (`words`)
    };
    struct Status
    {
        std::string user; // empty: signed out
        bool signing_in = false, loading = false;
        std::optional<platform::RetroGame> game; // of the disc shown last; id 0: the site has none for it
        Trouble trouble = Trouble::None;
        std::string words;
    };

    // `account`: RetroAccountFile; `version`: this build's; `send`: a test's.
    RetroService(std::filesystem::path account, const std::string& version, platform::RetroSend send = {});
    ~RetroService(); // stops what is asked

    const Status& Poll();
    // The password goes to the site and is forgotten here.
    void SignIn(const std::string& user, std::string password);
    void SignOut();
    // The page shows, for this disc image: gets its list once.
    void Show(const std::filesystem::path& disc);
    void Refresh() { shown_.reset(); }

private:
    void Fail(const std::exception_ptr& error, bool signing_in);
    void Cancel(std::shared_ptr<platform::HttpCancel>& cancel);

    std::filesystem::path file_;
    std::string user_agent_;
    platform::RetroSend send_;
    std::optional<platform::RetroAccount> account_;
    Status status_;
    std::optional<std::filesystem::path> shown_; // whose list is there or on its way
    std::shared_ptr<platform::HttpCancel> sign_in_cancel_, list_cancel_;
    BackgroundJob<platform::RetroAccount> sign_in_;
    BackgroundJob<platform::RetroGame> list_;
};
}
