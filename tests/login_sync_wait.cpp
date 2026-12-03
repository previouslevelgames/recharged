// The wait of a set's game for DWC's friend list sync after its WFC login
// (src/platform/login_sync_wait.h), run frame by frame at the frame rates
// players have: the search must never start while the sync runs (DWC refuses
// it, the game shows its matchmaking error and the set ends), however fast
// the menus run and however many sets one game plays, and the wait still
// ends after 10 s of a sync that never ends.
#include "platform/login_sync_wait.h"

#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>

using mscharged::platform::LoginSyncWait;
using Clock = LoginSyncWait::Clock;
using namespace std::chrono_literals;

namespace
{
unsigned checks = 0;
void Check(bool value, const std::string& message)
{
    ++checks;
    if (!value) throw std::runtime_error(message);
}

// One login's end at `fps`: the login screen is through `before` ahead of
// the sync's end (DWC syncs until then), and calls the wait every frame until
// it lets the search go. The time the search started, after the sync's end.
Clock::duration RunLogin(LoginSyncWait& wait, Clock::time_point& now, int fps, Clock::duration before)
{
    const auto frame = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps));
    wait.Begin();
    const Clock::time_point sync_end = now + before;
    while (wait.Waits(now < sync_end, now)) now += frame;
    return now - sync_end;
}

void SyncChecks()
{
    // The sync takes about 2.4 s on every machine; the login screen is
    // through well before it ends. A first set and a second one in the same
    // game (Jimboom's 240 FPS: the second's search went 1 s into its sync).
    for (int fps : {30, 60, 120, 144, 165, 240, 360, 500, 1000})
    {
        const auto frame = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps));
        Clock::time_point now{};
        LoginSyncWait wait;
        for (int set = 1; set <= 20; ++set)
        {
            const auto late = RunLogin(wait, now, fps, 2400ms);
            Check(late >= 0s && late <= frame,
                  "set " + std::to_string(set) + " at " + std::to_string(fps) + " FPS searched while DWC synced");
            now += 7min; // the set's match
        }
    }

    // A sync that is over when the login screen is through: no wait.
    {
        Clock::time_point now{};
        LoginSyncWait wait;
        wait.Begin();
        Check(!wait.Waits(false, now), "A login without a running sync waited");
    }

    // A sync that never ends: the search goes after 10 s, at any frame rate,
    // and the next login waits its full 10 s again.
    for (int fps : {60, 240, 1000})
    {
        Clock::time_point now{};
        LoginSyncWait wait;
        for (int login = 0; login < 3; ++login)
        {
            const Clock::time_point start = now;
            wait.Begin();
            const auto frame = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps));
            while (wait.Waits(true, now)) now += frame;
            const auto waited = now - start;
            Check(waited >= LoginSyncWait::kLimit && waited < LoginSyncWait::kLimit + frame + 1ms,
                  "An endless sync at " + std::to_string(fps) + " FPS waited "
                      + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(waited).count())
                      + " ms in login " + std::to_string(login + 1));
            now += 1min;
        }
    }

    // The wait counts from the first frame the sync is seen, not from Begin:
    // a player who chooses the Mii first (the login begins at the Mii screen)
    // still gets the full wait.
    {
        Clock::time_point now{};
        LoginSyncWait wait;
        wait.Begin();
        now += 5min;
        const Clock::time_point start = now;
        while (wait.Waits(true, now)) now += 4ms;
        Check(now - start >= LoginSyncWait::kLimit, "A login that began long before the sync waited less than 10 s");
    }
}
} // namespace

int main()
{
    try
    {
        SyncChecks();
        std::printf("Login sync wait: %u checks; searches wait out DWC's friend list sync at 30 to 1000 FPS in 20 "
                    "sets of one game, and an endless sync lets the search go after 10 s at any frame rate.\n",
                    checks);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Login sync wait: %s\n", error.what());
        return 1;
    }
}
