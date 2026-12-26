// The captain select's RANDOM (src/platform/captain_shuffle.h): the light's
// steps at any frame rate, the captains it may land on, and what the big
// screen shows meanwhile.
#include "platform/captain_shuffle.h"

#include <cstdio>
#include <vector>

namespace
{
using mscharged::platform::CaptainShuffle;

int g_checks = 0, g_failures = 0;

void Check(bool ok, const char* what, int line)
{
    ++g_checks;
    if (ok) return;
    ++g_failures;
    if (g_failures <= 20) std::fprintf(stderr, "line %d: %s\n", line, what);
}
#define CHECK(condition) Check((condition), #condition, __LINE__)

constexpr unsigned kAll = 0xFFF;

int Bits(unsigned set)
{
    int count = 0;
    for (; set != 0; set &= set - 1) ++count;
    return count;
}

void Steps()
{
    CHECK(CaptainShuffle::StepTime(0) == 0.0);
    double gap = 0.0;
    for (int i = 1; i < CaptainShuffle::kSteps; ++i)
    {
        const double next = CaptainShuffle::StepTime(i) - CaptainShuffle::StepTime(i - 1);
        CHECK(next >= gap); // it only slows down
        CHECK(next >= 0.04);
        gap = next;
    }
    const double lands = CaptainShuffle::StepTime(CaptainShuffle::kSteps - 1);
    CHECK(lands > 1.4999 && lands < 1.5001);
}

// One whole shuffle with frames of `frame` seconds.
void Run(unsigned free, int last, std::uint64_t seed, double frame)
{
    CaptainShuffle shuffle;
    CHECK(shuffle.Start(free, last, seed));
    const int result = shuffle.Result();
    CHECK(result >= 0 && (free >> result & 1u));
    const bool others = (free & ~(last >= 0 ? 1u << last : 0u)) != 0;
    CHECK(!others || result != last);

    double time = 0.0, landed = -1.0, shown_at = -1.0;
    int lit = -1, shown = -1, jumps = 0;
    unsigned seen = 0;
    bool finished = false;
    for (int i = 0; i < 20000 && !finished; ++i)
    {
        const auto now = shuffle.Advance(i == 0 ? 0.0 : frame, free);
        if (i != 0) time += frame;
        finished = now.finished;
        CHECK(shuffle.Running() == !finished);
        CHECK(finished || shuffle.Result() == result);
        if (now.lit != -1) CHECK(free >> now.lit & 1u);
        if (now.jumped)
        {
            ++jumps;
            CHECK(now.lit != -1);
            CHECK(now.lit != lit);
            lit = now.lit;
            seen |= 1u << lit;
        }
        if (now.shown != shown)
        {
            // A whole screen of another colour: never more often than every
            // 0.17 s, less what a frame rounds off.
            CHECK(shown_at < 0.0 || time - shown_at >= 0.17 - frame);
            CHECK(now.shown == lit);
            shown = now.shown;
            shown_at = time;
        }
        if (landed < 0.0 && time >= CaptainShuffle::kSeconds + 1e-9)
        {
            landed = time;
            CHECK(lit == result && shown == result);
        }
    }
    CHECK(finished);
    CHECK(shown == result && lit == result);
    CHECK(time >= CaptainShuffle::kSeconds + CaptainShuffle::kPickSeconds - 1e-9);
    CHECK(time < CaptainShuffle::kSeconds + CaptainShuffle::kPickSeconds + frame + 1e-9);
    if (frame < 0.03)
    {
        CHECK(jumps == CaptainShuffle::kSteps || Bits(free) <= 2); // the light can't jump among one or two
        CHECK(Bits(free) == 1 || Bits(seen) >= (Bits(free) < 12 ? Bits(free) - 1 : 11)); // it visits nearly all
    }
}

void Shuffles()
{
    const unsigned sets[] = {kAll, 0x1FF, 0x3F, 0x803, 0x005, 0x080};
    const double frames[] = {1.0 / 50, 1.0 / 60, 1.0 / 144, 1.0 / 1000, 0.05};
    std::uint64_t seed = 0;
    for (unsigned free : sets)
        for (double frame : frames)
            for (int last = -1; last < 12; last += 3)
                for (int i = 0; i < 8; ++i) Run(free, last, ++seed * 7919, frame);
}

// Every captain comes about as often as another.
void Fair()
{
    std::vector<int> counts(12);
    constexpr int kRuns = 24000;
    for (int i = 0; i < kRuns; ++i)
    {
        CaptainShuffle shuffle;
        shuffle.Start(kAll, -1, std::uint64_t(i) * 4); // as OSGetTime gives them
        ++counts[std::size_t(shuffle.Result())];
    }
    for (int count : counts) CHECK(count > kRuns / 12 * 85 / 100 && count < kRuns / 12 * 115 / 100);
}

// Another player takes the captain it was to land on.
void Taken()
{
    for (std::uint64_t seed = 1; seed < 400; ++seed)
        for (double at : {0.0, 0.3, 1.4, 1.6, 2.4})
        {
            CaptainShuffle shuffle;
            shuffle.Start(kAll, 4, seed);
            const int first = shuffle.Result();
            shuffle.Advance(at, kAll);
            unsigned free = kAll & ~(1u << first);
            CaptainShuffle::Frame frame = shuffle.Advance(1.0 / 60, free);
            const int second = shuffle.Result();
            CHECK(second != first && second != 4 && second >= 0);
            CHECK(frame.lit != first || at < CaptainShuffle::kSeconds);
            for (int i = 0; i < 400 && !frame.finished; ++i)
            {
                frame = shuffle.Advance(1.0 / 60, free);
                CHECK(frame.finished || shuffle.Result() == second);
            }
            CHECK(frame.finished && frame.shown == second && frame.lit == second);
        }
}

void Edges()
{
    CaptainShuffle shuffle;
    CHECK(!shuffle.Running() && shuffle.Result() == -1);
    CHECK(!shuffle.Start(0, -1, 1) && !shuffle.Running());
    CHECK(!shuffle.Start(0xF000, -1, 1)); // no portraits
    // Only the captain before is left: him again.
    CHECK(shuffle.Start(1u << 5, 5, 1) && shuffle.Result() == 5);
    // None is left while it runs: it stops without one.
    CHECK(shuffle.Start(kAll, -1, 1));
    const auto none = shuffle.Advance(0.5, 0);
    CHECK(!none.finished && !shuffle.Running() && none.lit == -1);
    // One frame as long as all of it.
    CHECK(shuffle.Start(kAll, -1, 9));
    const int result = shuffle.Result();
    const auto end = shuffle.Advance(10.0, kAll);
    CHECK(end.finished && end.shown == result && end.lit == result);
    // It waits (the portraits still come in), then starts at its first light.
    CHECK(shuffle.Start(kAll, -1, 9));
    const auto first = shuffle.Advance(0.0, kAll);
    CHECK(first.jumped && first.lit != -1 && first.shown == -1);
    for (int i = 0; i < 30; ++i) CHECK(!shuffle.Advance(0.0, kAll).jumped);
    shuffle.Stop();
    CHECK(!shuffle.Running() && shuffle.Result() == -1);
    CHECK(!shuffle.Advance(1.0, kAll).finished);
}
} // namespace

int main()
{
    Steps();
    Shuffles();
    Fair();
    Taken();
    Edges();
    std::printf("captain_shuffle: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
