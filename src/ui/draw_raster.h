#pragma once

#include "imgui.h"

#include <cstdint>
#include <vector>

// ImGui draw lists drawn on the CPU into a picture of their own: for what the
// game shows inside its own scene (ui/draft_card.h), where the menus' overlay
// is not.
namespace mscharged::ui
{
// RGBA, 8 bits each, its colours not multiplied by its alpha, rows top to
// bottom without padding.
struct Picture
{
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;

    explicit operator bool() const { return width > 0 && height > 0; }
};

// `picture` as the texture of a draw list that Rasterize draws. It must stay
// where it is until then.
ImTextureID PictureTexture(const Picture& picture);

// What `list` draws within `width` x `height` pixels from (0, 0), over
// nothing. Its textures are pictures (PictureTexture), its font atlas's too;
// drawing callbacks are left out.
Picture Rasterize(const ImDrawList& list, int width, int height);

// The part of `from` from (x, y) on, `w` x `h` of its pixels, made `width` x
// `height` pixels: each the average of those it covers (between them, where it
// gets larger).
Picture Resized(const Picture& from, float x, float y, float w, float h, int width, int height);
} // namespace mscharged::ui
