// Two machines with the rollback's time sync (rollback_time_sync.h), each
// measuring how far ahead it runs through a connection's jitter; and the
// session log's lines about a match (netplay_report.h).
#include "platform/rollback_time_sync.h"
#include "runtime/netplay_report.h"

#include <algorithm>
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

// A machine that predicts and one that cannot, for a minute; the input delay
// only grows here. What counts is from half of it on: the seconds the second
// one's steps waited for inputs, the first one's delay, and how many steps the
// match ran.
struct Lockstep
{
    double waited = 0, steps = 0;
    int delay[2] = {1, 1};

    // Inputs take `latency` steps, `jitter` more or less, one way; the two
    // machines draw `rate` and `rate2` frames a second.
    Lockstep(double latency, double jitter, double rate, double rate2, bool asksEarlier)
    {
        using namespace mscharged::rollback;
        constexpr double kSeconds = 60;
        constexpr int kSteps = 3600;
        // By machine: the step it ran last, the steps due, and when each of its inputs arrives at the other.
        int step[2] = {}, sent[2] = {};
        double due[2] = {}, changed[2] = {};
        float ahead[2] = {}, average[2] = {};
        SyncReport told[2] = {{0, 1}, {0, 1}};
        static double arrives[2][kSteps];
        for (auto& machine : arrives) std::fill(std::begin(machine), std::end(machine), 1e9);
        std::mt19937 random{11};
        std::uniform_real_distribution<double> late(latency - jitter, latency + jitter);
        const float dt[2] = {static_cast<float>(1 / rate), static_cast<float>(1 / rate2)};
        double next[2] = {0, 0.005}; // when each one's next frame starts
        for (bool half = false; std::min(next[0], next[1]) < kSeconds;)
        {
            const int n = next[1] < next[0];
            const double now = next[n];
            next[n] += dt[n];
            if (!half && now >= kSeconds / 2) half = true, waited = 0, steps = step[1];
            const double* inputs = arrives[1 - n];
            const auto has = [&](int of) { return of <= 1 || inputs[of] <= now; };
            int arrived = step[n];
            while (has(arrived + 1)) ++arrived;
            while (arrived > 0 && !has(arrived)) --arrived;
            ahead[n] += (static_cast<float>(arrived - step[n]) - ahead[n]) * 0.05f;
            const float pace = KeepTogether(average[n], StepsAheadOf(told[1 - n], ahead[n], delay[n]), dt[n]);
            for (due[n] += (dt[n] + pace) * 50; due[n] >= 1;)
            {
                if (n == 1 && !has(step[n] + 1))
                {
                    waited += dt[n];
                    due[n] = std::min(due[n], 1.5);
                    break;
                }
                --due[n];
                ++step[n];
                // In order: one that is late holds up those after it.
                for (; sent[n] < step[n] + delay[n] && sent[n] + 1 < kSteps; ++sent[n])
                    arrives[n][sent[n] + 1] = std::max(now + late(random) / 50, sent[n] ? arrives[n][sent[n]] : 0.0);
            }
            if (step[n] >= changed[n] + 150)
                if (DelayChange(told[1 - n].ahead, delay[n], 1, 6) > 0) ++delay[n], changed[n] = step[n];
            const SyncReport report{ahead[n], delay[n]};
            told[n] = UnpackReport(PackReport(n == 1 && asksEarlier ? AskedEarlier(report, dt[n] * 50) : report));
        }
        steps = step[1] - steps;
    }
};

void WithoutPrediction()
{
    using namespace mscharged::rollback;
    const SyncReport there{-1.25f, 4};
    const SyncReport back = UnpackReport(PackReport(there));
    Check(back.ahead == there.ahead && back.delay == there.delay, "a report arrives as it left");
    for (const float steps : {0.0f, 0.8f, 1.7f, 9.0f})
        Check(StepsAheadOf(AskedEarlier(there, steps), 0.5f, 2) == StepsAheadOf(there, 0.5f, 2),
              "asking for inputs earlier does not move the time sync");
    Check(DelayChange(-2.6f, 1, 1, 6) == 1 && DelayChange(-2.6f, 6, 1, 6) == 0, "the delay grows up to its longest");
    Check(DelayChange(1.1f, 2, 1, 6) == -1 && DelayChange(1.1f, 1, 1, 6) == 0, "and shrinks down to its shortest");
    for (const double latency : {0.5, 2.0, 3.5})
        for (const double jitter : {0.0, 0.5})
            for (const double rate : {60.0, 30.0})
                for (const double rate2 : {60.0, 30.0, 25.0})
                {
                    const Lockstep asks(latency, jitter, rate, rate2, true), silent(latency, jitter, rate, rate2, false);
                    std::printf("without prediction, %.1f +- %.1f steps apart, %.0f and %.0f FPS: waits %.2f s of 30 "
                                "(%.2f without asking), delay %d, %.0f steps\n", latency, jitter, rate, rate2, asks.waited,
                                silent.waited, asks.delay[0], asks.steps);
                    Check(asks.waited < 1, "a machine that cannot predict gets its inputs in time");
                    Check(asks.delay[0] >= latency && asks.delay[0] <= 6, "by a delay within its bounds");
                    Check(std::fabs(asks.steps - 30 * 50) < 12, "the match keeps its pace");
                }
    Check(Lockstep(3.5, 0.5, 60, 30, false).waited > 1, "which it would wait for otherwise");
}

void MatchReport()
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
    WithoutPrediction();
    MatchReport();
    std::printf("rollback time sync: %d checks, %d failed\n", sChecks, sFailed);
    return sFailed ? 1 : 0;
}
