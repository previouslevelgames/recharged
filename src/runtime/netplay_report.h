#pragma once

// The session log's lines about a network match's smoothness: each wait for
// the other player that they see as a freeze, and the match's totals, so that
// recharged.log alone tells a bad connection from a PC that is too slow.
#include "platform/netplay_snapshot.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <optional>
#include <string>

namespace mscharged::runtime
{
class NetplayReport
{
public:
    using Time = std::chrono::steady_clock::time_point;

    // Every game frame: in play, this PC's own long ones (Read takes them).
    void Frame(Time now)
    {
        if (start_ && frame_ != Time{})
        {
            const int ms = Ms(now - frame_);
            if (ms >= kLongFrameMs) ++newFrames_;
            newLongest_ = std::max(newLongest_, ms);
        }
        frame_ = now;
    }

    // Each snapshot, about once a second. A line for the log, or none.
    std::optional<std::string> Read(const ChargedNetplaySnapshot& snapshot, Time now)
    {
        if (!start_)
        {
            if (snapshot.rollback) Start(snapshot, now);
            return std::nullopt;
        }
        if (snapshot.rollback) roundTrip_ = std::max(roundTrip_, snapshot.round_trip_ms);
        // Loading has long frames of its own: those of a second in play.
        if (playing_ && snapshot.playing)
        {
            longFrames_ += newFrames_;
            longestFrame_ = std::max(longestFrame_, newLongest_);
        }
        playing_ = snapshot.playing != 0;
        newFrames_ = 0;
        newLongest_ = 0;
        const ChargedNetplaySnapshot& start = *start_;
        if (snapshot.long_waits != longWaits_)
        {
            const unsigned more = snapshot.long_waits - longWaits_;
            longWaits_ = snapshot.long_waits;
            longestWait_ = std::max(longestWait_, snapshot.last_long_wait_ms);
            if (snapshot.rollback)
                return Line("Network: the match waited %u ms for the other player%s (round trip %d ms)",
                    snapshot.last_long_wait_ms, more > 1 ? ", the last of several waits" : "", snapshot.round_trip_ms);
        }
        if (snapshot.rollback) return std::nullopt;
        const unsigned rollbacks = snapshot.rollbacks - start.rollbacks;
        const std::string longest = longestWait_ ? Line(" (%u of 100 ms or more, up to %u ms)",
            snapshot.long_waits - start.long_waits, longestWait_) : std::string();
        std::string line = Line("Network: a match of %d s: waited %u times for the other player, %.1f s in all%s; "
            "%u corrections of %.1f ms; time sync -%.1f s, +%.1f s; round trip up to %d ms; "
            "frames of this PC over %d ms in play: %u, the longest %d ms%s",
            Ms(now - since_) / 1000, snapshot.waits - start.waits, (snapshot.waited_ms - start.waited_ms) / 1000.0,
            longest.c_str(), rollbacks, rollbacks ? double(snapshot.rollback_ms - start.rollback_ms) / rollbacks : 0.0,
            (snapshot.slowed_ms - start.slowed_ms) / 1000.0, (snapshot.hurried_ms - start.hurried_ms) / 1000.0,
            roundTrip_, kLongFrameMs, longFrames_, longestFrame_,
            snapshot.desyncs != start.desyncs ? "; the two games no longer agreed (desync)" : "");
        start_.reset();
        return line;
    }

private:
    static constexpr int kLongFrameMs = 40;

    static int Ms(std::chrono::steady_clock::duration time)
    {
        return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(time).count());
    }

    template <typename... Values>
    static std::string Line(const char* format, Values... values)
    {
        char text[512];
        std::snprintf(text, sizeof text, format, values...);
        return text;
    }

    void Start(const ChargedNetplaySnapshot& snapshot, Time now)
    {
        start_ = snapshot;
        since_ = now;
        longWaits_ = snapshot.long_waits;
        longestWait_ = 0;
        longFrames_ = newFrames_ = 0;
        longestFrame_ = newLongest_ = 0;
        playing_ = false;
        roundTrip_ = std::max(snapshot.round_trip_ms, 0);
    }

    std::optional<ChargedNetplaySnapshot> start_;
    Time since_{}, frame_{};
    unsigned longWaits_ = 0, longestWait_ = 0, longFrames_ = 0, newFrames_ = 0;
    int longestFrame_ = 0, newLongest_ = 0, roundTrip_ = 0;
    bool playing_ = false; // at the last Read
};
} // namespace mscharged::runtime
