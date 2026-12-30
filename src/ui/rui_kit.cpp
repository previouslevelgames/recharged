#include "ui/rui_kit.h"

#include "bootstrap/texts.h"
#include "ui/draft_card.h"
#include "overlay/ranks.h"
#include "ui/text_glow.h"
#include "imgui_internal.h"
#include "overlay/flags.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <iterator>
#include <map>
#include <string>
#include <utility>

namespace mscharged::ui
{
namespace
{
// The game's own "LINE": a dark line sweeping down the screen every 4.8 s.
constexpr float kSweepPeriod = 4.8f, kSweepDelay = 0.8f;
// The screen's rounded corners; the frame's follow them, so its edge is as
// thin there as along the sides.
constexpr float kScreenRound = 14.0f, kFrameRound = kScreenRound + kBezel;

// The game's TITLE shake (pausemenu_v3's 12 keys over 0.574 s, looping), in
// front end units, eased between its keys.
ImVec2 TitleShake(float seconds)
{
    struct Key
    {
        float t, x, y;
    };
    constexpr Key kKeys[] = {{0.0f, 0, 0},   {0.045f, 0, 1},  {0.082f, -1, 0}, {0.135f, -1, 0},
                             {0.205f, 0, 0}, {0.251f, -1, 0}, {0.33f, 0, 1},   {0.371f, 1, 1},
                             {0.429f, 0, 0}, {0.476f, 0, 1},  {0.539f, 1, 1},  {0.574f, 1, 1}};
    const float t = std::fmod(std::max(0.0f, seconds), 0.574f);
    for (std::size_t n = 1; n < std::size(kKeys); ++n)
        if (t <= kKeys[n].t)
        {
            const Key& a = kKeys[n - 1];
            const Key& b = kKeys[n];
            const float f = (t - a.t) / std::max(0.001f, b.t - a.t);
            return {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
        }
    return {kKeys[std::size(kKeys) - 1].x, kKeys[std::size(kKeys) - 1].y};
}

} // namespace

std::string FitWidth(const Painter& p, ImFont* font, float size, const char* text, float width)
{
    std::string fitted = text ? text : "";
    if (p.TextWidth(font, size, fitted.c_str()) <= width) return fitted;
    while (!fitted.empty())
    {
        while (!fitted.empty() && (static_cast<unsigned char>(fitted.back()) & 0xC0) == 0x80) fitted.pop_back();
        if (!fitted.empty()) fitted.pop_back();
        while (!fitted.empty() && fitted.back() == ' ') fitted.pop_back();
        if (p.TextWidth(font, size, (fitted + "...").c_str()) <= width) return fitted + "...";
    }
    return "...";
}

std::string Upper(const char* text) { return texts::Upper(text ? text : ""); }

void Ease(float& value, float target)
{
    value += (target - value) * std::min(1.0f, std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f) * 14.0f);
    if (std::abs(target - value) < 0.5f) value = target;
}

ImVec2 Painter::At(float x, float y) const { return {std::round(c.x + x * s), std::round(c.y + y * s)}; }

ImU32 Painter::Col(int r, int g, int b, int a) const
{
    return IM_COL32(r, g, b, int(std::lround(float(a) * std::clamp(fade, 0.0f, 1.0f))));
}

void Painter::Rect(float x0, float y0, float x1, float y1, ImU32 col, float round) const
{
    draw->AddRectFilled(At(x0, y0), At(x1, y1), col, round * s);
}

void Painter::Frame(float x0, float y0, float x1, float y1, ImU32 col, float round, float thickness) const
{
    draw->AddRect(At(x0, y0), At(x1, y1), col, round * s, 0, std::max(1.0f, thickness * s));
}

void Painter::Gradient(float x0, float y0, float x1, float y1, ImU32 top, ImU32 bottom) const
{
    draw->AddRectFilledMultiColor(At(x0, y0), At(x1, y1), top, top, bottom, bottom);
}

namespace
{
// Text with a black outline around it, its corners as square as the letters':
// the text in black in 8 directions (16 for a wide one), then in `fill`.
void Outlined(const Painter& p, ImFont* font, float pixels, ImVec2 at, ImU32 fill, const char* text, float wrap = 0.0f)
{
    constexpr float kCorner = 0.85f; // along both axes: between a round corner's 0.71 and a square one's 1
    constexpr ImVec2 kDirections[16] = {
        {1, 0}, {-1, 0}, {0, 1}, {0, -1},
        {kCorner, kCorner}, {-kCorner, kCorner}, {kCorner, -kCorner}, {-kCorner, -kCorner},
        {0.96f, 0.42f}, {0.96f, -0.42f}, {-0.96f, 0.42f}, {-0.96f, -0.42f},
        {0.42f, 0.96f}, {0.42f, -0.96f}, {-0.42f, 0.96f}, {-0.42f, -0.96f}};
    const float width = std::max(1.0f, pixels * p.outline);
    const ImU32 black = IM_COL32(0, 0, 0, fill >> IM_COL32_A_SHIFT);
    const int count = width > 2.5f ? 16 : 8;
    for (int n = 0; n < count; ++n)
        p.draw->AddText(font, pixels, {at.x + kDirections[n].x * width, at.y + kDirections[n].y * width}, black, text,
                      nullptr, wrap);
    p.draw->AddText(font, pixels, at, fill, text, nullptr, wrap);
}
} // namespace

void Painter::Text(ImFont* font, float size, float x, float y, const char* text, ImU32 fill, float align,
                   bool outlined) const
{
    if (!font || !text || !*text) return;
    const float pixels = size * s;
    const ImVec2 extent = font->CalcTextSizeA(pixels, FLT_MAX, 0.0f, text);
    const ImVec2 at{std::round(c.x + x * s - extent.x * align), std::round(c.y + y * s - extent.y * 0.5f)};
    if (outlined) Outlined(*this, font, pixels, at, fill, text);
    else draw->AddText(font, pixels, at, fill, text);
}

void Painter::RoundGradient(float x0, float y0, float x1, float y1, ImU32 top, ImU32 bottom, float round) const
{
    // The rounded shape in the top colour (its alpha kept), then its corners
    // shaded from the top colour to the bottom one.
    const int first = draw->VtxBuffer.Size;
    const ImVec2 a = At(x0, y0), b = At(x1, y1);
    draw->AddRectFilled(a, b, top, round * s);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, first, draw->VtxBuffer.Size, a, {a.x, b.y}, top, bottom);
}

float Painter::TextWidth(ImFont* font, float size, const char* text) const
{
    if (!font || !text) return 0.0f;
    return font->CalcTextSizeA(size * s, FLT_MAX, 0.0f, text).x / s;
}

float Painter::WrappedHeight(ImFont* font, float size, float width, const char* text, float none) const
{
    if (!font) return none;
    return font->CalcTextSizeA(size * s, FLT_MAX, width * s, text).y / s;
}

float Painter::Wrapped(ImFont* font, float size, float x, float y, float width, const char* text, ImU32 fill) const
{
    if (!font || !text || !*text) return 0.0f;
    const float pixels = size * s;
    Outlined(*this, font, pixels, At(x, y), fill, text, width * s);
    return WrappedHeight(font, size, width, text);
}

void Painter::Title(ImFont* font, float size, float x, float y, float width, const char* text, std::uint32_t colour,
                    std::optional<std::uint32_t> glow) const
{
    if (!font || !text || !*text) return;
    const auto rgb = [&](std::uint32_t v) { return Col(int(v >> 16 & 0xFF), int(v >> 8 & 0xFF), int(v & 0xFF)); };
    const ImVec2 at = At(x, y);
    if (glow && glows) glows->Draw(draw, font, size * s, at, width * s, text, rgb(*glow));
    draw->AddText(font, size * s, at, rgb(colour), text, nullptr, width * s);
}

namespace
{
// A well-mixed hash of a texel (x, y) and a seed: no rows or columns in it.
std::uint32_t Hash2(std::uint32_t x, std::uint32_t y, std::uint32_t seed)
{
    std::uint32_t h = x * 0x8DA6B343u ^ y * 0xD8163841u ^ seed * 0xCB1AB31Fu;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}
} // namespace

std::vector<unsigned char> NoiseTexels()
{
    constexpr int size = kNoiseSize;
    // Fine grain, a few percent either way: dark and light texels at random.
    std::vector<unsigned char> rgba(std::size_t(size) * std::size_t(size) * 4);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const std::uint32_t h = Hash2(std::uint32_t(x), std::uint32_t(y), 0x9E37u);
            const bool light = (h & 1u) != 0;
            const float amount = float((h >> 8) & 0xFFu) / 255.0f;
            const std::size_t n = (std::size_t(y) * std::size_t(size) + std::size_t(x)) * 4;
            rgba[n + 0] = rgba[n + 1] = rgba[n + 2] = light ? 255 : 0;
            rgba[n + 3] = static_cast<unsigned char>(3.0f + amount * (light ? 11.0f : 15.0f));
        }
    return rgba;
}

