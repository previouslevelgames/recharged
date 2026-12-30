// The connection of the RANKED queue's match (src/platform/connection_check.h):
// a good one is accepted for the player, a poor one asks them, and neither
// before the host said that the game at its other end is the opponent's.
#include "platform/connection_check.h"

#include <cstdio>

using mscharged::connection_check::Check;
using mscharged::connection_check::Do;
using mscharged::connection_check::kLongest;
using mscharged::connection_check::Who;

namespace
{
unsigned checks = 0, failures = 0;
void Expect(bool value, const char* what)
{
    ++checks;
    if (!value)
    {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
} // namespace

int main()
{
    {
        Check check;
        Expect(check.Step(false, 0, Who::Opponent, 0.0) == Do::Wait, "Decided without a round trip");
        Expect(check.Step(true, 45, Who::Opponent, 0.4) == Do::Accept, "A good connection isn't accepted");
    }
    // The first measurement has the loading in it: a later good one counts.
    {
        Check check;
        Expect(check.Step(true, 310, Who::Opponent, 0.2) == Do::Wait, "Asked at the first poor round trip");
        Expect(check.Step(true, 149, Who::Opponent, 2.2) == Do::Accept, "The edge of three stars isn't good");
    }
    {
        Check check;
        for (double seconds = 0; seconds < kLongest; seconds += 0.5)
            Expect(check.Step(true, 150, Who::Opponent, seconds) == Do::Wait, "Asked before the time is up");
        Expect(check.Step(true, 150, Who::Opponent, kLongest) == Do::Ask, "A poor connection doesn't ask");
    }
    {
        Check check;
        Expect(check.Step(false, 0, Who::Opponent, kLongest) == Do::Ask, "An unmeasured connection doesn't ask");
    }
    // Good, but whose game is it? One good round trip stays good meanwhile.
    {
        Check check;
        Expect(check.Step(true, 60, Who::Unknown, 0.1) == Do::Wait, "Accepted without knowing the opponent");
        Expect(check.Step(true, 180, Who::Unknown, 2.1) == Do::Wait, "Asked before the time is up");
        Expect(check.Step(true, 180, Who::Opponent, 2.2) == Do::Accept, "The good round trip is forgotten");
    }
    {
        Check check;
        Expect(check.Step(true, 60, Who::Unknown, kLongest) == Do::Ask, "Accepted for an unknown player");
    }
    {
        Check check;
        Expect(check.Step(true, 30, Who::Other, 0.0) == Do::Ask, "Accepted for somebody else");
    }
    std::printf("%u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
