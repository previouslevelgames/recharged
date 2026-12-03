// Discord's logo as the launcher and the game's overlay draw it
// (launcher/discord_symbol.h): its official outline filled, its eyes holes,
// nothing around it, three quarters as tall as wide.
#include "launcher/discord_symbol.h"

#include <cstddef>
#include <cstdio>
#include <initializer_list>

using namespace mscharged::launcher;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

// The coverage at a point of the symbol's 64 x 48 frame.
int At(const DiscordSymbolRaster& raster, float x, float y)
{
    const float scale = float(raster.width) / 64.0f;
    const int px = int(x * scale), py = int(y * scale);
    if (px < 0 || py < 0 || px >= raster.width || py >= raster.height) return -1;
    return raster.alpha[std::size_t(py) * std::size_t(raster.width) + std::size_t(px)];
}

void Shape(int width)
{
    const DiscordSymbolRaster raster = RasterizeDiscordSymbol(width);
    CHECK(raster.width == width);
    CHECK(raster.height == (width * 3 + 3) / 4);
    CHECK(raster.alpha.size() == std::size_t(raster.width) * std::size_t(raster.height));
    // The head, its two arms and the chin between them.
    CHECK(At(raster, 32.0f, 14.0f) == 255);
    CHECK(At(raster, 6.0f, 41.0f) == 255);
    CHECK(At(raster, 58.0f, 41.0f) == 255);
    CHECK(At(raster, 32.0f, 41.5f) == 255);
    // The eyes are holes, their middles empty.
    CHECK(At(raster, 21.1f, 26.4f) == 0);
    CHECK(At(raster, 42.2f, 26.4f) == 0);
    // Around it: its ears' gap, under the chin, the corners.
    CHECK(At(raster, 31.0f, 1.0f) == 0);
    CHECK(At(raster, 32.0f, 46.5f) == 0);
    CHECK(At(raster, 1.0f, 1.0f) == 0);
    CHECK(At(raster, 63.0f, 1.0f) == 0);
    // Its edges are smooth: some pixels partly covered.
    int partial = 0;
    for (const auto alpha : raster.alpha) partial += alpha > 0 && alpha < 255;
    CHECK(partial > width / 2);
}
} // namespace

int main()
{
    for (const int width : {64, 128, 256}) Shape(width);
    // Small sizes still make a picture.
    CHECK(RasterizeDiscordSymbol(12).height == 9);
    CHECK(RasterizeDiscordSymbol(0).width == 1);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("discord_symbol: all passed");
    return failures ? 1 : 0;
}
