// Two machines with the rollback's time sync (rollback_time_sync.h), each
// measuring how far ahead it runs through a connection's jitter; and the
// session log's lines about a match (netplay_report.h).
#include "platform/rollback_time_sync.h"
#include "runtime/netplay_report.h"

#include <cmath>
#include <cstdio>
#include <random>

namespace
{
int sChecks, sFailed;
void Check(bool ok, const char* what)
{
    ++sChecks;
    if (ok) return;
    ++sFailed;
    std::fprintf(stderr, "FAILED: %s\n", what);
}

struct Pair
{
    float average[2] = {};
    double time[2] = {}; // each machine's steps, in steps
    double slowed = 0;
    std::mt19937 random{7};

    // `noise`: steps either way in each machine's measure.
    void Run(double seconds, double noise)
    {
        constexpr float dt = 1 / 60.0f;
        std::uniform_real_distribution<double> jitter(-noise, noise);
        for (double t = 0; t < seconds; t += dt)
        {
            const double ahead = time[0] - time[1];
            for (int n = 0; n < 2; ++n)
            {
                const float measured = static_cast<float>((n ? -ahead : ahead) + (noise > 0 ? jitter(random) : 0.0));
                const float pace = mscharged::rollback::KeepTogether(average[n], measured, dt);
                if (pace < 0) slowed -= pace;
                time[n] += (dt + pace) * 50;
            }
        }
    }
    double Ahead() const { return time[0] - time[1]; }
};

void TimeSync()
{
    // Together: a jitter of two steps either way costs nothing noticeable.
    Pair together;
    together.Run(60, 2);
    Check(std::fabs(together.Ahead()) < 0.8, "two machines in step stay in step");
    Check(together.slowed < 0.06, "jitter alone slows a match by less than a thousandth");
    Check(std::fabs(together.time[0] - 60 * 50) < 3, "a match in step keeps its pace");

    // Two steps ahead: they meet, and the match's own pace stays.
    Pair apart;
    apart.time[0] = 2;
    apart.Run(60, 0);
    Check(std::fabs(apart.Ahead()) < 0.6, "machines two steps apart meet within a minute");
    Check(std::fabs((apart.time[0] + apart.time[1]) / 2 - 1 - 60 * 50) < 2, "meeting costs the match no time");

    // One that loses 6 % of its time (a PC too slow): the other follows it
    // within three steps rather than waiting for its inputs.
    Pair slow;
    for (int n = 0; n < 60 * 60; ++n)
    {
        slow.time[1] -= 0.06 * 50 / 60;
        slow.Run(1 / 60.0, 0);
    }
    Check(std::fabs(slow.Ahead()) < 3, "a slow machine is not left behind");

    // Far apart: at most a tenth off the pace, whatever was measured.
    float average = 100;
    const float pace = mscharged::rollback::KeepTogether(average, 100, 0.02f);
    Check(pace < 0 && pace >= -0.02f * 0.1001f, "the pace changes by a tenth at most");
    average = 0;
    Check(mscharged::rollback::KeepTogether(average, 0.39f, 10) == 0, "within the dead zone nothing changes");
    average = -3;
    Check(mscharged::rollback::KeepTogether(average, -3, 0.02f) > 0, "the machine behind hurries");
    average = 3;
    Check(mscharged::rollback::KeepTogether(average, 3, -1) == 0, "a frame without time changes nothing");
}

void Report()
{
    using namespace std::chrono_literals;
    mscharged::runtime::NetplayReport report;
    const auto t0 = std::chrono::steady_clock::now();
    ChargedNetplaySnapshot s{};
    s.rollbacks = 10; // an earlier match's
    s.waits = 5;
    s.long_waits = 2;
    s.last_long_wait_ms = 900;
    Check(!report.Read(s, t0), "no match, no line");
    s.rollback = 1;
    s.round_trip_ms = 40;
    Check(!report.Read(s, t0 + 1s), "a match begins without a line");
    report.Frame(t0 + 1s);
    report.Frame(t0 + 1s + 480ms); // loading
    s.playing = 1;
    Check(!report.Read(s, t0 + 1s + 500ms), "play begins without a line");
    report.Frame(t0 + 1s + 496ms);
    report.Frame(t0 + 1s + 556ms);
    s.waits = 8;
    s.waited_ms = 250;
    s.long_waits = 3;
    s.last_long_wait_ms = 214;
    s.round_trip_ms = 62;
    const auto wait = report.Read(s, t0 + 2s);
    Check(wait && *wait == "Network: the match waited 214 ms for the other player (round trip 62 ms)", "a long wait's line");
    Check(!report.Read(s, t0 + 3s), "each long wait once");
    s.rollback = s.playing = 0;
    s.rollbacks = 110;
    s.rollback_ms = 250;
    s.slowed_ms = 100;
    const auto total = report.Read(s, t0 + 61s);
    Check(total && *total == "Network: a match of 60 s: waited 3 times for the other player, 0.2 s in all (1 of 100 "
        "ms or more, up to 214 ms); 100 corrections of 2.5 ms; time sync -0.1 s, +0.0 s; round trip up to 62 ms; "
        "frames of this PC over 40 ms in play: 1, the longest 60 ms", "the match's line");
    if (total) std::printf("%s\n", total->c_str());
    Check(!report.Read(s, t0 + 62s), "after the match, no line");
}
} // namespace

int main()
{
    TimeSync();
    Report();
    std::printf("rollback time sync: %d checks, %d failed\n", sChecks, sFailed);
    return sFailed ? 1 : 0;
}
