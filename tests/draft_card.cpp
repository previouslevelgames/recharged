// The draft screen's rows as pictures (src/ui/draft_card), and the drawing of
// ImGui's lists on the CPU they are made with (src/ui/draw_raster): pixels
// drawn once where triangles meet, blending, clipping, scaled pictures; a
// card's bar, panel, texts and icons where the design has them at any size, a
// long name short of the rank's icon. With MSCHARGED_TEST_PICTURES=FOLDER the
// cards are written there (PAM).

#include "ui/draft_card.h"

#include "overlay/flags.h"
#include "overlay/overlay_images.h"
#include "overlay/ranks.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace mscharged;
using ui::Picture;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "draft_card.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

struct Rgba
{
    int r, g, b, a;
};

Rgba At(const Picture& picture, int x, int y)
{
    if (x < 0 || y < 0 || x >= picture.width || y >= picture.height) return {-1, -1, -1, -1};
    const std::uint8_t* at = &picture.rgba[(std::size_t(y) * std::size_t(picture.width) + std::size_t(x)) * 4];
    return {at[0], at[1], at[2], at[3]};
}

bool Near(const Rgba& colour, int r, int g, int b, int a, int within = 2)
{
    return std::abs(colour.r - r) <= within && std::abs(colour.g - g) <= within && std::abs(colour.b - b) <= within
        && std::abs(colour.a - a) <= within;
}

// How many pixels of a rectangle (cut to the picture) `wanted` takes.
template<class Wanted> int Count(const Picture& picture, int x0, int y0, int x1, int y1, Wanted wanted)
{
    int count = 0;
    for (int y = std::max(0, y0); y < std::min(picture.height, y1); ++y)
        for (int x = std::max(0, x0); x < std::min(picture.width, x1); ++x) count += wanted(At(picture, x, y)) ? 1 : 0;
    return count;
}

Picture Plain(int width, int height, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255)
{
    Picture picture{width, height, {}};
    for (int n = 0; n < width * height; ++n) picture.rgba.insert(picture.rgba.end(), {r, g, b, a});
    return picture;
}

