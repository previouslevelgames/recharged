#include "ui/draft_card.h"

#include "launcher/fallback_fonts.h"
#include "overlay/flags.h"
#include "overlay/ranks.h"
#include "ui/rui_kit.h"
#include "ui/text_glow.h"

#include <misc/freetype/imgui_freetype.h>
#include "imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <deque>
#include <initializer_list>
#include <string_view>

namespace mscharged::ui
{
namespace
{
// A card's layout, in pixels from its top left corner at this height (the
// design's: the draft screen of a 1440-row picture).
constexpr float kHeight = kDraftCardHeight;
constexpr float kBar = kDraftCardBar;
constexpr float kAvatarX = 106.0f, kAvatarY = 98.0f, kAvatarRadius = 75.0f;
constexpr float kTextX = kDraftCardTextX;
constexpr float kNameEm = 63.0f, kNameBase = 64.0f;                     // ems and baselines
constexpr float kLineEm = 36.0f, kTitleBase = 108.0f, kStatusBase = 158.0f;
constexpr float kFlagHeight = 48.0f, kFlagY = 43.0f, kFlagGap = 32.0f;
constexpr float kBoxY = 118.0f, kBoxSide = 56.0f, kStatusX = 301.0f;
constexpr float kRankHeight = 90.0f, kRankY = 63.5f, kRankFromRight = 96.5f;
constexpr float kEloFromRight = 36.0f, kStatsHeight = 31.0f, kStatsBottom = 159.0f, kStatsGap = 9.0f;
constexpr float kStatsWidth = 1.155f;                                     // DrawStatsIcon's, in its heights
constexpr float kRoomBeforeRank = 24.0f;                                  // names and titles end before the icon
constexpr float kOutline = 0.078f;                                        // the texts' outline, in ems

// Arial's (and Liberation Sans's) measures in ems: a font's size is its whole
// line.
constexpr float kLine = 1.117f, kCapitals = 0.716f;
constexpr float Size(float em) { return em * kLine; }
// The em next to `em` whose font is a whole number of pixels large (ImGui's
// fonts are), at `scale` pixels to a unit.
float Whole(float em, float scale) { return std::max(1.0f, std::round(Size(em) * scale)) / (kLine * scale); }
// Where a text `size` units large has its top for its baseline to be at
// `baseline`, and where the kit centres it then. The font's measures are for
// the size it was made at, not always the one it is drawn at (the menus' fonts
// follow the window's height, the card the game's picture).
float Top(const ImFont* font, float size, float baseline)
{
    return baseline - (font && font->FontSize > 0.0f ? font->Ascent / font->FontSize : 0.0f) * size;
}
float Middle(const ImFont* font, float size, float baseline) { return Top(font, size, baseline) + size * 0.5f; }

// A draw list with its own font atlas, drawn into a picture.
class Canvas
{
public:
    struct Text
    {
        float pixels; // the font's size
        std::string_view text;
    };

    // Fonts for these texts, in their order (Font).
    Canvas(const std::vector<unsigned char>& file, std::initializer_list<Text> texts)
        : glows_([this](int width, int height, const void* rgba) {
              const auto* bytes = static_cast<const std::uint8_t*>(rgba);
              pictures_.push_back({width, height, {bytes, bytes + std::size_t(width) * std::size_t(height) * 4}});
              return PictureTexture(pictures_.back());
          })
    {
        atlas_.Flags |= ImFontAtlasFlags_NoMouseCursors;
        if (!Build(file, texts)) Build({}, texts);
        unsigned char* pixels = nullptr;
        int width = 0, height = 0;
        atlas_.GetTexDataAsRGBA32(&pixels, &width, &height);
        if (!pixels) return;
        pictures_.push_back({width, height, {pixels, pixels + std::size_t(width) * std::size_t(height) * 4}});
        atlas_.SetTexID(PictureTexture(pictures_.back()));

        shared_.TexUvWhitePixel = atlas_.TexUvWhitePixel;
        shared_.TexUvLines = atlas_.TexUvLines;
        shared_.Font = Font(0);
        shared_.FontSize = shared_.Font ? shared_.Font->FontSize : 0.0f;
        shared_.FontScale = 1.0f;
        shared_.CurveTessellationTol = 1.25f;
        shared_.SetCircleTessellationMaxError(0.15f);
        shared_.InitialFlags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
        shared_.ClipRectFullscreen = {0.0f, 0.0f, 1.0e5f, 1.0e5f};
        draw_._ResetForNewFrame();
        draw_.PushTextureID(atlas_.TexID);
        draw_.PushClipRectFullScreen();
    }

