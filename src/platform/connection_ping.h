#pragma once

// The connection quality before an online match (issue #226, tweak patch
// 0124): the slowest connection's round trip in ms, rated by how Recharged's
// rollback plays it. Steps are 20 ms; a network match starts with one step of
// input delay and adds a step while the other machine's inputs come more than
// two and a half steps late (rollback_netplay.cpp, up to six). Under 80 ms
// little is ever predicted; up to about 150 ms the delay stays at one step but
// corrections show more; up to 250 ms the delay grows to four steps; above, it
// reaches its six (from about 340 ms) and the corrections grow again.

#include <cstddef>
#include <optional>

namespace mscharged::connection_ping {

struct Band
{
    int stars;    // the game's star slides "1" to "4"
    unsigned rgb; // the round trip's colour, 0xRRGGBB
};

constexpr Band kBands[] = {
    {4, 0x3DDC5A}, // under 80 ms: green
    {3, 0xFFD21F}, // under 150 ms: yellow
    {2, 0xFF8A1F}, // under 250 ms: orange
    {1, 0xF03C32}, // 250 ms and more: red
};

constexpr Band BandOf(unsigned round_trip_ms)
{
    return round_trip_ms < 80 ? kBands[0] : round_trip_ms < 150 ? kBands[1] : round_trip_ms < 250 ? kBands[2] : kBands[3];
}

// The round trip a connection reports until the first answer to its ping
// (TransportConnection's constructor): the screen shows no number for it until
// it has seen another.
constexpr unsigned kUnmeasuredMs = 200;

// In the game module: the round trip of the connection its screen is up for;
// none before the transport has measured one.
std::optional<unsigned> RoundTrip();

// "117 ms" into `text` (UTF-16, ended by 0); without `unit` the number alone.
// The transport caps a round trip at 10000 ms.
template <std::size_t N>
void Format(unsigned round_trip_ms, bool unit, unsigned short (&text)[N])
{
    static_assert(N >= 9, "room for 10000 ms");
    char digits[12];
    std::size_t count = 0;
    do
    {
        digits[count++] = char('0' + round_trip_ms % 10);
        round_trip_ms /= 10;
    } while (round_trip_ms && count < sizeof digits);
    std::size_t n = 0;
    while (count && n + 1 < N) text[n++] = static_cast<unsigned short>(digits[--count]);
    if (unit && n + 4 <= N)
    {
        text[n++] = ' ';
        text[n++] = 'm';
        text[n++] = 's';
    }
    text[n] = 0;
}

// The layout beside the stars, in parts of the stars' height: the room
// between the stars and the number, and the number's capital height.
constexpr float kGapPerStarHeight = 0.4f;
constexpr float kCapsPerStarHeight = 0.55f;
// How far below the middle of the stars' pictures the number's line sits, in
// parts of their height: the stars sit low in their pictures, and a star looks
// centred on its centre point, below the middle of its points. Measured on the
// screen's star pictures with the timer font, so that the digits' middle is
// level with the stars' centre points.
constexpr float kNumberDropPerStarHeight = 0.085f;

} // namespace mscharged::connection_ping
