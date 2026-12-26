#include "ui/stadium_tiles.h"

#include <algorithm>
#include <iterator>

namespace mscharged::ui
{
namespace
{
// The hand with its four fingers, and the cuff beside it, in a square of 64
// (a thumb down is it upside down).
constexpr ImVec2 kHand[]{{46, 30}, {38, 21}, {36, 3},  {25, 7},  {27, 25}, {8, 25},  {8, 31.9f}, {21, 31.9f},
                         {21, 34.1f}, {5, 34.1f}, {5, 40.4f}, {21, 40.4f}, {21, 42.6f}, {7, 42.6f}, {7, 48.9f},
                         {21, 48.9f}, {21, 51.1f}, {10, 51.1f}, {10, 59}, {42, 59}, {46, 55}};
constexpr ImVec2 kCuff[]{{50, 28}, {50, 61}, {61, 61}, {61, 28}};
// The two together without the gaps between the fingers: their black edge.
constexpr ImVec2 kShape[]{{46, 28}, {38, 21}, {36, 3},  {25, 7},  {27, 25}, {8, 25},
                          {5, 34},  {5, 41},  {7, 49},  {10, 59}, {42, 59}, {50, 61}, {61, 61}, {61, 28}};
} // namespace

ImU32 ThumbColour(const Painter& p, bool up) { return up ? p.Col(53, 216, 67) : p.Col(240, 45, 38); }

void DrawThumb(ImDrawList* list, ImVec2 center, float size, bool up, ImU32 fill, ImU32 edge)
{
    const float scale = size / 58.0f; // the hand is 58 of the square's 64 tall
    const auto draw = [&](const auto& shape, auto&& paint) {
        ImVec2 points[std::size(kHand)];
        int count = 0;
        // ImGui fills shapes that go clockwise: these do upside down.
        for (std::size_t n = 0; n < std::size(shape); ++n)
        {
            const ImVec2 at = shape[up ? std::size(shape) - 1 - n : n];
            points[count++] = {center.x + (at.x - 33.0f) * scale,
                               center.y + (up ? at.y - 32.0f : 32.0f - at.y) * scale};
        }
        paint(points, count);
    };
    draw(kShape, [&](const ImVec2* points, int count) {
        list->AddPolyline(points, count, edge, ImDrawFlags_Closed, std::max(2.0f, 8.0f * scale));
        list->AddConcavePolyFilled(points, count, edge);
    });
    draw(kHand, [&](const ImVec2* points, int count) { list->AddConcavePolyFilled(points, count, fill); });
    draw(kCuff, [&](const ImVec2* points, int count) { list->AddConvexPolyFilled(points, count, fill); });
}

void DrawThumb(const Painter& p, float x, float y, float size, bool up, ImU32 fill)
{
    DrawThumb(p.draw, p.At(x, y), size * p.s, up, fill, p.Col(0, 0, 0));
}

void DrawStadiumTile(const Painter& p, const Fonts& fonts, const List::Cell& cell, const StadiumTile& tile)
{
    using platform::StadiumChoice;
    const float x0 = cell.x0, x1 = cell.x1, top = cell.top, bottom = cell.bottom;
    const bool liked = tile.choice == StadiumChoice::Liked, chosen = tile.choice != StadiumChoice::Neutral;
    p.Rect(x0 - 2, top - 2, x1 + 2, bottom + 2, p.Col(4, 6, 8, 230), 4.0f);
    if (tile.picture)
        p.draw->AddImage(tile.picture, p.At(x0, top), p.At(x1, bottom), {0, 0}, {1, 1},
                         tile.off ? p.Col(150, 150, 150) : p.Col(255, 255, 255));
    else p.Gradient(x0, top, x1, bottom, p.Col(40, 50, 56), p.Col(18, 24, 28));
    if (chosen)
    {
        // Its colour over the picture, stronger to the foot, and around it.
        const auto tint = [&](int alpha) { return liked ? p.Col(30, 210, 50, alpha) : p.Col(232, 30, 24, alpha); };
        p.Gradient(x0, top, x1, bottom, tint(46), tint(168));
        p.Frame(x0 - 1.5f, top - 1.5f, x1 + 1.5f, bottom + 1.5f, tint(110), 5.0f, 5.0f);
        p.Frame(x0 + 1.5f, top + 1.5f, x1 - 1.5f, bottom - 1.5f, ThumbColour(p, liked), 3.0f, 3.0f);
    }
    // Its name on a dark strip.
    constexpr float kStrip = 34.0f;
    p.Rect(x0 + (chosen ? 3.0f : 0.0f), top + (chosen ? 3.0f : 0.0f), x1 - (chosen ? 3.0f : 0.0f), top + kStrip,
           p.Col(0, 0, 0, 158));
    const float room = x1 - x0 - 22.0f, width = p.TextWidth(fonts.small, kSmallSize, tile.name.c_str());
    p.Text(fonts.small, width > room ? kSmallSize * room / width : kSmallSize, x0 + 11.0f, top + kStrip * 0.5f + 0.5f,
           tile.name.c_str(), tile.off ? p.Col(160, 166, 170) : p.Col(250, 250, 250), 0.0f);
    if (tile.off)
    {
        const float size = kSmallSize * 0.8f, off = p.TextWidth(fonts.small, size, tile.off);
        p.Text(fonts.small, off > room ? size * room / off : size, x0 + 11.0f, top + kStrip + 17.0f, tile.off,
               p.Col(206, 212, 216), 0.0f);
    }
    if (chosen)
        DrawThumb(p.draw, p.At(x1 - 32.0f, bottom - 31.0f), 44.0f * p.s, liked,
                  liked ? p.Col(238, 255, 210) : p.Col(255, 230, 207),
                  liked ? p.Col(170, 255, 140, 70) : p.Col(255, 150, 120, 70)); // a glow
    if (cell.lit) p.Frame(x0 - 5, top - 5, x1 + 5, bottom + 5, p.Col(190, 240, 255), 7.0f, 3.5f);
}
} // namespace mscharged::ui
