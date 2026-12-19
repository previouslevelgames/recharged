#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

// A player's title on the game's own RANKED rows as mariostrikers.gg shows it
// (tweak patch 0135), apart from the game so that a test can check it: in its
// colour over its soft glow (overlay/title_glow.h), without the outline the
// game's letters carry in their pictures. The title is one picture, made from
// the letters of the game's font where the game would draw them.
namespace mscharged::platform
{
// A page of the game's fonts as its bundles hold it: a byte a texel in tiles
// of 8 x 4, and a palette of big-endian RGB5A3 colours.
struct FontPage
{
    const std::uint8_t* texels = nullptr;
    const std::uint8_t* palette = nullptr;
    int width = 0, height = 0, colours = 0;
};

// A letter: `width` x `height` texels of its page from (u, v), drawn with its
// top left corner at (x, y), in texels, y down.
struct TitleLetter
{
    const FontPage* page = nullptr;
    int u = 0, v = 0, width = 0, height = 0;
    int x = 0, y = 0;
};

// Where a title's picture is drawn, in the letters' texels.
struct TitlePlace
{
    int left = 0, top = 0, width = 0, height = 0;
};

// The glow's room about the letters of a font of `size` (its line height).
int TitleRoom(float size);
// The place of the picture of `letters`: all of them with their glow's room,
// its sides multiples of 4 (the Wii's tiles). Empty (width 0) without letters.
TitlePlace PlaceTitle(const TitleLetter* letters, std::size_t count, float size);
// The picture as an RGBA8 texture of the Wii's, place.width x place.height x
// 4 bytes into `texture`: the letters in `colour` (0xRRGGBB) over their glow
// in `glow`, if any.
void DrawTitle(const TitleLetter* letters, std::size_t count, float size, std::uint32_t colour,
               std::optional<std::uint32_t> glow, const TitlePlace& place, std::uint8_t* texture);
} // namespace mscharged::platform
