#include "ui/side_buttons.h"

#include "launcher/ui_kit.h"
#include "ui/text_shade.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <string>

namespace mscharged::ui
{
namespace
{
constexpr float kPi = 3.14159265f;
// The names lean to the right like the buttons' ends, by this part of their height.
constexpr float kSlant = 0.22f;

float Hash(int x, int y, std::uint32_t seed)
{
    std::uint32_t h = std::uint32_t(x) * 374761393u + std::uint32_t(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
}

// Smooth noise, 0 to 1.
float Noise(float x, float y, std::uint32_t seed)
{
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = int(fx), iy = int(fy);
    float u = x - fx, v = y - fy;
    u = u * u * (3.0f - 2.0f * u);
    v = v * v * (3.0f - 2.0f * v);
    const float top = Hash(ix, iy, seed) * (1 - u) + Hash(ix + 1, iy, seed) * u;
    const float bottom = Hash(ix, iy + 1, seed) * (1 - u) + Hash(ix + 1, iy + 1, seed) * u;
    return top * (1 - v) + bottom * v;
}

ImU32 Faded(ImU32 colour, float opacity)
{
    const float alpha = float(colour >> IM_COL32_A_SHIFT & 0xFF) * std::clamp(opacity, 0.0f, 1.0f);
    return (colour & ~IM_COL32_A_MASK) | ImU32(alpha + 0.5f) << IM_COL32_A_SHIFT;
}

// The part of a button from `from` to `to` (at its top edge), moved by `by`:
// upright where it begins at the button's left edge, else leaning.
void Corners(const runtime::SideButtonLayout& b, float from, float to, float by, ImVec2 (&out)[4])
{
    const float left = from > b.left ? b.lean : 0.0f;
    out[0] = {from + by, b.top + by};
    out[1] = {to + by, b.top + by};
    out[2] = {to - b.lean + by, b.bottom + by};
    out[3] = {from - left + by, b.bottom + by};
}

// Two waves going out to both sides from behind the live icon and fading,
// then a pause, over and over: the launcher's sidebar's.
void Waves(ImDrawList* draw, ImVec2 centre, float size, double seconds, float opacity)
{
    constexpr double kEvery = 2.2, kApart = 0.35, kLong = 1.1;
    const double now = std::fmod(seconds, kEvery);
    for (const double start : {0.0, kApart})
    {
        const float part = float((now - start) / kLong);
        if (part <= 0.0f || part >= 1.0f) continue;
        const float gone = 1.0f - (1.0f - part) * (1.0f - part);
        const ImU32 colour = Faded(IM_COL32_WHITE, opacity * (1.0f - part * part));
        for (const float side : {0.0f, kPi})
        {
            draw->PathArcTo(centre, size * (0.45f + 0.55f * gone), side - kPi * 0.28f, side + kPi * 0.28f, 16);
            draw->PathStroke(colour, 0, std::max(1.5f, size * 0.10f));
        }
    }
}

void Icon(ImDrawList* draw, const SideButtonLook& look, ImVec2 centre, float unit)
{
    const auto mark = [&](ImVec2 at, ImU32 colour) {
        if (look.icon == SideButtonIcon::Discord) launcher::DrawDiscordMark(draw, at, 31.0f * unit, colour);
        else
            launcher::DrawIcon(draw, look.icon == SideButtonIcon::Replays ? launcher::Icon::Film : launcher::Icon::Live,
                               at, 27.0f * unit, colour);
    };
    mark({centre.x + 1.5f * unit, centre.y + 2.0f * unit}, Faded(IM_COL32(0, 0, 0, 170), look.opacity));
    mark(centre, Faded(IM_COL32_WHITE, look.opacity));
}

// The name in its black outline, leaning.
void Label(ImDrawList* draw, const SideButtonLook& look, ImVec2 at, float size, float unit)
{
    const int first = draw->VtxBuffer.Size;
    const float out = std::max(1.0f, 1.6f * unit);
    const ImU32 ink = Faded(IM_COL32_BLACK, look.opacity);
    for (int n = 0; n < 8; ++n)
    {
        const float angle = float(n) * kPi * 0.25f;
        AddTextShade(draw, look.font, size, {at.x + std::cos(angle) * out, at.y + std::sin(angle) * out}, ink,
                     look.label);
    }
    AddTextShade(draw, look.font, size, {at.x + 2.0f * unit, at.y + 2.5f * unit}, ink, look.label);
    draw->AddText(look.font, size, at, Faded(IM_COL32_WHITE, look.opacity), look.label);
    const float foot = at.y + size;
    for (int n = first; n < draw->VtxBuffer.Size; ++n)
        draw->VtxBuffer[n].pos.x += (foot - draw->VtxBuffer[n].pos.y) * kSlant;
}
} // namespace

std::vector<unsigned char> SideButtonTexels()
{
    // The title bar's red over orange to yellow, long dark and light streaks
    // across it, and a grain, all faint: the names stay what is seen first.
    // Two texels for each pixel of a 720-row picture.
    constexpr float kStops[3][3] = {{212, 80, 46}, {236, 138, 38}, {248, 184, 50}};
    std::vector<unsigned char> rgba(std::size_t(kSideButtonWidth) * kSideButtonHeight * 4);
    const auto over = [](float (&c)[3], float r, float g, float b, float a) {
        c[0] += (r - c[0]) * a;
        c[1] += (g - c[1]) * a;
        c[2] += (b - c[2]) * a;
    };
    for (int y = 0; y < kSideButtonHeight; ++y)
        for (int x = 0; x < kSideButtonWidth; ++x)
        {
            const float down = float(y) / float(kSideButtonHeight - 1) * 2.0f;
            const int stop = down < 1.0f ? 0 : 1;
            float c[3];
            for (int n = 0; n < 3; ++n)
                c[n] = kStops[stop][n] + (kStops[stop + 1][n] - kStops[stop][n]) * (down - float(stop));
            const float px = float(x) * 0.5f, py = float(y) * 0.5f;
            const auto streak = [&](float along, float across, std::uint32_t seed) {
                const float noise = 0.65f * Noise(px * along, py * across, seed)
                                  + 0.35f * Noise(px * along * 2.0f, py * across * 2.0f, seed + 7);
                const float part = std::clamp((noise - 0.46f) / 0.30f, 0.0f, 1.0f);
                return part * part * (3.0f - 2.0f * part);
            };
            over(c, 110, 30, 0, 0.22f * streak(0.004f, 0.34f, 11));
            over(c, 255, 232, 150, 0.20f * streak(0.004f, 0.40f, 47));
            over(c, 50, 14, 0, 0.10f * Hash(x, y, 101));
            unsigned char* texel = &rgba[(std::size_t(y) * kSideButtonWidth + std::size_t(x)) * 4];
            for (int n = 0; n < 3; ++n) texel[n] = static_cast<unsigned char>(std::clamp(c[n] + 0.5f, 0.0f, 255.0f));
            texel[3] = 255;
        }
    return rgba;
}

float SideButtonTextSize(float picture_height) { return std::round(22.0f * picture_height / 720.0f); }

float SideButtonTextWidth(ImFont* font, float size, const char* label)
{
    return font ? std::ceil(font->CalcTextSizeA(size, FLT_MAX, 0.0f, label).x + size * kSlant) : 0.0f;
}

void DrawSideButton(ImDrawList* draw, const runtime::SideButtonLayout& b, const SideButtonLook& look)
{
    const float u = b.unit;
    ImVec2 box[4];
    const auto fill = [&](float from, float to, float by, ImU32 colour) {
        Corners(b, from, to, by, box);
        draw->AddConvexPolyFilled(box, 4, Faded(colour, look.opacity));
    };
    fill(b.left, b.right, std::round(4.5f * u), IM_COL32(0, 0, 0, 235));
    // On air: a red strip of its own at the end.
    const bool strip = look.live > 0;
    const float gap = std::round(3.0f * u), stripWidth = std::round(11.0f * u);
    const float end = strip ? b.right - stripWidth - gap : b.right;
    if (strip) fill(b.left, b.right, 0.0f, IM_COL32_BLACK);
    fill(b.left, end, 0.0f, IM_COL32(232, 128, 38, 255));
    if (look.surface)
    {
        ImVec2 uv[4];
        for (int n = 0; n < 4; ++n)
            uv[n] = {std::min(1.0f, (box[n].x - b.left) * 2.0f / (float(kSideButtonWidth) * u)),
                     (box[n].y - b.top) / (b.bottom - b.top)};
        // Half a pixel in: the polygon under it smooths the leaning edge.
        draw->AddImageQuad(look.surface, {box[0].x, box[0].y}, {box[1].x - 0.7f, box[1].y},
                           {box[2].x - 0.7f, box[2].y}, {box[3].x, box[3].y}, uv[0], uv[1], uv[2], uv[3],
                           Faded(IM_COL32_WHITE, look.opacity));
    }
    if (look.lit > 0.0f) draw->AddConvexPolyFilled(box, 4, Faded(IM_COL32(255, 224, 138, 62), look.opacity * look.lit));
    if (strip) fill(end + gap, b.right, 0.0f, IM_COL32(255, 84, 92, 255));
    if (look.lit > 0.0f)
    {
        // The rim of what the pointer is on, but at the picture's edge.
        Corners(b, b.left, b.right, 0.0f, box);
        const ImVec2 rim[4] = {box[0], box[1], box[2], box[3]};
        draw->AddPolyline(rim, 4, Faded(IM_COL32_WHITE, look.opacity * look.lit), 0, std::max(1.5f, 2.2f * u));
    }
    const ImVec2 centre{b.icon_x, b.middle};
    if (strip && look.icon == SideButtonIcon::Live) Waves(draw, centre, 27.0f * u, look.seconds, look.opacity);
    Icon(draw, look, centre, u);
    if (!look.font) return;
    const float size = std::round(22.0f * u);
    if (b.named) Label(draw, look, {b.text_x, std::round(b.middle - size * 0.5f)}, size, u);
    if (strip && look.lit > 0.0f && b.named)
    {
        // How many, in a box past the end.
        const std::string count = std::to_string(look.live);
        const float text = look.font->CalcTextSizeA(size, FLT_MAX, 0.0f, count.c_str()).x;
        const float x0 = b.right + 5.0f * u, x1 = x0 + text + 18.0f * u, half = 14.0f * u;
        draw->AddRectFilled({x0, b.middle - half}, {x1, b.middle + half},
                            Faded(IM_COL32(16, 18, 22, 235), look.opacity * look.lit));
        draw->AddText(look.font, size, {std::round((x0 + x1 - text) * 0.5f), std::round(b.middle - size * 0.5f)},
                      Faded(IM_COL32_WHITE, look.opacity * look.lit), count.c_str());
    }
}
} // namespace mscharged::ui
