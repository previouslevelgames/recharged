#pragma once

#include <cstdint>
#include <vector>

// Shapes with a black outline and a hard shadow whose edges stay smooth: made
// from the shape drawn several times as large, then brought to its size.
// (Stamping the shape around itself adds up its soft edges until they are
// solid, which leaves steps.) Pure arithmetic.
namespace mscharged::launcher
{
// A shape's coverage (0..1), rows top to bottom.
struct ShapeMask
{
    int width = 0, height = 0;
    std::vector<float> cover;

    ShapeMask() = default;
    ShapeMask(int w, int h) : width(w), height(h), cover(std::size_t(w) * std::size_t(h), 0.0f) {}
};

// Moves a shape drawn `times` as large, by up to half a pixel, to where it lies
// sharpest on the pixels. Returns how much of it then still covers pixels in
// part.
float FitToGrid(ShapeMask& shape, int times);

// `shape`, drawn `times` as large as it is to be, over its edge: black within
// `outline` pixels of it and where it would pass going `shadow` pixels down to
// the right (both in pixels of the result). RGBA, the shape white, its colours
// not multiplied by its alpha, each `times` x `times` pixels of `shape` one.
// Without `fill` the edge alone, for a shape that is drawn over it itself.
std::vector<std::uint8_t> EdgedShape(const ShapeMask& shape, int times, float outline, float shadow, bool fill = true);
} // namespace mscharged::launcher