    ImFont* Font(std::size_t n) const
    {
        return int(n) < fonts_.Size ? fonts_[int(n)] : atlas_.Fonts.empty() ? nullptr : atlas_.Fonts[0];
    }

    // The kit's painter from (0, 0), `scale` pixels to its unit.
    Painter Paint(float scale)
    {
        Painter p;
        p.draw = &draw_;
        p.s = scale;
        p.glows = &glows_;
        p.outline = kOutline / kLine;
        return p;
    }

    // A picture of the canvas's own, kept until it is drawn.
    ImTextureID Keep(Picture picture)
    {
        if (!picture) return 0;
        pictures_.push_back(std::move(picture));
        return PictureTexture(pictures_.back());
    }

    Picture Finish(int width, int height)
    {
        draw_.PopClipRect();
        draw_.PopTextureID();
        return Rasterize(draw_, width, height);
    }

private:
    bool Build(const std::vector<unsigned char>& file, std::initializer_list<Text> texts)
    {
        atlas_.Clear();
        fonts_.clear();
        ranges_.clear();
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        config.FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;
        for (const Text& text : texts)
        {
            // The characters of the text alone (and a space: never none).
            ImFontGlyphRangesBuilder builder;
            builder.AddChar(' ');
            builder.AddText(text.text.data(), text.text.data() + text.text.size());
            builder.BuildRanges(&ranges_.emplace_back());
            const float size = std::round(text.pixels);
            config.SizePixels = size;
            ImFont* font = file.empty()
                ? atlas_.AddFontDefault(&config)
                : atlas_.AddFontFromMemoryTTF(const_cast<unsigned char*>(file.data()), int(file.size()), size,
                                              &config, ranges_.back().Data);
            if (!font) return false;
            fonts_.push_back(font);
            if (!file.empty()) launcher::MergeGlyphsOf(atlas_, size, text.text);
        }
        return atlas_.Build();
    }

    std::deque<Picture> pictures_; // the atlas's, the glows', kept ones: they stay where they are
    std::deque<ImVector<ImWchar>> ranges_;
    ImFontAtlas atlas_;
    ImVector<ImFont*> fonts_;
    ImDrawListSharedData shared_;
    ImDrawList draw_{&shared_};
    TextGlows glows_;
};

// The em a text of `em` is to have to be at most `width` wide, measured with
// `font` made for `em` (at `scale` pixels to a unit).
float Fitted(ImFont* font, float em, float scale, const std::string& text, float width)
{
    if (!font || text.empty() || width <= 0.0f) return em;
    const float wide = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, text.c_str()).x / scale;
    if (wide <= width) return em;
    const float whole = std::floor(std::round(Size(em) * scale) * width / wide);
    return std::max(8.0f, whole) / (kLine * scale);
}

// An atlas's cell as a texture of its own for a place `width` x `height`
// pixels large.
ImTextureID Cell(Canvas& canvas, const Picture& atlas, float u0, float v0, float u1, float v1, float width,
                 float height)
{
    const float w = float(atlas.width), h = float(atlas.height);
    return canvas.Keep(Resized(atlas, u0 * w, v0 * h, (u1 - u0) * w, (v1 - v0) * h, int(std::round(width)),
                               int(std::round(height))));
}

} // namespace

ImVec4 Ink(const Picture& picture)
{
    int x0 = picture.width, y0 = picture.height, x1 = 0, y1 = 0;
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x)
            if (picture.rgba[(std::size_t(y) * std::size_t(picture.width) + std::size_t(x)) * 4 + 3] >= 16)
            {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x + 1);
                y1 = std::max(y1, y + 1);
            }
    return x1 > x0 ? ImVec4{float(x0), float(y0), float(x1 - x0), float(y1 - y0)} : ImVec4{0, 0, 0, 0};
}

CardCircle DraftCardCircle(float height)
{
    const float scale = height / kHeight;
    return {kAvatarX * scale, kAvatarY * scale, kAvatarRadius * scale};
}

