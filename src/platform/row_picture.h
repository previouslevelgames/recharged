#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// The players' Discord pictures in RANKED's rows (tweak patch 0127), apart
// from the game so that a test can check them. A row draws its player's Mii
// from one of MiiManager's icons: a 128 x 128 GX texture in RGB5A3, which a
// picture fills in the Mii's place. The host fits the downloaded picture
// into the icon's square (FitRowPicture); the game module makes it the
// icon's texture (EncodeRowPicture).
namespace mscharged::platform
{
constexpr int kRowPictureSide = 128;
constexpr std::size_t kRowPictureRgbaBytes = std::size_t(kRowPictureSide) * kRowPictureSide * 4;
constexpr std::size_t kRowPictureTextureBytes = std::size_t(kRowPictureSide) * kRowPictureSide * 2;

// `rgba` (`width` x `height`, 8 bits each, rows top to bottom) in the icon's
// square, kRowPictureRgbaBytes: scaled to fit (nearest texel), centred, the
// rest transparent. Square, as Discord's pictures are, it fills it all.
inline std::vector<std::uint8_t> FitRowPicture(int width, int height, const std::uint8_t* rgba)
{
    std::vector<std::uint8_t> fitted(kRowPictureRgbaBytes, 0);
    if (width <= 0 || height <= 0 || !rgba) return fitted;
    const int side = kRowPictureSide;
    // The larger side spans the square.
    const int shown_width = width >= height ? side : (width * side + height / 2) / height;
    const int shown_height = height >= width ? side : (height * side + width / 2) / width;
    const int left = (side - shown_width) / 2, top = (side - shown_height) / 2;
    for (int y = 0; y < shown_height; ++y)
        for (int x = 0; x < shown_width; ++x)
        {
            const int from_x = x * width / shown_width, from_y = y * height / shown_height;
            const std::uint8_t* from = rgba + (std::size_t(from_y) * width + from_x) * 4;
            std::uint8_t* to = fitted.data() + (std::size_t(top + y) * side + left + x) * 4;
            for (int c = 0; c < 4; ++c) to[c] = from[c];
        }
    return fitted;
}

// One texel in RGB5A3, as the Wii reads it: opaque ones (alpha from 0xE0)
// with 5 bits a colour, the others with 3 bits of alpha and 4 a colour.
inline std::uint16_t Rgb5a3Texel(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a)
{
    if (a >= 0xE0) return std::uint16_t(0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3);
    return std::uint16_t((a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4);
}

// A fitted picture (kRowPictureRgbaBytes) as the icon's texture,
// kRowPictureTextureBytes: RGB5A3 in 4 x 4 tiles, left to right then down,
// each texel big-endian, as on the Wii (Aurora reads the game's textures so).
inline void EncodeRowPicture(const std::uint8_t* rgba, std::uint8_t* texture)
{
    const int side = kRowPictureSide;
    std::size_t out = 0;
    for (int tile_y = 0; tile_y < side; tile_y += 4)
        for (int tile_x = 0; tile_x < side; tile_x += 4)
            for (int y = tile_y; y < tile_y + 4; ++y)
                for (int x = tile_x; x < tile_x + 4; ++x)
                {
                    const std::uint8_t* texel = rgba + (std::size_t(y) * side + x) * 4;
                    const std::uint16_t value = Rgb5a3Texel(texel[0], texel[1], texel[2], texel[3]);
                    texture[out++] = std::uint8_t(value >> 8);
                    texture[out++] = std::uint8_t(value);
                }
}
} // namespace mscharged::platform
