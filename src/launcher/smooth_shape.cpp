#include "launcher/smooth_shape.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace mscharged::launcher
{
namespace
{
constexpr float kFar = 1.0e9f;

// One line's squared distances, each to the nearest of `from` plus its own
// (Felzenszwalb and Huttenlocher: the lower envelope of the parabolas).
void Nearest(const std::vector<float>& from, std::vector<float>& to, int count, std::vector<int>& at,
             std::vector<float>& starts)
{
    int last = 0;
    at[0] = 0;
    starts[0] = -kFar;
    starts[1] = kFar;
    const auto crossing = [&](int q, int p) {
        return (from[std::size_t(q)] + float(q) * float(q) - from[std::size_t(p)] - float(p) * float(p))
            / float(2 * (q - p));
    };
    for (int q = 1; q < count; ++q)
    {
        float start = crossing(q, at[std::size_t(last)]);
        while (last > 0 && start <= starts[std::size_t(last)]) start = crossing(q, at[std::size_t(--last)]);
        at[std::size_t(++last)] = q;
        starts[std::size_t(last)] = start;
        starts[std::size_t(last) + 1] = kFar;
    }
    for (int q = 0, n = 0; q < count; ++q)
    {
        while (starts[std::size_t(n) + 1] < float(q)) ++n;
        const int p = at[std::size_t(n)];
        to[std::size_t(q)] = float(q - p) * float(q - p) + from[std::size_t(p)];
    }
}

// Adds to `edge` all within `reach` pixels of the shape.
void AddOutline(const ShapeMask& shape, float reach, std::vector<float>& edge)
{
    const int width = shape.width, height = shape.height;
    const std::size_t longest = std::size_t(std::max(width, height));
    std::vector<float> squared(shape.cover.size());
    for (std::size_t n = 0; n < squared.size(); ++n) squared[n] = shape.cover[n] >= 0.5f ? 0.0f : 1.0e7f;
    std::vector<float> line(longest), out(longest), starts(longest + 1);
    std::vector<int> at(longest + 1);
    for (int x = 0; x < width; ++x)
    {
        for (int y = 0; y < height; ++y) line[std::size_t(y)] = squared[std::size_t(y) * std::size_t(width) + std::size_t(x)];
        Nearest(line, out, height, at, starts);
        for (int y = 0; y < height; ++y) squared[std::size_t(y) * std::size_t(width) + std::size_t(x)] = out[std::size_t(y)];
    }
    for (int y = 0; y < height; ++y)
    {
        const std::size_t row = std::size_t(y) * std::size_t(width);
        std::copy_n(squared.begin() + std::ptrdiff_t(row), width, line.begin());
        Nearest(line, out, width, at, starts);
        for (int x = 0; x < width; ++x)
            edge[row + std::size_t(x)] = std::max(edge[row + std::size_t(x)],
                                                  std::clamp(reach + 1.0f - std::sqrt(out[std::size_t(x)]), 0.0f, 1.0f));
    }
}

// Adds to `edge` where the shape passes on its way `reach` pixels down and as
// many to the right.
void AddShadow(const ShapeMask& shape, int reach, std::vector<float>& edge)
{
    const std::size_t width = std::size_t(shape.width);
    // How long ago, going along each diagonal, the shape was there.
    std::vector<int> above(width, reach + 1), here(width);
    for (int y = 0; y < shape.height; ++y)
    {
        const std::size_t row = std::size_t(y) * width;
        for (std::size_t x = 0; x < width; ++x)
        {
            const int before = x > 0 ? above[x - 1] : reach + 1;
            here[x] = shape.cover[row + x] >= 0.5f ? 0 : before + 1;
            if (here[x] <= reach) edge[row + x] = 1.0f;
        }
        above.swap(here);
    }
}
} // namespace

float FitToGrid(ShapeMask& shape, int times)
{
    // The covered area up to each point, for a pixel's anywhere.
    const std::size_t wide = std::size_t(shape.width) + 1;
    std::vector<float> area(wide * (std::size_t(shape.height) + 1), 0.0f);
    for (int y = 0; y < shape.height; ++y)
    {
        float row = 0.0f;
        for (int x = 0; x < shape.width; ++x)
        {
            row += shape.cover[std::size_t(y) * std::size_t(shape.width) + std::size_t(x)];
            area[std::size_t(y + 1) * wide + std::size_t(x + 1)] = area[std::size_t(y) * wide + std::size_t(x + 1)] + row;
        }
    }
    const auto upto = [&](int x, int y) {
        return area[std::size_t(std::clamp(y, 0, shape.height)) * wide + std::size_t(std::clamp(x, 0, shape.width))];
    };
    float least = kFar;
    int across = 0, down = 0;
    const float part = 1.0f / float(times * times);
    for (int dy = -times / 2; dy <= times / 2; ++dy)
        for (int dx = -times / 2; dx <= times / 2; ++dx)
        {
            float blur = 0.0f;
            for (int y = -dy; y < shape.height; y += times)
                for (int x = -dx; x < shape.width; x += times)
                {
                    const float c = (upto(x + times, y + times) - upto(x, y + times) - upto(x + times, y) + upto(x, y)) * part;
                    blur += c * (1.0f - c);
                }
            // (Of the same, the shorter way.)
            blur += 0.001f * float(dx * dx + dy * dy);
            if (blur < least) least = blur, across = dx, down = dy;
        }
    if (across == 0 && down == 0) return least;
    ShapeMask moved(shape.width, shape.height);
    for (int y = std::max(0, down); y < std::min(shape.height, shape.height + down); ++y)
        for (int x = std::max(0, across); x < std::min(shape.width, shape.width + across); ++x)
            moved.cover[std::size_t(y) * std::size_t(shape.width) + std::size_t(x)] =
                shape.cover[std::size_t(y - down) * std::size_t(shape.width) + std::size_t(x - across)];
    shape = std::move(moved);
    return least;
}

std::vector<std::uint8_t> EdgedShape(const ShapeMask& shape, int times, float outline, float shadow, bool fill)
{
    const int width = shape.width / times, height = shape.height / times;
    if (width <= 0 || height <= 0) return {};
    std::vector<float> edge(shape.cover.size(), 0.0f);
    if (outline > 0.0f) AddOutline(shape, outline * float(times), edge);
    if (shadow > 0.0f) AddShadow(shape, int(std::lround(shadow * float(times))), edge);

    std::vector<std::uint8_t> rgba(std::size_t(width) * std::size_t(height) * 4, 0);
    const float part = 1.0f / float(times * times);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            float shown = 0.0f, black = 0.0f;
            for (int sy = y * times; sy < (y + 1) * times; ++sy)
                for (int sx = x * times; sx < (x + 1) * times; ++sx)
                {
                    const std::size_t at = std::size_t(sy) * std::size_t(shape.width) + std::size_t(sx);
                    shown += shape.cover[at];
                    black += edge[at] * (1.0f - shape.cover[at]);
                }
            shown = std::min(shown * part, 1.0f);
            black *= part;
            // Alone, so much that the shape drawn over it leaves what is to be seen.
            if (!fill) black = shown > 0.98f ? 1.0f : black / (1.0f - shown), shown = 0.0f;
            const float alpha = std::min(shown + black, 1.0f);
            if (alpha <= 0.0f) continue;
            std::uint8_t* to = &rgba[(std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4];
            to[0] = to[1] = to[2] = std::uint8_t(std::min(shown / alpha, 1.0f) * 255.0f + 0.5f);
            to[3] = std::uint8_t(alpha * 255.0f + 0.5f);
        }
    return rgba;
}
} // namespace mscharged::launcher
