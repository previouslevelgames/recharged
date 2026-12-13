#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

// The glow of mariostrikers.gg's player titles (its player-popup.css,
// `text-shadow: 0 0 6px` at 15 px): one soft Gaussian blur of the letters,
// σ = 0.2 × the font's size, in the glow's colour at 95 %, under the text.
// Recharged's menus (ui/text_glow.h) and the game's own rows
// (platform/title_picture.h) both draw it so.
namespace mscharged::overlay
{
// σ for each pixel of the font's size (its line height, ascent to descent),
// and the glow's strength.
inline constexpr float kGlowSigmaPerPixel = 0.2f;
inline constexpr float kGlowStrength = 0.95f;

// Blurs `plane` (a vector of `width` x `height` floats, rows top to bottom)
// with a Gaussian of `sigma` pixels, horizontally then vertically; the plane
// is 0 past its edges. Nothing for sigma <= 0.
template <class Plane>
void GaussianBlur(Plane& plane, int width, int height, float sigma)
{
    if (sigma <= 0.0f || width <= 0 || height <= 0) return;
    const int radius = int(std::ceil(3.0f * sigma));
    Plane kernel(std::size_t(2 * radius + 1));
    float sum = 0.0f;
    for (int n = -radius; n <= radius; ++n)
        sum += kernel[std::size_t(n + radius)] = std::exp(-float(n * n) / (2.0f * sigma * sigma));
    for (float& weight : kernel) weight /= sum;

    Plane pass(plane.size(), 0.0f);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            float value = 0.0f;
            for (int n = std::max(-radius, -x); n <= std::min(radius, width - 1 - x); ++n)
                value += plane[std::size_t(y * width + x + n)] * kernel[std::size_t(n + radius)];
            pass[std::size_t(y * width + x)] = value;
        }
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            float value = 0.0f;
            for (int n = std::max(-radius, -y); n <= std::min(radius, height - 1 - y); ++n)
                value += pass[std::size_t((y + n) * width + x)] * kernel[std::size_t(n + radius)];
            plane[std::size_t(y * width + x)] = value;
        }
}
} // namespace mscharged::overlay
