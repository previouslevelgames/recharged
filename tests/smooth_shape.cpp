// The launcher's outlined shapes (launcher/smooth_shape.h): how far outline and
// shadow reach, and that their edges are soft.
#include "launcher/smooth_shape.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace mscharged::launcher;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (false)

constexpr int kTimes = 8, kSide = 40;

struct Result
{
    std::vector<std::uint8_t> rgba;
    int White(int x, int y) const { return rgba[std::size_t(y * kSide + x) * 4]; }
    int Alpha(int x, int y) const { return rgba[std::size_t(y * kSide + x) * 4 + 3]; }
};

// A box from (12, 12) to (20, 20), in pixels of the result.
Result Box(float outline, float shadow, bool fill = true)
{
    ShapeMask mask(kSide * kTimes, kSide * kTimes);
    for (int y = 12 * kTimes; y < 20 * kTimes; ++y)
        for (int x = 12 * kTimes; x < 20 * kTimes; ++x) mask.cover[std::size_t(y * mask.width + x)] = 1.0f;
    return {EdgedShape(mask, kTimes, outline, shadow, fill)};
}

void TestReach()
{
    const Result plain = Box(0.0f, 0.0f);
    CHECK(plain.Alpha(12, 12) == 255 && plain.White(12, 12) == 255 && plain.Alpha(19, 19) == 255);
    CHECK(plain.Alpha(11, 15) == 0 && plain.Alpha(20, 15) == 0);

    // The outline: black all around, as wide as asked.
    const Result outlined = Box(1.0f, 0.0f);
    CHECK(outlined.Alpha(11, 15) > 240 && outlined.White(11, 15) == 0 && outlined.Alpha(20, 15) > 240);
    CHECK(outlined.Alpha(10, 15) < 20 && outlined.Alpha(21, 15) < 20);
    const Result wide = Box(1.5f, 0.0f);
    CHECK(std::abs(wide.Alpha(10, 15) - 128) < 20); // half a pixel: half covered

    // The shadow: down to the right only, at 45 degrees.
    const Result shadowed = Box(0.0f, 3.0f);
    CHECK(shadowed.Alpha(22, 22) == 255 && shadowed.White(22, 22) == 0 && shadowed.Alpha(23, 23) == 0);
    CHECK(shadowed.Alpha(11, 11) == 0 && shadowed.Alpha(11, 15) == 0 && shadowed.Alpha(22, 12) < 255);

    // Only the edge, also under the shape.
    const Result edge = Box(1.0f, 2.0f, false);
    CHECK(edge.Alpha(15, 15) == 255 && edge.White(15, 15) == 0);
}

// Moved to the pixels: a line two pixels wide that lay on three.
void TestFit()
{
    ShapeMask mask(kSide * kTimes, kSide * kTimes);
    for (int y = 0; y < mask.height; ++y)
        for (int x = 12 * kTimes + 3; x < 14 * kTimes + 3; ++x) mask.cover[std::size_t(y * mask.width + x)] = 1.0f;
    CHECK(FitToGrid(mask, kTimes) < 0.1f);
    const Result line{EdgedShape(mask, kTimes, 0.0f, 0.0f)};
    CHECK(line.Alpha(12, 20) == 255 && line.Alpha(13, 20) == 255 && line.Alpha(14, 20) == 0 && line.Alpha(11, 20) == 0);
}

// A disc's outline has no steps: its pixels cover what the larger disc does.
void TestSmooth()
{
    ShapeMask mask(kSide * kTimes, kSide * kTimes);
    const auto disc = [&](float x, float y, float radius) { return std::hypot(x - 20.0f, y - 20.0f) <= radius; };
    for (int y = 0; y < mask.height; ++y)
        for (int x = 0; x < mask.width; ++x)
            if (disc((float(x) + 0.5f) / kTimes, (float(y) + 0.5f) / kTimes, 6.0f))
                mask.cover[std::size_t(y * mask.width + x)] = 1.0f;
    const Result result{EdgedShape(mask, kTimes, 1.0f, 0.0f)};
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
        {
            int covered = 0;
            for (int n = 0; n < 256; ++n)
                covered += disc(float(x) + (float(n % 16) + 0.5f) / 16.0f, float(y) + (float(n / 16) + 0.5f) / 16.0f, 7.0f);
            CHECK(std::abs(result.Alpha(x, y) - covered * 255 / 256) < 26);
        }
}
} // namespace

int main()
{
    TestReach();
    TestSmooth();
    TestFit();
    CHECK(EdgedShape({}, 4, 1.0f, 1.0f).empty());
    std::puts("Smooth shape checks passed");
}
