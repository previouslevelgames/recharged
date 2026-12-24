// The way to the match of the RANKED queue's offer (queue_walk.h): the player
// is never left waiting on the search's screen, whatever falls through. And
// whether the game is in RANKED itself (in_ranked.h): not any more on its
// online menu after a match, where the player is free for the next one.
#include "runtime/in_ranked.h"
#include "runtime/queue_walk.h"

#include <cstdio>

using mscharged::runtime::QueueWalk;
using Do = QueueWalk::Do;
using namespace std::chrono_literals;

namespace
{
unsigned checks = 0, failures = 0;
void Check(bool value, const char* what)
{
    ++checks;
    if (!value)
    {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

// A walk whose clock runs in tenths of a second.
struct Run
{
    QueueWalk walk;
    QueueWalk::Seen seen;
    QueueWalk::Time now{std::chrono::hours(1)};

    Run()
    {
        seen.going = seen.walking = seen.can_stop = true;
        walk.Start();
    }
    // `seen` for `time`: the first thing to do in it, or nothing.
    Do For(std::chrono::milliseconds time)
    {
        for (const auto end = now + time; now < end; now += 100ms)
            if (const Do act = walk.Step(seen, now); act != Do::Nothing)
            {
                now += 100ms;
                return act;
            }
        return Do::Nothing;
    }
    // The walk through the menus, then RANKED's search.
    void ToTheSearch()
    {
        Check(For(3s) == Do::Nothing, "Something to do as the walk begins");
        seen.can_stop = false;
        Check(For(10s) == Do::Nothing, "Something to do on the walk");
        seen.walking = false;
        Check(For(2s) == Do::Nothing, "Something to do before the search comes up");
        seen.flow = true;
        Check(For(100s) == Do::Nothing, "Something to do on the search");
    }
    void Connect()
    {
        ToTheSearch();
        Check(!walk.Met(), "Met before the games connected");
        seen.connected = true;
        Check(For(1s) == Do::Nothing && walk.Met(), "The games' connection isn't seen");
    }
};
} // namespace

int main()
{
    Check(!QueueWalk{}.On() && QueueWalk{}.Step({}, {}) == Do::Nothing, "A walk is on before it starts");
    {
        // To the kickoff: the teams take their time, and the match loads.
        Run run;
        run.Connect();
        Check(run.For(400s) == Do::Nothing && run.walk.Met(), "Choosing the teams ends the way to the match");
        run.seen.flow = false;
        Check(run.For(40s) == Do::Nothing, "The match's loading ends the way to it");
        run.seen.in_match = true;
        Check(run.For(1s) == Do::Over && !run.walk.On() && !run.walk.Met(), "The match doesn't end the way to it");
    }
    {
        // The opponent goes while the player is still in their own menus.
        Run run;
        Check(run.For(2s) == Do::Nothing, "Something to do as the walk begins");
        run.seen.going = false;
        Check(run.For(1s) == Do::StopWalk && !run.walk.On(), "The walk goes on without an opponent");
    }
    {
        // On the way through the online menus: on to the search, and out of it.
        Run run;
        run.seen.can_stop = false;
        run.seen.going = false;
        Check(run.For(20s) == Do::Nothing && run.walk.On(), "The walk stops between the menus");
        run.seen.walking = false;
        Check(run.For(5s) == Do::Nothing, "The way ends before the search comes up");
        run.seen.flow = true;
        Check(run.For(1s) == Do::LeaveSearch, "The search is not left");
        Check(run.For(900ms) == Do::Nothing && run.For(1s) == Do::LeaveSearch, "The search is not left when it can");
        run.seen.flow = false;
        Check(run.For(900ms) == Do::Nothing && run.For(1s) == Do::Over && !run.walk.On(), "The way back doesn't end it");
    }
    {
        // On the search: left at once.
        Run run;
        run.ToTheSearch();
        run.seen.going = false;
        Check(run.For(1s) == Do::LeaveSearch, "The player waits on the search without an opponent");
    }
    {
        // The player's own BACK from the search: they turned the match down.
        Run run;
        run.ToTheSearch();
        run.seen.flow = false;
        Check(run.For(2500ms) == Do::Nothing, "The search's BACK is told too soon");
        Check(run.For(1s) == Do::Failed && run.walk.Why() == CHARGED_QUEUE_DECLINED, "The search's BACK isn't told");
        Check(run.For(1s) == Do::Over, "The way goes on after the search's BACK");
    }
    {
        // The game says why the match fell through: told once, though the
        // queue's word comes later.
        Run run;
        run.Connect();
        run.seen.failure = CHARGED_QUEUE_OPPONENT_DECLINED;
        Check(run.For(1s) == Do::Failed && run.walk.Why() == CHARGED_QUEUE_OPPONENT_DECLINED && !run.walk.Met(),
              "The opponent's REJECT isn't told");
        Check(run.For(1s) == Do::Nothing, "It is told again");
        run.seen.failure = 0;
        run.seen.connected = false;
        Check(run.For(500ms) == Do::LeaveSearch, "The player searches on after it");
        run.seen.flow = run.seen.going = false;
        Check(run.For(2s) == Do::Over && !run.walk.On(), "The way back doesn't end it");
    }
    {
        // The queue lost the offer, but the games are connected: they play.
        Run run;
        run.Connect();
        run.seen.going = false;
        Check(run.For(60s) == Do::Nothing, "Connected games are taken apart");
        run.seen.in_match = true;
        Check(run.For(1s) == Do::Over, "Their match doesn't end the way to it");
    }
    {
        // The player starts another match instead: they turned this one down,
        // and the opponent hears it at once.
        Run run;
        Check(run.For(2s) == Do::Nothing, "Something to do as the walk begins");
        run.seen.in_match = true;
        run.seen.walking = run.seen.can_stop = false;
        Check(run.For(1s) == Do::Failed && run.walk.Why() == CHARGED_QUEUE_DECLINED,
              "A match started instead isn't told");
        Check(run.For(1s) == Do::Over && !run.walk.On(), "The way goes on in a match started instead");
    }
    {
        // An error on the way: the walk ends and no search comes up.
        Run run;
        Check(run.For(2s) == Do::Nothing, "Something to do as the walk begins");
        run.seen.walking = run.seen.can_stop = false;
        Check(run.For(19s) == Do::Nothing, "The search doesn't get its time to come up");
        Check(run.For(2s) == Do::NotArrived && !run.walk.On(), "A walk that went nowhere isn't told");
        // The next offer starts afresh.
        run.walk.Start();
        run.seen.walking = true;
        Check(run.For(5s) == Do::Nothing && run.walk.On(), "The next walk isn't its own");
    }
    {
        // Into RANKED, a match, and its end on the game's online menu.
        mscharged::runtime::InRanked ranked;
        mscharged::runtime::InRanked::Time now{std::chrono::hours(1)};
        const auto see = [&](bool flag, bool busy, std::chrono::milliseconds time) {
            for (const auto end = now + time; now < end; now += 100ms) ranked.See(flag, busy, now);
            return ranked.On();
        };
        Check(!see(false, false, 5s) && !see(false, true, 5s), "In RANKED without the game's flag");
        // The flag comes with the search, its screen is seen a moment later.
        Check(see(true, false, 1s) && see(true, true, 30s), "Not in RANKED in its search");
        Check(see(true, false, 1s) && see(true, true, 600s), "Not in RANKED in its match");
        Check(see(true, false, 1s) && !see(true, false, 2s) && !see(true, false, 600s),
              "Still in RANKED on the online menu after the match");
        // The next one from there, the flag on all along.
        Check(see(true, true, 5s) && see(true, false, 1s) && see(true, true, 5s), "Not in RANKED in the next search");
        Check(!see(false, false, 100ms), "In RANKED back on the main menu");
    }

    std::printf("%u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
