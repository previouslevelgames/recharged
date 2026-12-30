#pragma once

#include "platform/achievement_memory.h"
#include "platform/retro_account.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

struct rc_client_t;
struct rc_api_server_response_t;

namespace mscharged::platform
{
// RetroAchievements while the game runs: signs in with the account kept on
// this computer, gets the achievements of the disc's game and has the site's
// own library judge their conditions on the game's values
// (AchievementMemory), as often as the console draws a picture. Always the
// site's casual mode, the only one for a port like this. The library runs on
// the thread that calls Frame; the requests wait on a thread of their own.
class RetroClient
{
public:
    using Clock = std::chrono::steady_clock;

    enum class State
    {
        Starting,   // signing in or getting the achievements, or waiting to try again
        Ready,
        NoSet,      // the site has no achievements for this disc
        SignedOut,  // the site does not take the sign-in any more
    };

    struct Options
    {
        RetroAccount account;
        std::string user_agent;
        // The disc's hash (RetroDiscHash), taken on the requests' thread.
        std::function<std::string()> disc_hash;
        std::function<void(const std::string&)> log;
        RetroSend send; // a test's own; else HttpGet
    };

    // Something to tell the player.
    struct News
    {
        enum class Kind
        {
            Ready,     // `unlocked` of `total` are the player's
            Unlocked,  // `achievement`
            Completed, // the last one of `title`'s
            NoSet,
            SignedOut,
            Offline,   // an unlock could not be sent yet; it is tried again
            Online,    // and now they are
        };
        Kind kind;
        RetroAchievement achievement{};
        unsigned unlocked = 0, total = 0;
        std::string title{};
    };

    explicit RetroClient(Options options);
    ~RetroClient();
    RetroClient(const RetroClient&) = delete;
    RetroClient& operator=(const RetroClient&) = delete;
    // Before the program ends (the destructor does it too): waits up to
    // `kFinish` for an unlock that is on its way to the site.
    void Finish();
    static constexpr std::chrono::milliseconds kFinish{3000};

    // Once a frame, after the game's own: its values (none before it has set
    // itself up), and whether what is played counts (AchievementRule).
    void Frame(const ChargedAchievementValues* values, bool counts, Clock::time_point now);

    State Now() const { return state_; }
    std::optional<News> TakeNews();
    // The game's achievements, once Ready.
    std::vector<RetroAchievement> Achievements() const;

private:
    struct Library; // the library's callbacks
    struct Job
    {
        HttpRequest request;
        void (*done)(const rc_api_server_response_t*, void*) = nullptr;
        void* data = nullptr;
        HttpResponse response;
        std::string error; // no answer
    };

    static bool IsUnlock(const Job& job);
    void Run();
    void Deliver();
    void SignIn();
    void Load();
    void TryAgain(Clock::time_point now, const std::string& what);
    void Say(News news) { news_.push_back(std::move(news)); }

    Options options_;
    AchievementMemory memory_;
    rc_client_t* client_ = nullptr;
    State state_ = State::Starting;
    enum class Step { SignIn, Asked, Load } step_ = Step::SignIn;
    std::string hash_;
    Clock::time_point next_{};      // when the current step is due
    Clock::time_point due_{};       // the next judgement
    Clock::time_point idle_{};
    Clock::time_point now_{};
    unsigned tries_ = 0;
    bool counting_ = false;
    std::deque<News> news_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_, finished_;
    bool sending_unlock_ = false, stop_ = false;
    std::optional<std::string> found_hash_, hash_error_; // from the worker
    std::shared_ptr<HttpCancel> cancel_;
    std::thread worker_;
};
}