void DrawTv(const Painter& p, const Painter& c, const TvLook& look)
{
    const float fw = look.half_width, iw = fw - kBezel;
    const float screenBottom = look.screen_bottom, frameBottom = look.frame_bottom;
    // The frame: dark metal with rounded, bevelled edges and a soft shadow.
    for (int n = 4; n >= 1; --n)
    {
        const float spread = float(n) * 6.0f;
        p.Rect(-fw - spread, kFrameTop - spread + 12.0f, fw + spread, frameBottom + spread + 12.0f,
               p.Col(0, 0, 0, 34), kFrameRound + spread);
    }
    p.Rect(-fw - 2, kFrameTop - 2, fw + 2, frameBottom + 2, p.Col(12, 12, 14), kFrameRound + 2);
    p.Rect(-fw, kFrameTop, fw, frameBottom, p.Col(56, 56, 59), kFrameRound);
    p.Frame(-fw + 1, kFrameTop + 1, fw - 1, frameBottom - 1, p.Col(112, 112, 116, 150), kFrameRound, 2.0f);
    // The bezel's dark recess around the screen.
    p.Rect(-iw - 4, kScreenTop - 4, iw + 4, screenBottom + 4, p.Col(14, 16, 18), kScreenRound + 4);

    // The screen, an old TV: deep teal to light cyan, darker towards its
    // corners, a fine flicker of noise, scanlines and the game's dark
    // interference bar sweeping down it.
    p.Gradient(-iw, kScreenTop, iw, screenBottom, p.Col(26, 50, 58), p.Col(108, 168, 184));
    p.Gradient(-iw, screenBottom - 80, iw, screenBottom, p.Col(140, 210, 228, 0), p.Col(150, 222, 238, 70));
    if (look.noise)
    {
        // A new grain about 15 times a second: the picture in tiles of about
        // a texel per 1.4 screen pixels across the screen, each frame from
        // another place in it and mirrored or turned another way (never
        // stretched past its edges).
        const int step = int(look.elapsed * 15.0f);
        const std::uint32_t roll = Hash2(std::uint32_t(step), 7u, 3u);
        const int variant = int(roll & 7u);
        const float tile = float(kNoiseSize) * 1.4f / p.s; // design pixels per tile
        const float shiftX = float((roll >> 8) & 0xFFu) / 255.0f * tile, shiftY = float((roll >> 16) & 0xFFu) / 255.0f * tile;
        const ImVec2 clipMin = p.At(-iw, kScreenTop), clipMax = p.At(iw, screenBottom);
        p.draw->PushClipRect(clipMin, clipMax, true);
        for (float y = kScreenTop - shiftY; y < screenBottom; y += tile)
            for (float x = -iw - shiftX; x < iw; x += tile)
            {
                ImVec2 uv[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
                if (variant & 1)
                    for (ImVec2& v : uv) v.x = 1.0f - v.x;
                if (variant & 2)
                    for (ImVec2& v : uv) v.y = 1.0f - v.y;
                if (variant & 4)
                    for (ImVec2& v : uv) std::swap(v.x, v.y);
                p.draw->AddImageQuad(look.noise, p.At(x, y), p.At(x + tile, y), p.At(x + tile, y + tile),
                                     p.At(x, y + tile), uv[0], uv[1], uv[2], uv[3], p.Col(255, 255, 255, 255));
            }
        p.draw->PopClipRect();
    }
    // The tube's darker corners: shade creeping in from each edge.
    const float edge = 110.0f;
    const ImU32 shade = p.Col(0, 0, 0, 70), clear = p.Col(0, 0, 0, 0);
    p.draw->AddRectFilledMultiColor(p.At(-iw, kScreenTop), p.At(-iw + edge, screenBottom), shade, clear, clear, shade);
    p.draw->AddRectFilledMultiColor(p.At(iw - edge, kScreenTop), p.At(iw, screenBottom), clear, shade, shade, clear);
    p.Gradient(-iw, kScreenTop, iw, kScreenTop + edge, shade, clear);
    p.Gradient(-iw, screenBottom - edge * 0.6f, iw, screenBottom, clear, p.Col(0, 0, 0, 40));
    for (float y = kScreenTop + 6; y < screenBottom; y += 18.0f) c.Rect(-iw, y, iw, y + 2, c.Col(255, 255, 255, 14));
    const float sweep = std::fmod(look.elapsed, kSweepPeriod) - kSweepDelay;
    if (sweep >= 0.0f && c.fade > 0.0f)
    {
        const float y = kScreenTop + (screenBottom - kScreenTop) * sweep / (kSweepPeriod - kSweepDelay);
        const float glowTop = std::max(kScreenTop, y - 34.0f), barBottom = std::min(screenBottom, y + 6.0f);
        if (glowTop < y) c.Gradient(-iw, glowTop, iw, y, c.Col(255, 255, 255, 0), c.Col(220, 250, 255, 22));
        if (y < barBottom) c.Rect(-iw, y, iw, barBottom, c.Col(0, 0, 0, 56));
    }
}

void DrawScreenMask(const Painter& p, float half_width, float screenBottom)
{
    // Over what the screen shows, so its square corners don't: at each
    // corner the frame's grey out to its dark rim, then the rim itself (as
    // thin as DrawTv's, inside the frame) all the way round.
    const float iw = half_width - kBezel, r = kScreenRound;
    struct Corner
    {
        float x, y, sx, sy; // the square corner, and which way is out
        float start;        // the arc's first angle (screen y points down)
    };
    const float pi = 3.14159265f;
    const Corner corners[4] = {{-iw, kScreenTop, -1, -1, pi},
                               {iw, kScreenTop, 1, -1, 1.5f * pi},
                               {iw, screenBottom, 1, 1, 0.0f},
                               {-iw, screenBottom, -1, 1, 0.5f * pi}};
    constexpr int kSteps = 12;
    const float rim = r + 3.5f; // just inside the rim's outer edge
    for (const Corner& c : corners)
    {
        ImVec2 points[kSteps + 2];
        points[0] = p.At(c.x, c.y);
        const float cx = c.x - c.sx * r, cy = c.y - c.sy * r;
        for (int n = 0; n <= kSteps; ++n)
        {
            const float a = c.start + 0.5f * pi * float(n) / float(kSteps);
            points[n + 1] = p.At(cx + std::cos(a) * rim, cy + std::sin(a) * rim);
        }
        // A fan from the square corner (ImGui fills a convex polygon so).
        p.draw->AddConvexPolyFilled(points, kSteps + 2, p.Col(56, 56, 59));
    }
    p.draw->AddRect(p.At(-iw - 2.0f, kScreenTop - 2.0f), p.At(iw + 2.0f, screenBottom + 2.0f), p.Col(14, 16, 18),
                    (r + 2.0f) * p.s, 0, 4.0f * p.s);
}

void DrawHeader(const Painter& c, float half_width, ImTextureID header, const ImVec2* corners)
{
    const float iw = half_width - kBezel;
    if (header)
    {
        // A wider screen: the picture's edges drawn on to its sides.
        const ImVec2 left = c.At(-iw, 0.0f), right = c.At(iw, 0.0f);
        const ImU32 white = c.Col(255, 255, 255);
        if (left.x < corners[0].x)
            c.draw->AddImageQuad(header, {left.x, corners[0].y}, corners[0], corners[3], {left.x, corners[3].y},
                                 {0.0f, 0.0f}, {0.004f, 0.0f}, {0.004f, 1.0f}, {0.0f, 1.0f}, white);
        if (right.x > corners[1].x)
            c.draw->AddImageQuad(header, corners[1], {right.x, corners[1].y}, {right.x, corners[2].y}, corners[2],
                                 {0.996f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.996f, 1.0f}, white);
        c.draw->AddImageQuad(header, corners[0], corners[1], corners[2], corners[3], {0, 0}, {1, 0}, {1, 1}, {0, 1},
                             white);
        return;
    }
    // Drawn alike: an orange bar, dark red at its top, yellow at its foot.
    const float mid = (kScreenTop + kHeaderBottom) * 0.5f;
    c.Gradient(-iw, kScreenTop, iw, mid, c.Col(98, 36, 30), c.Col(212, 132, 74));
    c.Gradient(-iw, mid, iw, kHeaderBottom, c.Col(212, 132, 74), c.Col(226, 200, 92));
    c.Rect(-iw, kHeaderBottom, iw, kHeaderBottom + 5, c.Col(16, 18, 18));
}

void DrawTitle(const Painter& c, ImFont* font, const char* title, float elapsed)
{
    if (!title || !*title) return;
    struct Ghost
    {
        float scale, phase;
        int alpha;
    };
    constexpr Ghost kGhosts[] = {{1.09f, 0.19f, 51}, {0.91f, 0.38f, 38}};
    for (const Ghost& ghost : kGhosts)
    {
        const ImVec2 shake = TitleShake(elapsed + ghost.phase);
        c.Text(font, kTitleSize * ghost.scale, shake.x * kDesignPerUnit, kTitleY - shake.y * kDesignPerUnit, title,
               c.Col(255, 255, 255, ghost.alpha), 0.5f, false);
    }
    const ImVec2 shake = TitleShake(elapsed);
    const float tx = shake.x * kDesignPerUnit, ty = kTitleY - shake.y * kDesignPerUnit;
    c.Text(font, kTitleSize, tx, ty + 3, title, c.Col(0, 0, 0, 150));
    c.Text(font, kTitleSize, tx, ty, title, c.Col(250, 248, 244));
}



namespace
{
// The game's pages' colours: their values' orange, their bars' green
// (OptionsAudioMenuV2::UpdateVolumeBars), their arrows' gold.
constexpr int kOrangeR = 255, kOrangeG = 186, kOrangeB = 24;
constexpr int kBarR = 0xA9, kBarG = 0xD0, kBarB = 0x46;
// The lists' items: a plate's and a row's height, a caption's, the gap; an
// arrow button's and a choice's size.
constexpr float kPlateHeight = 90.0f, kRowHeight = 78.0f, kCaptionHeight = 48.0f, kGap = 8.0f;
// Above a page's first item, under the screen's title strip (a caption has its own).
constexpr float kTopGap = 16.0f;
constexpr float kArrowSize = 54.0f, kPillHeight = 50.0f;
// A list's plates a little smaller than the pause menu's (which keep the game's).
constexpr float kListPlate = 0.94f;
// The scroll rail's width (its arrows are squares of it).
constexpr float kRailWidth = 46.0f;
// A plate's top and bottom around its text's middle (the game's 480x70 plate).
constexpr float kPlateTop = -39.0f, kPlateBottom = 45.0f;

// The bar along a panel's top; a mode's name and what goes with it (the
// stats picture, the season reward level's label).
ImU32 TopBar(const Painter& p) { return p.Col(0xCC, 0x54, 0x00); }
constexpr int kModeR = 0xFF, kModeG = 0xD8, kModeB = 0xB8;
// A player's title on a card.
constexpr float kTitleLine = 27.1f;

// The game's orange (its values, captions, the lit category).
ImU32 Orange(const Painter& p, int alpha = 255) { return p.Col(kOrangeR, kOrangeG, kOrangeB, alpha); }

// The official rules' badge, as a social network's "verified" one: an
// eight-pointed seal in the game's orange with a dark tick in it, outlined as
// the texts are. (x, y): its centre; kBadgeRoom: its room after a text.
constexpr float kBadgeRadius = 13.0f, kBadgeRoom = 2.0f * kBadgeRadius + 12.0f;
void VerifiedBadge(const Painter& p, float x, float y)
{
    // Eight rounded points: the radius swells eight times around.
    constexpr int kSteps = 64;
    constexpr float kPi = 3.14159265f;
    ImVec2 outline[kSteps], seal[kSteps];
    for (int i = 0; i < kSteps; ++i)
    {
        const float angle = 2.0f * kPi * float(i) / kSteps;
        const float r = kBadgeRadius * (0.88f + 0.12f * std::cos(8.0f * angle));
        outline[i] = p.At(x + std::cos(angle) * (r + 2.5f), y + std::sin(angle) * (r + 2.5f));
        seal[i] = p.At(x + std::cos(angle) * r, y + std::sin(angle) * r);
    }
    p.draw->AddConcavePolyFilled(outline, kSteps, p.Col(4, 12, 16, 220));
    p.draw->AddConcavePolyFilled(seal, kSteps, Orange(p));
    const float k = kBadgeRadius;
    const ImVec2 tick[] = {p.At(x - 0.42f * k, y + 0.02f * k), p.At(x - 0.12f * k, y + 0.32f * k),
                           p.At(x + 0.44f * k, y - 0.3f * k)};
    p.draw->AddPolyline(tick, 3, p.Col(4, 12, 16), 0, 0.24f * k * p.s);
}

// The hover sound when the hand comes over another of a strip's items.
void HoverSound(int& last, int hover, const std::function<void(Sound)>& sound)
{
    if (hover != last && hover >= 0 && sound) sound(Sound::Hover);
    last = hover;
}

bool Inside(ImVec2 at, float x0, float y0, float x1, float y1)
{
    return at.x >= x0 && at.x <= x1 && at.y >= y0 && at.y <= y1;
}

// A square arrow button as the game's (gold, its black chevron pointing
// `dir`: 0 left, 1 right, 2 up, 3 down; silver and blank when it does nothing).
void ArrowSquare(const Painter& p, float x0, float y0, float size, int dir, bool enabled, bool over)
{
    const float x1 = x0 + size, y1 = y0 + size;
    p.Rect(x0 - 3, y0 - 3, x1 + 3, y1 + 3, p.Col(16, 18, 20, 230), 9.0f);
    if (enabled)
        p.RoundGradient(x0, y0, x1, y1, over ? p.Col(255, 236, 140) : p.Col(255, 216, 86),
                        over ? p.Col(232, 172, 40) : p.Col(204, 140, 16), 7.0f);
    else p.RoundGradient(x0, y0, x1, y1, p.Col(236, 238, 242), p.Col(150, 156, 164), 7.0f);
    p.Rect(x0 + 6, y0 + 3, x1 - 6, y0 + 6, p.Col(255, 255, 255, 90), 2.0f);
    if (!enabled) return;
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, s = size * 0.2f;
    const ImU32 ink = p.Col(12, 10, 6);
    switch (dir)
    {
    case 0: p.draw->AddTriangleFilled(p.At(cx + s * 0.6f, cy - s), p.At(cx + s * 0.6f, cy + s), p.At(cx - s * 0.9f, cy), ink); break;
    case 1: p.draw->AddTriangleFilled(p.At(cx - s * 0.6f, cy - s), p.At(cx - s * 0.6f, cy + s), p.At(cx + s * 0.9f, cy), ink); break;
    case 2: p.draw->AddTriangleFilled(p.At(cx - s, cy + s * 0.6f), p.At(cx + s, cy + s * 0.6f), p.At(cx, cy - s * 0.9f), ink); break;
    default: p.draw->AddTriangleFilled(p.At(cx - s, cy - s * 0.6f), p.At(cx + s, cy - s * 0.6f), p.At(cx, cy + s * 0.9f), ink); break;
    }
}

// A bar as the rows' (the game's pages' dark title bar), lighter when
// chosen, its edge lit.
void Bar(const Painter& p, float x0, float y0, float x1, float y1, bool chosen, bool lit)
{
    p.Gradient(x0, y0, x1, y1, chosen ? p.Col(42, 56, 62, 240) : p.Col(18, 24, 28, 215),
               chosen ? p.Col(22, 32, 38, 240) : p.Col(6, 9, 11, 215));
    p.Rect(x0, y0, x1, y0 + 2, p.Col(255, 255, 255, chosen ? 40 : 18));
    if (lit) p.Frame(x0 - 3, y0 - 3, x1 + 3, y1 + 3, p.Col(130, 226, 255, 210), 6.0f, 2.5f);
}

// A plate centred on (cx, mid), `half` to each side.
// `shift`: the label this far left of the plate's centre (room for a value
// at its right end).
void PlateAt(const Painter& c, ImFont* font, float cx, float half, float mid, const char* label, bool lit,
             bool chosen = false, float textSize = kPlateSize, float shift = 0.0f)
{
    // Lit, the plate grows and turns solid as in the game ("over").
    const float grow = lit ? 1.042f : 1.0f, tall = lit ? 1.10f : 1.0f;
    const float x0 = cx - half * grow, x1 = cx + half * grow, centreY = mid + (kPlateTop + kPlateBottom) * 0.5f;
    const float top = centreY + (kPlateTop - kPlateBottom) * 0.5f * tall;
    const float bottom = centreY + (kPlateBottom - kPlateTop) * 0.5f * tall;
    const int alpha = lit || chosen ? 255 : 196;
    c.Rect(x0 - 2, top - 2, x1 + 2, bottom + 2, c.Col(8, 12, 14, alpha), 7.0f);
    c.Gradient(x0, top, x1, top + (bottom - top) * 0.32f, c.Col(22, 30, 34, alpha), c.Col(66, 78, 84, alpha));
    c.Gradient(x0, top + (bottom - top) * 0.32f, x1, bottom, c.Col(84, 96, 102, alpha), c.Col(96, 108, 114, alpha));
    c.Rect(x0 + 6, top + 2, x1 - 6, top + 4, c.Col(255, 255, 255, 26));
    if (chosen)
    {
        // The category shown: a gold edge at its left and a gold rim.
        c.Rect(x0, top, x0 + 9, bottom, c.Col(255, 200, 60), 3.0f);
        c.Frame(x0 - 2, top - 2, x1 + 2, bottom + 2, c.Col(255, 196, 50, 200), 7.0f, 2.0f);
    }
    if (lit) c.Frame(x0 - 3, top - 3, x1 + 3, bottom + 3, c.Col(130, 226, 255, 200), 8.0f, 2.5f);
    const float size = textSize * (lit ? kLitPlateScale : 1.0f);
    c.Text(font, size, cx - shift, mid, label, chosen ? c.Col(255, 230, 150) : c.Col(247, 247, 247));
}

} // namespace

void DrawPlate(const Painter& c, ImFont* font, float half, float mid, const char* label, bool lit)
{
    PlateAt(c, font, 0.0f, half, mid, label, lit);
}

int DrawFooter(const Painter& p, const Fonts& fonts, float half_width, const FooterButton* buttons, int count,
               ImVec2 pointer, bool pointer_shown, float* right_x0)
{
    const ImVec2 at = p.ToDesign(pointer);
    int under = -1;
    if (right_x0) *right_x0 = half_width - 40.0f;
    for (int n = 0; n < count; ++n)
    {
        // The game's BACK: a white arrow and the word, big; the way on alike
        // at the right, its arrow after the word.
        const FooterButton& button = buttons[n];
        const float size = kPlateSize * 0.86f;
        const float text = p.TextWidth(fonts.plate, size, button.label);
        const float width = 38.0f + text;
        const float x0 = button.right ? half_width - 40.0f - width : -half_width + 40.0f;
        if (button.right && right_x0) *right_x0 = x0;
        const bool over = pointer_shown && Inside(at, x0 - 16, kFooterY - 44, x0 + width + 16, kFooterY + 44);
        if (over) under = n;
        const ImU32 fill = over ? p.Col(255, 214, 80) : p.Col(250, 250, 250);
        const float ax = button.right ? x0 + width : x0;              // the arrow's point
        const float dir = button.right ? 1.0f : -1.0f;                // where it points
        const float base = ax - dir * 22.0f;
        p.draw->AddTriangleFilled(p.At(base, kFooterY - 15), p.At(base, kFooterY + 15), p.At(ax, kFooterY),
                                  p.Col(0, 0, 0, 160));
        p.draw->AddTriangleFilled(p.At(base + dir, kFooterY - 14), p.At(base + dir, kFooterY + 14),
                                  p.At(ax - dir, kFooterY), fill);
        p.Text(fonts.plate, size, button.right ? x0 : x0 + 38.0f, kFooterY, button.label, fill, 0.0f);
    }
    return under;
}

namespace
{
// The footer plate's place: its label a little smaller than a list's.
constexpr float kFooterPlateText = kPlateSize * 0.72f, kFooterPlateHalfHeight = 27.0f;
Area FooterPlateArea(const Painter& p, const Fonts& fonts, float half_width, const char* label)
{
    const float width = std::max(210.0f, p.TextWidth(fonts.plate, kFooterPlateText, label) + 56.0f);
    return {half_width - 36.0f - width, half_width - 36.0f, kFooterY - kFooterPlateHalfHeight,
            kFooterY + kFooterPlateHalfHeight};
}
} // namespace

void DrawFooterPlate(const Painter& p, const Fonts& fonts, float half_width, const FooterPlate& plate)
{
    const Area a = FooterPlateArea(p, fonts, half_width, plate.label.c_str());
    p.Rect(a.x0 - 2, a.top - 2, a.x1 + 2, a.bottom + 2, p.Col(8, 12, 14), 7.0f);
    p.Gradient(a.x0, a.top, a.x1, a.bottom, plate.lit ? p.Col(84, 98, 106) : p.Col(52, 62, 68),
               plate.lit ? p.Col(104, 118, 126) : p.Col(72, 84, 90));
    p.Rect(a.x0 + 6, a.top + 2, a.x1 - 6, a.top + 4, p.Col(255, 255, 255, 26));
    if (plate.lit) p.Frame(a.x0 - 3, a.top - 3, a.x1 + 3, a.bottom + 3, p.Col(130, 226, 255, 200), 8.0f, 2.5f);
    p.Text(fonts.plate, kFooterPlateText, (a.x0 + a.x1) * 0.5f, kFooterY - 1.0f, plate.label.c_str(),
           plate.enabled ? p.Col(247, 247, 247) : p.Col(150, 158, 162));
}

int DrawPartyBar(const Painter& p, const Fonts& fonts, float right, const std::vector<PartyBarMember>& members,
                 const char* free_text, float hold, int hold_member, ImVec2 pointer, bool pointer_shown)
{
    // Pictures as the rows' (a little smaller), from the left: the members,
    // then the free place; its words before them all.
    constexpr float kRadius = 25.0f, kStep = 64.0f;
    const ImVec2 at = p.ToDesign(pointer);
    const int places = int(members.size()) + (free_text ? 1 : 0);
    float x = right - kRadius - float(places - 1) * kStep;
    const ImU32 gold = p.Col(255, 200, 60);
    const auto ring = [&](float cx, float amount) {
        if (amount <= 0.0f) return;
        const float a0 = -IM_PI * 0.5f;
        p.draw->PathArcTo(p.At(cx, kFooterY), (kRadius + 6.0f) * p.s, a0, a0 + IM_PI * 2.0f * std::min(amount, 1.0f), 40);
        p.draw->PathStroke(gold, ImDrawFlags_None, 4.0f * p.s);
    };
    if (free_text)
    {
        const float size = kSmallSize * 0.86f;
        p.Text(fonts.small, size, x - kRadius - 16.0f, kFooterY, free_text, p.Col(226, 232, 236), 1.0f);
    }
    int under = -1;
    for (std::size_t n = 0; n < members.size(); ++n, x += kStep)
    {
        const bool over = pointer_shown && Inside(at, x - kRadius - 6, kFooterY - kRadius - 6, x + kRadius + 6,
                                                  kFooterY + kRadius + 6);
        if (over) under = int(n);
        DrawPerson(p, fonts.small, x, kFooterY, kRadius, members[n].person);
        if (over) p.draw->AddCircle(p.At(x, kFooterY), (kRadius + 3.0f) * p.s, p.Col(255, 214, 80), 40, 2.5f * p.s);
        if (int(n) == hold_member) ring(x, hold);
        if (members[n].leader)
        {
            // A crown over the picture.
            DrawCrown(p, x, kFooterY - kRadius - 2.0f, 15.0f, 12.0f);
        }
    }
    if (free_text)
    {
        // The free place: a ring and a +.
        p.draw->AddCircleFilled(p.At(x, kFooterY), kRadius * p.s, p.Col(10, 12, 14, 150), 40);
        p.draw->AddCircle(p.At(x, kFooterY), kRadius * p.s, p.Col(226, 232, 236, 150), 40, 2.0f * p.s);
        p.Text(fonts.plate, kRadius * 1.4f, x, kFooterY, "+", p.Col(226, 232, 236), 0.5f);
        if (hold_member < 0) ring(x, hold);
    }
    return under;
}

int DrawCategories(const Painter& c, const Fonts& fonts, const Input& in, Area area,
                   const std::vector<std::string>& names, int selected, const std::function<void(Sound)>& sound,
                   float* height)
{
    // As the rows' bars: the one shown lighter, with a gold edge, its name in
    // orange and an arrow towards its rows.
    static int lastHover = -1;
    const ImVec2 at = c.ToDesign(in.pointer);
    float y = area.top;
    int clicked = -1, hover = -1;
    for (std::size_t n = 0; n < names.size(); ++n)
    {
        const float top = y, bottom = y + kRowHeight, mid = (top + bottom) * 0.5f;
        const bool chosen = int(n) == selected;
        const bool over = in.pointer_shown && Inside(at, area.x0, top, area.x1, bottom);
        if (over) hover = int(n);
        Bar(c, area.x0, top, area.x1, bottom, chosen, over);
        if (chosen)
        {
            c.Rect(area.x0, top, area.x0 + 7, bottom, c.Col(255, 200, 60), 2.0f);
            const float ax = area.x1 - 26.0f;
            c.draw->AddTriangleFilled(c.At(ax - 8, mid - 11), c.At(ax - 8, mid + 11), c.At(ax + 6, mid), Orange(c));
        }
        // A long name (a Ranked Rush's) smaller, down to 70%, before the
        // arrow; still too long, cut ("...").
        const float room = area.x1 - 48.0f - (area.x0 + 28.0f), full = kRowSize * 0.92f;
        const float wide = c.TextWidth(fonts.row, full, names[n].c_str());
        const float size = wide > room ? full * std::max(0.7f, room / wide) : full;
        const std::string name = FitWidth(c, fonts.row, size, names[n].c_str(), room);
        c.Text(fonts.row, size, area.x0 + 28.0f, mid, name.c_str(),
               chosen ? Orange(c) : over ? c.Col(255, 255, 255) : c.Col(228, 232, 234), 0.0f);
        if (over && in.click && !chosen) clicked = int(n);
        y = bottom + kGap;
    }
    if (height) *height = y - area.top;
    HoverSound(lastHover, hover, sound);
    if (clicked >= 0 && sound) sound(Sound::Switch);
    return clicked;
}

List::List(const Painter& content, const Fonts& fonts, const Input& input, ListState& state,
           std::function<void(Sound)> sound, Area rows, std::optional<Area> help)
    : p_(content), fonts_(fonts), in_(input), state_(state), sound_(std::move(sound)), rows_(rows), help_area_(help),
      listBottom_(!help && state.help ? rows.bottom - kHelpHeight : rows.bottom)
{
    state_.own.reset();
    state_.plate.reset();
    // The D-pad moves the lit item, over last frame's items.
    if (state_.columns > 0) MoveInGrid();
    else if (state_.count > 0)
    {
        const int before = state_.lit;
        if (in_.down) state_.lit = (state_.lit + 1) % state_.count;
        if (in_.up) state_.lit = (state_.lit + state_.count - 1) % state_.count;
        if (state_.lit != before)
        {
            Play(Sound::Hover);
            state_.reveal = true;
        }
    }
    const float view = listBottom_ - rows_.top;
    // More than the screen shows: the rail at the right takes its place.
    if (state_.height > view + 1.0f)
    {
        rail_ = true;
        railX0_ = rows_.x1 - kRailWidth;
        rows_.x1 = railX0_ - 16.0f;
    }
    if (in_.wheel != 0.0f) state_.target -= in_.wheel * 90.0f;
    state_.target = std::clamp(state_.target, 0.0f, std::max(0.0f, state_.height - view));
    Ease(state_.scroll, state_.target);
    // The items stay in their part of the screen (their lit edge included).
    p_.draw->PushClipRect(p_.At(rows_.x0 - 8.0f, rows_.top - 4.0f), p_.At(rows_.x1 + 8.0f, listBottom_), true);
    clipped_ = true;
}

List::~List()
{
    if (clipped_) p_.draw->PopClipRect();
    state_.count = index_;
    if (index_ > 0) state_.lit = std::clamp(state_.lit, 0, index_ - 1);
    state_.height = y_;
    const float view = listBottom_ - rows_.top;
    // The lit item into view, once, with what is around it: back to the item
    // before it (the page's top for the first: its card and captions) and on
    // to the item after it (the end for the last), as far as that fits.
    if (state_.reveal && litPlaced_)
    {
        const float lo = state_.lit_bottom + 12.0f - view; // its bottom just in view
        const float hi = state_.lit_top - 12.0f;           // its top just in view
        const float above = std::min(hi, litAbove_);
        const float below = std::max(state_.lit_bottom + 12.0f, litBelow_ >= 0.0f ? litBelow_ : y_);
        if (lo > hi) state_.target = lo;
        else if (below - view <= above) state_.target = std::clamp(state_.target, below - view, above);
        else if (state_.target > hi) state_.target = std::max(lo, above);
        else if (state_.target < lo) state_.target = std::min(hi, below - view);
    }
    state_.reveal = false;
    state_.target = std::clamp(state_.target, 0.0f, std::max(0.0f, y_ - view));
    if (rail_) Rail(view);
    // The lit item's help (its name is on its row), in a box as the rows'
    // bars: in the help area, else at the bottom of the rows. An item without
    // help shows no box; its place stays free, so the rows don't move.
    state_.help = anyHelp_;
    if (!help_.empty())
    {
        const Area a = help_area_.value_or(Area{rows_.x0, rail_ ? railX0_ + kRailWidth : rows_.x1,
                                                rows_.bottom - kHelpHeight + 10.0f, rows_.bottom - 4.0f});
        p_.Gradient(a.x0, a.top, a.x1, a.bottom, p_.Col(18, 24, 28, 200), p_.Col(6, 9, 11, 200));
        p_.Rect(a.x0, a.top, a.x1, a.top + 2, p_.Col(255, 255, 255, 18));
        p_.Rect(a.x0, a.top, a.x0 + 6, a.bottom, Orange(p_, 220), 2.0f);
        p_.Wrapped(fonts_.small, kSmallSize * 0.92f, a.x0 + 22.0f, a.top + 14.0f, a.x1 - a.x0 - 40.0f, help_.c_str(),
                   p_.Col(232, 244, 248, 240));
    }
    state_.entered = true;
}

List::Slot List::Place(float height, bool litable, bool spaced)
{
    if (y_ == 0.0f && spaced) y_ = kTopGap;
    // At the bottom, as far from it as the first item is from the top (the
    // gap after it then stays inside the view: no rail for it).
    if (bottom_)
    {
        bottom_ = false;
        y_ = std::max(y_, listBottom_ - rows_.top - kTopGap - height);
    }
    Slot slot{};
    slot.top = rows_.top + y_ - state_.scroll;
    slot.bottom = slot.top + height;
    slot.index = -1;
    if (litable)
    {
        slot.index = index_++;
        slot.lit = slot.index == state_.lit;
        const ImVec2 at = p_.ToDesign(in_.pointer);
        slot.hovered = in_.pointer_shown && at.x >= rows_.x0 - 8 && at.x <= rows_.x1 + 8 && at.y >= slot.top
            && at.y < slot.bottom + kGap && at.y >= rows_.top && at.y < listBottom_;
        if (slot.lit && state_.reveal)
        {
            // Its place, for scrolling to it, and where what is above it
            // begins (the end of the item before it).
            state_.lit_top = y_;
            state_.lit_bottom = y_ + height;
            litAbove_ = slot.index == 0 ? 0.0f : litableEnd_;
            litPlaced_ = true;
        }
        else if (state_.reveal && slot.index == state_.lit + 1) litBelow_ = y_;
        litableEnd_ = y_ + height;
    }
    y_ += height + kGap;
    return slot;
}

void List::MoveInGrid()
{
    // Across a row and round it; down its column, past the last row to the
    // footer's plate (if there is one) and from it back to the tile it was
    // left from.
    const int before = state_.lit, columns = state_.columns, tiles = state_.tiles;
    const bool plate = state_.count > tiles;
    int& lit = state_.lit;
    if (lit < tiles)
    {
        const int row = lit / columns * columns, across = std::min(columns, tiles - row);
        if (in_.right) lit = row + (lit - row + 1) % across;
        if (in_.left) lit = row + (lit - row + across - 1) % across;
        const int column = lit % columns;
        if (in_.down) lit = lit + columns < tiles ? lit + columns : plate ? tiles : column;
        else if (in_.up)
            lit = lit >= columns ? lit - columns
                : plate          ? tiles
                                 : (tiles - 1 - column) / columns * columns + column;
    }
    else if (in_.up) lit = state_.tile;
    else if (in_.down) lit = state_.tile % columns;
    if (lit < tiles) state_.tile = lit;
    // (The first of them is lit as the page opens.)
    if (lit != before)
    {
        Play(Sound::Hover);
        state_.reveal = true;
    }
    state_.columns = 0; // until this frame's grid
}

void List::KeepLitBelow()
{
    if (state_.above >= 0 && state_.lit >= state_.above)
    {
        const float moved = y_ - state_.above_height;
        state_.lit += index_ - state_.above;
        state_.scroll += moved;
        state_.target += moved;
    }
    state_.above = index_;
    state_.above_height = y_;
}

void List::LightUnderPointer(Slot& slot)
{
    if (!slot.hovered) return;
    pointerOver_ = true;
    if ((in_.pointer_moved || in_.click) && state_.lit != slot.index)
    {
        state_.lit = slot.index;
        if (state_.entered) Play(Sound::Hover);
    }
    slot.lit = state_.lit == slot.index;
}

List::Slot List::ValueRow(const char* label, const char* about)
{
    Slot slot = Place(kRowHeight, true);
    LightUnderPointer(slot);
    RowBar(slot, label);
    Help(about, slot.lit);
    return slot;
}

bool List::Pressed(const Slot& slot, bool right)
{
    const bool pressed = (slot.lit && (in_.accept || (right && in_.right))) || (slot.hovered && in_.click);
    if (pressed) Play(Sound::Select);
    return pressed;
}

void List::Chevron(float mid, bool lit)
{
    p_.Text(fonts_.row, kRowSize, rows_.x1 - 24.0f, mid - 2.0f, "\xE2\x80\xBA",
            lit ? p_.Col(255, 255, 255) : p_.Col(190, 200, 206), 1.0f);
}

void List::Tick(float mid)
{
    // In the game's orange.
    const float cx = rows_.x1 - 30.0f;
    const ImVec2 points[3] = {p_.At(cx - 11.0f, mid), p_.At(cx - 3.0f, mid + 9.0f), p_.At(cx + 11.0f, mid - 10.0f)};
    p_.draw->AddPolyline(points, 3, Orange(p_), ImDrawFlags_None, 5.0f * p_.s);
}

void List::Help(const char* about, bool lit)
{
    if (!about) return;
    anyHelp_ = true;
    if (!lit) return;
    help_ = about;
}

void List::Caption(const char* text)
{
    const Slot slot = Place(kCaptionHeight, false, false);
    CaptionAt(slot.bottom - 16.0f, text);
}

void List::CaptionAt(float y, const char* text)
{
    // The game's orange, in capitals.
    const std::string upper = Upper(text);
    p_.Text(fonts_.small, kSmallSize, rows_.x0 + 4.0f, y, upper.c_str(), Orange(p_), 0.0f);
    const float after = rows_.x0 + 4.0f + p_.TextWidth(fonts_.small, kSmallSize, upper.c_str()) + 16.0f;
    if (after < rows_.x1) p_.Rect(after, y - 1, rows_.x1, y + 1, Orange(p_, 80));
}

void List::Note(const char* text)
{
    if (!text || !*text) return;
    const float size = kSmallSize * 0.92f, width = rows_.x1 - rows_.x0 - 8.0f;
    const Slot slot = Place(p_.WrappedHeight(fonts_.small, size, width, text) + 6.0f, false);
    p_.Wrapped(fonts_.small, size, rows_.x0 + 4.0f, slot.top + 3.0f, width, text, p_.Col(226, 240, 246, 225));
}

void List::RowBar(const Slot& slot, const char* label)
{
    // The game's pages' dark title bar, the label in white capitals.
    const bool lit = slot.lit;
    const float x0 = rows_.x0, top = slot.top, bottom = slot.bottom;
    Bar(p_, x0, top, rows_.x1, bottom, lit, lit);
    const std::string upper = Upper(label);
    p_.Text(fonts_.row, kRowSize, x0 + 24.0f, (top + bottom) * 0.5f, upper.c_str(),
            lit ? p_.Col(255, 255, 255) : p_.Col(236, 238, 240), 0.0f);
}

bool List::Pill(const Slot& slot, float x0, float x1, const char* text, bool chosen)
{
    const float mid = (slot.top + slot.bottom) * 0.5f, y0 = mid - kPillHeight * 0.5f, y1 = mid + kPillHeight * 0.5f;
    const ImVec2 at = p_.ToDesign(in_.pointer);
    const bool over = slot.hovered && Inside(at, x0, y0, x1, y1);
    if (chosen)
    {
        // Chosen: the game's gold, as its arrows.
        p_.RoundGradient(x0, y0, x1, y1, p_.Col(255, 216, 86), p_.Col(214, 150, 22), 8.0f);
        p_.Frame(x0, y0, x1, y1, p_.Col(90, 56, 0, 220), 8.0f, 2.0f);
        p_.Text(fonts_.small, kSmallSize, (x0 + x1) * 0.5f, mid, text, p_.Col(40, 24, 0), 0.5f, false);
    }
    else
    {
        // As its outlined ACCEPT.
        p_.Rect(x0, y0, x1, y1, over ? p_.Col(255, 255, 255, 40) : p_.Col(0, 0, 0, 130), 8.0f);
        p_.Frame(x0, y0, x1, y1, over ? p_.Col(255, 214, 80) : p_.Col(240, 240, 240, 150), 8.0f, 2.0f);
        p_.Text(fonts_.small, kSmallSize, (x0 + x1) * 0.5f, mid, text, p_.Col(236, 238, 240));
    }
    return over && in_.click;
}

bool List::Arrow(const Slot& slot, float x, bool right, bool enabled)
{
    const float mid = (slot.top + slot.bottom) * 0.5f, y0 = mid - kArrowSize * 0.5f;
    const ImVec2 at = p_.ToDesign(in_.pointer);
    const bool over = enabled && slot.hovered && Inside(at, x, y0, x + kArrowSize, y0 + kArrowSize);
    ArrowSquare(p_, x, y0, kArrowSize, right ? 1 : 0, enabled, over);
    return over && in_.click;
}

void List::Rail(float view)
{
    const float x0 = railX0_, x1 = railX0_ + kRailWidth, top = rows_.top, bottom = listBottom_;
    const float most = std::max(1.0f, y_ - view);
    const ImVec2 at = p_.ToDesign(in_.pointer);
    const double now = ImGui::GetTime();
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    // Its arrows at both ends, the track between them with the thumb (as long
    // as the screen shows of the items).
    const float trackTop = top + kRailWidth + 8.0f, trackBottom = bottom - kRailWidth - 8.0f;
    const float track = std::max(1.0f, trackBottom - trackTop);
    const float thumb = std::clamp(track * view / std::max(view, y_), 44.0f, track);
    const float thumbTop = trackTop + (track - thumb) * std::clamp(state_.scroll / most, 0.0f, 1.0f);
    const bool shown = in_.pointer_shown;
    const bool overUp = shown && Inside(at, x0, top, x1, top + kRailWidth);
    const bool overDown = shown && Inside(at, x0, bottom - kRailWidth, x1, bottom);
    const bool overThumb = shown && Inside(at, x0, thumbTop, x1, thumbTop + thumb);
    const bool overTrack = shown && Inside(at, x0, trackTop, x1, trackBottom);
    const float rowStep = kRowHeight + kGap;
    if (in_.click)
    {
        if (overUp || overDown)
        {
            // A row's step, then on while held.
            state_.hold = overUp ? -1 : 1;
            state_.since = now;
            state_.target += float(state_.hold) * rowStep;
            Play(Sound::Step);
        }
        else if (overThumb)
        {
            state_.dragging = true;
            state_.drag = at.y - thumbTop;
        }
        else if (overTrack)
        {
            state_.target += (at.y < thumbTop ? -1.0f : 1.0f) * view * 0.85f;
            Play(Sound::Step);
        }
    }
    if (!in_.held) state_.hold = 0, state_.dragging = false;
    if (state_.hold != 0 && now - state_.since > 0.35 && (state_.hold < 0 ? overUp : overDown))
        state_.target += float(state_.hold) * 900.0f * dt;
    if (state_.dragging)
    {
        const float f = std::clamp((at.y - state_.drag - trackTop) / std::max(1.0f, track - thumb), 0.0f, 1.0f);
        state_.target = state_.scroll = f * most;
    }
    state_.target = std::clamp(state_.target, 0.0f, most);
    // Drawn: the track a dark groove, the thumb as the silver arrow (gold
    // under the hand or dragged).
    p_.Rect(x0 + 12.0f, trackTop, x1 - 12.0f, trackBottom, p_.Col(0, 0, 0, 160), 8.0f);
    const bool hot = overThumb || state_.dragging;
    p_.Rect(x0 + 3.0f, thumbTop - 1.0f, x1 - 3.0f, thumbTop + thumb + 1.0f, p_.Col(16, 18, 20, 230), 9.0f);
    p_.RoundGradient(x0 + 5.0f, thumbTop + 1.0f, x1 - 5.0f, thumbTop + thumb - 1.0f,
                     hot ? p_.Col(255, 226, 120) : p_.Col(232, 236, 240),
                     hot ? p_.Col(220, 160, 30) : p_.Col(150, 156, 164), 7.0f);
    for (int n = -1; n <= 1; ++n)
    {
        const float y = thumbTop + thumb * 0.5f + float(n) * 7.0f;
        p_.Rect(x0 + 14.0f, y - 1.0f, x1 - 14.0f, y + 1.0f, p_.Col(40, 44, 48, 160));
    }
    ArrowSquare(p_, x0, top, kRailWidth, 2, state_.scroll > 0.5f, overUp);
    ArrowSquare(p_, x0, bottom - kRailWidth, kRailWidth, 3, state_.scroll < most - 0.5f, overDown);
}

bool List::Plate(const char* label, const char* about, bool enabled, const char* value, bool ticked)
{
    Slot slot = Place(kPlateHeight, enabled);
    if (enabled) LightUnderPointer(slot);
    const float mid = (slot.top + slot.bottom) * 0.5f - 3.0f;
    const float cx = (rows_.x0 + rows_.x1) * 0.5f, half = (rows_.x1 - rows_.x0) * 0.5f - 30.0f;
    const Painter& p = enabled ? p_ : p_.Faded(0.45f);
    // A value at the right end: the label moves left just enough to clear
    // it (measured at its lit size), never past the plate's left end.
    const float valueSize = kSmallSize * 0.92f, labelSize = kPlateSize * kListPlate * kLitPlateScale;
    float shift = 0.0f;
    const float badge = ticked ? kBadgeRoom : 0.0f; // the badge's room after the value
    if (value && *value)
    {
        const float valueWidth = p.TextWidth(fonts_.small, valueSize, value) + badge;
        const float labelHalf = p.TextWidth(fonts_.plate, labelSize, label) * 0.5f;
        const float room = half - 26.0f - valueWidth - 28.0f; // from the centre to the value's left, with a gap
        shift = std::clamp(labelHalf - room, 0.0f, std::max(0.0f, half - 24.0f - labelHalf));
    }
    PlateAt(p, fonts_.plate, cx, half, mid, label, enabled && slot.lit, false, kPlateSize * kListPlate, shift);
    if (value && *value)
    {
        const float right = cx + half - 26.0f;
        p.Text(fonts_.small, valueSize, right - badge, mid + 3.0f, value, Orange(p), 1.0f);
        if (ticked) VerifiedBadge(p, right - kBadgeRadius - 2.5f, mid + 3.0f);
    }
    Help(about, enabled && slot.lit);
    return enabled && Pressed(slot, false);
}

namespace
{
// A season's name as its logo: its words on two lines as even as they can
// be, each as wide as the other, leaning, from ice white to blue, in a wide
// outline; from x0 on, `height` design pixels tall around `mid`.
void SeasonLogo(const Painter& p, ImFont* font, float x0, float mid, float height, const std::string& name)
{
    constexpr float kLean = 0.2f, kWidest = 205.0f;
    const auto width = [&](const std::string& text) { return p.TextWidth(font, 100.0f, text.c_str()); };
    std::string lines[2] = {name, {}};
    for (std::size_t at = name.find(' '); at != std::string::npos; at = name.find(' ', at + 1))
    {
        const std::string first = name.substr(0, at), rest = name.substr(at + 1);
        if (std::max(width(first), width(rest)) < std::max(width(lines[0]), width(lines[1])))
        {
            lines[0] = first;
            lines[1] = rest;
        }
    }
    const int count = lines[1].empty() ? 1 : 2;
    // Both lines end together (one of a short word no more than a half taller).
    const float widest = std::max(width(lines[0]), count > 1 ? width(lines[1]) : 0.0f);
    float sizes[2]{}, total = 0.0f;
    for (int n = 0; n < count; ++n)
    {
        sizes[n] = std::min(widest / std::max(width(lines[n]), 1.0f), 1.5f);
        total += sizes[n];
    }
    // Capitals are 0.72 of their size tall.
    const float unit = std::min(height / (total * 0.72f + (count > 1 ? 0.12f : 0.0f)), kWidest * 100.0f / widest);
    float bottom = mid + unit * (total * 0.72f + (count > 1 ? 0.12f : 0.0f)) * 0.5f;
    const float foot = bottom;
    for (int n = count - 1; n >= 0; --n)
    {
        const float size = sizes[n] * unit, pixels = size * p.s, middle = bottom - size * 0.36f;
        const ImVec2 at = p.At(x0, middle);
        const ImVec2 corner{at.x, at.y - font->CalcTextSizeA(pixels, FLT_MAX, 0.0f, lines[n].c_str()).y * 0.5f};
        const int first = p.draw->VtxBuffer.Size;
        const float edge = std::max(1.0f, pixels * 0.1f);
        for (int step = 0; step < 16; ++step)
        {
            const float turn = float(step) * 0.3926991f;
            p.draw->AddText(font, pixels, {corner.x + std::cos(turn) * edge, corner.y + std::sin(turn) * edge},
                            p.Col(0, 0, 0), lines[n].c_str());
        }
        const int fill = p.draw->VtxBuffer.Size;
        p.draw->AddText(font, pixels, corner, p.Col(255, 255, 255), lines[n].c_str());
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(p.draw, fill, p.draw->VtxBuffer.Size,
                                                      p.At(x0, middle - size * 0.36f), p.At(x0, middle + size * 0.36f),
                                                      p.Col(232, 248, 255), p.Col(92, 176, 240));
        const float base = p.At(0.0f, foot).y;
        for (int v = first; v < p.draw->VtxBuffer.Size; ++v)
            p.draw->VtxBuffer[v].pos.x += (base - p.draw->VtxBuffer[v].pos.y) * kLean;
        bottom -= size * 0.72f + unit * 0.12f;
    }
}
// A season's or a Ranked Rush's time left, ending at `right` on `y`:
// `label`, then each number and its unit, in one piece: its outline first,
// then each part's colour. One wider than `room` (beside the logo, kLogoGap
// from it) shrinks to it.
constexpr float kLogoGap = 24.0f;
void TimeLeft(const Painter& p, ImFont* font, float right, float y, float room, const char* label,
              const std::vector<std::pair<std::string, std::string>>& left)
{
    float size = 43.8f;
    struct Part
    {
        std::string text;
        bool unit;
        float x;
    };
    std::vector<Part> parts{{label, false, 0.0f}};
    for (const auto& [number, unit] : left)
    {
        parts.push_back({" " + number, false, 0.0f});
        parts.push_back({unit, true, 0.0f});
    }
    float width = 0.0f;
    for (const auto& part : parts) width += p.TextWidth(font, size, part.text.c_str());
    if (width > room && room > 0.0f) size *= room / width;
    float x = right;
    for (auto part = parts.rbegin(); part != parts.rend(); ++part)
        part->x = x -= p.TextWidth(font, size, part->text.c_str());
    for (const auto& part : parts) p.Text(font, size, part.x, y, part.text.c_str(), p.Col(0, 0, 0), 0.0f);
    for (const auto& part : parts)
        p.Text(font, size, part.x, y, part.text.c_str(), part.unit ? p.Col(192, 198, 202) : p.Col(255, 255, 255),
               0.0f, false);
}
} // namespace

void List::SeasonLine(const std::string& name, ImTextureID logo, const char* ends,
                      const std::vector<std::pair<std::string, std::string>>& left, bool small)
{
    const float height = small ? kPlateHeight * 0.73f : kPlateHeight;
    const Slot slot = Place(height, false);
    if (name.empty() || !fonts_.name) return;
    const float mid = (slot.top + slot.bottom) * 0.5f;
    const float cx = (rows_.x0 + rows_.x1) * 0.5f, half = (rows_.x1 - rows_.x0) * 0.5f - 30.0f;
    if (logo)
        p_.draw->AddImage(logo, p_.At(cx - half, mid - height * 0.5f),
                          p_.At(cx - half + height * overlay::kSeasonLogoSide, mid + height * 0.5f),
                          {0.0f, 0.0f}, {1.0f, 1.0f}, p_.Col(255, 255, 255));
    else SeasonLogo(p_, fonts_.name, cx - half + 4.0f, mid, height - 8.0f, name);
    TimeLeft(p_, fonts_.name, cx + half, mid, 2.0f * half - height * overlay::kSeasonLogoSide - kLogoGap, ends, left);
}

void List::RushLine(const std::string& name, ImTextureID logo, const char* label,
                    const std::vector<std::pair<std::string, std::string>>& left, const std::string& detail,
                    bool small)
{
    const float height = kPlateHeight * (small ? 1.1f : 1.4f);
    const Slot slot = Place(height, false);
    if (name.empty() || !fonts_.name) return;
    const float mid = (slot.top + slot.bottom) * 0.5f;
    const float cx = (rows_.x0 + rows_.x1) * 0.5f, half = (rows_.x1 - rows_.x0) * 0.5f - 30.0f;
    if (logo)
        p_.draw->AddImage(logo, p_.At(cx - half, slot.top), p_.At(cx - half + height * overlay::kRushLogoAspect, slot.bottom),
                          {0.0f, 0.0f}, {1.0f, 1.0f}, p_.Col(255, 255, 255));
    else SeasonLogo(p_, fonts_.name, cx - half + 4.0f, mid, kPlateHeight - 8.0f, name);
    // The time left as the season's, over the detail.
    const bool two = !detail.empty() && fonts_.row;
    TimeLeft(p_, fonts_.name, cx + half, two ? mid - 22.0f : mid,
             2.0f * half - height * overlay::kRushLogoAspect - kLogoGap, label, left);
    if (two) p_.Text(fonts_.row, kRowSize, cx + half, mid + 26.0f, detail.c_str(), p_.Col(255, 216, 184), 1.0f);
}

bool List::TitlePlate(const char* label, std::uint32_t colour, std::optional<std::uint32_t> glow, bool enabled,
                      const char* value)
{
    Slot slot = Place(64.0f, enabled);
    if (enabled) LightUnderPointer(slot);
    const bool lit = enabled && slot.lit;
    const Painter& p = enabled ? p_ : p_.Faded(0.45f);
    Bar(p, rows_.x0, slot.top, rows_.x1, slot.bottom, lit, lit);
    // The title as the card shows it: its colour, its glow.
    const float mid = (slot.top + slot.bottom) * 0.5f, size = kRowSize * 0.9f;
    const float width = rows_.x1 - rows_.x0 - 260.0f;
    const float height = p.WrappedHeight(fonts_.row, size, width, label);
    p.Title(fonts_.row, size, rows_.x0 + 32.0f, mid - height * 0.5f, width, label, colour, glow);
    if (value && *value)
        p.Text(fonts_.small, kSmallSize * 0.92f, rows_.x1 - 30.0f, mid, value, Orange(p), 1.0f);
    return enabled && Pressed(slot, false);
}

bool List::Row(const char* label, const char* value, const char* about)
{
    const Slot slot = ValueRow(label, about);
    const float mid = (slot.top + slot.bottom) * 0.5f;
    // A long value shrinks to fit beside the label (to 60 % at most); longer
    // still it is cut.
    const std::string upper = Upper(label);
    const float room = rows_.x1 - 56.0f - (rows_.x0 + 24.0f + p_.TextWidth(fonts_.row, kRowSize, upper.c_str()) + 32.0f);
    const float full = value ? p_.TextWidth(fonts_.row, kRowSize * 0.9f, value) : 0.0f;
    const float size = full > room && full > 0.0f ? kRowSize * 0.9f * std::max(0.6f, room / full) : kRowSize * 0.9f;
    const std::string shown = FitWidth(p_, fonts_.row, size, value, std::max(room, 1.0f));
    p_.Text(fonts_.row, size, rows_.x1 - 56.0f, mid, shown.c_str(), Orange(p_), 1.0f);
    Chevron(mid, slot.lit);
    return Pressed(slot, true);
}

bool List::Pick(const char* label, bool chosen, const char* about)
{
    const Slot slot = ValueRow("", about);
    const float mid = (slot.top + slot.bottom) * 0.5f, x = rows_.x0 + 24.0f, width = rows_.x1 - 62.0f - x;
    const float full = p_.TextWidth(fonts_.row, kRowSize, label);
    const float size = full > width ? kRowSize * std::max(0.7f, width / full) : kRowSize;
    p_.Text(fonts_.row, size, x, mid, FitWidth(p_, fonts_.row, size, label, width).c_str(),
            chosen ? Orange(p_) : slot.lit ? p_.Col(255, 255, 255) : p_.Col(236, 238, 240), 0.0f);
    if (chosen) Tick(mid);
    return Pressed(slot, false);
}

namespace
{
// The characters of UTF-8 text, and where its last one starts.
std::size_t Utf8Count(const std::string& text)
{
    return std::size_t(std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}
std::size_t LastUtf8(const std::string& text)
{
    std::size_t at = text.size();
    while (at > 0 && (text[--at] & 0xC0) == 0x80) {}
    return at;
}
} // namespace

bool List::TextField(const char* label, std::string& text, const char* placeholder, std::size_t max)
{
    Slot slot = ValueRow(label, nullptr);
    // What is typed goes in, a character at a time (no control characters),
    // up to `max`; Backspace takes the last one off.
    bool changed = false;
    for (std::size_t at = 0; at < in_.typed.size();)
    {
        std::size_t next = at + 1;
        while (next < in_.typed.size() && (in_.typed[next] & 0xC0) == 0x80) ++next;
        const unsigned char first = static_cast<unsigned char>(in_.typed[at]);
        if (first >= 0x20 && first != 0x7F && Utf8Count(text) < max)
        {
            text.append(in_.typed, at, next - at);
            changed = true;
        }
        at = next;
    }
    if (in_.erase && !text.empty())
    {
        text.erase(LastUtf8(text));
        changed = true;
    }
    if (changed && !slot.lit)
    {
        state_.lit = slot.index;
        state_.reveal = true;
        slot.lit = true;
    }
    // The box from after the label to the row's right end; the text's end
    // shows when it is longer than the box.
    const float mid = (slot.top + slot.bottom) * 0.5f;
    const std::string upper = Upper(label);
    const float x0 = rows_.x0 + 24.0f + p_.TextWidth(fonts_.row, kRowSize, upper.c_str()) + 32.0f;
    const float x1 = rows_.x1 - 18.0f, y0 = slot.top + 12.0f, y1 = slot.bottom - 12.0f;
    p_.Rect(x0, y0, x1, y1, p_.Col(4, 8, 10, slot.lit ? 235 : 190), 8.0f);
    p_.Frame(x0, y0, x1, y1, slot.lit ? p_.Col(255, 214, 80) : p_.Col(240, 240, 240, 90), 8.0f, 2.0f);
    const float size = kRowSize * 0.9f, room = x1 - x0 - 40.0f;
    if (text.empty())
    {
        if (placeholder) p_.Text(fonts_.row, size, x0 + 18.0f, mid, placeholder, p_.Col(170, 180, 186, 150), 0.0f, false);
    }
    std::size_t from = 0;
    while (from < text.size() && p_.TextWidth(fonts_.row, size, text.c_str() + from) > room)
    {
        ++from;
        while (from < text.size() && (text[from] & 0xC0) == 0x80) ++from;
    }
    const char* shown = text.c_str() + from;
    if (*shown) p_.Text(fonts_.row, size, x0 + 18.0f, mid, shown, p_.Col(255, 255, 255), 0.0f);
    // The caret, blinking, while lit.
    if (slot.lit && std::fmod(ImGui::GetTime(), 1.0) < 0.6)
    {
        const float x = x0 + 18.0f + (*shown ? p_.TextWidth(fonts_.row, size, shown) + 3.0f : 0.0f);
        p_.Rect(x, mid - size * 0.42f, x + 3.0f, mid + size * 0.42f, p_.Col(255, 214, 80));
    }
    const bool submitted = slot.lit && in_.accept;
    if (submitted) Play(Sound::Select);
    return submitted;
}

std::optional<int> List::Bars(const char* label, int value, int min, int max, int step, int bars, const char* text,
                              const char* about)
{
    const Slot drawn = ValueRow(label, about);
    const Slot& slot = drawn;
    const bool lit = slot.lit;
    const float mid = (slot.top + slot.bottom) * 0.5f;
    // From the right: the value in orange, the right arrow, the bars, the
    // left arrow (the game's Audio Options, in a row).
    const float textRight = rows_.x1 - 22.0f, textWidth = 112.0f;
    const float rightArrow = textRight - textWidth - 12.0f - kArrowSize;
    const float barsWidth = std::clamp(rows_.x1 - rows_.x0 - 470.0f - textWidth - 2.0f * kArrowSize, 180.0f, 420.0f);
    const float barsRight = rightArrow - 14.0f, barsLeft = barsRight - barsWidth;
    const float leftArrow = barsLeft - 14.0f - kArrowSize;
    int next = value;
    if (Arrow(drawn, leftArrow, false, value > min)) next = value - step;
    if (Arrow(drawn, rightArrow, true, value < max)) next = value + step;
    const float gap = bars > 12 ? 4.0f : 7.0f;
    const float barWidth = (barsWidth - gap * float(bars - 1)) / float(bars);
    const int range = std::max(1, max - min);
    const int filled = int(std::lround(float(value - min) * float(bars) / float(range)));
    for (int n = 0; n < bars; ++n)
    {
        const float x0 = barsLeft + float(n) * (barWidth + gap), x1 = x0 + barWidth;
        // Rising towards the right, as the game's.
        const float rise = 5.0f + 24.0f * float(n) / float(std::max(1, bars - 1));
        const float y0 = mid + 16.0f - rise - 8.0f, y1 = mid + 16.0f;
        if (n < filled)
        {
            p_.Rect(x0, y0, x1, y1, p_.Col(kBarR, kBarG, kBarB), 1.0f);
            p_.Rect(x0, y0, x1, y0 + 2, p_.Col(230, 255, 170, 140));
        }
        else p_.Rect(x0, y0, x1, y1, p_.Col(0, 0, 0, 200), 1.0f);
    }
    p_.Text(fonts_.row, kRowSize * 0.95f, textRight, mid, text, Orange(p_), 1.0f);
    if (lit && in_.left) next = value - step;
    if (lit && in_.right) next = value + step;
    // Held on the bars: the value under the hand.
    const ImVec2 at = p_.ToDesign(in_.pointer);
    if (slot.hovered && in_.held && at.x >= barsLeft - 6.0f && at.x <= barsRight + 6.0f)
    {
        const float f = std::clamp((at.x - barsLeft) / barsWidth, 0.0f, 1.0f);
        const int steps = (range + step - 1) / step;
        next = min + int(std::lround(f * float(steps))) * step;
    }
    next = std::clamp(next, min, max);
    if (next == value) return std::nullopt;
    Play(Sound::Step);
    return next;
}

std::optional<bool> List::Switch(const char* label, bool on, const char* about, const char* off_text,
                                 const char* on_text)
{
    if (!off_text) off_text = texts::T("menus.common.off");
    if (!on_text) on_text = texts::T("menus.common.on");
    const Slot drawn = ValueRow(label, about);
    const Slot& slot = drawn;
    const bool lit = slot.lit;
    const char* texts[2] = {off_text, on_text};
    const float w = std::max({130.0f, p_.TextWidth(fonts_.small, kSmallSize, off_text) + 36.0f,
                              p_.TextWidth(fonts_.small, kSmallSize, on_text) + 36.0f});
    const float right = rows_.x1 - 22.0f;
    int clicked = -1;
    for (int n = 0; n < 2; ++n)
    {
        const float x1 = right - float(1 - n) * (w + 12.0f), x0 = x1 - w;
        if (Pill(drawn, x0, x1, texts[n], (n == 1) == on)) clicked = n;
    }
    bool next = on;
    if (lit && (in_.left || in_.right || in_.accept)) next = !on;
    if (clicked >= 0) next = clicked == 1;
    else if (slot.hovered && in_.click && !lit) next = on;
    if (next == on) return std::nullopt;
    Play(Sound::Switch);
    return next;
}

std::optional<int> List::Choice(const char* label, const std::vector<std::string>& choices, int index,
                                const char* about)
{
    const Slot drawn = ValueRow(label, about);
    const bool lit = drawn.lit;
    if (choices.empty()) return std::nullopt;
    const int count = int(choices.size());
    index = std::clamp(index, 0, count - 1);
    // Each choice its own button, right-aligned.
    const auto width = [&](const std::string& choice) {
        return std::max(84.0f, p_.TextWidth(fonts_.small, kSmallSize, choice.c_str()) + 34.0f);
    };
    float total = 0.0f;
    for (const auto& choice : choices) total += width(choice) + 10.0f;
    int clicked = -1;
    float x = rows_.x1 - 22.0f - total + 10.0f;
    for (int n = 0; n < count; ++n)
    {
        const float x0 = x, x1 = x + width(choices[std::size_t(n)]);
        if (Pill(drawn, x0, x1, choices[std::size_t(n)].c_str(), n == index)) clicked = n;
        x = x1 + 10.0f;
    }
    int next = index;
    if (lit && in_.left) next = std::max(0, index - 1);
    if (lit && in_.right) next = std::min(count - 1, index + 1);
    if (lit && in_.accept) next = (index + 1) % count;
    if (clicked >= 0) next = clicked;
    if (next == index) return std::nullopt;
    Play(Sound::Switch);
    return next;
}

namespace
{
ImU32 ToneColour(const Painter& p, Tone tone)
{
    switch (tone)
    {
    case Tone::Good: return p.Col(74, 222, 128);
    case Tone::Busy: return Orange(p);
    case Tone::Away: return p.Col(152, 160, 164);
    case Tone::Bad: return p.Col(255, 110, 92);
    case Tone::Solo: return p.Col(255, 179, 0);
    case Tone::Ranked: return p.Col(255, 77, 77);
    case Tone::Private: return p.Col(255, 122, 0);
    case Tone::Party: return p.Col(96, 176, 255);
    default: return p.Col(226, 232, 236);
    }
}
} // namespace

void DrawPerson(const Painter& p, ImFont* font, float cx, float cy, float r, const Person& person)
{
    const ImVec2 centre = p.At(cx, cy);
    const float radius = r * p.s;
    // A dark ring, then the picture or the initials on their colour.
    p.draw->AddCircleFilled(centre, radius + 3.0f * p.s, p.Col(10, 12, 14, 230), 40);
    if (person.image)
        p.draw->AddImageRounded(person.image, {centre.x - radius, centre.y - radius},
                                {centre.x + radius, centre.y + radius}, {0, 0}, {1, 1}, p.Col(255, 255, 255), radius);
    else
    {
        constexpr int kTints[8][3] = {{214, 84, 64},  {224, 150, 40}, {120, 170, 60}, {50, 150, 130},
                                      {60, 120, 200}, {120, 90, 200}, {190, 80, 150}, {110, 120, 130}};
        const int* tint = kTints[std::size_t(person.tint % 8 + 8) % 8];
        p.draw->AddCircleFilled(centre, radius, p.Col(tint[0], tint[1], tint[2]), 40);
        p.Text(font, r * 1.05f, cx, cy, person.initials.c_str(), p.Col(255, 255, 255));
    }
    p.draw->AddCircle(centre, radius, p.Col(255, 255, 255, 60), 40, std::max(1.0f, 1.5f * p.s));
    if (person.presence >= 0)
    {
        // Free, busy or away: a dot at the lower right.
        const ImVec2 dot{centre.x + radius * 0.72f, centre.y + radius * 0.72f};
        const float d = std::max(4.0f, r * 0.24f * p.s);
        const ImU32 colour = person.presence == 0 ? p.Col(110, 220, 90)
                             : person.presence == 1 ? Orange(p) : p.Col(140, 148, 152);
        p.draw->AddCircleFilled(dot, d + 2.0f * p.s, p.Col(10, 12, 14), 20);
        p.draw->AddCircleFilled(dot, d, colour, 20);
    }
}

float DrawCountry(const Painter& p, ImFont* font, float x, float y, float height, const Person& person)
{
    if (person.country.empty()) return 0.0f;
    if (person.flag)
    {
        // The flag (4:3) in the letters' light border.
        const float width = height * 4.0f / 3.0f;
        p.draw->AddImageRounded(person.flag, p.At(x, y - height * 0.5f), p.At(x + width, y + height * 0.5f),
                                person.flag_uv0, person.flag_uv1, p.Col(255, 255, 255), 4.0f * p.s);
        p.Frame(x, y - height * 0.5f, x + width, y + height * 0.5f, p.Col(240, 240, 240, 150), 4.0f, 1.5f);
        return width;
    }
    const std::string code(overlay::FlagLetters(person.country));
    const float size = height * 0.78f;
    const float width = p.TextWidth(font, size, code.c_str()) + height * 0.7f;
    p.Frame(x, y - height * 0.5f, x + width, y + height * 0.5f, p.Col(240, 240, 240, 150), 5.0f, 1.5f);
    p.Text(font, size, x + width * 0.5f, y, code.c_str(), p.Col(236, 238, 240), 0.5f, false);
    return width;
}

bool List::PlayerRow(const Person& person, const char* name, const char* status, Tone tone, const char* tag,
                     const char* about)
{
    Slot slot = Place(90.0f, true);
    LightUnderPointer(slot);
    const bool lit = slot.lit;
    Bar(p_, rows_.x0, slot.top, rows_.x1, slot.bottom, lit, lit);
    Help(about, lit);
    const float mid = (slot.top + slot.bottom) * 0.5f;
    DrawPerson(p_, fonts_.row, rows_.x0 + 52.0f, mid, 32.0f, person);
    const float x = rows_.x0 + 104.0f;
    p_.Text(fonts_.row, kRowSize, x, mid - 16.0f, name, p_.Col(255, 255, 255), 0.0f);
    const float nameWidth = p_.TextWidth(fonts_.row, kRowSize, name);
    DrawCountry(p_, fonts_.small, x + nameWidth + 16.0f, mid - 16.0f, 28.0f, person);
    if (status && *status)
        p_.Text(fonts_.small, 25.0f, x, mid + 22.0f, status, ToneColour(p_, tone), 0.0f);
    Chevron(mid, lit);
    const float right = rows_.x1 - 58.0f;
    if (tag && *tag)
    {
        const float w = p_.TextWidth(fonts_.small, kSmallSize * 0.85f, tag) + 20.0f;
        p_.Frame(right - w, mid - 17.0f, right, mid + 17.0f, p_.Col(240, 240, 240, 150), 6.0f, 1.5f);
        p_.Text(fonts_.small, kSmallSize * 0.85f, right - w * 0.5f, mid, tag, p_.Col(236, 238, 240), 0.5f, false);
    }
    return Pressed(slot, true);
}

bool List::LiveRow(const LiveGame& game, const char* about)
{
    Slot slot = Place(152.0f, true);
    LightUnderPointer(slot);
    const bool lit = slot.lit;
    // (A long list of replays: only those in view are drawn.)
    if (!lit && (slot.bottom < rows_.top || slot.top > listBottom_)) return false;
    Help(about, lit);
    LiveFacts(slot, game);
    return Pressed(slot, !game.full);
}

void List::LiveHead(const LiveGame& game, const std::string& facts)
{
    const Slot slot = Place(facts.empty() ? 152.0f : 190.0f, false);
    LiveFacts(slot, game);
    if (facts.empty()) return;
    const float room = rows_.x1 - rows_.x0 - 48.0f, wide = p_.TextWidth(fonts_.small, kSmallSize * 0.92f, facts.c_str());
    p_.Text(fonts_.small, kSmallSize * 0.92f * (wide > room ? room / wide : 1.0f), (rows_.x0 + rows_.x1) * 0.5f,
            slot.top + 164.0f, facts.c_str(), p_.Col(206, 212, 216));
}

List::Panel List::Block(float height)
{
    Slot slot = Place(height, true, false);
    LightUnderPointer(slot);
    const bool shown = slot.bottom >= rows_.top && slot.top <= listBottom_;
    if (shown) Bar(p_, rows_.x0, slot.top, rows_.x1, slot.bottom, false, slot.lit);
    return {p_, fonts_, rows_.x0, rows_.x1, slot.top, slot.bottom, shown};
}

List::Panel List::Strip(float height)
{
    const Slot slot = Place(height, false, false);
    return {p_, fonts_, rows_.x0, rows_.x1, slot.top, slot.bottom,
            slot.bottom >= rows_.top && slot.top <= listBottom_};
}

std::vector<List::Cell> List::Grid(int count, int columns, float height)
{
    constexpr float kAcross = 7.5f; // between two tiles
    const float width = (rows_.x1 - rows_.x0 - kAcross * float(columns - 1)) / float(columns);
    const ImVec2 at = p_.ToDesign(in_.pointer);
    std::vector<Cell> cells;
    cells.reserve(std::size_t(std::max(0, count)));
    for (int n = 0; n < count; n += columns)
    {
        // A row is one slot; its tiles after the first share it (PlatePair).
        const float before = litableEnd_;
        const Slot row = Place(height, true, false);
        for (int column = 0; column < columns && n + column < count; ++column)
        {
            const int index = column == 0 ? row.index : index_++;
            Cell cell{};
            cell.x0 = rows_.x0 + float(column) * (width + kAcross);
            cell.x1 = cell.x0 + width;
            cell.top = row.top;
            cell.bottom = row.bottom;
            if (column > 0 && state_.reveal && state_.lit == index)
            {
                state_.lit_top = row.top - rows_.top + state_.scroll;
                state_.lit_bottom = state_.lit_top + height;
                litAbove_ = n == 0 ? 0.0f : before;
                litPlaced_ = true;
            }
            const bool over = row.hovered && at.x >= cell.x0 - kAcross * 0.5f && at.x < cell.x1 + kAcross * 0.5f;
            if (over)
            {
                pointerOver_ = true;
                if ((in_.pointer_moved || in_.click) && state_.lit != index)
                {
                    state_.lit = index;
                    if (state_.entered) Play(Sound::Hover);
                }
            }
            cell.pressed = (state_.lit == index && in_.accept) || (over && in_.click);
            cells.push_back(cell);
        }
    }
    if (!cells.empty() && state_.lit < count) cells[std::size_t(std::max(0, state_.lit))].lit = true;
    if (state_.lit < count) state_.tile = std::max(0, state_.lit);
    state_.columns = columns;
    state_.tiles = count;
    return cells;
}

bool List::FooterPlate(const char* label, bool enabled)
{
    const int index = index_++;
    const Area area = FooterPlateArea(p_, fonts_, kWideHalfWidth, label);
    const ImVec2 at = p_.ToDesign(in_.pointer);
    const bool over = in_.pointer_shown && Inside(at, area.x0 - 6, area.top - 10, area.x1 + 6, area.bottom + 10);
    if (over)
    {
        pointerOver_ = true;
        if ((in_.pointer_moved || in_.click) && state_.lit != index)
        {
            state_.lit = index;
            if (state_.entered) Play(Sound::Hover);
        }
    }
    const bool lit = state_.lit == index;
    state_.plate = ui::FooterPlate{label, lit, enabled};
    const bool pressed = enabled && ((lit && in_.accept) || (over && in_.click));
    if (pressed) Play(Sound::Select);
    return pressed;
}

void List::LiveFacts(const Slot& slot, const LiveGame& game)
{
    Bar(p_, rows_.x0, slot.top, rows_.x1, slot.bottom, slot.lit && !game.full, slot.lit);
    const Painter p = game.full ? p_.Faded(0.5f) : p_;
    const float middle = (rows_.x0 + rows_.x1) * 0.5f, top = slot.top + 26.0f;
    const float names = slot.top + 66.0f, heads = slot.top + 116.0f;
    // Above: what it is, and how many watch.
    p.Text(fonts_.small, kSmallSize * 0.96f, rows_.x1 - 24.0f, top, game.watching.c_str(),
           game.full ? Orange(p) : p.Col(206, 212, 216), 1.0f);
    const float room = rows_.x1 - rows_.x0 - 80.0f - p.TextWidth(fonts_.small, kSmallSize * 0.96f, game.watching.c_str());
    const float wide = p.TextWidth(fonts_.small, kSmallSize, game.kind.c_str());
    p.Text(fonts_.small, wide > room ? kSmallSize * room / wide : kSmallSize, rows_.x0 + 24.0f, top,
           game.kind.c_str(), game.tournament ? p.Col(110, 190, 255) : Orange(p), 0.0f);
    // The score in the middle, under it which game of the series.
    p.Text(fonts_.name, kNameSize, middle, names, game.score.c_str(), p.Col(255, 255, 255));
    p.Text(fonts_.small, kSmallSize * 0.88f, middle, heads, game.under.c_str(), p.Col(190, 198, 202));
    const float score = std::max(p.TextWidth(fonts_.name, kNameSize, game.score.c_str()),
                                 p.TextWidth(fonts_.small, kSmallSize * 0.88f, game.under.c_str()));
    const float edge = std::max(130.0f, score * 0.5f + 28.0f);
    const auto side = [&](const LiveSide& team, float step) {
        // From the score outwards: the flag and the name, under them the
        // captain and the sidekicks.
        float x = middle + step * edge;
        constexpr float kFlag = 26.0f, kFlagWide = kFlag * 4.0f / 3.0f;
        if (team.person.flag)
        {
            DrawCountry(p, fonts_.small, step < 0 ? x - kFlagWide : x, names, kFlag, team.person);
            x += step * (kFlagWide + 14.0f);
        }
        const float space = step < 0 ? x - rows_.x0 - 24.0f : rows_.x1 - 24.0f - x;
        const float width = p.TextWidth(fonts_.row, kRowSize, team.name.c_str());
        p.Text(fonts_.row, width > space ? kRowSize * space / width : kRowSize, x, names, team.name.c_str(),
               p.Col(255, 255, 255), step < 0 ? 1.0f : 0.0f);
        constexpr float kCaptain = 50.0f, kSidekick = 38.0f, kGap = 5.0f;
        if (!team.captain) return;
        x = middle + step * (edge + kCaptain * 0.5f);
        p.draw->AddImage(team.captain, p.At(x - kCaptain * 0.5f, heads - kCaptain * 0.5f),
                         p.At(x + kCaptain * 0.5f, heads + kCaptain * 0.5f), {0, 0}, {1, 1}, p.Col(255, 255, 255));
        x += step * (kCaptain * 0.5f + kGap + kSidekick * 0.5f);
        for (const ImTextureID sidekick : team.sidekicks)
        {
            // The head: the upper middle of the 1:2 picture.
            const float r = kSidekick * 0.5f;
            p.draw->AddCircleFilled(p.At(x, heads), (r + 1.5f) * p.s, p.Col(10, 12, 14, 230), 28);
            if (sidekick)
                p.draw->AddImageRounded(sidekick, p.At(x - r, heads - r), p.At(x + r, heads + r), {0.0f, 0.10f},
                                        {1.0f, 0.60f}, p.Col(255, 255, 255), r * p.s);
            x += step * (kSidekick + kGap);
        }
    };
    side(game.home, -1.0f);
    side(game.away, 1.0f);
}

namespace
{
// A controller's picture, about 72 x 52 design pixels around (x, y): its
// body in `body`, buttons and keys in `detail`.
void DrawDevice(const Painter& p, float x, float y, DeviceIcon icon, ImU32 body, ImU32 detail)
{
    const auto circle = [&](float cx, float cy, float r, ImU32 col) {
        p.draw->AddCircleFilled(p.At(cx, cy), r * p.s, col, 24);
    };
    const auto remote = [&](float rx) {
        p.Rect(rx - 9.0f, y - 26.0f, rx + 9.0f, y + 26.0f, body, 6.0f);
        p.Rect(rx - 6.0f, y - 17.0f, rx + 6.0f, y - 13.0f, detail); // D-pad
        p.Rect(rx - 2.0f, y - 21.0f, rx + 2.0f, y - 9.0f, detail);
        circle(rx, y - 1.0f, 4.0f, detail);                          // A
        circle(rx, y + 12.0f, 2.5f, detail);                         // 1 and 2
        circle(rx, y + 19.0f, 2.5f, detail);
    };
    switch (icon)
    {
    case DeviceIcon::Keyboard:
        p.Rect(x - 36.0f, y - 13.0f, x + 15.0f, y + 15.0f, body, 4.0f);
        for (int row = 0; row < 2; ++row)
            for (int key = 0; key < 6; ++key)
            {
                const float kx = x - 32.0f + 7.6f * float(key), ky = y - 9.0f + 7.0f * float(row);
                p.Rect(kx, ky, kx + 5.6f, ky + 5.0f, detail, 1.0f);
            }
        p.Rect(x - 24.0f, y + 5.0f, x + 3.0f, y + 10.0f, detail, 1.0f); // space bar
        p.Rect(x + 21.0f, y - 9.0f, x + 36.0f, y + 15.0f, body, 7.5f);   // the mouse
        p.Rect(x + 28.0f, y - 9.0f, x + 29.0f, y + 1.0f, detail);
        break;
    case DeviceIcon::Remote: remote(x); break;
    case DeviceIcon::Nunchuk:
        remote(x - 12.0f);
        p.Rect(x + 6.0f, y - 6.0f, x + 24.0f, y + 24.0f, body, 9.0f);
        circle(x + 15.0f, y + 1.0f, 5.0f, detail); // its stick
        p.draw->AddBezierCubic(p.At(x - 12.0f, y + 26.0f), p.At(x - 10.0f, y + 34.0f), p.At(x + 14.0f, y + 34.0f),
                               p.At(x + 15.0f, y + 24.0f), body, 2.0f * p.s);
        break;
    case DeviceIcon::Gamepad:
        circle(x - 21.0f, y + 7.0f, 10.0f, body); // the grips
        circle(x + 21.0f, y + 7.0f, 10.0f, body);
        p.Rect(x - 31.0f, y - 13.0f, x + 31.0f, y + 9.0f, body, 10.0f);
        p.Rect(x - 25.0f, y - 5.0f, x - 13.0f, y - 1.0f, detail); // D-pad
        p.Rect(x - 21.0f, y - 9.0f, x - 17.0f, y + 3.0f, detail);
        circle(x + 19.0f, y - 8.0f, 2.8f, detail); // face buttons
        circle(x + 13.0f, y - 3.0f, 2.8f, detail);
        circle(x + 25.0f, y - 3.0f, 2.8f, detail);
        circle(x + 19.0f, y + 2.0f, 2.8f, detail);
        circle(x - 8.0f, y + 5.0f, 4.0f, detail); // sticks
        circle(x + 8.0f, y + 5.0f, 4.0f, detail);
        break;
    case DeviceIcon::None:
        p.draw->AddCircle(p.At(x, y), 16.0f * p.s, body, 24, 3.0f * p.s);
        p.draw->AddLine(p.At(x - 11.0f, y + 11.0f), p.At(x + 11.0f, y - 11.0f), body, 3.0f * p.s);
        break;
    }
}

// A battery at its level (percent) left of `right`: four bars, red at a
// quarter or less, orange at half or less; the percent beside it.
void DrawBattery(const Painter& p, ImFont* font, float right, float mid, int battery)
{
    const ImU32 frame = p.Col(220, 226, 230);
    p.Frame(right - 44.0f, mid - 11.0f, right - 6.0f, mid + 11.0f, frame, 3.0f, 2.0f);
    p.Rect(right - 6.0f, mid - 4.5f, right - 2.0f, mid + 4.5f, frame, 1.0f);
    const int level = std::clamp(battery, 0, 100);
    const int bars = std::clamp((level + 24) / 25, level > 0 ? 1 : 0, 4);
    const ImU32 fill = level <= 25 ? p.Col(232, 72, 56) : level <= 50 ? p.Col(255, 170, 40) : p.Col(120, 210, 90);
    for (int n = 0; n < bars; ++n)
        p.Rect(right - 41.0f + 8.0f * float(n), mid - 7.5f, right - 34.5f + 8.0f * float(n), mid + 7.5f, fill, 1.0f);
    const std::string text = std::to_string(level) + " %";
    p.Text(font, kSmallSize * 0.85f, right - 54.0f, mid, text.c_str(), p.Col(220, 226, 230), 1.0f);
}
} // namespace

bool List::DeviceRow(DeviceIcon icon, const char* title, const char* status, Tone tone, int battery, bool chosen,
                     bool opens, const char* about)
{
    Slot slot = Place(90.0f, true);
    LightUnderPointer(slot);
    const bool lit = slot.lit;
    Bar(p_, rows_.x0, slot.top, rows_.x1, slot.bottom, lit, lit);
    Help(about, lit);
    const float mid = (slot.top + slot.bottom) * 0.5f;
    const bool away = tone == Tone::Away;
    DrawDevice(p_, rows_.x0 + 58.0f, mid, icon, away ? p_.Col(120, 130, 136) : p_.Col(226, 232, 236),
               p_.Col(22, 28, 32));
    const float x = rows_.x0 + 112.0f;
    const std::string upper = Upper(title ? title : "");
    const bool second = status && *status;
    p_.Text(fonts_.row, kRowSize, x, second ? mid - 16.0f : mid, upper.c_str(),
            lit ? p_.Col(255, 255, 255) : p_.Col(236, 238, 240), 0.0f);
    if (second)
        p_.Text(fonts_.small, kSmallSize * 0.92f, x, mid + 22.0f, status, ToneColour(p_, tone), 0.0f);
    const float right = rows_.x1 - (opens || chosen ? 58.0f : 22.0f);
    if (battery >= 0) DrawBattery(p_, fonts_.small, right, mid, battery);
    if (opens) Chevron(mid, lit);
    else if (chosen) Tick(mid);
    return Pressed(slot, true);
}

void List::Gauges(const std::vector<Gauge>& gauges)
{
    if (gauges.empty()) return;
    constexpr float kBarWidth = 40.0f, kAbove = 24.0f, kBelow = 96.0f;
    const bool raw = std::any_of(gauges.begin(), gauges.end(), [](const Gauge& gauge) { return gauge.raw; });
    const float kRadius = raw ? 96.0f : 64.0f; // a calibrated stick's edge is worth a closer look
    const Slot slot = Place(kAbove + kRadius * 2.0f + kBelow, false);
    const float x0 = rows_.x0, x1 = rows_.x1, top = slot.top;
    p_.Gradient(x0, top, x1, slot.bottom, p_.Col(30, 40, 46, 225), p_.Col(10, 14, 16, 225));
    // Columns: a stick's twice as wide as a trigger's.
    float units = 0.0f;
    for (const auto& gauge : gauges) units += gauge.trigger ? 1.0f : 2.0f;
    const float column = (x1 - x0 - 24.0f) / units, cy = top + kAbove + kRadius;
    const ImU32 field = p_.Col(8, 12, 14, 240), border = p_.Col(104, 116, 124), shade = p_.Col(120, 130, 136, 110);
    const ImU32 bright = p_.Col(255, 214, 120), idle = p_.Col(150, 160, 166);
    auto& draw = *p_.draw;
    const float s = p_.s;
    float left = x0 + 12.0f;
    for (const auto& gauge : gauges)
    {
        const float width = column * (gauge.trigger ? 1.0f : 2.0f), cx = left + width * 0.5f;
        left += width;
        bool active = gauge.trigger ? gauge.on : gauge.pushed > 0.0f;
        if (gauge.trigger)
        {
            const float t = cy - kRadius, b = cy + kRadius, l = cx - kBarWidth * 0.5f, r = cx + kBarWidth * 0.5f;
            p_.Rect(l, t, r, b, field, 8.0f);
            const float travel = std::clamp(gauge.pushed, 0.0f, 1.0f);
            if (travel > 0.0f) p_.Rect(l, b - (b - t) * travel, r, b, gauge.on ? Orange(p_, 220) : p_.Col(150, 160, 166, 120), 8.0f);
            const float mark = b - (b - t) * std::clamp(gauge.press, 0.0f, 1.0f);
            p_.Rect(l - 7.0f, mark - 2.0f, r + 7.0f, mark + 2.0f, bright);
            p_.Frame(l, t, r, b, border, 8.0f, 2.5f);
        }
        else
        {
            const ImVec2 c = p_.At(cx, cy);
            const float radius = kRadius * s, hair = std::max(1.0f, 2.0f * s);
            float reach = radius;
            if (gauge.raw)
            {
                // The axes' square, the circle a stick in order reaches, and
                // what was measured: its edge and where it rests.
                draw.AddRectFilled({c.x - radius, c.y - radius}, {c.x + radius, c.y + radius}, field, 8.0f * s);
                draw.AddRectFilled({c.x - radius, c.y - hair * 0.5f}, {c.x + radius, c.y + hair * 0.5f}, shade);
                draw.AddRectFilled({c.x - hair * 0.5f, c.y - radius}, {c.x + hair * 0.5f, c.y + radius}, shade);
                draw.AddCircle(c, radius, shade, 64, 2.0f * s);
                draw.AddRect({c.x - radius, c.y - radius}, {c.x + radius, c.y + radius}, border, 8.0f * s, 0, 2.5f * s);
                const ImVec2 rest{c.x + gauge.rest_x * radius, c.y + gauge.rest_y * radius};
                const std::size_t directions = gauge.edge.size();
                const auto point = [&](std::size_t n) {
                    const float angle = 6.283185307f * float(n) / float(directions), length = gauge.edge[n] * radius;
                    return ImVec2{rest.x + length * std::cos(angle), rest.y + length * std::sin(angle)};
                };
                for (std::size_t n = 0; n < directions; ++n)
                    if (const std::size_t next = (n + 1) % directions; gauge.edge[n] > 0.0f && gauge.edge[next] > 0.0f)
                        draw.AddLine(point(n), point(next), Orange(p_), 3.5f * s);
                const float arm = 11.0f * s;
                draw.AddLine({rest.x - arm, rest.y}, {rest.x + arm, rest.y}, bright, 2.5f * s);
                draw.AddLine({rest.x, rest.y - arm}, {rest.x, rest.y + arm}, bright, 2.5f * s);
            }
            else if (gauge.octagon)
            {
                ImVec2 corners[8];
                for (int n = 0; n < 8; ++n)
                    corners[n] = {c.x + radius * std::cos(float(n) * 0.785398163f),
                                  c.y + radius * std::sin(float(n) * 0.785398163f)};
                draw.AddConvexPolyFilled(corners, 8, field);
                // The game's dead zone along each axis, up to the gate's edge.
                const float band = radius * gauge.dead;
                reach = radius - band * 0.4142f;
                draw.AddRectFilled({c.x - reach, c.y - band}, {c.x + reach, c.y + band}, shade);
                draw.AddRectFilled({c.x - band, c.y - reach}, {c.x + band, c.y + reach}, shade);
                draw.AddRectFilled({c.x - reach, c.y - hair * 0.5f}, {c.x + reach, c.y + hair * 0.5f}, border);
                draw.AddRectFilled({c.x - hair * 0.5f, c.y - reach}, {c.x + hair * 0.5f, c.y + reach}, border);
                draw.AddPolyline(corners, 8, border, ImDrawFlags_Closed, 2.5f * s);
            }
            else
            {
                // Past the outer dead zone it is pushed all the way: tinted.
                draw.AddCircleFilled(c, radius, field, 48);
                draw.AddCircleFilled(c, radius, Orange(p_, 30), 48);
                draw.AddCircleFilled(c, radius * gauge.outer, field, 48);
                draw.AddCircle(c, radius * gauge.outer, Orange(p_, 150), 48, 2.0f * s);
                draw.AddRectFilled({c.x - radius, c.y - hair * 0.5f}, {c.x + radius, c.y + hair * 0.5f}, border);
                draw.AddRectFilled({c.x - hair * 0.5f, c.y - radius}, {c.x + hair * 0.5f, c.y + radius}, border);
                if (gauge.inner > 0.0f) draw.AddCircleFilled(c, radius * gauge.inner, shade, 32);
                draw.AddCircle(c, radius, border, 48, 2.5f * s);
            }
            const ImU32 dot = gauge.pushed <= 0.0f ? idle : gauge.pushed >= 1.0f ? bright : Orange(p_);
            const ImVec2 at{c.x + std::clamp(gauge.x, -1.0f, 1.0f) * radius, c.y + std::clamp(gauge.y, -1.0f, 1.0f) * radius};
            draw.AddCircleFilled(at, 10.0f * s, p_.Col(6, 6, 6, 200), 20);
            draw.AddCircleFilled(at, 8.0f * s, dot, 20);
        }
        // Its two lines, made smaller to fit their column.
        const auto line = [&](float y, const std::string& text, ImU32 colour) {
            if (text.empty()) return;
            const float full = p_.TextWidth(fonts_.small, kSmallSize * 0.8f, text.c_str());
            const float size = kSmallSize * 0.8f * std::min(1.0f, std::max(0.6f, (width - 12.0f) / std::max(full, 1.0f)));
            p_.Text(fonts_.small, size, cx, y, text.c_str(), colour);
        };
        line(cy + kRadius + 30.0f, gauge.name, p_.Col(200, 208, 214));
        line(cy + kRadius + 64.0f, gauge.state, active ? Orange(p_) : p_.Col(130, 140, 146));
    }
}

void DrawRankIcon(const Painter& p, ImTextureID atlas, int cell, float x, float y, float height, float align)
{
    if (!atlas || cell < 0) return;
    const overlay::RankUv uv = overlay::RankCellUv(cell);
    const overlay::RankInk ink = overlay::RankCellInk(cell);
    const float scale = height / ink.Height(); // design pixels a cell's pixel
    const float x0 = x - (ink.left + ink.Width() * align) * scale;
    const float y0 = y - (ink.top + ink.Height() * 0.5f) * scale, side = float(overlay::kRankCell) * scale;
    p.draw->AddImage(atlas, p.At(x0, y0), p.At(x0 + side, y0 + side), {uv.u0, uv.v0}, {uv.u1, uv.v1},
                     p.Col(255, 255, 255));
}

void DrawCrown(const Painter& p, float x, float base, float half, float height)
{
    const float w = half, h = height / 1.15f;
    const ImVec2 crown[] = {p.At(x - w, base), p.At(x - w, base - h), p.At(x - w * 0.5f, base - h * 0.45f),
                            p.At(x, base - h * 1.15f), p.At(x + w * 0.5f, base - h * 0.45f), p.At(x + w, base - h),
                            p.At(x + w, base)};
    p.draw->AddConcavePolyFilled(crown, IM_ARRAYSIZE(crown), p.Col(255, 200, 60));
    p.draw->AddPolyline(crown, IM_ARRAYSIZE(crown), p.Col(40, 26, 0), ImDrawFlags_Closed, 1.5f * p.s);
}

void DrawStatsIcon(const Painter& p, float x, float bottom, float height, ImU32 ground)
{
    // In units of its height: the bars' ends, their slanted tops.
    const ImU32 ink = p.Col(kModeR, kModeG, kModeB);
    const auto at = [&](float across, float up) {
        return ImVec2{p.c.x + (x + across * height) * p.s, p.c.y + (bottom - up * height) * p.s};
    };
    const auto bar = [&](float x0, float x1, float left, float right) {
        const ImVec2 corners[4] = {at(x0, left), at(x1, right), at(x1, 0.0f), at(x0, 0.0f)};
        p.draw->AddConvexPolyFilled(corners, 4, ink);
    };
    bar(0.0f, 0.361f, 0.65f, 0.614f);
    bar(0.404f, 0.747f, 0.978f, 1.0f);
    bar(0.805f, 1.155f, 0.394f, 0.372f);
    // The star, its point up.
    ImVec2 star[10];
    for (int n = 0; n < 10; ++n)
    {
        const float angle = -1.5707963f + float(n) * 0.62831853f, r = n % 2 == 0 ? 0.155f : 0.066f;
        star[n] = at(0.576f + r * std::cos(angle), 0.783f - r * std::sin(angle));
    }
    p.draw->AddConcavePolyFilled(star, 10, ground);
}

namespace
{
// DOMINATION DRAFT's cards: as wide as the list, as tall as the game's rows
// are for their width (a card of the draft screen is 542 x 63.3 units).
constexpr float kDraftCardAspect = 542.0f / 63.33f;
}

void List::DraftCard(const DraftCardPaint& card)
{
    // A compact card is as wide, less tall (its units as large).
    const float units = card.compact ? kDraftCompactHeight : kDraftCardHeight;
    const float width = rows_.x1 - rows_.x0, height = width / kDraftCardAspect * units / kDraftCardHeight;
    const Slot slot = Place(height, false);
    // The card in its own units, its top left corner at the slot's.
    Painter at = p_;
    at.s = p_.s * height / units;
    at.c = p_.At(rows_.x0, slot.top);
    at.outline = 0.078f / 1.117f; // the cards' own: a little thinner than the menus'
    PaintDraftCard(at, width * units / height, card, {fonts_.plate, fonts_.row, fonts_.row});
}

void List::TeamHeader(const DraftTeam& team)
{
    constexpr float kHeight = 56.0f;
    const Slot slot = Place(kHeight, false);
    const float x0 = rows_.x0, x1 = rows_.x1, top = slot.top, bottom = slot.bottom, mid = (top + bottom) * 0.5f;
    if (team.colour)
    {
        // The kit's colour, a little darker towards the bottom, in a dark rim.
        const int r = int(*team.colour >> 16 & 0xFF), g = int(*team.colour >> 8 & 0xFF), b = int(*team.colour & 0xFF);
        const auto shade = [](int c) { return int(float(c) * 0.62f); };
        p_.Rect(x0 - 2, top - 2, x1 + 2, bottom + 2, p_.Col(8, 12, 14, 230), 8.0f);
        p_.RoundGradient(x0, top, x1, bottom, p_.Col(r, g, b), p_.Col(shade(r), shade(g), shade(b)), 6.0f);
        p_.Rect(x0 + 6, top, x1 - 6, top + 2, p_.Col(255, 255, 255, 70));
    }
    else
        // No captain yet: the rows' dark bar.
        Bar(p_, x0, top, x1, bottom, false, false);
    // Its captain's head at the left, as tall as the plate leaves room for.
    float textX = x0 + 24.0f;
    if (team.captain)
    {
        const float tall = kHeight - 10.0f, aspect = team.captain_aspect > 0.0f ? team.captain_aspect : 1.0f;
        const float w = tall * std::min(1.0f, aspect), h = tall * std::min(1.0f, 1.0f / aspect);
        const float cx = x0 + 16.0f + tall * 0.5f;
        p_.draw->AddImage(team.captain, p_.At(cx - w * 0.5f, mid - h * 0.5f), p_.At(cx + w * 0.5f, mid + h * 0.5f),
                          team.captain_uv0, team.captain_uv1, p_.Col(255, 255, 255));
        textX = x0 + 16.0f + tall + 14.0f;
    }
    // White capitals in their black outline: legible on any kit.
    const std::string name = Upper(team.name.c_str()), side = Upper(team.side.c_str());
    p_.Text(fonts_.row, kRowSize, textX, mid, name.c_str(), p_.Col(255, 255, 255), 0.0f);
    if (!side.empty()) p_.Text(fonts_.small, kSmallSize, x1 - 24.0f, mid, side.c_str(), p_.Col(255, 255, 255, 235), 1.0f);
}

void List::DraftSlot(const char* text, bool compact)
{
    // (A compact one as a compact card: as wide, its units as large.)
    const float units = compact ? kDraftCompactHeight : kDraftCardHeight;
    const float width = rows_.x1 - rows_.x0, height = width / kDraftCardAspect * units / kDraftCardHeight;
    const Slot slot = Place(height, false);
    // As a card without a player, a little transparent, breathing as it waits.
    const float breath = 0.72f + 0.18f * std::sin(float(ImGui::GetTime()) * 3.0f);
    const Painter p = p_.Faded(breath);
    const float unit = height / units; // design pixels a card's unit
    p.Gradient(rows_.x0, slot.top + kDraftCardBar * unit, rows_.x1, slot.bottom, p.Col(28, 39, 45, 170),
               p.Col(10, 16, 18, 170));
    p.Rect(rows_.x0, slot.top, rows_.x1, slot.top + kDraftCardBar * unit, p.Col(204, 84, 0, 150));
    const CardCircle circle = compact ? DraftCompactCircle(height) : DraftCardCircle(height);
    const ImVec2 centre = p.At(rows_.x0 + circle.x, slot.top + circle.y);
    p.draw->AddCircleFilled(centre, (circle.radius + 3.0f * unit) * p.s, p.Col(10, 12, 14, 200));
    p.draw->AddCircle(centre, circle.radius * p.s, p.Col(255, 255, 255, 40), 0, 2.0f * p.s);
    if (text && *text)
        p.Text(fonts_.plate, kPlateSize, rows_.x0 + (compact ? kDraftCompactTextX : kDraftCardTextX) * unit,
               (slot.top + slot.bottom) * 0.5f, text, p.Col(226, 240, 246), 0.0f);
}

namespace
{
// The XP level's icon: two chevrons up, `height` tall around (x, y).
void DrawXpIcon(const Painter& p, float x, float y, float height)
{
    const float half = height * 0.46f, rise = height * 0.4f, thick = height * 0.17f;
    for (const float foot : {y + rise * 0.14f, y + height * 0.5f - thick * 0.6f})
    {
        const ImVec2 chevron[] = {p.At(x - half, foot), p.At(x, foot - rise), p.At(x + half, foot)};
        p.draw->AddPolyline(chevron, 3, p.Col(4, 12, 16, 220), 0, (thick + 5.0f) * p.s);
        p.draw->AddPolyline(chevron, 3, Orange(p), 0, thick * p.s);
    }
}

// An XP bar's filled part, `fill` (0 to 1) of x0 to x1: orange, the last
// match's (from `from` on) gold.
void XpFilled(const Painter& p, float x0, float y0, float x1, float y1, float from, float fill)
{
    const float end = x0 + (x1 - x0) * std::clamp(fill, 0.0f, 1.0f);
    const float start = std::min(x0 + (x1 - x0) * std::clamp(from, 0.0f, 1.0f), end);
    if (start > x0) p.Gradient(x0, y0, start, y1, p.Col(255, 150, 40), p.Col(214, 92, 0));
    if (end > start) p.Gradient(start, y0, end, y1, p.Col(255, 240, 170), p.Col(255, 196, 50));
}
} // namespace

void List::XpPanel(const XpLevel& xp)
{
    constexpr float kEdge = 4.7f, kSide = 22.0f, kHead = 58.0f, kBar = 16.0f, kLine = 25.0f, kLineGap = 7.0f;
    const float x0 = rows_.x0, x1 = rows_.x1, width = x1 - x0 - 2.0f * kSide;
    std::vector<float> heights;
    float text = xp.title.empty() ? 0.0f : kTitleLine + kLineGap;
    for (const auto& line : xp.lines)
    {
        heights.push_back(p_.WrappedHeight(fonts_.small, kLine, width, line.c_str(), 28.0f));
        text += heights.back() + kLineGap;
    }
    const Slot slot = Place(kEdge + kHead + kBar + (text > 0.0f ? 8.0f + text + 9.0f : 20.0f), false);
    // As a card: the orange bar along its top.
    const float top = slot.top + kEdge, mid = top + kHead * 0.5f + 1.0f;
    p_.Gradient(x0, slot.top, x1, slot.bottom, p_.Col(30, 40, 46, 225), p_.Col(10, 14, 16, 225));
    p_.Rect(x0, slot.top, x1, top, TopBar(p_));
    const ImU32 mode = p_.Col(kModeR, kModeG, kModeB), white = p_.Col(255, 255, 255), gold = p_.Col(255, 206, 64);
    // The level at the left, how far it is and what the match gave at the right.
    DrawXpIcon(p_, x0 + kSide + 13.0f, mid, 29.0f);
    float x = x0 + kSide + 42.0f;
    const auto word = [&](ImFont* font, float size, const std::string& text, ImU32 colour, float gap) {
        p_.Text(font, size, x, mid, text.c_str(), colour, 0.0f);
        x += p_.TextWidth(font, size, text.c_str()) + gap;
    };
    word(fonts_.small, kSmallSize, xp.label, mode, 14.0f);
    word(fonts_.row, kRowSize, xp.level, white, 26.0f);
    if (!xp.level_up.empty()) word(fonts_.row, kRowSize * 0.9f, xp.level_up, gold, 0.0f);
    float right = x1 - kSide;
    p_.Text(fonts_.small, kSmallSize, right, mid, xp.count.c_str(), white, 1.0f);
    right -= p_.TextWidth(fonts_.small, kSmallSize, xp.count.c_str()) + 26.0f;
    if (!xp.gained.empty()) p_.Text(fonts_.row, kRowSize * 0.9f, right, mid, xp.gained.c_str(), gold, 1.0f);
    // The bar.
    float y = top + kHead;
    const float bx0 = x0 + kSide, bx1 = x1 - kSide;
    p_.Rect(bx0 - 2.0f, y - 2.0f, bx1 + 2.0f, y + kBar + 2.0f, p_.Col(4, 8, 10, 230));
    p_.Rect(bx0, y, bx1, y + kBar, p_.Col(44, 54, 60));
    XpFilled(p_, bx0, y, bx1, y + kBar, xp.from, xp.fill);
    p_.Rect(bx0, y, bx1, y + 2.0f, p_.Col(255, 255, 255, 40));
    y += kBar + 8.0f + kLineGap;
    if (!xp.title.empty())
    {
        const float middle = y + kTitleLine * 0.5f - 1.0f;
        p_.Text(fonts_.small, kLine, bx0, middle, xp.title_label.c_str(), mode, 0.0f);
        const float at = bx0 + p_.TextWidth(fonts_.small, kLine, xp.title_label.c_str()) + 18.0f;
        p_.Title(fonts_.small, kTitleLine, at, middle - kTitleLine * 0.5f, bx1 - at, xp.title.c_str(), xp.title_colour,
                 xp.title_glow);
        y += kTitleLine + kLineGap;
    }
    for (std::size_t n = 0; n < xp.lines.size(); ++n)
    {
        p_.Wrapped(fonts_.small, kLine, bx0, y, width, xp.lines[n].c_str(), p_.Col(0xC0, 0xC6, 0xCA));
        y += heights[n] + kLineGap;
    }
}

void List::Card(const Person* person, const char* kicker, const char* title, const std::vector<std::string>& lines,
                Tone tone, int games, int won, int lost, const std::optional<LineLook>& look, const CardRank* rank,
                const std::vector<CardStrip>& strips)
{
    // The rank's box (its size the same on every card) and the strips under
    // it: square, the same gap to the card's edges and between them.
    constexpr float kEdge = 4.7f, kBoxGap = 7.5f, kBoxWidth = 254.0f, kBoxHeight = 155.4f, kStrip = 53.2f;
    // Its text beside the picture (and before the score or the rank's box),
    // lines wrapped.
    const float textX = person ? rows_.x0 + 163.0f : rows_.x0 + 26.0f;
    const float textRight = rows_.x1 - (games > 0 ? 200.0f : rank ? kBoxWidth + kBoxGap + 20.0f : 26.0f);
    const float wrap = std::max(120.0f, textRight - textX);
    const bool headed = kicker && *kicker, titled = title && *title;
    const auto lineSize = [&](std::size_t n) { return look && look->line == n ? kTitleLine : kSmallSize; };
    // The space above each line: a player's title a little further down.
    const auto lineGap = [&](std::size_t n) {
        return n == 0 && !titled ? 0.0f : look && look->line == n ? (n == 0 ? 18.0f : 23.0f) : n == 0 ? 6.0f : 7.0f;
    };
    std::vector<float> heights;
    float text = (headed ? kSmallSize + 8.0f : 0.0f) + (titled ? kNameSize : 0.0f);
    for (std::size_t n = 0; n < lines.size(); ++n)
    {
        heights.push_back(p_.WrappedHeight(fonts_.small, lineSize(n), wrap, lines[n].c_str(), 30.0f));
        text += lineGap(n) + heights.back();
    }
    const float body = std::max(rank ? kBoxHeight + 2.0f * kBoxGap : person ? 130.0f : 0.0f, text + 36.0f);
    const Slot slot = Place(kEdge + body + float(strips.size()) * (kStrip + kBoxGap), false);
    const float x0 = rows_.x0, x1 = rows_.x1, top = slot.top, bodyTop = top + kEdge, bodyBottom = bodyTop + body;
    // As the rows' bars, a little lighter, the orange bar along its top.
    p_.Gradient(x0, top, x1, slot.bottom, p_.Col(30, 40, 46, 225), p_.Col(10, 14, 16, 225));
    p_.Rect(x0, top, x1, bodyTop, TopBar(p_));
    const float middle = (bodyTop + bodyBottom) * 0.5f;
    if (person) DrawPerson(p_, fonts_.plate, x0 + 82.5f, middle - 4.7f, 52.0f, *person);
    const ImU32 mode = p_.Col(kModeR, kModeG, kModeB), white = p_.Col(255, 255, 255);
    const auto box = [&](float bx0, float by0, float bx1, float by1) {
        p_.Rect(bx0, by0, bx1, by1, p_.Col(0, 0, 0, 56));
        p_.Frame(bx0, by0, bx1, by1, p_.Col(255, 255, 255, 31), 0.0f, 1.0f);
    };
    if (rank)
    {
        // The box: the mode and the rank's icon above, the rank and the ELO
        // below.
        const float bx1 = x1 - kBoxGap, bx0 = bx1 - kBoxWidth, by0 = bodyTop + kBoxGap, left = bx0 + 14.3f;
        box(bx0, by0, bx1, by0 + kBoxHeight);
        p_.Text(fonts_.row, 36.5f, left, by0 + 25.0f, rank->one_v_one.c_str(), mode, 0.0f);
        DrawRankIcon(p_, rank->icon, rank->cell, bx1 - 14.3f, by0 + 41.0f, 59.7f, 1.0f);
        const float room = kBoxWidth - 2.0f * 14.3f, full = p_.TextWidth(fonts_.small, kSmallSize, rank->rank.c_str());
        p_.Text(fonts_.small, full > room ? kSmallSize * room / full : kSmallSize, left, by0 + 94.5f,
                rank->rank.c_str(), white, 0.0f);
        if (!rank->elo.empty())
        {
            DrawStatsIcon(p_, left, by0 + 140.9f, 25.9f, p_.Col(16, 24, 28));
            p_.Text(fonts_.row, 33.4f, left + 38.8f, by0 + 127.6f, rank->elo.c_str(), white, 0.0f);
        }
    }
    float stripTop = bodyBottom;
    for (const CardStrip& strip : strips)
    {
        // A level: its icon, name and count, its label.
        const float sx0 = x0 + kBoxGap, sx1 = x1 - kBoxGap, sy0 = stripTop, mid = sy0 + kStrip * 0.5f;
        constexpr float kStripText = 25.0f, kFill = 5.0f;
        box(sx0, sy0, sx1, sy0 + kStrip);
        if (strip.xp)
        {
            XpFilled(p_, sx0 + 1.0f, sy0 + kStrip - kFill - 1.0f, sx1 - 1.0f, sy0 + kStrip - 1.0f, 1.0f, strip.fill);
            DrawXpIcon(p_, sx0 + 32.7f, mid - 1.0f, 27.0f);
        }
        else DrawRankIcon(p_, strip.icon, strip.cell, sx0 + 32.7f, mid, 34.5f);
        float x = sx0 + 62.7f;
        p_.Text(fonts_.small, kStripText, x, mid, strip.name.c_str(),
                p_.Col(int(strip.colour >> 16 & 0xFF), int(strip.colour >> 8 & 0xFF), int(strip.colour & 0xFF)), 0.0f);
        x += p_.TextWidth(fonts_.small, kStripText, strip.name.c_str()) + 18.0f;
        p_.Text(fonts_.small, kStripText, x, mid, strip.count.c_str(), white, 0.0f);
        p_.Text(fonts_.small, kStripText, sx1 - 14.3f, mid, strip.label.c_str(), mode, 1.0f);
        stripTop += kStrip + kBoxGap;
    }
    // The text, in the middle of the card beside the picture.
    float y = middle - text * 0.5f - 0.8f;
    if (headed)
    {
        p_.Text(fonts_.small, kSmallSize, textX, y + kSmallSize * 0.5f, kicker, Orange(p_), 0.0f);
        y += kSmallSize + 8.0f;
    }
    if (titled)
    {
        // A long name shrinks to fit (to 70 % at most), then ends in "...".
        const float flag = person && !person->country.empty() ? 62.0f : 0.0f;
        const float full = p_.TextWidth(fonts_.name, kNameSize, title);
        const float size = full > wrap - flag ? kNameSize * std::max(0.7f, (wrap - flag) / full) : kNameSize;
        const std::string name = FitWidth(p_, fonts_.name, size, title, wrap - flag);
        const float mid = y + kNameSize * 0.5f;
        p_.Text(fonts_.name, size, textX, mid, name.c_str(), white, 0.0f);
        if (person) DrawCountry(p_, fonts_.small, textX + p_.TextWidth(fonts_.name, size, name.c_str()) + 20.0f, mid + 0.6f, 33.6f, *person);
        y += kNameSize;
    }
    for (std::size_t n = 0; n < lines.size(); ++n)
    {
        y += lineGap(n);
        if (look && look->line == n)
            p_.Title(fonts_.small, kTitleLine, textX, y, wrap, lines[n].c_str(), look->colour, look->glow);
        else
            p_.Wrapped(fonts_.small, kSmallSize, textX, y, wrap, lines[n].c_str(),
                       n == 0 && tone != Tone::Neutral ? ToneColour(p_, tone) : p_.Col(0xC0, 0xC6, 0xCA));
        y += heights[n];
    }
    if (games > 0)
    {
        // The series: the games won and lost, big, at the right; best of under it.
        const std::string score = std::to_string(won) + " \xE2\x80\x93 " + std::to_string(lost);
        p_.Text(fonts_.title, kTitleSize * 0.8f, x1 - 30.0f, middle - 14.0f, score.c_str(), white, 1.0f);
        const std::string of = texts::Count("menus.common.best_of", games);
        p_.Text(fonts_.small, kSmallSize * 0.92f, x1 - 30.0f, middle + 32.0f, of.c_str(), Orange(p_), 1.0f);
    }
}

namespace
{
// A box leaning right as the game's slanted ones (tags, banners, the clock):
// its top a quarter of its height right of its bottom; its upper half in
// `top`, the lower in `bottom`, an outline in `edge` (0: none).
void Slanted(const Painter& p, float x0, float y0, float x1, float y1, ImU32 top, ImU32 bottom, ImU32 edge)
{
    const float half = (y1 - y0) * 0.125f, mid = (y0 + y1) * 0.5f;
    if (edge)
    {
        constexpr float e = 2.5f;
        p.draw->AddQuadFilled(p.At(x0 + half - e, y0 - e), p.At(x1 + half + e, y0 - e), p.At(x1 - half + e, y1 + e),
                              p.At(x0 - half - e, y1 + e), edge);
    }
    p.draw->AddQuadFilled(p.At(x0 + half, y0), p.At(x1 + half, y0), p.At(x1, mid), p.At(x0, mid), top);
    p.draw->AddQuadFilled(p.At(x0, mid), p.At(x1, mid), p.At(x1 - half, y1), p.At(x0 - half, y1), bottom);
}

// A tag's or banner's colours in a tone: ready green, not now red, waiting
// dark, no answer grey.
struct TagLook
{
    ImU32 top, bottom, ink, edge;
};
TagLook TagColours(const Painter& p, Tone tone)
{
    switch (tone)
    {
    case Tone::Good: return {p.Col(124, 240, 166), p.Col(44, 154, 85), p.Col(6, 20, 11), p.Col(16, 18, 20)};
    case Tone::Bad: return {p.Col(255, 147, 132), p.Col(200, 57, 43), p.Col(26, 5, 3), p.Col(16, 18, 20)};
    case Tone::Busy: return {p.Col(255, 216, 86), p.Col(204, 140, 16), p.Col(12, 10, 6), p.Col(16, 18, 20)};
    case Tone::Party: return {p.Col(130, 200, 255), p.Col(40, 120, 200), p.Col(4, 12, 24), p.Col(16, 18, 20)};
    case Tone::Away: return {p.Col(42, 47, 49), p.Col(42, 47, 49), p.Col(185, 198, 202), p.Col(86, 102, 108)};
    default: return {p.Col(28, 36, 39), p.Col(28, 36, 39), p.Col(215, 226, 230), p.Col(86, 102, 108)};
    }
}

// The size of `text` at `size` that fits `width` (smaller only).
float FitSize(const Painter& p, ImFont* font, float size, float width, const char* text)
{
    const float full = p.TextWidth(font, size, text);
    return full > width && full > 0.0f ? size * width / full : size;
}
} // namespace

void List::ReadyHead(const Person* person, const char* kicker, const char* title, const char* line,
                     const char* clock_label, const char* clock, float left)
{
    constexpr float kHeight = 118.0f, kClockRoom = 200.0f;
    const Slot slot = Place(kHeight, false);
    const float x0 = rows_.x0, x1 = rows_.x1, top = slot.top, bottom = slot.bottom;
    // As a card, the game's orange along its top.
    p_.Gradient(x0, top, x1, bottom, p_.Col(30, 40, 46, 225), p_.Col(10, 14, 16, 225));
    p_.Rect(x0, top, x1, top + 4, Orange(p_, 200));
    if (person) DrawPerson(p_, fonts_.plate, x0 + 62.0f, top + 55.0f, 37.0f, *person);
    const bool timed = clock && *clock;
    const float textX = person ? x0 + 122.0f : x0 + 26.0f, room = x1 - (timed ? kClockRoom : 26.0f) - textX;
    if (kicker && *kicker)
        p_.Text(fonts_.small, FitSize(p_, fonts_.small, kSmallSize * 0.85f, room, kicker), textX, top + 25.0f, kicker,
                Orange(p_), 0.0f);
    if (title && *title)
        p_.Text(fonts_.plate, FitSize(p_, fonts_.plate, kPlateSize * 0.72f, room, title), textX, top + 58.0f, title,
                p_.Col(250, 250, 250), 0.0f);
    if (line && *line)
        p_.Text(fonts_.small, FitSize(p_, fonts_.small, kSmallSize * 0.8f, room, line), textX, top + 89.0f, line,
                p_.Col(220, 228, 232), 0.0f);
    if (timed)
    {
        // The time left in gold in a dark slanted box, what it is above it.
        const float bx1 = x1 - 28.0f, bx0 = bx1 - 136.0f, by0 = top + 42.0f, by1 = top + 92.0f;
        if (clock_label && *clock_label)
            p_.Text(fonts_.small, kSmallSize * 0.7f, (bx0 + bx1) * 0.5f, top + 24.0f, clock_label,
                    p_.Col(169, 189, 196), 0.5f);
        const ImU32 box = p_.Col(16, 18, 18);
        Slanted(p_, bx0, by0, bx1, by1, box, box, p_.Col(6, 6, 6));
        p_.Text(fonts_.title, kTitleSize * 0.58f, (bx0 + bx1) * 0.5f, (by0 + by1) * 0.5f, clock,
                p_.Col(255, 216, 86), 0.5f);
    }
    // Along its bottom, the part of its time left: gold segments on dark.
    const float by0 = bottom - 9.0f, by1 = bottom;
    const ImU32 dark = p_.Col(16, 18, 18);
    p_.Rect(x0, by0, x1, by1, dark);
    const float fill = x0 + (x1 - x0) * std::clamp(left, 0.0f, 1.0f);
    if (fill > x0 + 1.0f) p_.Gradient(x0, by0, fill, by1, p_.Col(255, 229, 138), p_.Col(217, 154, 24));
    for (float gx = x0 + 24.0f; gx < fill; gx += 28.0f)
        p_.draw->AddQuadFilled(p_.At(gx + 1.5f, by0), p_.At(gx + 5.5f, by0), p_.At(gx + 3.0f, by1),
                               p_.At(gx - 1.0f, by1), dark);
}

void List::ReadyRow(const Person* person, const char* name, const char* note, const char* tag, Tone tone, bool you,
                    bool top)
{
    constexpr float kHeight = 50.0f;
    const Slot slot = Place(kHeight, false);
    const float x0 = rows_.x0, x1 = rows_.x1, y0 = slot.top, y1 = slot.bottom, mid = (y0 + y1) * 0.5f;
    p_.Gradient(x0, y0, x1, y1, p_.Col(27, 42, 48, 230), p_.Col(8, 12, 14, 230));
    // The side's colour at its left: the starter's blue, the other red.
    p_.Rect(x0, y0, x0 + 7.0f, y1, top ? p_.Col(58, 160, 224) : p_.Col(224, 72, 58));
    if (you) p_.Frame(x0 + 1.0f, y0 + 1.0f, x1 - 1.0f, y1 - 1.0f, p_.Col(130, 226, 255, 210), 0.0f, 2.5f);
    // Its tag first: the name gets the room before it.
    float tagX0 = x1 - 18.0f;
    if (tag && *tag)
    {
        const TagLook look = TagColours(p_, tone);
        const float size = kSmallSize * 0.76f, width = p_.TextWidth(fonts_.small, size, tag) + 32.0f;
        const float tx1 = x1 - 20.0f;
        tagX0 = tx1 - width;
        Slanted(p_, tagX0, mid - 14.0f, tx1, mid + 14.0f, look.top, look.bottom, look.edge);
        p_.Text(fonts_.small, size, (tagX0 + tx1) * 0.5f, mid, tag, look.ink, 0.5f, false);
    }
    float x = x0 + 24.0f;
    if (person)
    {
        DrawPerson(p_, fonts_.small, x + 18.0f, mid, 18.0f, *person);
        x += 50.0f;
    }
    const float size = FitSize(p_, fonts_.name, kRowSize * 0.78f, std::max(60.0f, tagX0 - 24.0f - x), name);
    p_.Text(fonts_.name, size, x, mid, name, p_.Col(255, 255, 255), 0.0f);
    x += p_.TextWidth(fonts_.name, size, name);
    if (person)
    {
        const float flag = DrawCountry(p_, fonts_.small, x + 12.0f, mid, size * overlay::kFlagHeightPerNameSize, *person);
        if (flag > 0.0f) x += 12.0f + flag;
    }
    if (note && *note && x + 14.0f < tagX0 - 20.0f)
        p_.Text(fonts_.small, FitSize(p_, fonts_.small, kSmallSize * 0.7f, tagX0 - 34.0f - x, note), x + 14.0f,
                mid + 2.0f, note, p_.Col(159, 180, 188), 0.0f);
}

void List::Versus(const char* text)
{
    const Slot slot = Place(26.0f, false);
    const float mid = (slot.top + slot.bottom) * 0.5f, cx = (rows_.x0 + rows_.x1) * 0.5f;
    const float size = kSmallSize * 0.95f, half = p_.TextWidth(fonts_.plate, size, text) * 0.5f + 26.0f;
    const ImU32 line = p_.Col(11, 17, 20), light = p_.Col(255, 255, 255, 30);
    p_.Rect(rows_.x0, mid - 1.5f, cx - half - 12.0f, mid + 1.5f, line);
    p_.Rect(cx + half + 12.0f, mid - 1.5f, rows_.x1, mid + 1.5f, line);
    p_.Rect(rows_.x0, mid + 1.5f, cx - half - 12.0f, mid + 2.5f, light);
    p_.Rect(cx + half + 12.0f, mid + 1.5f, rows_.x1, mid + 2.5f, light);
    const ImU32 box = p_.Col(16, 18, 18);
    Slanted(p_, cx - half, mid - 13.0f, cx + half, mid + 13.0f, box, box, p_.Col(6, 6, 6));
    p_.Text(fonts_.plate, size, cx, mid, text, p_.Col(255, 216, 86), 0.5f);
}

int List::PlatePair(const char* first, const char* second)
{
    if (!second || !*second) return Plate(first) ? 1 : 0;
    // The item before them ends here (what comes into view above either).
    const float before = litableEnd_;
    Slot slot = Place(kPlateHeight, true);
    const int one = slot.index, two = index_++;
    if (state_.reveal && state_.lit == two)
    {
        // The second shares the row: in view as the first would be.
        state_.lit_top = slot.top - rows_.top + state_.scroll;
        state_.lit_bottom = state_.lit_top + kPlateHeight;
        litAbove_ = one == 0 ? 0.0f : before;
        litPlaced_ = true;
    }
    // Left and right go between them.
    if (state_.lit == one && in_.right)
    {
        state_.lit = two;
        Play(Sound::Hover);
    }
    else if (state_.lit == two && in_.left)
    {
        state_.lit = one;
        Play(Sound::Hover);
    }
    const float cx = (rows_.x0 + rows_.x1) * 0.5f, gap = 18.0f;
    const float half = ((rows_.x1 - rows_.x0) * 0.5f - 30.0f - gap * 0.5f) * 0.5f;
    const ImVec2 at = p_.ToDesign(in_.pointer);
    const bool overOne = slot.hovered && at.x < cx, overTwo = slot.hovered && at.x >= cx;
    if (overOne || overTwo)
    {
        pointerOver_ = true;
        const int want = overOne ? one : two;
        if ((in_.pointer_moved || in_.click) && state_.lit != want)
        {
            state_.lit = want;
            if (state_.entered) Play(Sound::Hover);
        }
    }
    const bool litOne = state_.lit == one, litTwo = state_.lit == two;
    const float mid = (slot.top + slot.bottom) * 0.5f - 3.0f;
    PlateAt(p_, fonts_.plate, cx - gap * 0.5f - half, half, mid, first, litOne, false, kPlateSize * kListPlate);
    PlateAt(p_, fonts_.plate, cx + gap * 0.5f + half, half, mid, second, litTwo, false, kPlateSize * kListPlate);
    const int pressed = (litOne && in_.accept) || (overOne && in_.click) ? 1
                      : (litTwo && in_.accept) || (overTwo && in_.click) ? 2
                                                                           : 0;
    if (pressed) Play(Sound::Select);
    return pressed;
}

void List::Banner(const char* text, Tone tone)
{
    const Slot slot = Place(kPlateHeight * 0.7f, false);
    const TagLook look = TagColours(p_, tone);
    Slanted(p_, rows_.x0 + 24.0f, slot.top + 4.0f, rows_.x1 - 24.0f, slot.bottom - 4.0f, look.top, look.bottom,
            look.edge);
    const float width = rows_.x1 - rows_.x0 - 90.0f;
    p_.Text(fonts_.plate, FitSize(p_, fonts_.plate, kPlateSize * 0.66f, width, text), (rows_.x0 + rows_.x1) * 0.5f,
            (slot.top + slot.bottom) * 0.5f, text, look.ink, 0.5f, false);
}

namespace
{
// Ten rows fill the screen under the header: with the gap, 69.1 pixels each.
constexpr float kBoardRowHeight = 61.6f, kBoardRowGap = 7.5f;

// A leaderboard row's columns in a bar from x0 to x1, centred on `mid`.
void BoardColumns(const Painter& p, const Fonts& fonts, float x0, float x1, float mid, const BoardEntry& entry)
{
    constexpr float kSize = kRowSize * 1.09f;
    const std::string place = entry.place > 0 ? std::to_string(entry.place) : std::string("-");
    const ImU32 white = p.Col(250, 250, 250);
    p.Text(fonts.name, kSize, x0 + 92.0f, mid, place.c_str(),
           entry.place == 1 ? p.Col(248, 196, 0) : entry.place == 2 ? p.Col(167, 198, 235)
               : entry.place == 3                                   ? p.Col(221, 111, 32)
                                                                    : white,
           1.0f);
    const float x = x0 + 118.0f, right = x1 - 24.0f;
    // A long name ends before the rank's icon (the record's line).
    const float room = x1 - (entry.record.empty() || entry.rank_cell >= 0 ? 205.0f : 400.0f) - x;
    const float full = p.TextWidth(fonts.name, kSize, entry.name.c_str());
    const float size = full > room ? kSize * std::max(room / full, 0.6f) : kSize;
    p.Text(fonts.name, size, x, mid, entry.name.c_str(), white, 0.0f);
    if (entry.person)
        DrawCountry(p, fonts.small, x + std::min(full, room) + kSize * overlay::kFlagGapPerNameSize, mid,
                    kSize * overlay::kFlagHeightPerNameSize, *entry.person);
    if (entry.rank_cell >= 0 && entry.ranks) DrawRankIcon(p, entry.ranks, entry.rank_cell, x1 - 161.5f, mid, 43.5f);
    else if (!entry.record.empty())
        p.Text(fonts.small, kSmallSize * 0.92f, x1 - 190.0f, mid, entry.record.c_str(), p.Col(200, 210, 214), 1.0f);
    p.Text(fonts.row, kRowSize, right, mid, entry.points.c_str(), Orange(p), 1.0f);
}
} // namespace

void List::BoardRow(const BoardEntry& entry)
{
    Slot slot = Place(kBoardRowHeight, true, false);
    y_ += kBoardRowGap - kGap;
    LightUnderPointer(slot);
    Bar(p_, rows_.x0, slot.top, rows_.x1, slot.bottom, entry.you || slot.lit, slot.lit);
    if (entry.you) p_.Rect(rows_.x0, slot.top, rows_.x0 + 7, slot.bottom, p_.Col(255, 200, 60), 2.0f);
    BoardColumns(p_, fonts_, rows_.x0, rows_.x1, (slot.top + slot.bottom) * 0.5f, entry);
}

void List::OwnBoardRow(BoardEntry entry)
{
    state_.own = std::move(entry);
    state_.own_x0 = rows_.x0;
    state_.own_x1 = rows_.x1;
}

void DrawBoardFooter(const Painter& p, const Fonts& fonts, float half_width, float x0, float x1,
                     const BoardEntry& entry, const char* back)
{
    // BACK as DrawFooter has it, with room for the hand beside it; the row
    // as long as the list's (beside the LEADERBOARD's categories), its
    // columns under theirs.
    const float word = -half_width + 40.0f + 38.0f + p.TextWidth(fonts.plate, kPlateSize * 0.86f, back);
    const float left = std::max(x0, word + 24.0f);
    constexpr float kMid = kFooterY - 3.2f, kHalf = kBoardRowHeight * 0.5f;
    Bar(p, left, kMid - kHalf, x1, kMid + kHalf, false, false);
    BoardColumns(p, fonts, left, x1, kMid, entry);
}

namespace
{
// A set's card: its two entrants (name, score), the winner bright, the
// player in gold; a green edge while it is played, the game's orange around
// the player's next one.
void BracketCard(const Painter& p, const Fonts& fonts, float x, float y, const BracketSet& set, bool picked, bool lit)
{
    const float w = kBracketCardWidth, h = kBracketCardHeight, mid = y + h * 0.5f;
    p.Gradient(x, y, x + w, y + h, p.Col(24, 32, 38, 230), p.Col(8, 11, 13, 230));
    p.Rect(x, mid - 1, x + w, mid + 1, p.Col(255, 255, 255, 22));
    if (set.state == BracketSetState::Going) p.Rect(x, y, x + 6, y + h, p.Col(140, 228, 110), 2.0f);
    if (set.yours) p.Frame(x - 3, y - 3, x + w + 3, y + h + 3, Orange(p), 6.0f, 2.5f);
    if (picked || lit)
        p.Frame(x - 1, y - 1, x + w + 1, y + h + 1, p.Col(246, 248, 250, picked ? 230 : 120), 4.0f, 2.0f);
    const float size = kSmallSize * 0.9f;
    for (int n = 0; n < 2; ++n)
    {
        const BracketEntrant& entrant = set.slots[n];
        const float row = y + h * (n == 0 ? 0.25f : 0.75f);
        const bool lost = set.state == BracketSetState::Done && !entrant.winner;
        const ImU32 ink = entrant.name.empty() ? p.Col(130, 140, 146)
            : entrant.you ? p.Col(255, 214, 80)
            : lost ? p.Col(150, 160, 166) : p.Col(246, 248, 250);
        p.draw->PushClipRect(p.At(x, y), p.At(x + w - 52.0f, y + h), true);
        p.Text(fonts.small, size, x + 16.0f, row, entrant.name.empty() ? "\xE2\x80\x94" : entrant.name.c_str(), ink, 0.0f);
        p.draw->PopClipRect();
        if (!entrant.score.empty())
            p.Text(fonts.small, size, x + w - 16.0f, row, entrant.score.c_str(),
                   entrant.winner ? Orange(p) : p.Col(200, 210, 214), 1.0f);
    }
}
} // namespace

std::optional<std::size_t> List::Bracket(const std::vector<BracketSet>& sets, const std::string& picked,
                                         const char* winners, const char* losers)
{
    const BracketLayout layout = LayOutBracket(sets);
    const float view = rows_.x1 - rows_.x0, most = std::max(0.0f, layout.width - view);
    const float band = most > 0.0f ? kArrowSize + 16.0f : 0.0f; // the arrow buttons' row
    const float contentTop = y_;
    // Room under the last cards for the edge around the player's set.
    constexpr float kEdge = 8.0f;
    Slot slot = Place(layout.height + band + kEdge, false, false);
    const float step = kBracketCardWidth + kBracketColumnGap;
    // The player's set into view, once.
    if (!state_.entered)
        if (const BracketCell* yours = YourBracketCell(layout, sets))
        {
            state_.target_x = state_.scroll_x = std::clamp(yours->x - (view - kBracketCardWidth) * 0.5f, 0.0f, most);
            state_.target = std::max(0.0f, contentTop + band + yours->y - 120.0f);
        }
    // Sideways: left and right, the arrows, the hand's drag.
    const ImVec2 at = p_.ToDesign(in_.pointer);
    const bool over = in_.pointer_shown && Inside(at, rows_.x0, std::max(slot.top, rows_.top), rows_.x1,
                                                  std::min(slot.bottom, listBottom_));
    const float before = state_.target_x;
    // The card under the hand of a set with games: pressed, it lists them.
    std::optional<std::size_t> under;
    for (const auto& cell : layout.cells)
    {
        const float x = rows_.x0 - state_.scroll_x + cell.x, y = slot.top + band + cell.y;
        if (over && !sets[cell.set].games.empty()
            && Inside(at, x, y, x + kBracketCardWidth, y + kBracketCardHeight))
            under = cell.set;
    }
    std::optional<std::size_t> pressed;
    if (under && in_.click && !state_.dragging_x)
    {
        pressed = under;
        Play(Sound::Select);
    }
    if (most > 0.0f)
    {
        if (in_.left) state_.target_x -= step;
        if (in_.right) state_.target_x += step;
        const float arrowY = slot.top + 4.0f, rightX = rows_.x1 - kArrowSize, leftX = rightX - kArrowSize - 12.0f;
        const bool leftOn = state_.target_x > 0.5f, rightOn = state_.target_x < most - 0.5f;
        const bool overLeft = over && leftOn && Inside(at, leftX, arrowY, leftX + kArrowSize, arrowY + kArrowSize);
        const bool overRight =
            over && rightOn && Inside(at, rightX, arrowY, rightX + kArrowSize, arrowY + kArrowSize);
        ArrowSquare(p_, leftX, arrowY, kArrowSize, 0, leftOn, overLeft);
        ArrowSquare(p_, rightX, arrowY, kArrowSize, 1, rightOn, overRight);
        if (overLeft && in_.click) state_.target_x -= step;
        else if (overRight && in_.click) state_.target_x += step;
        else if (over && in_.click && !pressed)
        {
            state_.dragging_x = true;
            state_.drag_x = at.x + state_.target_x;
        }
    }
    if (!in_.held) state_.dragging_x = false;
    if (state_.dragging_x)
    {
        state_.target_x = std::clamp(state_.drag_x - at.x, 0.0f, most);
        state_.scroll_x = state_.target_x;
    }
    state_.target_x = std::clamp(state_.target_x, 0.0f, most);
    if (!state_.dragging_x && std::abs(state_.target_x - before) > 0.5f) Play(Sound::Hover);
    Ease(state_.scroll_x, state_.target_x);
    if (over) pointerOver_ = true;

    const float ox = rows_.x0 - state_.scroll_x, oy = slot.top + band;
    // The sections' titles stay at the left, as the captions.
    auto title = [&](float y, const char* text) {
        if (text && *text) CaptionAt(oy + y + 18.0f, text);
    };
    title(0.0f, winners);
    if (layout.losers_top >= 0.0f) title(layout.losers_top, losers);
    p_.draw->PushClipRect(p_.At(rows_.x0 - 8.0f, slot.top), p_.At(rows_.x1 + 8.0f, slot.bottom), true);
    for (const auto& column : layout.columns)
        p_.Text(fonts_.small, kSmallSize * 0.8f, ox + column.x, oy + column.y, column.caption.c_str(),
                p_.Col(200, 210, 214, 220));
    // The lines: from the sets an entrant comes from (in the same section)
    // to its set, as the game's own brackets draw them.
    std::map<std::string, const BracketCell*> byId;
    for (const auto& cell : layout.cells) byId[sets[cell.set].id] = &cell;
    const ImU32 line = p_.Col(170, 186, 194, 150);
    for (const auto& cell : layout.cells)
        for (const auto& prereq : sets[cell.set].prereq)
        {
            const auto it = byId.find(prereq);
            if (prereq.empty() || it == byId.end() || it->second->losers != cell.losers) continue;
            const BracketCell& from = *it->second;
            const float x0 = ox + from.x + kBracketCardWidth, y0 = oy + from.y + kBracketCardHeight * 0.5f;
            const float x1 = ox + cell.x, y1 = oy + cell.y + kBracketCardHeight * 0.5f, xm = (x0 + x1) * 0.5f;
            p_.Rect(x0, y0 - 1.0f, xm, y0 + 1.0f, line);
            p_.Rect(xm - 1.0f, std::min(y0, y1) - 1.0f, xm + 1.0f, std::max(y0, y1) + 1.0f, line);
            p_.Rect(xm, y1 - 1.0f, x1, y1 + 1.0f, line);
        }
    for (const auto& cell : layout.cells)
    {
        const BracketSet& set = sets[cell.set];
        BracketCard(p_, fonts_, ox + cell.x, oy + cell.y, set, !set.games.empty() && set.id == picked,
                    under == cell.set);
    }
    p_.draw->PopClipRect();
    return pressed;
}

std::optional<int> List::Cycle(const char* label, const char* value, const char* about, bool ticked)
{
    const Slot drawn = ValueRow(label, about);
    const Slot& slot = drawn;
    const bool lit = slot.lit;
    // The value between the game's arrow buttons, at the right.
    const float width = 380.0f, right = rows_.x1 - 22.0f;
    const float rightArrow = right - kArrowSize, leftArrow = right - width;
    int step = 0;
    if (Arrow(drawn, leftArrow, false, true)) step = -1;
    if (Arrow(drawn, rightArrow, true, true)) step = 1;
    // Ticked: the value and the badge after it, centred together.
    const float centre = (leftArrow + kArrowSize + rightArrow) * 0.5f, middle = (slot.top + slot.bottom) * 0.5f;
    const float badge = ticked ? kBadgeRoom : 0.0f;
    // A long value shrinks to fit between the arrows (to 70 % at most); one
    // longer still keeps its start and ends in "...".
    const float room = rightArrow - (leftArrow + kArrowSize) - 16.0f;
    const float full = p_.TextWidth(fonts_.small, kSmallSize, value) + badge;
    const float size = full > room ? kSmallSize * std::max(0.7f, room / full) : kSmallSize;
    const std::string shown = FitWidth(p_, fonts_.small, size, value, room - badge);
    p_.draw->PushClipRect(p_.At(leftArrow + kArrowSize + 4.0f, slot.top), p_.At(rightArrow - 4.0f, slot.bottom), true);
    p_.Text(fonts_.small, size, centre - badge * 0.5f, middle, shown.c_str(), Orange(p_));
    p_.draw->PopClipRect();
    if (ticked)
        VerifiedBadge(p_, centre + p_.TextWidth(fonts_.small, size, shown.c_str()) * 0.5f + badge * 0.5f - kBadgeRadius,
                      middle);
    if (lit && in_.left) step = -1;
    if (lit && (in_.right || in_.accept)) step = 1;
    if (step == 0) return std::nullopt;
    Play(Sound::Switch);
    return step;
}
} // namespace mscharged::ui
