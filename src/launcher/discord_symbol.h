#pragma once

#include <cstdint>
#include <vector>

namespace mscharged::launcher {

// Discord's logo, its symbol exactly as discord.com/branding publishes it
// (Symbol.svg, a 64 x 48 frame): `width` pixels wide and three quarters as
// tall (rounded up), each pixel's coverage 0-255, rows top to bottom. Its
// eyes are holes. Pure arithmetic: any thread.
struct DiscordSymbolRaster {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> alpha;
};
DiscordSymbolRaster RasterizeDiscordSymbol(int width);

} // namespace mscharged::launcher
