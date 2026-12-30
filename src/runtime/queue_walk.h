#pragma once

// The game's way to the match of the RANKED queue's offer: from both players'
// ACCEPT through the menus, RANKED's search, the connection's question and the
// teams to the kickoff. When the offer or the match falls through on the way,
// nobody is left on the search's screen, waiting for an opponent who doesn't
// come: the game goes back to the main menu, and the player is asked whether
// they stay in the queue. This class only decides what to do next; the host
// says what it sees of the game and does it.
#include "platform/queue_match.h"

#include <chrono>

namespace mscharged::runtime
{
class QueueWalk
{
public:
    using Time = std::chrono::steady_clock::time_point;

    // The game and the queue as they are now.
    struct Seen
    {
        bool going = false;     // the player's offer is on its way: both accepted, nothing fell through
        bool walking = false;   // the walk through the menus to RANKED is on
        bool can_stop = false;  // and hasn't left the player's menus yet
        bool flow = false;      // RANKED's search, and what follows it up to the match
        bool connected = false; // the two games are connected
        bool in_match = false;  // a match is played
        int failure = 0;        // why the game says the match fell through (ChargedQueueFailure): once each
    };
    enum class Do
    {
        Nothing,
        Failed,      // the match fell through (Why()): the server hears it, the player is asked
        NotArrived,  // the walk ended, but the search never came up
        StopWalk,    // the offer fell through before the walk left the player's menus: it stops
        LeaveSearch, // it fell through later: the search is left for the main menu, asked again until it is
        Over,        // the match began, or the game is back
    };

    // The walk begins, or the one that is on goes for the next offer now.
    void Start()
    {
        *this = QueueWalk{};
        on_ = true;
    }
    bool On() const { return on_; }
    // The two games met: from their connection on, the match may take as long
    // as the players need for their teams.
    bool Met() const { return on_ && met_ && !failed_; }
    int Why() const { return why_; }

    Do Step(const Seen& seen, Time now)
    {
        if (!on_) return Do::Nothing;
        met_ = met_ || seen.connected;
        flow_ = flow_ || seen.flow;
        // A match without the opponent's game: one the player started instead.
        if (seen.in_match)
            return met_ || failed_ || !seen.going ? End(Do::Over) : Fail(CHARGED_QUEUE_DECLINED);
        const bool somewhere = seen.walking || seen.flow || seen.connected;
        if (somewhere) gone_ = Time{};
        else if (gone_ == Time{}) gone_ = now;
        const auto gone = somewhere ? Time::duration{} : now - gone_;

        if (seen.going && !failed_)
        {
            if (seen.failure) return Fail(seen.failure);
            // Out of RANKED's screens without a word: the player left the
            // search with its own BACK.
            if (flow_ && gone >= kLeft) return Fail(CHARGED_QUEUE_DECLINED);
            if (!flow_ && gone >= kComesUp) return End(Do::NotArrived);
            return Do::Nothing;
        }
        if (seen.walking) return seen.can_stop ? End(Do::StopWalk) : Do::Nothing;
        // Connected all the same: the match goes on, or the connection closes
        // in a moment.
        if (seen.connected) return Do::Nothing;
        if (seen.flow)
        {
            if (now - asked_ < kAskAgain) return Do::Nothing;
            asked_ = now;
            return Do::LeaveSearch;
        }
        // (The search comes up a moment after the walk.)
        return gone >= (flow_ ? kBack : kComesUp) ? End(Do::Over) : Do::Nothing;
    }

private:
    static constexpr std::chrono::seconds kLeft{3}, kBack{1}, kComesUp{20}, kAskAgain{1};

    Do Fail(int why)
    {
        failed_ = true;
        why_ = why;
        return Do::Failed;
    }
    Do End(Do how)
    {
        on_ = false;
        return how;
    }

    bool on_ = false, met_ = false, flow_ = false, failed_ = false;
    int why_ = 0;
    Time gone_{};  // since when none of its screens shows
    Time asked_{}; // when the search was last left
};

} // namespace mscharged::runtime
