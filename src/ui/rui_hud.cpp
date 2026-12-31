#include "ui/rui_hud.h"

#include "imgui_internal.h"
#include "ui/rui_kit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace mscharged::ui
{
namespace
{
// The mock-up's measures, in design pixels of a 1080-row picture. The bar:
// its top below the picture's, its height; x from its middle, y from its top.
constexpr float kTop = 8.0f, kHeight = 56.0f;
// Each side's parts from the middle out (their inner edges; away's mirror
// home's): the middle (the clock) up to kScoreIn, the score, the name, the
// captain, then two item slots with a gap before each.
constexpr float kScoreIn = 108.0f, kScoreOut = 192.0f;
constexpr float kNameOut = 544.0f, kHeadOut = 600.0f;
constexpr float kSlotGap = 8.0f, kSlotWidth = 56.0f;
constexpr float kHalfWidth = kHeadOut + 2 * (kSlotGap + kSlotWidth); // 728
// The slanted bar's cuts: 15.4 pixels across its height, their upper ends
// outwards; the parts keep their widths at half its height.
constexpr float kLean = 15.4f / kHeight;
// The bar over a name, the set's lamps (from the score out), the name 16
// beside the score.
constexpr float kBarHeight = 4.0f;
constexpr float kLampTop = 45.0f, kLampTopSlanted = 44.0f, kLampBottom = 50.0f;
constexpr float kLampWidth = 28.0f, kLampGap = 6.0f, kLampInset = 16.0f;
constexpr float kNameInset = 16.0f, kNameRoom = 320.0f;
constexpr float kNameLeast = 0.6f; // a long name gets smaller down to this, then is cut
// The captain's portrait fills its box (black behind it); an item's picture
// in its slot, and a running super ability's tank under it, a black pixel
// between them.
constexpr float kHeadPicture = 56.0f;
constexpr float kItemPicture = 46.0f, kItemPictureTop = 5.0f;
constexpr float kTankTop = kHeight + 1.0f, kTankBottom = kTankTop + 8.0f;

// Texts: Arial Bold, a size in ems (a font's whole line is 1.117 of it), the
// black outline's width and the baseline below the bar's top.
constexpr float kLineEm = 1.117f;
struct TextLook
{
    float em, outline, baseline;
};
constexpr TextLook kScoreText{46.0f, 3.6f, 44.0f};
constexpr TextLook kClockText{36.0f, 2.8f, 41.0f}; // the goals, the time, its last 30 seconds
constexpr TextLook kWordsText{24.0f, 1.9f, 37.0f}; // SUDDEN DEATH
constexpr TextLook kNameText{30.0f, 2.3f, 35.0f};  // in a Bo1 (no lamps) at 40
constexpr float kNameBaselineNoLamps = 40.0f;
constexpr TextLook kCountText{22.0f, 2.2f, 52.0f}; // 2 from the slot's right edge
constexpr float kCountInset = 2.0f;

// A colour 0xRRGGBB.
using Rgb = std::uint32_t;
constexpr Rgb kRed = 0xFF4D4D;
constexpr Rgb kLampOff = 0x05080A;
constexpr int kDarkAlpha = 240;       // the dark boxes': 94 %
constexpr int kLampOffEdgeAlpha = 92; // white at 36 %
// A box's fade top to bottom, by height in it: `top` from 0 to 4, `mid` at
// 31, `bottom` at 56.
struct Fade
{
    Rgb top, mid, bottom;
};
constexpr Fade kHomeScore{0xFE8D4D, 0xE0661A, 0x4A1E04};
constexpr Fade kAwayScore{0x8DD1F8, 0x4BA6DE, 0x0F3349};
// From a colour to another straight down (its middle stop on the way).
Fade Straight(Rgb top, Rgb bottom)
{
    const auto at = [&](int shift) {
        const int t = int((top >> shift) & 0xFF), b = int((bottom >> shift) & 0xFF);
        return Rgb(t + (b - t) * 27 / 52) << shift;
    };
    return {top, at(16) | at(8) | at(0), bottom};
}
const Fade kDark = Straight(0x1C272D, 0x0A1012); // the names, the middle, the items
// A captain's score: its colour at the top, a quarter of it at the bottom.
Fade CaptainFade(Rgb top)
{
    const auto quarter = [&](int shift) { return Rgb((((top >> shift) & 0xFF) + 2) / 4) << shift; };
    return Straight(top, quarter(16) | quarter(8) | quarter(0));
}

// The captains' colours by eTeamID (Mario, Bowser, Daisy, Donkey Kong,
// Luigi, Peach, Waluigi, Wario, Yoshi, Bowser Jr., Diddy Kong, Petey): their
// kit's and their away kit's (0: the port makes it, its colour from the game).
constexpr std::array<std::pair<Rgb, Rgb>, 12> kCaptains = {{
    {0xED0012, 0},        {0xE6431A, 0xFFF100}, {0xDD6B08, 0x59C6A7}, {0xE9C435, 0x8B00CF},
    {0x2B7117, 0},        {0xE3578C, 0x5DB9FF}, {0x501592, 0},        {0xFFCB05, 0},
    {0x34A631, 0xF75D05}, {0xE6431A, 0xFFF100}, {0xFFA800, 0x9000D5}, {0xE32616, 0xFFF100},
}};

// Both sides' score fades (their tops the bars' and lamps' colour): orange
// and blue, or the captains' colours with the away kit's where the game
// dresses a team in it; the same colour twice (no away kit): away blue.
std::array<Fade, 2> SideFades(const HudModel& hud)
{
    if (!hud.captain_colours) return {kHomeScore, kAwayScore};
    std::array<Rgb, 2> tops{};
    for (int n = 0; n < 2; ++n) {
        const HudSide& side = n == 0 ? hud.home : hud.away;
        if (side.captain < 0 || side.captain >= int(kCaptains.size())) return {kHomeScore, kAwayScore};
        const auto [kit, away] = kCaptains[std::size_t(side.captain)];
        tops[std::size_t(n)] = !side.away_kit ? kit : away ? away : side.made_away_colour ? side.made_away_colour : kit;
    }
    return {CaptainFade(tops[0]), tops[0] == tops[1] ? kAwayScore : CaptainFade(tops[1])};
}

struct Bar
{
    Painter p;
    float lean = 0.0f; // kLean slanted, 0 straight

    ImU32 Col(Rgb c, int alpha = 255) const
    {
        return p.Col(int(c >> 16) & 0xFF, int(c >> 8) & 0xFF, int(c) & 0xFF, alpha);
    }
    // A point of the bar on the screen: a cut through (x, y) leans with its
    // side (the middle's edges are its sides' cuts).
    ImVec2 At(float x, float y) const
    {
        const float out = x > 0.0f ? 1.0f : x < 0.0f ? -1.0f : 0.0f;
        return p.At(x + out * (kHeight * 0.5f - y) * lean, kTop + y);
    }
    // The box between the cuts at x0 < x1, from y0 down to y1: its corners
    // top left, top right, bottom right, bottom left.
    std::array<ImVec2, 4> Box(float x0, float x1, float y0, float y1) const
    {
        return {At(x0, y0), At(x1, y0), At(x1, y1), At(x0, y1)};
    }
    void Fill(float x0, float x1, float y0, float y1, ImU32 top) const { Fill(x0, x1, y0, y1, top, top); }
    void Fill(float x0, float x1, float y0, float y1, ImU32 top, ImU32 bottom) const
    {
        const auto q = Box(x0, x1, y0, y1);
        const int first = p.draw->VtxBuffer.Size;
        p.draw->AddQuadFilled(q[0], q[1], q[2], q[3], top);
        if (top != bottom)
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(p.draw, first, p.draw->VtxBuffer.Size, {0, q[0].y},
                                                          {0, q[2].y}, top, bottom);
    }
    // A box in a fade over the bar's height.
    void Faded(float x0, float x1, const Fade& fade, int alpha = 255) const
    {
        Fill(x0, x1, 0.0f, kBarHeight, Col(fade.top, alpha));
        Fill(x0, x1, kBarHeight, 31.0f, Col(fade.top, alpha), Col(fade.mid, alpha));
        Fill(x0, x1, 31.0f, kHeight, Col(fade.mid, alpha), Col(fade.bottom, alpha));
    }
    // Text upright: its anchor at x (`align` 0 left, 0.5 centred, 1 right),
    // its baseline below the bar's top (the look's, or `baseline`); wider
    // than `room` it gets smaller until it fits, the outline with it.
    void Text(ImFont* font, const TextLook& look, float x, const char* text, ImU32 fill, float align, float room,
              float baseline = -1.0f) const
    {
        if (!font) return;
        if (baseline < 0.0f) baseline = look.baseline;
        float size = look.em * kLineEm;
        const float wide = p.TextWidth(font, size, text);
        if (wide > room) size *= room / wide;
        Painter q = p;
        q.outline = look.outline / (look.em * kLineEm);
        const float ascent = font->FontSize > 0.0f ? font->Ascent / font->FontSize : 0.0f;
        q.Text(font, size, x, kTop + baseline - ascent * size + size * 0.5f, text, fill, align);
    }
};

// A picture `size` wide and tall, its top middle at (x, top) (design pixels
// from the bar's top middle), mirrored when asked, inside the box `clip`
// (its corners in order): the square cut to the box, the picture where it
// was.
void Picture(const Bar& bar, ImTextureID texture, float x, float top, float size, bool mirrored,
             const std::array<ImVec2, 4>& clip, ImU32 tint)
{
    const ImVec2 a = bar.p.At(x - size * 0.5f, kTop + top), b = bar.p.At(x + size * 0.5f, kTop + top + size);
    if (b.x - a.x < 1.0f || b.y - a.y < 1.0f) return;
    // The square, cut by each of the box's edges (Sutherland-Hodgman).
    ImVec2 poly[16] = {a, {b.x, a.y}, b, {a.x, b.y}};
    int count = 4;
    ImVec2 centre{0, 0};
    for (const ImVec2& v : clip) centre = {centre.x + v.x * 0.25f, centre.y + v.y * 0.25f};
    for (std::size_t e = 0; e < 4 && count > 0; ++e) {
        const ImVec2 p0 = clip[e], p1 = clip[(e + 1) % 4];
        const auto side = [&](ImVec2 v) { return (p1.x - p0.x) * (v.y - p0.y) - (p1.y - p0.y) * (v.x - p0.x); };
        const float inside = side(centre) >= 0.0f ? 1.0f : -1.0f;
        ImVec2 out[16];
        int kept = 0;
        for (int n = 0; n < count && kept < 15; ++n) {
            const ImVec2 u = poly[n], v = poly[(n + 1) % count];
            const float su = side(u) * inside, sv = side(v) * inside;
            if (su >= 0.0f) out[kept++] = u;
            if ((su >= 0.0f) != (sv >= 0.0f)) {
                const float t = su / (su - sv);
                out[kept++] = {u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t};
            }
        }
        std::copy(out, out + kept, poly);
        count = kept;
    }
    if (count < 3) return;
    const auto uv = [&](ImVec2 v) {
        float u = (v.x - a.x) / (b.x - a.x);
        if (mirrored) u = 1.0f - u;
        return ImVec2{u, (v.y - a.y) / (b.y - a.y)};
    };
    ImDrawList* draw = bar.p.draw;
    draw->PushTextureID(texture);
    draw->PrimReserve((count - 2) * 3, count);
    const auto base = ImDrawIdx(draw->_VtxCurrentIdx);
    for (int n = 0; n < count; ++n) draw->PrimWriteVtx(poly[n], uv(poly[n]), tint);
    for (int n = 1; n + 1 < count; ++n) {
        draw->PrimWriteIdx(base);
        draw->PrimWriteIdx(ImDrawIdx(base + n));
        draw->PrimWriteIdx(ImDrawIdx(base + n + 1));
    }
    draw->PopTextureID();
}

// A name that fits its room at kNameLeast of its size: a longer one is cut,
// of two players' ("A & B") each to its part of the room.
std::string FitName(const Bar& bar, ImFont* font, const std::string& name)
{
    const float size = kNameText.em * kLineEm * kNameLeast;
    const auto width = [&](const std::string& text) { return bar.p.TextWidth(font, size, text.c_str()); };
    if (!font || width(name) <= kNameRoom) return name;
    const std::string both = " & ";
    const auto at = name.find(both);
    if (at == std::string::npos) return FitWidth(bar.p, font, size, name.c_str(), kNameRoom);
    const std::string first = name.substr(0, at), second = name.substr(at + both.size());
    // (A short one leaves the other its rest.)
    const float room = kNameRoom - width(both), half = room * 0.5f;
    const float one = width(first), two = width(second);
    return FitWidth(bar.p, font, size, first.c_str(), one <= half ? half : std::max(half, room - two)) + both
         + FitWidth(bar.p, font, size, second.c_str(), two <= half ? half : std::max(half, room - one));
}

void DrawSide(const Bar& bar, const HudFonts& fonts, const HudSide& side, int dir, const Fade& fade, int needed,
              float pop)
{
    const bool home = dir < 0;
    const float d = float(dir);
    // A part between distances from the middle, as x0 < x1 on the screen.
    const auto span = [&](float inner, float outer) {
        return home ? std::pair{-outer, -inner} : std::pair{inner, outer};
    };
    const ImU32 white = bar.Col(0xFFFFFF);

    // The name's box under its bar, the bar running into the score's top.
    {
        const auto [x0, x1] = span(kScoreOut, kNameOut);
        bar.Faded(x0, x1, kDark, kDarkAlpha);
        bar.Fill(x0, x1, 0.0f, kBarHeight, bar.Col(fade.top));
    }
    // The score.
    {
        const auto [x0, x1] = span(kScoreIn, kScoreOut);
        bar.Faded(x0, x1, fade);
        char score[16];
        std::snprintf(score, sizeof score, "%d", side.score);
        bar.Text(fonts.number, kScoreText, d * (kScoreIn + kScoreOut) * 0.5f, score, white, 0.5f,
                 kScoreOut - kScoreIn - 8.0f);
    }
    // The name, 16 beside the score; one wider than 320 smaller until it fits.
    bar.Text(fonts.name, kNameText, d * (kScoreOut + kNameInset), FitName(bar, fonts.name, side.name).c_str(), white, home ? 1.0f : 0.0f,
             kNameRoom, needed > 0 ? kNameText.baseline : kNameBaselineNoLamps);
    // The set's lamps, lit from the score out. The slanted ones are a pixel
    // taller and lean about their own middle, which stays 16 beside the score.
    const float lampTop = bar.lean > 0.0f ? kLampTopSlanted : kLampTop;
    const float lampShift = ((lampTop + kLampBottom) * 0.5f - kHeight * 0.5f) * bar.lean;
    for (int n = 0; n < needed; ++n) {
        const float inner = kScoreOut + kLampInset + lampShift + n * (kLampWidth + kLampGap);
        const auto [x0, x1] = span(inner, inner + kLampWidth);
        if (n < side.wins) {
            bar.Fill(x0, x1, lampTop, kLampBottom, bar.Col(fade.top));
        } else {
            bar.Fill(x0, x1, lampTop, kLampBottom, bar.Col(kLampOff));
            // Its edge: a pixel inside, white at 36 %.
            const auto q = bar.Box(x0 + 0.5f, x1 - 0.5f, lampTop + 0.5f, kLampBottom - 0.5f);
            bar.p.draw->AddQuad(q[0], q[1], q[2], q[3], bar.Col(0xFFFFFF, kLampOffEdgeAlpha), bar.p.s);
        }
    }
    // The captain: the portrait on black, looking at the middle.
    {
        const auto [x0, x1] = span(kNameOut, kHeadOut);
        bar.Fill(x0, x1, 0.0f, kHeight, bar.Col(0x000000));
        if (side.head)
            Picture(bar, side.head, d * (kNameOut + kHeadOut) * 0.5f, 0.0f, kHeadPicture,
                    side.head_mirrored, bar.Box(x0, x1, 0.0f, kHeight), white);
    }
    // The items: the next one beside the captain, the second outside. Under
    // the first, a running super ability's tank (white on black, emptying to
    // the left as the game's fuel tank).
    for (int slot = 0; slot < 2; ++slot) {
        const float inner = kHeadOut + kSlotGap + slot * (kSlotGap + kSlotWidth);
        const auto [x0, x1] = span(inner, inner + kSlotWidth);
        bar.Faded(x0, x1, kDark, kDarkAlpha);
        if (slot == 0 && side.meter >= 0.0f) {
            const float full = std::clamp(side.meter, 0.0f, 1.0f);
            bar.Fill(x0, x1, kHeight, kTankBottom, bar.Col(0x000000));
            if (full > 0.0f) bar.Fill(x0, x0 + (x1 - x0) * full, kTankTop, kTankBottom, white);
        }
        const HudItem& item = side.items[slot];
        if (!item.texture) continue;
        // A fresh one pops in: larger, then settling.
        const float grow = item.fresh ? 1.0f + 0.25f * std::sin(pop * 3.14159265f) : 1.0f;
        const float size = kItemPicture * grow;
        Picture(bar, item.texture, (x0 + x1) * 0.5f, kItemPictureTop + (kItemPicture - size) * 0.5f, size, false,
                bar.Box(x0, x1, 0.0f, kHeight), white);
        if (item.count > 1) {
            char count[16];
            std::snprintf(count, sizeof count, "\xC3\x97%d", item.count);
            bar.Text(fonts.small, kCountText, x1 - kCountInset, count, white, 1.0f, kSlotWidth);
        }
    }
}

// Where the bar is in a picture: its top middle's place, its scale and how
// far it has come in.
struct Place
{
    ImVec2 middle;
    float s;
    float offset; // up from where it comes to stand, in design pixels
    float eased;
};
Place PlaceBar(ImVec2 area_min, ImVec2 area_max, const HudModel& hud)
{
    // Design pixels to the picture's; a picture narrower than the bar (4:3)
    // makes it smaller.
    const float s = std::min((area_max.y - area_min.y) / kDesignHeight,
                             (area_max.x - area_min.x) / (2.0f * (kHalfWidth + 16.0f)));
    // Sliding in from above, fading as it goes.
    const float shown = std::clamp(hud.shown, 0.0f, 1.0f);
    const float eased = 1.0f - (1.0f - shown) * (1.0f - shown) * (1.0f - shown);
    return {{std::round((area_min.x + area_max.x) * 0.5f), area_min.y}, s, (1.0f - eased) * -(kTop + kHeight + 8.0f),
            eased};
}
} // namespace

ImVec4 HudArea(ImVec2 area_min, ImVec2 area_max, const HudModel& hud)
{
    const Place at = PlaceBar(area_min, area_max, hud);
    const float half = (kHalfWidth + (hud.slanted ? kHeight * 0.5f * kLean : 0.0f)) * at.s;
    return {at.middle.x - half, at.middle.y + kTop * at.s, at.middle.x + half,
            at.middle.y + (kTop + kTankBottom + at.offset) * at.s};
}

void DrawHud(ImDrawList* draw, const HudFonts& fonts, ImVec2 area_min, ImVec2 area_max, const HudModel& hud)
{
    if (!draw || area_max.y <= area_min.y || area_max.x <= area_min.x || hud.shown <= 0.0f) return;
    const Place at = PlaceBar(area_min, area_max, hud);
    Bar bar;
    bar.p.draw = draw;
    bar.p.s = at.s;
    bar.p.c = {at.middle.x, at.middle.y + at.offset * at.s};
    bar.p.fade = at.eased;
    bar.lean = hud.slanted ? kLean : 0.0f;
    draw->PushClipRect(area_min, area_max, true);
    // The middle between the scores.
    bar.Faded(-kScoreIn, kScoreIn, kDark, kDarkAlpha);
    const auto fades = SideFades(hud);
    DrawSide(bar, fonts, hud.home, -1, fades[0], hud.needed, hud.pop);
    DrawSide(bar, fonts, hud.away, 1, fades[1], hud.needed, hud.pop);
    if (!hud.centre.empty()) {
        const TextLook& look = hud.centre_small ? kWordsText : kClockText;
        const ImU32 col = hud.centre_red ? bar.Col(kRed) : bar.Col(0xFFFFFF);
        bar.Text(fonts.number, look, 0.0f, hud.centre.c_str(), col, 0.5f, 2.0f * kScoreIn - 16.0f);
    }
    draw->PopClipRect();
}
} // namespace mscharged::ui
