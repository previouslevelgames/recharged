#pragma once

// Whether the game is in RANKED itself: on the way there, in its search or
// what follows it, in the match or on its results. The game's own flag stays
// set after a RANKED match, as long as the game rests on its online menu
// (where the ONLINE hub stands in for it): the player is free for the next
// match there. This class only decides; the host says what it sees of the
// game.
#include <chrono>

namespace mscharged::runtime
{
class InRanked
{
public:
    using Time = std::chrono::steady_clock::time_point;

    // `flag`: the game's own (ChargedWfcSnapshot::ranked_online). `busy`: it
    // is on the way to RANKED, shows its search or what follows it, is
    // connected to another machine or in a match.
    void See(bool flag, bool busy, Time now)
    {
        if (flag && (busy || !flag_))
        {
            on_ = true;
            busy_ = now;
        }
        else if (!flag || now - busy_ >= kSettles) on_ = false;
        flag_ = flag;
    }
    bool On() const { return on_; }

private:
    // The search comes up a moment after the way there ended, and the host
    // reads the game's screens once a second.
    static constexpr std::chrono::seconds kSettles{2};

    bool on_ = false, flag_ = false;
    Time busy_{}; // when it was last seen busy
};

} // namespace mscharged::runtime