namespace
{
// A compact card's layout (kDraftCompactHeight tall): two lines beside the
// picture, the status at the right end, centred.
constexpr float kCompactAvatarX = 80.0f, kCompactAvatarY = 72.5f, kCompactAvatarRadius = 55.0f;
constexpr float kCompactTextX = kDraftCompactTextX, kCompactNameEm = 54.0f, kCompactNameBase = 62.0f;
constexpr float kCompactTitleBase = 108.0f, kCompactFlagY = 44.0f, kCompactFlagHeight = 40.0f;
constexpr float kCompactStatusFromRight = 36.0f, kCompactStatusGap = 30.0f;
constexpr float kCompactNumberEm = 64.0f, kCompactNumberGap = 36.0f;

} // namespace

CardCircle DraftCompactCircle(float height)
{
    const float scale = height / kDraftCompactHeight;
    return {kCompactAvatarX * scale, kCompactAvatarY * scale, kCompactAvatarRadius * scale};
}

namespace
{
void PaintCompactCard(const Painter& p, float right, const DraftCardPaint& card, const DraftCardFonts& fonts)
{
    const ImU32 white = p.Col(255, 255, 255), soft = p.Col(255, 216, 184);
    const float lineEm = fonts.line_em > 0.0f ? fonts.line_em : kLineEm;
    const float numberWidth = card.number.empty() || !fonts.name
        ? 0.0f
        : p.TextWidth(fonts.name, Size(kCompactNumberEm), card.number.c_str()) + kCompactNumberGap;
    const float statusRight = right - kCompactStatusFromRight - numberWidth;
    const float statusWidth = card.status.empty() || !fonts.line
        ? 0.0f
        : p.TextWidth(fonts.line, Size(lineEm), card.status.c_str()) + kCompactStatusGap;
    const float room = statusRight - statusWidth - kCompactTextX;
    const float flagWidth = kCompactFlagHeight * 4.0f / 3.0f;
    const float nameRoom = card.flag ? room - kFlagGap - flagWidth : room;
    float nameEm = fonts.name_em > 0.0f ? fonts.name_em : kCompactNameEm;
    float titleEm = fonts.title_em > 0.0f ? fonts.title_em : kLineEm;
    if (fonts.fit)
    {
        const auto fitted = [&](ImFont* font, float em, const std::string& text, float width) {
            const float wide = font && !text.empty() ? p.TextWidth(font, Size(em), text.c_str()) : 0.0f;
            return wide > width && width > 0.0f ? em * width / wide : em;
        };
        nameEm = fitted(fonts.name, nameEm, card.name, nameRoom);
        titleEm = fitted(fonts.title, titleEm, card.title, room);
    }
    const float s = p.s;
    p.Gradient(0.0f, kBar, right, kDraftCompactHeight, p.Col(28, 39, 45, 240), p.Col(10, 16, 18, 240));
    p.Rect(0.0f, 0.0f, right, kBar, p.Col(204, 84, 0));
    const ImVec2 centre = p.At(kCompactAvatarX, kCompactAvatarY);
    const float radius = kCompactAvatarRadius * s;
    p.draw->AddCircleFilled(centre, radius + 3.0f * s, p.Col(10, 12, 14));
    if (card.avatar)
        p.draw->AddImageRounded(card.avatar, {centre.x - radius, centre.y - radius},
                                {centre.x + radius, centre.y + radius}, {0, 0}, {1, 1}, white, radius);
    // The party leader's crown on their head, over the ring's top.
    if (card.leader) DrawCrown(p, kCompactAvatarX, kCompactAvatarY - kCompactAvatarRadius + 16.0f, 24.0f, 30.0f);
    p.Text(fonts.name, Size(nameEm), kCompactTextX, Middle(fonts.name, Size(nameEm), kCompactNameBase),
           card.name.c_str(), white, 0.0f);
    if (card.flag)
    {
        const float x = kCompactTextX + p.TextWidth(fonts.name, Size(nameEm), card.name.c_str()) + kFlagGap;
        const float y0 = kCompactFlagY - kCompactFlagHeight * 0.5f, y1 = y0 + kCompactFlagHeight;
        p.draw->AddImageRounded(card.flag, p.At(x, y0), p.At(x + flagWidth, y1), card.flag_uv0, card.flag_uv1, white,
                                4.0f * s);
        p.Frame(x, y0, x + flagWidth, y1, p.Col(240, 240, 240, 150), 4.0f, 1.5f);
    }
    if (!card.title.empty())
        p.Title(fonts.title, Size(titleEm), kCompactTextX, Top(fonts.title, Size(titleEm), kCompactTitleBase), 0.0f,
                card.title.c_str(), card.title_colour, card.title_glow);
    if (!card.status.empty())
        p.Text(fonts.line, Size(lineEm), statusRight, (kBar + kDraftCompactHeight) * 0.5f, card.status.c_str(), soft,
               1.0f);
    // Their number over their character in the games, where the rank was.
    if (numberWidth > 0.0f)
        p.Text(fonts.name, Size(kCompactNumberEm), right - kCompactStatusFromRight, (kBar + kDraftCompactHeight) * 0.5f,
               card.number.c_str(), white, 1.0f);
}
} // namespace

