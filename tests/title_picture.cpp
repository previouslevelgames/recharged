// A title on the game's RANKED rows as mariostrikers.gg shows it
// (src/platform/title_picture.h): made from letters of a font page as the
// game's bundles hold them, white in a black outline or (the Japanese fonts)
// black in a white one. The outline goes, the letters have the title's
// colour, and one blur of them (σ = 0.2 × the font's size, 95 %) lies under
// them in the glow's colour, or nothing without a glow.
#include "platform/title_picture.h"

#include <array>
#include <cmath>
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

constexpr int kPageWidth = 64, kPageHeight = 32;
constexpr int kCellWidth = 7, kCellHeight = 9;
constexpr int kLetterU = 13, kLetterV = 6; // across the page's tiles
constexpr float kSize = 10.0f;
constexpr int kRoom = 6; // 3 σ

// A letter's cell: a 3 x 5 stem in the middle, a ring of outline about it and
// clear texels about that.
bool Stem(int x, int y) { return x >= 2 && x < 5 && y >= 2 && y < 7; }
bool Outline(int x, int y) { return x >= 1 && x < 6 && y >= 1 && y < 8 && !Stem(x, y); }

struct Font
{
    std::vector<std::uint8_t> texels = std::vector<std::uint8_t>(kPageWidth * kPageHeight, 0);
    // Clear, opaque white, opaque black.
    std::array<std::uint8_t, 6> palette{0x00, 0x00, 0xFF, 0xFF, 0x80, 0x00};
    FontPage page;

    explicit Font(bool dark)
    {
        for (int y = 0; y < kCellHeight; ++y)
            for (int x = 0; x < kCellWidth; ++x)
            {
                const int u = kLetterU + x, v = kLetterV + y;
                const std::size_t at = std::size_t(v / 4 * (kPageWidth / 8) + u / 8) * 32 + std::size_t(v % 4 * 8 + u % 8);
                if (Stem(x, y)) texels[at] = dark ? 2 : 1;
                else if (Outline(x, y)) texels[at] = dark ? 1 : 2;
            }
        page = {texels.data(), palette.data(), kPageWidth, kPageHeight, 3};
    }
    TitleLetter At(int x, int y) const { return {&page, kLetterU, kLetterV, kCellWidth, kCellHeight, x, y}; }
};

struct Picture
{
    TitlePlace place;
    std::vector<std::uint8_t> texture;
    // The texel (red, green, blue, alpha) at (x, y) of the letters' texels.
    std::array<int, 4> At(int x, int y) const
    {
        x -= place.left;
        y -= place.top;
        const std::size_t tile = std::size_t(y / 4 * (place.width / 4) + x / 4) * 64;
        const std::size_t at = tile + std::size_t(y % 4 * 4 + x % 4) * 2;
        return {texture[at + 1], texture[at + 32], texture[at + 33], texture[at]};
    }
};

Picture Draw(const std::vector<TitleLetter>& letters, std::uint32_t colour, std::optional<std::uint32_t> glow)
{
    Picture picture;
    picture.place = PlaceTitle(letters.data(), letters.size(), kSize);
    // Nothing is written past the picture.
    const std::size_t bytes = std::size_t(picture.place.width * picture.place.height * 4);
    picture.texture.assign(bytes + 64, 0xA5);
    DrawTitle(letters.data(), letters.size(), kSize, colour, glow, picture.place, picture.texture.data());
    for (std::size_t n = bytes; n < picture.texture.size(); ++n)
        Check(picture.texture[n] == 0xA5, "the picture keeps to its bytes");
    return picture;
}

const std::vector<std::array<int, 2>> kPlaces{{0, 0}, {8, 1}};

bool Letter(int x, int y)
{
    for (const auto& [left, top] : kPlaces)
        if (Stem(x - left, y - top)) return true;
    return false;
}

void Places()
{
    Check(TitleRoom(kSize) == kRoom, "a glow has room for 3 sigma");
    const Font font(false);
    const std::vector<TitleLetter> letters{font.At(0, 0), font.At(8, 1)};
    const TitlePlace place = PlaceTitle(letters.data(), letters.size(), kSize);
    Check(place.left == -kRoom && place.top == -kRoom, "the picture starts the glow's room before the letters");
    Check(place.width == 28 && place.height == 24, "15 x 10 texels and the glow's room, in whole tiles");
    Check(PlaceTitle(nullptr, 0, kSize).width == 0, "no letters, no picture");
}

void Plain(bool dark)
{
    const Font font(dark);
    const Picture picture = Draw({font.At(0, 0), font.At(8, 1)}, 0xE8BC00, std::nullopt);
    for (int y = -kRoom; y < -kRoom + picture.place.height; ++y)
        for (int x = -kRoom; x < -kRoom + picture.place.width; ++x)
        {
            const std::string at = " at " + std::to_string(x) + ", " + std::to_string(y);
            const auto [r, g, b, alpha] = picture.At(x, y);
            Check(alpha == (Letter(x, y) ? 255 : 0), "only the letters are drawn, no outline," + at);
            Check(r == 0xE8 && g == 0xBC && b == 0x00, "all of it has the title's colour," + at);
        }
}

void Glows(bool dark)
{
    const Font font(dark);
    const Picture picture = Draw({font.At(0, 0), font.At(8, 1)}, 0xBFFF72, 0x58E600);
    const float sigma = 0.2f * kSize;
    float sum = 0.0f;
    for (int n = -kRoom; n <= kRoom; ++n) sum += std::exp(-float(n * n) / (2.0f * sigma * sigma));
    for (int y = -kRoom; y < -kRoom + picture.place.height; ++y)
        for (int x = -kRoom; x < -kRoom + picture.place.width; ++x)
        {
            const std::string at = " at " + std::to_string(x) + ", " + std::to_string(y);
            const auto [r, g, b, alpha] = picture.At(x, y);
            if (Letter(x, y))
            {
                Check(alpha == 255 && r == 0xBF && g == 0xFF && b == 0x72, "the letters have the title's colour," + at);
                continue;
            }
            float blur = 0.0f;
            for (int v = -kRoom; v <= kRoom; ++v)
                for (int u = -kRoom; u <= kRoom; ++u)
                    if (Letter(x + u, y + v)) blur += std::exp(-float(u * u + v * v) / (2.0f * sigma * sigma));
            blur /= sum * sum;
            Check(std::abs(alpha - int(std::lround(blur * 0.95f * 255.0f))) <= 1, "one blur at 95 %," + at);
            Check(r == 0x58 && g == 0xE6 && b == 0x00, "in the glow's colour," + at);
        }
}

// Letters that reach past their page, or a palette smaller than its texels,
// read nothing else.
void Bounds()
{
    Font font(false);
    TitleLetter letter = font.At(0, 0);
    letter.u = kPageWidth - 2;
    letter.v = kPageHeight - 2;
    const Picture edge = Draw({letter}, 0xFFFFFF, std::nullopt);
    Check(edge.At(0, 0)[3] == 0 && edge.At(6, 8)[3] == 0, "past the page is clear");
    font.page.colours = 1;
    Check(Draw({font.At(0, 0)}, 0xFFFFFF, 0xFF0000).At(3, 3)[3] == 0, "past the palette is clear");
}
} // namespace

int main()
{
    try
    {
        Places();
        for (const bool dark : {false, true})
        {
            Plain(dark);
            Glows(dark);
        }
        Bounds();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "title picture: %s\n", error.what());
        return 1;
    }
    std::printf("title picture: %u checks passed\n", checks);
    return 0;
}
