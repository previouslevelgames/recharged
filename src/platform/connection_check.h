#pragma once

// The connection of the match the RANKED queue found (tweak patch 0146). Both
// players said yes to the match already: a good connection is accepted for
// them, and the game's question about it only comes up for a poor one, one or
// two of its stars (connection_ping.h). The transport measures the round trip
// about every two seconds, each time with both games' frame times in it, and
// the first time while the games load a screen. So one good round trip is
// enough, and a poor connection is one that shows none in time.

#include "platform/connection_ping.h"

namespace mscharged::connection_check {

// The most stars a poor connection has.
constexpr int kPoorStars = 2;
// So long, in seconds, a connection may take to show a good round trip (two or
// three are measured by then), and the host to say who the opponent is.
constexpr double kLongest = 5.0;

enum class Who
{
    Unknown,  // the server hasn't said yet which game the opponent's is
    Opponent, // the other game is the opponent's
    Other,    // it is somebody else's
};

enum class Do
{
    Wait,
    Accept, // for the player
    Ask,    // the player: the game's screen comes up
};

class Check
{
public:
    // After `seconds` of the connection's screen: `measured` with a round trip
    // of `round_trip_ms`, or none measured yet.
    Do Step(bool measured, unsigned round_trip_ms, Who who, double seconds)
    {
        if (who == Who::Other) return Do::Ask;
        good_ = good_ || (measured && connection_ping::BandOf(round_trip_ms).stars > kPoorStars);
        if (good_ && who == Who::Opponent) return Do::Accept;
        return seconds < kLongest ? Do::Wait : Do::Ask;
    }

private:
    bool good_ = false;
};

} // namespace mscharged::connection_check