void PaintDraftCard(const Painter& p, float right, const DraftCardPaint& card, const DraftCardFonts& fonts)
{
    if (card.compact)
    {
        PaintCompactCard(p, right, card, fonts);
        return;
    }
    const ImU32 white = p.Col(255, 255, 255), soft = p.Col(255, 216, 184);
    // The name (its flag after it) and the title end before the rank's icon.
    const float room = right - kRankFromRight - kRankHeight * 0.5f - kRoomBeforeRank - kTextX;
    const float nameRoom = card.flag ? room - kFlagGap - kFlagHeight * 4.0f / 3.0f : room;
    float nameEm = fonts.name_em > 0.0f ? fonts.name_em : kNameEm;
    float titleEm = fonts.title_em > 0.0f ? fonts.title_em : kLineEm;
    const float lineEm = fonts.line_em > 0.0f ? fonts.line_em : kLineEm;
    if (fonts.fit)
    {
        const auto fitted = [&](ImFont* font, float em, const std::string& text, float width) {
            const float wide = font && !text.empty() ? p.TextWidth(font, Size(em), text.c_str()) : 0.0f;
            return wide > width && width > 0.0f ? em * width / wide : em;
        };
        nameEm = fitted(fonts.name, nameEm, card.name, nameRoom);
        titleEm = fitted(fonts.title, titleEm, card.title, room);
    }
    const float s = p.s;

    p.Gradient(0.0f, kBar, right, kHeight, p.Col(28, 39, 45, 240), p.Col(10, 16, 18, 240));
    p.Rect(0.0f, 0.0f, right, kBar, p.Col(204, 84, 0));

    // The player's picture in its dark ring. (Without one the ring alone:
    // what the game shows there comes over it.)
    const ImVec2 centre = p.At(kAvatarX, kAvatarY);
    const float radius = kAvatarRadius * s;
    p.draw->AddCircleFilled(centre, radius + 3.0f * s, p.Col(10, 12, 14));
    if (card.avatar)
        p.draw->AddImageRounded(card.avatar, {centre.x - radius, centre.y - radius},
                                {centre.x + radius, centre.y + radius}, {0, 0}, {1, 1}, white, radius);

    p.Text(fonts.name, Size(nameEm), kTextX, Middle(fonts.name, Size(nameEm), kNameBase), card.name.c_str(), white, 0.0f);
    if (card.flag)
    {
        const float x = kTextX + p.TextWidth(fonts.name, Size(nameEm), card.name.c_str()) + kFlagGap;
        const float w = kFlagHeight * 4.0f / 3.0f, y0 = kFlagY - kFlagHeight * 0.5f, y1 = y0 + kFlagHeight;
        p.draw->AddImageRounded(card.flag, p.At(x, y0), p.At(x + w, y1), card.flag_uv0, card.flag_uv1, white,
                                4.5f * s);
        p.Frame(x, y0, x + w, y1, p.Col(240, 240, 240, 150), 4.5f, 1.5f);
    }
    if (!card.title.empty())
        p.Title(fonts.title, Size(titleEm), kTextX, Top(fonts.title, Size(titleEm), kTitleBase), 0.0f, card.title.c_str(),
                card.title_colour, card.title_glow);

    if (card.captain)
    {
        // The head as large as the box it stands in for, on whole pixels.
        const float aspect = card.captain_aspect > 0.0f ? card.captain_aspect : 1.0f;
        const float w = card.captain_pixels.x > 0.0f ? card.captain_pixels.x
                                                     : std::round(kBoxSide * s * std::min(1.0f, aspect));
        const float h = card.captain_pixels.y > 0.0f ? card.captain_pixels.y
                                                     : std::round(kBoxSide * s * std::min(1.0f, 1.0f / aspect));
        const ImVec2 middle = p.At(kTextX + kBoxSide * 0.5f, kBoxY + kBoxSide * 0.5f);
        const ImVec2 from{middle.x - std::round(w * 0.5f), middle.y - std::round(h * 0.5f)};
        p.draw->AddImage(card.captain, from, {from.x + w, from.y + h}, card.captain_uv0, card.captain_uv1, white);
    }
    else
    {
        p.Rect(kTextX, kBoxY, kTextX + kBoxSide, kBoxY + kBoxSide, p.Col(19, 26, 30));
        p.Frame(kTextX, kBoxY, kTextX + kBoxSide, kBoxY + kBoxSide, p.Col(255, 255, 255, 31), 0.0f, 1.0f);
        p.Text(fonts.line, Size(lineEm), kTextX + kBoxSide * 0.5f, kBoxY + kBoxSide * 0.5f, "?",
               p.Col(192, 198, 202));
    }
    p.Text(fonts.line, Size(lineEm), kStatusX, Middle(fonts.line, Size(lineEm), kStatusBase), card.status.c_str(), soft, 0.0f);

    if (card.rank) card.rank(p, right - kRankFromRight, kRankY, kRankHeight);
    if (!card.elo.empty())
    {
        const float end = right - kEloFromRight;
        p.Text(fonts.line, Size(lineEm), end, Middle(fonts.line, Size(lineEm), kStatusBase), card.elo.c_str(), white, 1.0f);
        const float number = p.TextWidth(fonts.line, Size(lineEm), card.elo.c_str());
        DrawStatsIcon(p, end - number - kStatsGap - kStatsWidth * kStatsHeight, kStatsBottom, kStatsHeight,
                      p.Col(16, 24, 27));
    }
}

