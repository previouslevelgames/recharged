// The players' Discord pictures in RANKED's rows (src/platform/row_picture.h):
// fitted into the Mii icon's square and made its RGB5A3 texture, texel by
// texel where the Wii's tiles put them.
#include "platform/row_picture.h"

#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mscharged::platform;

namespace
{
unsigned checks = 0;
void Check(bool value, const std::string& message)
{
    ++checks;
    if (!value) throw std::runtime_error(message);
}

std::vector<std::uint8_t> Solid(int width, int height, std::uint8_t r, std::uint8_t g, std::uint8_t b,
                                std::uint8_t a)
{
    std::vector<std::uint8_t> rgba;
    for (int n = 0; n < width * height; ++n) rgba.insert(rgba.end(), {r, g, b, a});
    return rgba;
}

std::uint8_t AlphaAt(const std::vector<std::uint8_t>& fitted, int x, int y)
{
    return fitted[(std::size_t(y) * kRowPictureSide + x) * 4 + 3];
}

// The big-endian texel the texture holds for (x, y) of the square.
std::uint16_t TexelAt(const std::vector<std::uint8_t>& texture, int x, int y)
{
    const int tiles_across = kRowPictureSide / 4;
    const std::size_t tile = std::size_t(y / 4) * tiles_across + x / 4;
    const std::size_t at = (tile * 16 + std::size_t(y % 4) * 4 + x % 4) * 2;
    return std::uint16_t(texture[at] << 8 | texture[at + 1]);
}

void Fits()
{
    // Discord's own size fills the square as it is.
    auto square = Solid(128, 128, 10, 20, 30, 255);
    square[(5 * 128 + 7) * 4] = 99;
    const auto same = FitRowPicture(128, 128, square.data());
    Check(same == square, "a 128 x 128 picture is kept as it is");
    // Larger and smaller square ones fill it too.
    for (int side : {256, 64, 1})
    {
        const auto source = Solid(side, side, 1, 2, 3, 255);
        const auto fitted = FitRowPicture(side, side, source.data());
        Check(AlphaAt(fitted, 0, 0) == 255 && AlphaAt(fitted, 127, 127) == 255,
              std::to_string(side) + " x " + std::to_string(side) + " fills the square");
    }
    // A wide one spans the width, centred, transparent above and below.
    const auto wide = Solid(200, 100, 1, 2, 3, 255);
    const auto fitted = FitRowPicture(200, 100, wide.data());
    Check(AlphaAt(fitted, 64, 31) == 0 && AlphaAt(fitted, 64, 32) == 255 && AlphaAt(fitted, 64, 95) == 255
              && AlphaAt(fitted, 64, 96) == 0 && AlphaAt(fitted, 0, 64) == 255 && AlphaAt(fitted, 127, 64) == 255,
          "a wide picture is centred between transparent bands");
    // Nothing to fit: transparent.
    const auto none = FitRowPicture(0, 0, nullptr);
    Check(none.size() == kRowPictureRgbaBytes && AlphaAt(none, 64, 64) == 0, "no picture is transparent");
}

void Encodes()
{
    Check(Rgb5a3Texel(255, 255, 255, 255) == 0xFFFF, "opaque white");
    Check(Rgb5a3Texel(255, 0, 0, 255) == 0xFC00, "opaque red");
    Check(Rgb5a3Texel(0, 0, 255, 0xE0) == 0x801F, "alpha from 0xE0 is opaque");
    Check(Rgb5a3Texel(0, 255, 0, 0) == 0x00F0, "transparent green keeps its colour in 4 bits");
    Check(Rgb5a3Texel(255, 255, 255, 0x80) == 0x4FFF, "half alpha in 3 bits");

    // Each texel lands in its tile, big-endian.
    auto rgba = Solid(128, 128, 0, 0, 0, 255);
    const auto paint = [&](int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        std::uint8_t* texel = rgba.data() + (std::size_t(y) * 128 + x) * 4;
        texel[0] = r;
        texel[1] = g;
        texel[2] = b;
    };
    paint(0, 0, 255, 0, 0);
    paint(5, 1, 0, 255, 0);
    paint(127, 127, 0, 0, 255);
    paint(4, 4, 255, 255, 255);
    std::vector<std::uint8_t> texture(kRowPictureTextureBytes);
    EncodeRowPicture(rgba.data(), texture.data());
    Check(texture[0] == 0xFC && texture[1] == 0x00, "the first texel is the first two bytes, high byte first");
    Check(TexelAt(texture, 5, 1) == 0x83E0 && TexelAt(texture, 127, 127) == 0x801F
              && TexelAt(texture, 4, 4) == 0xFFFF && TexelAt(texture, 1, 0) == 0x8000,
          "texels sit in their 4 x 4 tiles");
    // (5, 1): the second tile across, its second row: bytes from (1 * 16 + 4 + 1) * 2.
    Check(texture[42] == 0x83 && texture[43] == 0xE0, "the second tile follows the first");
}
} // namespace

int main()
{
    try
    {
        Fits();
        Encodes();
        std::printf("Row picture: %u checks; pictures fill the Mii icon's square and become its RGB5A3 tiles.\n",
                    checks);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Row picture: %s\n", error.what());
        return 1;
    }
}