std::vector<unsigned char> File(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

Picture Png(const std::string& path)
{
    const auto bytes = File(path);
    overlay::OverlayImage image;
    if (!overlay::DecodeOverlayPng({bytes.begin(), bytes.end()}, image, 8192)) return {};
    return {image.width, image.height, std::move(image.rgba)};
}

void Write(const Picture& picture, const char* name)
{
    const char* folder = std::getenv("MSCHARGED_TEST_PICTURES");
    if (!folder || !picture) return;
    std::ofstream file(std::string(folder) + "/" + name + ".pam", std::ios::binary);
    file << "P7\nWIDTH " << picture.width << "\nHEIGHT " << picture.height
         << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
    file.write(reinterpret_cast<const char*>(picture.rgba.data()), std::streamsize(picture.rgba.size()));
}

void TestRaster()
{
    const Picture white = Plain(1, 1, 255, 255, 255);
    ImDrawListSharedData shared; // no smoothed edges
    ImDrawList draw(&shared);
    draw._ResetForNewFrame();
    draw.PushTextureID(ui::PictureTexture(white));
    draw.PushClipRect({0.0f, 0.0f}, {100.0f, 100.0f});
    // A half clear square of two triangles: every pixel once, its edges
    // where they are.
    draw.PrimReserve(6, 4);
    draw.PrimRect({2.0f, 3.0f}, {12.0f, 9.0f}, IM_COL32(200, 100, 0, 128));
    Picture drawn = ui::Rasterize(draw, 16, 12);
    CHECK(drawn.width == 16 && drawn.height == 12);
    CHECK(Count(drawn, 0, 0, 16, 12, [](const Rgba& c) { return Near(c, 200, 100, 0, 128, 1); }) == 60);
    CHECK(Count(drawn, 0, 0, 16, 12, [](const Rgba& c) { return c.a == 0; }) == 16 * 12 - 60);
    // One over another, clipped.
    draw.PushClipRect({4.0f, 4.0f}, {8.0f, 6.0f}, true);
    draw.PrimReserve(6, 4);
    draw.PrimRect({0.0f, 0.0f}, {16.0f, 12.0f}, IM_COL32(0, 0, 255, 128));
    draw.PopClipRect();
    drawn = ui::Rasterize(draw, 16, 12);
    CHECK(Near(At(drawn, 5, 5), 67, 33, 170, 192));
    CHECK(Near(At(drawn, 3, 5), 200, 100, 0, 128));
    CHECK(At(drawn, 8, 1).a == 0);
    CHECK(!ui::Rasterize(draw, 0, 12));

    // A picture's texels, pixel for pixel, and its clear ones.
    Picture two = Plain(2, 1, 255, 0, 0);
    two.rgba[4] = 0, two.rgba[5] = 255, two.rgba[7] = 0;
    ImDrawList image(&shared);
    image._ResetForNewFrame();
    image.PushClipRect({0.0f, 0.0f}, {100.0f, 100.0f});
    image.AddImage(ui::PictureTexture(two), {1.0f, 1.0f}, {3.0f, 2.0f});
    drawn = ui::Rasterize(image, 4, 3);
    CHECK(Near(At(drawn, 1, 1), 255, 0, 0, 255, 0));
    CHECK(At(drawn, 2, 1).a == 0 && At(drawn, 0, 1).a == 0 && At(drawn, 1, 2).a == 0);
}

void TestResized()
{
    // Half the size: the average, a clear texel without a say in the colour.
    Picture checks = Plain(4, 4, 200, 0, 0);
    for (int n = 0; n < 16; n += 2)
    {
        checks.rgba[std::size_t(n) * 4 + 1] = 255;
        checks.rgba[std::size_t(n) * 4 + 3] = 0;
    }
    const Picture half = ui::Resized(checks, 0.0f, 0.0f, 4.0f, 4.0f, 2, 2);
    CHECK(half.width == 2 && half.height == 2);
    CHECK(Near(At(half, 0, 0), 200, 0, 0, 128, 1) && Near(At(half, 1, 1), 200, 0, 0, 128, 1));
    // A part of it at its own size; larger: no other colours, the ends kept.
    Picture ramp = Plain(4, 1, 0, 0, 0);
    for (int n = 0; n < 4; ++n) ramp.rgba[std::size_t(n) * 4] = std::uint8_t(n * 80);
    const Picture part = ui::Resized(ramp, 1.0f, 0.0f, 2.0f, 1.0f, 2, 1);
    CHECK(At(part, 0, 0).r == 80 && At(part, 1, 0).r == 160);
    const Picture wide = ui::Resized(ramp, 0.0f, 0.0f, 4.0f, 1.0f, 16, 1);
    CHECK(At(wide, 0, 0).r == 0 && At(wide, 15, 0).r == 240 && At(wide, 8, 0).r > At(wide, 6, 0).r);
    CHECK(!ui::Resized(Picture(), 0.0f, 0.0f, 1.0f, 1.0f, 2, 2));
}

bool White(const Rgba& c) { return c.r > 235 && c.g > 235 && c.b > 235; }
bool Soft(const Rgba& c) { return Near(c, 255, 216, 184, 255, 6); }

void TestCard(const std::vector<unsigned char>& font, const Picture& flags, const Picture& ranks)
{
    const Picture avatar = Plain(256, 256, 40, 160, 90);
    ui::DraftCard card;
    card.name = "einbirnenbaum";
    card.flag = overlay::FlagCell("AT");
    card.title = "MARIO STRIKERS: BETTER LEAGUE";
    card.title_colour = 0xB6B6B6;
    card.avatar = &avatar;
    card.status = "AWAY";
    card.rank = overlay::RankCell("Platinum II");
    card.elo = "1349";
    card.flags = &flags;
    card.ranks = &ranks;
    const int width = 1629, height = 190;
    const Picture drawn = ui::DrawDraftCard(card, font, width, height);
    Write(drawn, "card");
    CHECK(drawn.width == width && drawn.height == height);
    // The bar, the panel (not quite covering) from lighter to darker.
    CHECK(Near(At(drawn, 800, 2), 204, 84, 0, 255, 0) && Near(At(drawn, 0, 0), 204, 84, 0, 255, 0));
    CHECK(Near(At(drawn, 1300, 8), 28, 39, 45, 240, 2) && Near(At(drawn, 1300, 188), 10, 16, 18, 240, 2));
    // The player's picture in its ring.
    const ui::CardCircle circle = ui::DraftCardCircle(float(height));
    CHECK(circle.x == 106.0f && circle.y == 98.0f && circle.radius == 75.0f);
    CHECK(Near(At(drawn, 106, 98), 40, 160, 90, 255, 1) && Near(At(drawn, 106 - 77, 98), 10, 12, 14, 255, 4));
    // The name in white, its capitals' height; the flag's red after it.
    CHECK(Count(drawn, 231, 18, 700, 66, White) > 1500);
    CHECK(Count(drawn, 231, 80, 900, 110, [](const Rgba& c) { return Near(c, 0xB6, 0xB6, 0xB6, 255, 3); }) > 1000);
    int red0 = width, red1 = 0;
    for (int x = 231; x < 1300; ++x)
        if (Near(At(drawn, x, 26), 200, 16, 46, 255, 40)) red0 = std::min(red0, x), red1 = std::max(red1, x);
    CHECK(red1 - red0 >= 58 && red1 - red0 <= 66);
    // The box with its question mark, what the player does beside it.
    CHECK(Near(At(drawn, 240, 125), 19, 26, 30, 255, 2));
    CHECK(Count(drawn, 301, 130, 420, 161, Soft) > 300);
    CHECK(Count(drawn, 301, 161, 420, 190, Soft) == 0);
    // The rank's icon, and the ELO's number and bars.
    CHECK(Count(drawn, width - 150, 18, width - 40, 110, [](const Rgba& c) { return c.g > 180 && c.b > 180; }) > 500);
    CHECK(Count(drawn, width - 120, 130, width - 34, 161, White) > 300);
    CHECK(Count(drawn, width - 170, 125, width - 120, 161, Soft) > 300);

    // Another player's: no ELO, the captain's head in the box's place, the
    // circle left to their Mii.
    Picture head = Plain(64, 64, 0, 0, 0, 0);
    for (int y = 16; y < 48; ++y)
        for (int x = 8; x < 56; ++x)
        {
            const std::size_t at = (std::size_t(y) * 64 + std::size_t(x)) * 4;
            head.rgba[at] = 250, head.rgba[at + 3] = 255;
        }
    ui::DraftCard other = card;
    other.avatar = nullptr;
    other.captain = &head;
    other.title.clear();
    other.elo.clear();
    const Picture theirs = ui::DrawDraftCard(other, font, width, height);
    Write(theirs, "captain");
    CHECK(Near(At(theirs, 106, 98), 10, 12, 14, 255, 1));
    CHECK(Count(theirs, width - 170, 125, width, 161, [](const Rgba& c) { return c.r > 100; }) == 0);
    CHECK(Count(theirs, 231, 80, 900, 110, [](const Rgba& c) { return c.r > 100; }) == 0);
    // As wide as the box, centred in it.
    CHECK(Near(At(theirs, 233, 146), 250, 0, 0, 255, 1) && Near(At(theirs, 285, 146), 250, 0, 0, 255, 1));
    CHECK(At(theirs, 259, 120).r < 40 && At(theirs, 259, 172).r < 40);

    // A name and a title that would not fit get smaller: nothing in front of
    // the icon, in the room the card keeps before it (from 24 px before its
    // box, width - 165.5). How close they come depends on the rasterizer:
    // FreeType's glyphs (the game's build) are narrower than stb_truetype's.
    ui::DraftCard wide = card;
    wide.name = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
    wide.title = std::string(80, 'W');
    const Picture fitted = ui::DrawDraftCard(wide, font, width, height);
    Write(fitted, "long");
    CHECK(Count(fitted, width - 165, 10, width - 150, 115, [](const Rgba& c) { return c.r > 100; }) == 0);
    CHECK(Count(fitted, 1100, 18, 1500, 66, White) > 500);

    // A small window: the same card at a third, and none without pixels.
    const Picture small = ui::DrawDraftCard(card, font, width / 3, height / 3);
    Write(small, "small");
    CHECK(Near(At(small, 270, 0), 204, 84, 0, 255, 0) && Near(At(small, 35, 33), 40, 160, 90, 255, 1));
    CHECK(Count(small, 77, 6, 233, 22, White) > 60);
    CHECK(!ui::DrawDraftCard(card, font, 0, 0));
    // Without the menus' font, in ImGui's own.
    CHECK(bool(ui::DrawDraftCard(card, {}, width, height)));
}

void TestTitle(const std::vector<unsigned char>& font)
{
    const ui::TitlePicture plain = ui::DrawTitle("SEASON WORLD RECORD", 0x33CCFF, std::nullopt, font, 32.0f, 2000.0f);
    CHECK(bool(plain.picture));
    const auto blue = [](const Rgba& c) { return c.a > 200 && Near({c.r, c.g, c.b, 255}, 0x33, 0xCC, 0xFF, 255, 3); };
    // Its capitals stand on the baseline, as tall as asked for, from x on.
    int top = plain.picture.height, bottom = 0, left = plain.picture.width;
    for (int y = 0; y < plain.picture.height; ++y)
        for (int x = 0; x < plain.picture.width; ++x)
            if (blue(At(plain.picture, x, y)))
                top = std::min(top, y), bottom = std::max(bottom, y + 1), left = std::min(left, x);
    CHECK(std::abs(bottom - int(plain.y)) <= 2 && std::abs(bottom - top - 32) <= 3);
    CHECK(left >= int(plain.x) && left <= int(plain.x) + 6);
    CHECK(At(plain.picture, int(plain.x) - 4, int(plain.y) - 16).a == 0);

    // The glow about it; too wide: smaller.
    const ui::TitlePicture glowing = ui::DrawTitle("SEASON WORLD RECORD", 0x33CCFF, 0x33CCFF, font, 32.0f, 2000.0f);
    Write(glowing.picture, "title");
    CHECK(At(glowing.picture, int(glowing.x) - 4, int(glowing.y) - 16).a > 10);
    const ui::TitlePicture fitted = ui::DrawTitle("SEASON WORLD RECORD", 0x33CCFF, std::nullopt, font, 32.0f, 200.0f);
    CHECK(float(fitted.picture.width) - 2.0f * fitted.x <= 201.0f);
    CHECK(!ui::DrawTitle("", 0xFFFFFF, std::nullopt, font, 32.0f, 200.0f).picture);
}

void TestRank(const Picture& ranks)
{
    const ui::RankPicture icon = ui::DrawRank(ranks, overlay::RankCell("Platinum II"), 90.0f);
    Write(icon.picture, "rank");
    CHECK(icon.picture.width == icon.picture.height && icon.picture.width > 90);
    CHECK(std::abs(icon.bottom - icon.top - 90.0f) < 1.0f && icon.right > icon.left);
    // The glow past the icon.
    CHECK(Count(icon.picture, 0, 0, icon.picture.width, int(icon.top), [](const Rgba& c) { return c.a > 4; }) > 0);
    CHECK(!ui::DrawRank(ranks, -1, 90.0f).picture && !ui::DrawRank(Picture(), 3, 90.0f).picture);
}
} // namespace

int main()
{
    ImGui::CreateContext();
    const std::string assets = MSCHARGED_TEST_ASSETS;
    const auto font = File(assets + "/launcher/LiberationSans-Bold.ttf");
    const Picture flags = Png(assets + "/flags/flags_large.png"), ranks = Png(assets + "/ranks/ranks.png");
    CHECK(!font.empty() && flags && ranks);
    TestRaster();
    TestResized();
    TestCard(font, flags, ranks);
    TestTitle(font);
    TestRank(ranks);
    ImGui::DestroyContext();
    if (failures) return 1;
    std::puts("draft_card: ok");
    return 0;
}
