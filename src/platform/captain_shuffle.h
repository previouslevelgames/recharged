#pragma once

#include <cstdint>

namespace mscharged::platform
{
// The captain select's RANDOM (issue #277): a light that jumps between the
// captains a side may pick, slows down and lands on one. The captain it lands
// on is decided as it starts, so a draft whose clock runs out meanwhile takes
// that one. Captains are the select's portraits, 0-11, sets of them bit masks.
class CaptainShuffle
{
public:
    static constexpr int kPortraits = 12;
    static constexpr int kSteps = 15;            // lights, the last one the captain it lands on
    static constexpr double kSeconds = 1.5;      // from the first light to that one
    static constexpr double kPickSeconds = 1.05; // then it blinks and is picked

    struct Frame
    {
        int lit;       // the lit portrait, -1 none
        int shown;     // the captain on the side's big screen, -1 none yet
        bool jumped;   // the light moved to another captain
        bool finished; // `Result` is picked now
    };

    bool Running() const { return mRunning; }
    // The captain it lands on, -1 when it doesn't run.
    int Result() const { return mRunning ? mResult : -1; }
    void Stop() { mRunning = false; }

    // Starts with the captains that are free; `last` is the side's previous
    // one, which it doesn't land on again while another is free. False (and
    // not running) when none is free.
    bool Start(unsigned free, int last, std::uint64_t seed)
    {
        mRunning = false;
        mRandom = seed ^ 0x9E3779B97F4A7C15u;
        if (mRandom == 0) mRandom = 1;
        for (int i = 0; i < 4; ++i) Next(1);
        mLast = last;
        if (!Decide(free)) return false;
        mBag = 0;
        mLit = mShown = -1;
        mStep = 0;
        mShownAt = -1.0;
        mTime = 0.0;
        mRunning = true;
        return true;
    }

    // `seconds` later, with the captains free by now: another player may have
    // picked one, even the one it was to land on.
    Frame Advance(double seconds, unsigned free)
    {
        Frame frame = {-1, mShown, false, false};
        if (!mRunning) return frame;
        if (!(free >> mResult & 1u) && !Decide(free))
        {
            mRunning = false;
            return frame;
        }
        mTime += seconds;
        // A captain taken after the light had landed: it moves on to the new one.
        if (mStep == kSteps && mLit != mResult) mStep = kSteps - 1;
        const int before = mLit;
        while (mStep < kSteps && mTime >= StepTime(mStep))
        {
            const int step = mStep++;
            const bool lands = step == kSteps - 1;
            mLit = lands ? mResult : Jump(free, step == kSteps - 2);
            // The big screen follows once the light is slow: a whole screen of
            // another colour never comes more often than every kShowSeconds.
            const double at = StepTime(step);
            if (lands || (at - mShownAt >= kShowSeconds && StepTime(step + 1) - at >= kSlowSeconds))
            {
                mShown = mLit;
                mShownAt = at;
            }
        }
        frame.jumped = mLit != before;
        const double landed = mTime - kSeconds;
        const bool dark = (landed >= 0.12 && landed < 0.22) || (landed >= 0.34 && landed < 0.44);
        frame.lit = dark ? -1 : mLit;
        frame.shown = mShown;
        if (landed >= kPickSeconds)
        {
            frame.lit = mLit;
            frame.finished = true;
            mRunning = false;
        }
        return frame;
    }

    // When light `step` comes, in seconds: quick jumps first, slow ones last.
    static double StepTime(int step)
    {
        double before = 0.0, all = 0.0;
        for (int i = 0; i < kSteps - 1; ++i)
        {
            const double part = double(i) / kSteps;
            const double length = 1.0 + 5.0 * part * part * part;
            if (i < step) before += length;
            all += length;
        }
        if (step >= kSteps) return kSeconds + kPickSeconds;
        return before / all * kSeconds;
    }

private:
    static constexpr double kShowSeconds = 0.17;
    static constexpr double kSlowSeconds = 0.14;

    // One of the free captains, not `last` while there are others.
    bool Decide(unsigned free)
    {
        free &= (1u << kPortraits) - 1u;
        if (free == 0) return false;
        const unsigned others = mLast >= 0 ? free & ~(1u << mLast) : free;
        mResult = Pick(others != 0 ? others : free);
        return true;
    }

    // The next light: every free captain once before one comes again, never
    // the lit one, and just before it lands not the one it lands on.
    int Jump(unsigned free, bool before_last)
    {
        unsigned wanted = free;
        if (mLit >= 0) wanted &= ~(1u << mLit);
        if (before_last) wanted &= ~(1u << mResult);
        if (wanted == 0) return mLit >= 0 && (free >> mLit & 1u) ? mLit : mResult;
        if ((mBag & wanted) == 0) mBag = wanted;
        const int next = Pick(mBag & wanted);
        mBag &= ~(1u << next);
        return next;
    }

    int Pick(unsigned set)
    {
        int count = 0;
        for (int i = 0; i < kPortraits; ++i) count += int(set >> i & 1u);
        int skip = Next(count);
        for (int i = 0; i < kPortraits; ++i)
            if ((set >> i & 1u) && skip-- == 0) return i;
        return -1;
    }

    // Its own random numbers (xorshift64*): the game's stay as they are.
    int Next(int below)
    {
        mRandom ^= mRandom >> 12;
        mRandom ^= mRandom << 25;
        mRandom ^= mRandom >> 27;
        return int((mRandom * 0x2545F4914F6CDD1Du >> 32) % std::uint64_t(below));
    }

    std::uint64_t mRandom = 1;
    double mTime = 0.0, mShownAt = -1.0;
    unsigned mBag = 0;
    int mResult = -1, mLast = -1, mLit = -1, mShown = -1, mStep = 0;
    bool mRunning = false;
};
} // namespace mscharged::platform