Picture DrawDraftCard(const DraftCard& card, const std::vector<unsigned char>& font, int width, int height)
{
    if (width <= 0 || height <= 0) return {};
    const float s = float(height) / kHeight;
    const float right = float(width) / s;
    // The name (its flag after it) and the title end before the rank's icon.
    const float room = right - kRankFromRight - kRankHeight * 0.5f - kRoomBeforeRank - kTextX;
    const bool flag = card.flag >= 0 && card.flags && *card.flags;
    const float nameRoom = flag ? room - kFlagGap - kFlagHeight * 4.0f / 3.0f : room;
    const float lineEm = Whole(kLineEm, s);
    float nameEm = Whole(kNameEm, s), titleEm = lineEm;
    {
        const Canvas measure(font, {{Size(nameEm) * s, card.name}, {Size(titleEm) * s, card.title}});
        nameEm = Fitted(measure.Font(0), nameEm, s, card.name, nameRoom);
        titleEm = Fitted(measure.Font(1), titleEm, s, card.title, room);
    }
    const std::string line = card.status + "?" + card.elo;
    Canvas canvas(font, {{Size(nameEm) * s, card.name}, {Size(titleEm) * s, card.title}, {Size(lineEm) * s, line}});
    const Painter p = canvas.Paint(s);

    // The pictures, made at the size they are drawn in.
    DraftCardPaint paint;
    paint.name = card.name;
    paint.title = card.title;
    paint.status = card.status;
    paint.elo = card.elo;
    paint.title_colour = card.title_colour;
    paint.title_glow = card.title_glow;
    if (card.avatar && *card.avatar)
    {
        const int side = std::max(1, int(std::ceil(2.0f * kAvatarRadius * s)));
        paint.avatar = canvas.Keep(
            Resized(*card.avatar, 0.0f, 0.0f, float(card.avatar->width), float(card.avatar->height), side, side));
    }
    if (flag)
    {
        const overlay::FlagUv uv = overlay::FlagCellUv(card.flag);
        paint.flag = Cell(canvas, *card.flags, uv.u0, uv.v0, uv.u1, uv.v1, kFlagHeight * 4.0f / 3.0f * s,
                          kFlagHeight * s);
    }
    if (card.captain && *card.captain)
    {
        const ImVec4 ink = Ink(*card.captain);
        const float scale = ink.z > 0.0f ? kBoxSide * s / std::max(ink.z, ink.w) : 0.0f;
        const int w = int(std::round(ink.z * scale)), h = int(std::round(ink.w * scale));
        paint.captain = canvas.Keep(Resized(*card.captain, ink.x, ink.y, ink.z, ink.w, w, h));
        paint.captain_aspect = h > 0 ? float(w) / float(h) : 1.0f;
        paint.captain_pixels = {float(w), float(h)};
    }
    if (card.ranks && *card.ranks && card.rank >= 0)
    {
        const overlay::RankInk ink = overlay::RankCellInk(card.rank);
        RankPicture icon = DrawRank(*card.ranks, card.rank, kRankHeight * s);
        const float w = float(icon.picture.width), h = float(icon.picture.height);
        const ImVec4 place{icon.left, icon.top, icon.right, icon.bottom};
        if (const ImTextureID texture = canvas.Keep(std::move(icon.picture)); texture && ink.Height() > 0.0f)
            paint.rank = [texture, place, w, h](const Painter& at, float x, float y, float) {
                // On whole pixels of the picture.
                const ImVec2 from = {at.c.x + std::round(x * at.s - (place.x + place.z) * 0.5f),
                                     at.c.y + std::round(y * at.s - (place.y + place.w) * 0.5f)};
                at.draw->AddImage(texture, from, {from.x + w, from.y + h}, {0, 0}, {1, 1}, at.Col(255, 255, 255));
            };
    }
    PaintDraftCard(p, right, paint, {canvas.Font(0), canvas.Font(1), canvas.Font(2), nameEm, titleEm, lineEm, false});
    return canvas.Finish(width, height);
}

