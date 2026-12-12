#include "platform/title_picture.h"

#include "overlay/title_glow.h"
#include "platform/gx_texture.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace mscharged::platform
{
namespace
{
// How much of a texel is drawn and how bright that is, both 0..1.
struct Ink
{
    float alpha, light;
};

Ink InkAt(const TitleLetter& letter, int x, int y)
{
    const FontPage& page = *letter.page;
    x += letter.u;
    y += letter.v;
    if (x < 0 || y < 0 || x >= page.width || y >= page.height) return {0.0f, 0.0f};
    const std::size_t tile = std::size_t(y / 4) * std::size_t(page.width / 8) + std::size_t(x / 8);
    const int colour = page.texels[tile * 32 + std::size_t(y % 4) * 8 + std::size_t(x % 8)];
    if (colour >= page.colours) return {0.0f, 0.0f};
    const gx::Texel texel = gx::DecodeRGB5A3(gx::BE16(page.palette + std::size_t(colour) * 2));
    return {texel.alpha, (texel.colour.r + texel.colour.g + texel.colour.b) / 3.0f};
}

// The letters are white in a black outline, or without one; the Japanese
// fonts' are black in a white one. So it is the ink at the cells' clear
// texels that tells: dark letters have light ink there and dark ink too.
bool DarkLetters(const TitleLetter* letters, std::size_t count)
{
    float edge = 0.0f, edges = 0.0f, dark = 0.0f, inks = 0.0f;
    for (std::size_t n = 0; n < count; ++n)
        for (int y = 0; y < letters[n].height; ++y)
            for (int x = 0; x < letters[n].width; ++x)
            {
                const Ink ink = InkAt(letters[n], x, y);
                if (ink.alpha < 0.5f) continue;
                ++inks;
                if (ink.light < 0.25f) ++dark;
                static constexpr std::array<std::array<int, 2>, 4> kBeside{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
                for (const auto& [dx, dy] : kBeside)
                    if (x + dx >= 0 && y + dy >= 0 && x + dx < letters[n].width && y + dy < letters[n].height
                        && InkAt(letters[n], x + dx, y + dy).alpha < 0.25f)
                    {
                        edge += ink.light;
                        ++edges;
                        break;
                    }
            }
    return edges > 0.0f && edge / edges > 0.5f && dark > 0.1f * inks;
}
} // namespace

int TitleRoom(float size) { return int(std::ceil(3.0f * overlay::kGlowSigmaPerPixel * size)); }

TitlePlace PlaceTitle(const TitleLetter* letters, std::size_t count, float size)
{
    if (!count) return {};
    int left = letters[0].x, top = letters[0].y, right = left, bottom = top;
    for (std::size_t n = 0; n < count; ++n)
    {
        left = std::min(left, letters[n].x);
        top = std::min(top, letters[n].y);
        right = std::max(right, letters[n].x + letters[n].width);
        bottom = std::max(bottom, letters[n].y + letters[n].height);
    }
    const int room = TitleRoom(size);
    return {left - room, top - room, (right - left + 2 * room + 3) & ~3, (bottom - top + 2 * room + 3) & ~3};
}

void DrawTitle(const TitleLetter* letters, std::size_t count, float size, std::uint32_t colour,
               std::optional<std::uint32_t> glow, const TitlePlace& place, std::uint8_t* texture)
{
    // The letters' coverage, without their outline.
    gx::HostVector<float> cover(std::size_t(place.width) * std::size_t(place.height), 0.0f);
    const bool dark = DarkLetters(letters, count);
    float most = 0.0f;
    for (std::size_t n = 0; n < count; ++n)
        for (int y = 0; y < letters[n].height; ++y)
            for (int x = 0; x < letters[n].width; ++x)
            {
                const int to_x = letters[n].x + x - place.left, to_y = letters[n].y + y - place.top;
                if (to_x < 0 || to_y < 0 || to_x >= place.width || to_y >= place.height) continue;
                const Ink ink = InkAt(letters[n], x, y);
                float& at = cover[std::size_t(to_y) * std::size_t(place.width) + std::size_t(to_x)];
                at = std::max(at, ink.alpha * (dark ? 1.0f - ink.light : ink.light));
                most = std::max(most, at);
            }
    // The fonts' white is not all of it.
    if (most > 0.0f)
        for (float& at : cover) at /= most;
    gx::HostVector<float> blur;
    if (glow)
    {
        blur = cover;
        overlay::GaussianBlur(blur, place.width, place.height, overlay::kGlowSigmaPerPixel * size);
    }

    const auto channel = [](std::uint32_t rgb, int c) { return float(rgb >> (16 - 8 * c) & 0xFF); };
    const auto byte = [](float value) { return std::uint8_t(std::clamp(value, 0.0f, 255.0f) + 0.5f); };
    for (int y = 0; y < place.height; ++y)
        for (int x = 0; x < place.width; ++x)
        {
            const std::size_t from = std::size_t(y) * std::size_t(place.width) + std::size_t(x);
            const float letter = cover[from];
            const float under = glow ? blur[from] * overlay::kGlowStrength * (1.0f - letter) : 0.0f;
            const float alpha = letter + under;
            // Clear texels have the colour of what is beside them: the
            // renderer blends between texels.
            std::array<float, 3> rgb{};
            for (int c = 0; c < 3; ++c)
                rgb[std::size_t(c)] = alpha > 0.0f
                    ? (channel(colour, c) * letter + channel(glow.value_or(colour), c) * under) / alpha
                    : channel(glow.value_or(colour), c);
            // Tiles of 4 x 4 texels: their alpha and red, then their green
            // and blue.
            const std::size_t tile = std::size_t(y / 4) * std::size_t(place.width / 4) + std::size_t(x / 4);
            std::uint8_t* to = texture + tile * 64 + (std::size_t(y % 4) * 4 + std::size_t(x % 4)) * 2;
            to[0] = byte(alpha * 255.0f);
            to[1] = byte(rgb[0]);
            to[32] = byte(rgb[1]);
            to[33] = byte(rgb[2]);
        }
}
} // namespace mscharged::platform
