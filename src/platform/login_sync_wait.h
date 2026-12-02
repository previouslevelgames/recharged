#pragma once

#include <chrono>

// The wait of a set's game (and of Play RANKED) between its WFC login and its
// RANKED search (competitive_match.cpp), apart from the game so that a test
// can run it frame by frame. After the login, DWC syncs the friend list with
// the server (DWC_STATE_UPDATE_SERVERS, about 2.4 s), and it refuses to start
// a search meanwhile: the game would show its matchmaking error. The retail
// menus always outlast the sync; the walk, which passes them by itself, waits
// for it, at most 10 s. In real time: the menus run at the display's frame
// rate (a wait of 600 frames was 2.5 s at 240 FPS). Each login waits anew.
namespace mscharged::platform
{
class LoginSyncWait
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds kLimit{10};

    // A login of the walk begins: its sync is waited for from its start.
    void Begin() { waiting_ = false; }

    // The login screen is through at `now`, with DWC syncing the friend list
    // or not: true while the search waits.
    bool Waits(bool syncing, Clock::time_point now)
    {
        if (!syncing) return false;
        if (!waiting_)
        {
            waiting_ = true;
            since_ = now;
        }
        return now - since_ < kLimit;
    }

private:
    bool waiting_ = false;
    Clock::time_point since_{};
};
} // namespace mscharged::platform