TitlePicture DrawTitle(const std::string& title, std::uint32_t colour, std::optional<std::uint32_t> glow,
                       const std::vector<unsigned char>& font, float capitals, float width)
{
    if (title.empty() || capitals <= 0.0f) return {};
    float em = Whole(capitals / kCapitals, 1.0f);
    {
        const Canvas measure(font, {{Size(em), title}});
        em = Fitted(measure.Font(0), em, 1.0f, title, width);
    }
    Canvas canvas(font, {{Size(em), title}});
    const Painter p = canvas.Paint(1.0f);
    // Room for the glow about it.
    const float room = std::ceil(3.0f * kGlowSigmaPerPixel * Size(em)) + 2.0f;
    const float text = p.TextWidth(canvas.Font(0), Size(em), title.c_str());
    p.Title(canvas.Font(0), Size(em), room, room, 0.0f, title.c_str(), colour, glow);
    TitlePicture drawn;
    drawn.picture = canvas.Finish(int(std::ceil(text + 2.0f * room)), int(std::ceil(Size(em) + 2.0f * room)));
    drawn.x = room;
    drawn.y = room + (canvas.Font(0) ? canvas.Font(0)->Ascent : 0.0f);
    return drawn;
}

RankPicture DrawRank(const Picture& ranks, int cell, float height)
{
    if (!ranks || cell < 0 || height <= 0.0f) return {};
    const overlay::RankUv uv = overlay::RankCellUv(cell);
    const overlay::RankInk ink = overlay::RankCellInk(cell);
    if (ink.Height() <= 0.0f) return {};
    const float scale = height / ink.Height();
    const int side = std::max(1, int(std::round(float(overlay::kRankCell) * scale)));
    const float w = float(ranks.width), h = float(ranks.height);
    RankPicture drawn;
    drawn.picture = Resized(ranks, uv.u0 * w, uv.v0 * h, (uv.u1 - uv.u0) * w, (uv.v1 - uv.v0) * h, side, side);
    const float exact = float(side) / float(overlay::kRankCell);
    drawn.left = ink.left * exact;
    drawn.top = ink.top * exact;
    drawn.right = ink.right * exact;
    drawn.bottom = ink.bottom * exact;
    return drawn;
}
} // namespace mscharged::ui
