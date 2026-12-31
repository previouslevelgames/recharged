#include "launcher/ui_kit.h"

#include "launcher/discord_symbol.h"
#include "launcher/fallback_fonts.h"
#include "launcher/smooth_shape.h"
#include "ui/draw_raster.h"
#include "ui/text_shade.h"

#include "imgui_internal.h"
#ifdef IMGUI_ENABLE_FREETYPE
#include <misc/freetype/imgui_freetype.h>
#endif

#include "bootstrap/texts.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace mscharged::launcher
{
namespace
{
float g_ui = 1.0f;
Fonts g_fonts;
ui::TextGlows* g_text_glows = nullptr; // SetTextGlows'

TextureMaker sTextureMaker = nullptr;
TextureFreer sTextureFreer = nullptr;
void* sTextureContext = nullptr;

// An icon, or the edge of one or of a label, made as a texture (its corner
// this many of the screen's pixels from the middle of an icon or the start of
// a text); by what it shows and how large.
struct Shape
{
    ImTextureID texture = 0; // 0: could not be made
    int x = 0, y = 0, width = 0, height = 0;
    int used = 0; // the frame it was last drawn in
};
std::map<std::string, Shape> sShapes;

// The screen's pixels for one of the layout's units.
float Density()
{
    const float density = ImGui::GetIO().DisplayFramebufferScale.x;
    return density > 0.0f ? density : 1.0f;
}

ImVec2 Add(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }
ImVec2 Sub(ImVec2 a, ImVec2 b) { return {a.x - b.x, a.y - b.y}; }
} // namespace

ImU32 Col(const ImVec4& color, float alpha)
{
    // ImGui's style alpha is lowered inside BeginDisabled: the launcher's own
    // drawing dims with it, as ImGui's widgets do, so a disabled control looks it.
    const float style = ImGui::GetCurrentContext() ? ImGui::GetStyle().Alpha : 1.0f;
    return ImGui::ColorConvertFloat4ToU32(
        {color.x, color.y, color.z, color.w * std::clamp(alpha, 0.0f, 1.0f) * style});
}

ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t};
}

void SetUiScale(float ui) { g_ui = ui; }
float UiScale() { return g_ui; }

#ifdef IMGUI_ENABLE_FREETYPE
namespace
{
// ImGui's FreeType loader makes fonts of whole pixels only, a size too small
// for the small ones. So they are loaded at the whole size below with a denser
// raster, which is the exact size, and their glyphs then drawn pixel for pixel:
// `by` times larger, in lines of whole pixels.
void Stretch(ImFont& font, float by)
{
    const float size = font.FontSize * by, height = std::ceil(size - 0.05f);
    // (The letters stand on Arial's line, 0.81 of its height down.)
    const float line = std::round(font.Ascent);
    const float moved = std::round(size * 0.81f + (height - size) * 0.5f) - line * by;
    for (ImFontGlyph& glyph : font.Glyphs)
    {
        glyph.X0 *= by;
        glyph.X1 *= by;
        glyph.Y0 = glyph.Y0 * by + moved;
        glyph.Y1 = glyph.Y1 * by + moved;
        glyph.AdvanceX *= by;
    }
    font.FontSize = height;
    font.Ascent *= by;
    font.Descent *= by;
    font.EllipsisWidth *= by;
    font.EllipsisCharStep *= by;
    font.BuildLookupTable();
}
} // namespace
#endif

Fonts LoadFonts(const std::string& ttf, float font_raster, float density)
{
    auto& io = ImGui::GetIO();
    io.Fonts->Clear();
    // (The labels' edges were the old fonts'.)
    if (sTextureFreer)
        for (const auto& [key, shape] : sShapes)
            if (shape.texture) sTextureFreer(sTextureContext, shape.texture);
    sShapes.clear();
    // Players' names may need characters it lacks: those from the system's fonts.
    PrepareNameGlyphs();
    // Latin-1 plus the typographic punctuation and arrows used by the
    // launcher, and all the font has for players' names: Latin Extended,
    // Greek, Cyrillic, the general punctuation, currency and letterlike
    // symbols (™).
    static ImVector<ImWchar> ranges;
    if (ranges.empty())
    {
        static const ImWchar kNames[] = {0x0100, 0x024F, 0x0370, 0x03FF, 0x0400, 0x052F, 0x2000, 0x206F,
                                         0x20A0, 0x20CF, 0x2100, 0x214F, 0};
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        builder.AddRanges(kNames);
        builder.AddText("\xE2\x80\x93\xE2\x80\x94\xE2\x80\xA2\xE2\x80\xA6\xE2\x86\x90\xE2\x86\x91\xE2\x86\x92"
                        "\xE2\x86\x93\xE2\x88\x92\xE2\x80\x98\xE2\x80\x99\xE2\x80\x9C\xE2\x80\x9D");
        builder.BuildRanges(&ranges);
    }
    // The largest titles: the alphabets and common punctuation only.
    static const ImWchar kTitles[] = {0x0020, 0x007E, 0x00A0, 0x017F, 0x0370, 0x03FF, 0x0400, 0x045F,
                                      0x2010, 0x2026, 0};
#ifdef IMGUI_ENABLE_FREETYPE
    std::vector<std::pair<ImFont*, float>> stretched;
#endif
    auto add = [&](float dp, const ImWchar* glyphs, bool slanted, bool names) {
        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 1;
        config.PixelSnapH = false;
#ifdef IMGUI_ENABLE_FREETYPE
        config.FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;
        if (slanted) config.FontBuilderFlags |= ImGuiFreeTypeBuilderFlags_Oblique;
#endif
        float pixels = dp * font_raster;
#ifdef IMGUI_ENABLE_FREETYPE
        config.RasterizerDensity = pixels / std::max(1.0f, std::floor(pixels));
        pixels = std::max(1.0f, std::floor(pixels));
#endif
        ImFont* font = io.Fonts->AddFontFromFileTTF(ttf.c_str(), pixels, &config, glyphs);
        if (!font) throw std::runtime_error("Cannot load the launcher font; rebuild to restore resources");
        if (names) MergeNameGlyphs(*io.Fonts, pixels);
#ifdef IMGUI_ENABLE_FREETYPE
        stretched.push_back({font, config.RasterizerDensity});
#endif
        return font;
    };
    // A font's size is its line's height, 1.117 times Arial's letter size.
    Fonts fonts;
    fonts.body = add(14.4f, ranges.Data, false, true); // first font is the ImGui default
    fonts.caption = add(13.4f, ranges.Data, false, true);
    fonts.label = add(16.75f, ranges.Data, false, true);
    fonts.heading = add(19.0f, ranges.Data, false, true);
    fonts.title = add(29.0f, kTitles, false, true);
    fonts.small_caps = add(13.4f, ranges.Data, true, true);
    fonts.caps = add(15.7f, ranges.Data, true, true);
    fonts.section = add(19.0f, ranges.Data, true, true);
    fonts.page = add(40.2f, kTitles, true, true);
    fonts.play = add(35.8f, kTitles, true, false);
    static const ImWchar kBrand[] = {'A', 'Z', 0}; // RECHARGED
    fonts.brand = add(33.5f, kBrand, true, false);
    fonts.tag = add(11.2f, kTitles, false, false);
    static const ImWchar kDigits[] = {'0', '9', 0};
    fonts.display = add(72.0f, kDigits, false, false);
#ifdef IMGUI_ENABLE_FREETYPE
    io.Fonts->Build();
    for (const auto& [font, by] : stretched) Stretch(*font, by);
#endif
    io.FontDefault = fonts.body;
    io.FontGlobalScale = 1.0f / density;
    g_fonts = fonts;
    return fonts;
}

const Fonts& CurrentFonts() { return g_fonts; }
float FontSize(ImFont* font)
{
    return font->FontSize * ImGui::GetIO().FontGlobalScale;
}

void ApplyTheme(float ui)
{
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = {20, 20};
    style.FramePadding = {12, 9};
    style.ItemSpacing = {10, 10};
    style.ItemInnerSpacing = {8, 6};
    style.CellPadding = {6, 7};
    style.ScrollbarSize = 10;
    style.GrabMinSize = 14;
    // Straight edges everywhere, as the game's menus.
    style.WindowRounding = 0;
    style.ChildRounding = 0;
    style.FrameRounding = 0;
    style.PopupRounding = 0;
    style.ScrollbarRounding = 0;
    style.GrabRounding = 0;
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 1;
    style.PopupBorderSize = 1;
    style.FrameBorderSize = 1;
    style.SelectableTextAlign = {0.0f, 0.5f};
    auto* c = style.Colors;
    c[ImGuiCol_Text] = color::text;
    c[ImGuiCol_TextDisabled] = color::dim;
    c[ImGuiCol_WindowBg] = color::window;
    c[ImGuiCol_ChildBg] = {0, 0, 0, 0};
    c[ImGuiCol_PopupBg] = color::field;
    c[ImGuiCol_Border] = color::border;
    c[ImGuiCol_BorderShadow] = {0, 0, 0, 0};
    c[ImGuiCol_FrameBg] = color::field;
    c[ImGuiCol_FrameBgHovered] = Mix(color::field, color::raised, 0.45f);
    c[ImGuiCol_FrameBgActive] = Mix(color::field, color::raised, 0.7f);
    c[ImGuiCol_Button] = color::raised;
    c[ImGuiCol_ButtonHovered] = Mix(color::raised, color::border, 0.7f);
    c[ImGuiCol_ButtonActive] = Mix(color::raised, color::accent, 0.25f);
    c[ImGuiCol_Header] = Mix(color::field, color::accent, 0.30f);
    c[ImGuiCol_HeaderHovered] = Mix(color::field, color::accent, 0.20f);
    c[ImGuiCol_HeaderActive] = Mix(color::field, color::accent, 0.40f);
    c[ImGuiCol_CheckMark] = color::accent;
    c[ImGuiCol_SliderGrab] = color::accent;
    c[ImGuiCol_SliderGrabActive] = color::accent_hi;
    c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    c[ImGuiCol_ScrollbarGrab] = color::border;
    c[ImGuiCol_ScrollbarGrabHovered] = Mix(color::border, color::muted, 0.4f);
    c[ImGuiCol_ScrollbarGrabActive] = color::muted;
    c[ImGuiCol_Separator] = color::border;
    c[ImGuiCol_NavCursor] = color::text; // (the accent is the buttons' own)
    c[ImGuiCol_TextSelectedBg] = {color::accent.x, color::accent.y, color::accent.z, 0.40f};
    c[ImGuiCol_ModalWindowDimBg] = {0.0f, 0.0f, 0.0f, 0.62f};
    c[ImGuiCol_TableRowBg] = {0, 0, 0, 0};
    c[ImGuiCol_TableRowBgAlt] = {0, 0, 0, 0};
    c[ImGuiCol_TableBorderLight] = {0, 0, 0, 0};
    c[ImGuiCol_TableBorderStrong] = {0, 0, 0, 0};
    style.ScaleAllSizes(ui);
    ImGui::GetStyle() = style;
}

namespace
{
// Discord's logo is this much wider than an icon of its size.
constexpr float kDiscordIcon = 1.3f;

// An icon's shape; its lines are at least one and a half of `pixel` wide.
void PaintIcon(ImDrawList* draw, Icon icon, ImVec2 c, float s, ImU32 color, float pixel = 1.0f)
{
    const float t = std::max(1.5f * pixel, s * 0.09f);
    auto p = [&](float x, float y) { return ImVec2{c.x + x * s, c.y + y * s}; };
    switch (icon)
    {
    case Icon::None: break;
    case Icon::Discord: DrawDiscordMark(draw, c, kDiscordIcon * s, color); break;
    case Icon::GitHub:
    {
        // Simplified GitHub mark: the Octocat's head, ears, neck and tail in a ring.
        draw->AddCircle(c, 0.46f * s, color, 0, t);
        draw->AddEllipseFilled(p(0.0f, -0.03f), ImVec2{0.22f * s, 0.18f * s}, color);
        draw->AddTriangleFilled(p(-0.21f, -0.09f), p(-0.19f, -0.32f), p(-0.06f, -0.19f), color);
        draw->AddTriangleFilled(p(0.21f, -0.09f), p(0.19f, -0.32f), p(0.06f, -0.19f), color);
        draw->AddRectFilled(p(-0.08f, 0.10f), p(0.08f, 0.44f), color);
        draw->AddBezierQuadratic(p(-0.08f, 0.27f), p(-0.27f, 0.30f), p(-0.29f, 0.12f), color, t);
        break;
    }
    case Icon::Back:
    {
        const ImVec2 arrow[] = {p(0.10f, -0.32f), p(-0.24f, 0.0f), p(0.10f, 0.32f)};
        draw->AddPolyline(arrow, 3, color, 0, t * 1.3f);
        draw->AddLine(p(-0.22f, 0.0f), p(0.38f, 0.0f), color, t * 1.3f);
        break;
    }
    case Icon::Target:
    {
        // A diamond and the four markers around it.
        const ImVec2 ring[] = {p(0.0f, -0.26f), p(0.26f, 0.0f), p(0.0f, 0.26f), p(-0.26f, 0.0f)};
        draw->AddPolyline(ring, 4, color, ImDrawFlags_Closed, t);
        draw->AddLine(p(0.0f, -0.52f), p(0.0f, -0.26f), color, t);
        draw->AddLine(p(0.0f, 0.26f), p(0.0f, 0.52f), color, t);
        draw->AddLine(p(-0.52f, 0.0f), p(-0.26f, 0.0f), color, t);
        draw->AddLine(p(0.26f, 0.0f), p(0.52f, 0.0f), color, t);
        break;
    }
    case Icon::Play:
        draw->AddTriangleFilled(p(-0.30f, -0.42f), p(-0.30f, 0.42f), p(0.44f, 0.0f), color);
        break;
    case Icon::Disc:
        draw->AddCircle(c, 0.44f * s, color, 0, t);
        draw->AddCircleFilled(c, 0.12f * s, color);
        draw->PathArcTo(c, 0.28f * s, 3.6f, 4.9f);
        draw->PathStroke(color, 0, t * 0.8f);
        break;
    case Icon::Display:
        draw->AddRect(p(-0.48f, -0.38f), p(0.48f, 0.22f), color, 0.08f * s, 0, t);
        draw->AddLine(p(0.0f, 0.22f), p(0.0f, 0.40f), color, t);
        draw->AddLine(p(-0.22f, 0.42f), p(0.22f, 0.42f), color, t);
        break;
    case Icon::Audio:
    {
        // Speaker body.
        const ImVec2 body[] = {
            p(-0.46f, -0.15f),
            p(-0.24f, -0.15f),
            p( 0.00f, -0.40f),
            p( 0.00f,  0.40f),
            p(-0.24f,  0.15f),
            p(-0.46f,  0.15f)
        };

        draw->PathClear();

        for (const ImVec2& point : body)
            draw->PathLineTo(point);

        draw->PathFillConcave(color);

        // Sound waves.
        draw->PathArcTo(
            p(0.04f, 0.0f),
            0.20f * s,
            -0.85f,
             0.85f
        );
        draw->PathStroke(color, 0, t);

        draw->PathArcTo(
            p(0.04f, 0.0f),
            0.38f * s,
            -0.85f,
             0.85f
        );
        draw->PathStroke(color, 0, t);

        break;
    }
    case Icon::Keyboard:
        draw->AddRect(p(-0.50f, -0.32f), p(0.50f, 0.32f), color, 0.10f * s, 0, t);
        for (int row = 0; row < 2; ++row)
            for (int key = 0; key < 4; ++key)
            {
                const ImVec2 center = p(-0.30f + 0.20f * key, -0.12f + 0.18f * row);
                draw->AddRectFilled(Sub(center, {0.05f * s, 0.045f * s}), Add(center, {0.05f * s, 0.045f * s}),
                                    color, 0.02f * s);
            }
        draw->AddLine(p(-0.22f, 0.20f), p(0.22f, 0.20f), color, t);
        break;
    case Icon::Sliders:
    {
        const float knobs[] = {-0.15f, 0.20f, -0.05f};
        for (int i = 0; i < 3; ++i)
        {
            const float y = -0.30f + 0.30f * float(i);
            draw->AddLine(p(-0.46f, y), p(0.46f, y), color, t);
            draw->AddCircleFilled(p(knobs[i], y), 0.11f * s, color);
        }
        break;
    }
    case Icon::Info:
    {
        // Outer ring.
        draw->AddCircle(c, 0.44f * s, color, 0, t);

        // Stem.
        const float stem_x = c.x - 0.025f * s;

        draw->AddLine(
            {stem_x, c.y - 0.04f * s},
            {stem_x, c.y + 0.24f * s},
            color,
            t * 1.2f
        );

        // Dot: slightly less left-shifted than the stem.
        const float dot_x = c.x - 0.010f * s;

        draw->AddCircleFilled(
            {dot_x, c.y - 0.20f * s},
            0.065f * s,
            color
        );

        break;
    }
    case Icon::Folder:
    {
        const ImVec2 outline[] = {p(-0.46f, -0.30f), p(-0.14f, -0.30f), p(-0.04f, -0.18f), p(0.46f, -0.18f),
                                  p(0.46f, 0.34f), p(-0.46f, 0.34f)};
        draw->AddPolyline(outline, 6, color, ImDrawFlags_Closed, t);
        break;
    }
    case Icon::Check:
    {
        const ImVec2 mark[] = {p(-0.34f, 0.0f), p(-0.10f, 0.24f), p(0.36f, -0.26f)};
        draw->AddPolyline(mark, 3, color, 0, t * 1.4f);
        break;
    }
    case Icon::Warning:
        draw->AddTriangle(p(0.0f, -0.42f), p(0.46f, 0.38f), p(-0.46f, 0.38f), color, t);
        draw->AddLine(p(0.0f, -0.12f), p(0.0f, 0.12f), color, t * 1.2f);
        draw->AddCircleFilled(p(0.0f, 0.25f), 0.06f * s, color);
        break;
    case Icon::Error:
        draw->AddCircle(c, 0.44f * s, color, 0, t);
        draw->AddLine(p(-0.17f, -0.17f), p(0.17f, 0.17f), color, t * 1.2f);
        draw->AddLine(p(0.17f, -0.17f), p(-0.17f, 0.17f), color, t * 1.2f);
        break;
    case Icon::Refresh:
    {
        // An open ring around to the left, where its head points up.
        draw->PathArcTo(p(0.04f, -0.02f), 0.36f * s, -1.05f, 3.14f);
        draw->PathStroke(color, 0, t * 1.2f);
        draw->AddTriangleFilled(p(-0.50f, 0.02f), p(-0.32f, -0.26f), p(-0.14f, 0.02f), color);
        break;
    }
    case Icon::Undo:
    {
        // Back to how it was: an arrow that turns to the left.
        draw->PathLineTo(p(-0.34f, -0.14f));
        draw->PathLineTo(p(0.06f, -0.14f));
        draw->PathBezierCubicCurveTo(p(0.30f, -0.14f), p(0.38f, 0.06f), p(0.38f, 0.40f));
        draw->PathStroke(color, 0, t * 1.2f);
        const ImVec2 head[] = {p(-0.12f, -0.42f), p(-0.40f, -0.14f), p(-0.12f, 0.14f)};
        draw->AddPolyline(head, 3, color, 0, t * 1.2f);
        break;
    }
    case Icon::Globe:
        // The world (online): a ring with its equator and one meridian.
        draw->AddCircle(c, 0.46f * s, color, 0, t);
        draw->AddEllipse(c, ImVec2{0.20f * s, 0.46f * s}, color, 0.0f, 0, t);
        draw->AddLine(p(-0.46f, 0.0f), p(0.46f, 0.0f), color, t);
        break;
    case Icon::Nut:
    {
        // A six-sided frame around a dot (the game itself).
        ImVec2 frame[6];
        for (int i = 0; i < 6; ++i)
        {
            const float a = 1.0471976f * float(i) - 1.5707963f;
            frame[i] = p(std::cos(a) * 0.48f, std::sin(a) * 0.48f);
        }
        draw->AddPolyline(frame, 6, color, ImDrawFlags_Closed, t);
        draw->AddCircleFilled(c, 0.16f * s, color);
        break;
    }
    case Icon::Film:
        // A recording: a play sign on a screen.
        draw->AddRect(p(-0.48f, -0.38f), p(0.48f, 0.38f), color, 0, 0, t);
        draw->AddTriangleFilled(p(-0.12f, -0.18f), p(-0.12f, 0.18f), p(0.20f, 0.0f), color);
        break;
    case Icon::Pin:
    {
        // A place (the image's region): a pin with its hole.
        const ImVec2 outline[] = {p(0.0f, -0.46f), p(0.32f, -0.12f), p(0.0f, 0.48f), p(-0.32f, -0.12f)};
        draw->AddPolyline(outline, 4, color, ImDrawFlags_Closed, t);
        draw->AddCircleFilled(p(0.0f, -0.12f), 0.08f * s, color);
        break;
    }
    case Icon::Paint:
    {
        // A painter's palette: a round board with a notch for the thumb at the
        // lower right, and three dots of paint.
        draw->PathArcTo(c, 0.44f * s, 1.05f, 0.30f + 2.0f * IM_PI, 28);
        draw->PathBezierQuadraticCurveTo(p(0.10f, 0.20f), p(0.218f, 0.382f));
        draw->PathStroke(color, 0, t);
        draw->AddCircleFilled(p(-0.20f, -0.12f), 0.105f * s, color);
        draw->AddCircleFilled(p(0.10f, -0.22f), 0.105f * s, color);
        draw->AddCircleFilled(p(-0.14f, 0.20f), 0.105f * s, color);
        break;
    }
    case Icon::Stats:
        // A bar chart (a match's stats): three bars on a base line.
        draw->AddRectFilled(p(-0.40f, 0.04f), p(-0.18f, 0.36f), color, 0.04f * s);
        draw->AddRectFilled(p(-0.11f, -0.36f), p(0.11f, 0.36f), color, 0.04f * s);
        draw->AddRectFilled(p(0.18f, -0.14f), p(0.40f, 0.36f), color, 0.04f * s);
        draw->AddRectFilled(p(-0.46f, 0.42f), p(0.46f, 0.48f), color);
        break;
    case Icon::Live:
    {
        // Broadcasting (games watched live): a dot with two waves each side.
        draw->AddCircleFilled(c, 0.11f * s, color);
        for (const float r : {0.27f, 0.45f})
        {
            draw->PathArcTo(c, r * s, IM_PI * 0.72f, IM_PI * 1.28f, 10);
            draw->PathStroke(color, 0, t);
            draw->PathArcTo(c, r * s, -IM_PI * 0.28f, IM_PI * 0.28f, 10);
            draw->PathStroke(color, 0, t);
        }
        break;
    }
    case Icon::Eye:
        // Spectators: an eye, its lids two arcs, and the pupil.
        draw->PathArcTo(p(0.0f, 0.42f), 0.62f * s, IM_PI * 1.237f, IM_PI * 1.763f, 14);
        draw->PathStroke(color, 0, t);
        draw->PathArcTo(p(0.0f, -0.42f), 0.62f * s, IM_PI * 0.237f, IM_PI * 0.763f, 14);
        draw->PathStroke(color, 0, t);
        draw->AddCircleFilled(c, 0.14f * s, color);
        break;
    case Icon::Bell:
    case Icon::BellOff:
        // A bell (the notification sound): its dome flaring to the rim, the
        // clapper under it and the knob on top; off, its outline crossed out.
        draw->PathArcTo(p(0.0f, -0.08f), 0.28f * s, IM_PI, 2.0f * IM_PI, 14);
        draw->PathLineTo(p(0.30f, 0.16f));
        draw->PathLineTo(p(0.42f, 0.28f));
        draw->PathLineTo(p(-0.42f, 0.28f));
        draw->PathLineTo(p(-0.30f, 0.16f));
        if (icon == Icon::Bell) draw->PathFillConcave(color);
        else draw->PathStroke(color, ImDrawFlags_Closed, t);
        draw->AddCircleFilled(p(0.0f, 0.38f), 0.09f * s, color);
        draw->AddCircleFilled(p(0.0f, -0.42f), 0.06f * s, color);
        if (icon == Icon::BellOff) draw->AddLine(p(-0.44f, -0.44f), p(0.44f, 0.44f), color, t * 1.2f);
        break;
    case Icon::Lock:
        // A padlock (rules that stay as they are): the shackle over its body.
        draw->PathArcTo(p(0.0f, -0.10f), 0.20f * s, IM_PI, 2.0f * IM_PI, 12);
        draw->PathLineTo(p(0.20f, 0.02f));
        draw->PathStroke(color, 0, t);
        draw->PathLineTo(p(-0.20f, 0.02f));
        draw->PathLineTo(p(-0.20f, -0.10f));
        draw->PathStroke(color, 0, t);
        draw->AddRectFilled(p(-0.34f, 0.0f), p(0.34f, 0.44f), color, 0.08f * s);
        break;
    case Icon::Dice:
        draw->AddRect(p(-0.40f, -0.40f), p(0.40f, 0.40f), color, 0.14f * s, 0, t);
        draw->AddCircleFilled(p(-0.18f, -0.18f), 0.07f * s, color);
        draw->AddCircleFilled(c, 0.07f * s, color);
        draw->AddCircleFilled(p(0.18f, 0.18f), 0.07f * s, color);
        break;
    case Icon::Mouse:
        draw->AddRect(p(-0.28f, -0.45f), p(0.28f, 0.45f), color, 0.28f * s, 0, t);
        draw->AddLine(p(0.0f, -0.38f), p(0.0f, -0.14f), color, t);
        break;
    case Icon::Gamepad:
        draw->AddRect(p(-0.50f, -0.28f), p(0.50f, 0.30f), color, 0.26f * s, 0, t);
        draw->AddLine(p(-0.34f, 0.0f), p(-0.14f, 0.0f), color, t);
        draw->AddLine(p(-0.24f, -0.10f), p(-0.24f, 0.10f), color, t);
        draw->AddCircleFilled(p(0.18f, 0.06f), 0.06f * s, color);
        draw->AddCircleFilled(p(0.32f, -0.06f), 0.06f * s, color);
        break;
    case Icon::Copy:
        draw->AddRect(p(-0.40f, -0.30f), p(0.16f, 0.40f), color, 0.08f * s, 0, t);
        draw->AddRect(p(-0.16f, -0.44f), p(0.40f, 0.20f), color, 0.08f * s, 0, t);
        break;
    case Icon::Download:
    {
        // An arrow down into a tray.
        draw->AddLine(p(0.0f, -0.44f), p(0.0f, 0.14f), color, t * 1.2f);
        const ImVec2 head[] = {p(-0.22f, -0.06f), p(0.0f, 0.16f), p(0.22f, -0.06f)};
        draw->AddPolyline(head, 3, color, 0, t * 1.2f);
        const ImVec2 tray[] = {p(-0.42f, 0.10f), p(-0.42f, 0.40f), p(0.42f, 0.40f), p(0.42f, 0.10f)};
        draw->AddPolyline(tray, 4, color, 0, t);
        break;
    }
    case Icon::Flask:
    {
        // A lab flask (test builds): a narrow neck widening into a cone, with its level.
        const ImVec2 outline[] = {p(-0.12f, -0.42f), p(-0.12f, -0.12f), p(-0.40f, 0.34f), p(-0.34f, 0.44f),
                                  p(0.34f, 0.44f),   p(0.40f, 0.34f),   p(0.12f, -0.12f), p(0.12f, -0.42f)};
        draw->AddPolyline(outline, 8, color, 0, t);
        draw->AddLine(p(-0.21f, -0.43f), p(0.21f, -0.43f), color, t);
        draw->AddLine(p(-0.27f, 0.12f), p(0.27f, 0.12f), color, t);
        break;
    }
    case Icon::Tag:
    {
        // A label tag (releases), pointing right, with its hole.
        const ImVec2 outline[] = {p(0.46f, 0.0f), p(0.18f, -0.28f), p(-0.44f, -0.28f), p(-0.44f, 0.28f),
                                  p(0.18f, 0.28f)};
        draw->AddPolyline(outline, 5, color, ImDrawFlags_Closed, t);
        draw->AddCircleFilled(p(-0.22f, 0.0f), 0.07f * s, color);
        break;
    }
    case Icon::Trophy:
    {
        // A cup (competitive play): the bowl with its two handles, the stem and the base.
        draw->PathLineTo(p(-0.30f, -0.42f));
        draw->PathLineTo(p(0.30f, -0.42f));
        draw->PathBezierCubicCurveTo(p(0.30f, -0.06f), p(0.14f, 0.10f), p(0.0f, 0.10f));
        draw->PathBezierCubicCurveTo(p(-0.14f, 0.10f), p(-0.30f, -0.06f), p(-0.30f, -0.42f));
        draw->PathFillConvex(color);
        draw->PathArcTo(p(-0.30f, -0.22f), 0.15f * s, 1.57f, 4.71f);
        draw->PathStroke(color, 0, t);
        draw->PathArcTo(p(0.30f, -0.22f), 0.15f * s, -1.57f, 1.57f);
        draw->PathStroke(color, 0, t);
        draw->AddLine(p(0.0f, 0.06f), p(0.0f, 0.30f), color, t * 1.3f);
        draw->AddRectFilled(p(-0.24f, 0.28f), p(0.24f, 0.42f), color, 0.04f * s);
        break;
    }
    case Icon::Gear:
    {
        // A gear's outline with eight teeth, and its hole.
        ImVec2 rim[32];
        for (int i = 0; i < 8; ++i)
        {
            const float a = float(i) * 0.785398f;
            const auto polar = [&](float angle, float radius) {
                return p(std::cos(angle) * radius, std::sin(angle) * radius);
            };
            rim[i * 4] = polar(a - 0.24f, 0.36f);
            rim[i * 4 + 1] = polar(a - 0.15f, 0.49f);
            rim[i * 4 + 2] = polar(a + 0.15f, 0.49f);
            rim[i * 4 + 3] = polar(a + 0.24f, 0.36f);
        }
        draw->AddPolyline(rim, 32, color, ImDrawFlags_Closed, t);
        draw->AddCircle(c, 0.15f * s, color, 0, t);
        break;
    }
    case Icon::Link:
        draw->AddRect(p(-0.42f, -0.30f), p(0.30f, 0.42f), color, 0.08f * s, 0, t);
        draw->AddLine(p(-0.04f, 0.04f), p(0.44f, -0.44f), color, t);
        draw->AddLine(p(0.14f, -0.44f), p(0.44f, -0.44f), color, t);
        draw->AddLine(p(0.44f, -0.44f), p(0.44f, -0.14f), color, t);
        break;
    case Icon::Close:
        draw->AddLine(p(-0.28f, -0.28f), p(0.28f, 0.28f), color, t * 1.3f);
        draw->AddLine(p(0.28f, -0.28f), p(-0.28f, 0.28f), color, t * 1.3f);
        break;
    case Icon::Medal:
        // A medal (competitive play): the ribbon's two bands over the disc.
        draw->AddLine(p(-0.24f, -0.44f), p(-0.04f, -0.06f), color, t * 1.6f);
        draw->AddLine(p(0.24f, -0.44f), p(0.04f, -0.06f), color, t * 1.6f);
        draw->AddCircle(p(0.0f, 0.18f), 0.24f * s, color, 0, t * 1.3f);
        draw->AddCircleFilled(p(0.0f, 0.18f), 0.11f * s, color);
        break;
    case Icon::Person:
        // A Mii: the head over rounded shoulders.
        draw->AddCircleFilled(p(0.0f, -0.20f), 0.20f * s, color);
        draw->PathArcTo(p(0.0f, 0.42f), 0.38f * s, 3.14159f, 6.28318f);
        draw->PathFillConvex(color);
        break;
    case Icon::Pitch:
    {
        // Outer pitch boundary.
        draw->AddRect(
            p(-0.46f, -0.32f),
            p( 0.46f,  0.32f),
            color,
            0.06f * s,
            0,
            t
        );

        // Halfway line: slight left and upward correction.
        draw->AddLine(
            {c.x - 0.25f, c.y - 0.32f * s - 0.25f},
            {c.x - 0.25f, c.y + 0.32f * s - 0.25f},
            color,
            t
        );

        // Center spot: intermediate offset, slightly higher.
        draw->AddCircle(
            {c.x + 0.25f, c.y + 0.25f},
            0.13f * s,
            color,
            0,
            t
        );

        break;
    }
    case Icon::Archive:
    {
        // A zip file: a page with a zipper down its middle.
        draw->AddRect(p(-0.32f, -0.42f), p(0.32f, 0.42f), color, s * 0.08f, 0, t);
        for (int i = 0; i < 4; ++i)
        {
            const float y = -0.34f + 0.13f * float(i);
            const float x = i % 2 ? 0.0f : -0.08f;
            draw->AddRectFilled(p(x, y), p(x + 0.08f, y + 0.07f), color);
        }
        draw->AddRect(p(-0.09f, 0.14f), p(0.09f, 0.32f), color, 0.0f, 0, t);
        break;
    }
    case Icon::More:
        for (int i = -1; i <= 1; ++i) draw->AddCircleFilled(p(0.28f * float(i), 0.0f), s * 0.075f, color);
        break;
    case Icon::Heart:
        // Two lobes and the point below them.
        draw->PathLineTo(p(0.0f, 0.40f));
        draw->PathBezierCubicCurveTo(p(-0.30f, 0.16f), p(-0.48f, 0.02f), p(-0.48f, -0.14f));
        draw->PathBezierCubicCurveTo(p(-0.48f, -0.32f), p(-0.34f, -0.42f), p(-0.22f, -0.42f));
        draw->PathBezierCubicCurveTo(p(-0.10f, -0.42f), p(-0.03f, -0.34f), p(0.0f, -0.24f));
        draw->PathBezierCubicCurveTo(p(0.03f, -0.34f), p(0.10f, -0.42f), p(0.22f, -0.42f));
        draw->PathBezierCubicCurveTo(p(0.34f, -0.42f), p(0.48f, -0.32f), p(0.48f, -0.14f));
        draw->PathBezierCubicCurveTo(p(0.48f, 0.02f), p(0.30f, 0.16f), p(0.0f, 0.40f));
        draw->PathFillConcave(color);
        break;
    case Icon::Chat:
        // A speech bubble, its tail at the lower left, with three dots.
        draw->AddRect(p(-0.46f, -0.38f), p(0.46f, 0.22f), color, 0.16f * s, 0, t);
        draw->AddTriangleFilled(p(-0.30f, 0.20f), p(-0.04f, 0.20f), p(-0.32f, 0.46f), color);
        for (int n = -1; n <= 1; ++n) draw->AddCircleFilled(p(0.21f * float(n), -0.08f), 0.065f * s, color);
        break;
    case Icon::Bug:
    {
        // A beetle: body, head, antennae and three legs a side.
        draw->AddEllipseFilled(p(0.0f, 0.10f), ImVec2{0.24f * s, 0.32f * s}, color);
        draw->AddCircleFilled(p(0.0f, -0.28f), 0.13f * s, color);
        draw->AddLine(p(-0.06f, -0.36f), p(-0.16f, -0.48f), color, t);
        draw->AddLine(p(0.06f, -0.36f), p(0.16f, -0.48f), color, t);
        for (int side = -1; side <= 1; side += 2)
        {
            const float x = float(side);
            draw->AddLine(p(0.20f * x, -0.06f), p(0.46f * x, -0.18f), color, t);
            draw->AddLine(p(0.22f * x, 0.10f), p(0.48f * x, 0.10f), color, t);
            draw->AddLine(p(0.20f * x, 0.26f), p(0.44f * x, 0.40f), color, t);
        }
        break;
    }
    case Icon::Bulb:
        // A light bulb (ideas): the glass, its neck and the screw base.
        draw->PathArcTo(p(0.0f, -0.12f), 0.30f * s, 2.45f, 7.0f);
        draw->PathStroke(color, 0, t);
        draw->AddLine(p(-0.23f, 0.07f), p(-0.14f, 0.22f), color, t);
        draw->AddLine(p(0.23f, 0.07f), p(0.14f, 0.22f), color, t);
        draw->AddRectFilled(p(-0.15f, 0.25f), p(0.15f, 0.33f), color, 0.03f * s);
        draw->AddRectFilled(p(-0.10f, 0.37f), p(0.10f, 0.45f), color, 0.03f * s);
        break;
    case Icon::Layers:
    {
        // Stacked tiles (what Recharged is built on): the top one, then the
        // edges of two below it.
        const ImVec2 top[] = {p(0.0f, -0.46f), p(0.48f, -0.20f), p(0.0f, 0.06f), p(-0.48f, -0.20f)};
        draw->AddPolyline(top, 4, color, ImDrawFlags_Closed, t);
        for (int i = 1; i <= 2; ++i)
        {
            const float y = -0.20f + 0.20f * float(i);
            const ImVec2 edge[] = {p(-0.48f, y), p(0.0f, y + 0.26f), p(0.48f, y)};
            draw->AddPolyline(edge, 3, color, 0, t);
        }
        break;
    }
    case Icon::Code:
    {
        // "</>" (the people who write the code).
        const ImVec2 left[] = {p(-0.17f, -0.27f), p(-0.46f, 0.0f), p(-0.17f, 0.27f)};
        const ImVec2 right[] = {p(0.17f, -0.27f), p(0.46f, 0.0f), p(0.17f, 0.27f)};
        draw->AddPolyline(left, 3, color, 0, t * 1.3f);
        draw->AddPolyline(right, 3, color, 0, t * 1.3f);
        draw->AddLine(p(0.08f, -0.40f), p(-0.08f, 0.40f), color, t * 1.3f);
        break;
    }
    case Icon::Clipboard:
        // A coach's clipboard: the board, its clip and two lines of notes.
        draw->AddRect(p(-0.32f, -0.34f), p(0.32f, 0.46f), color, s * 0.08f, 0, t);
        draw->AddRectFilled(p(-0.15f, -0.46f), p(0.15f, -0.24f), color, s * 0.05f);
        draw->AddLine(p(-0.15f, -0.02f), p(0.15f, -0.02f), color, t);
        draw->AddLine(p(-0.15f, 0.20f), p(0.07f, 0.20f), color, t);
        break;
    case Icon::Bracket:
    {
        // A tournament's bracket: four lines meeting in two, the two in one.
        for (const float y : {-0.40f, -0.12f, 0.12f, 0.40f})
            draw->AddLine(p(-0.46f, y), p(-0.18f, y), color, t);
        for (const float y : {-0.26f, 0.26f})
        {
            const float half = 0.14f;
            const ImVec2 arm[] = {p(-0.18f, y - half), p(-0.18f, y + half)};
            draw->AddPolyline(arm, 2, color, 0, t);
            draw->AddLine(p(-0.18f, y), p(0.10f, y), color, t);
        }
        const ImVec2 join[] = {p(0.10f, -0.26f), p(0.10f, 0.26f)};
        draw->AddPolyline(join, 2, color, 0, t);
        draw->AddLine(p(0.10f, 0.0f), p(0.30f, 0.0f), color, t);
        draw->AddCircleFilled(p(0.36f, 0.0f), 0.10f * s, color);
        break;
    }
    case Icon::Podium:
        // A leaderboard's podium: the winner's block in the middle, higher.
        draw->AddRectFilled(p(-0.46f, 0.02f), p(-0.17f, 0.42f), color, 0.04f * s);
        draw->AddRectFilled(p(-0.14f, -0.26f), p(0.14f, 0.42f), color, 0.04f * s);
        draw->AddRectFilled(p(0.17f, 0.14f), p(0.46f, 0.42f), color, 0.04f * s);
        draw->AddCircleFilled(p(0.0f, -0.40f), 0.07f * s, color);
        break;
    case Icon::Up:
    case Icon::Down:
    {
        const float y = icon == Icon::Up ? 1.0f : -1.0f;
        const ImVec2 points[] = {p(-0.3f, 0.15f * y), p(0.0f, -0.15f * y), p(0.3f, 0.15f * y)};
        draw->AddPolyline(points, 3, color, 0, t * 1.3f);
        break;
    }
    }
}
} // namespace

void DrawRegionFlag(ImDrawList* draw, ImVec2 pos, float height, char region)
{
    const float width = height * 1.5f;
    const ImVec2 max{pos.x + width, pos.y + height};
    const ImVec2 center{pos.x + width * 0.5f, pos.y + height * 0.5f};
    const ImU32 white = IM_COL32(245, 245, 245, 255);
    const float rounding = std::max(1.0f, height * 0.12f);
    switch (region)
    {
    case 'E':
    {
        // Thirteen stripes and the blue canton with a few stars.
        draw->AddRectFilled(pos, max, white, rounding);
        const float stripe = height / 13.0f;
        for (int n = 0; n < 13; n += 2)
            draw->AddRectFilled({pos.x, pos.y + stripe * float(n)}, {max.x, pos.y + stripe * float(n + 1)},
                                IM_COL32(178, 34, 52, 255), n == 0 || n == 12 ? rounding : 0.0f,
                                n == 0 ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersBottom);
        const ImVec2 canton{pos.x + width * 0.42f, pos.y + stripe * 7.0f};
        draw->AddRectFilled(pos, canton, IM_COL32(60, 59, 110, 255), rounding, ImDrawFlags_RoundCornersTopLeft);
        const float star = std::max(0.6f, height * 0.035f);
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 4; ++column)
                draw->AddCircleFilled({pos.x + (canton.x - pos.x) * (0.17f + 0.22f * float(column)),
                                       pos.y + (canton.y - pos.y) * (0.22f + 0.28f * float(row))},
                                      star, white, 6);
        break;
    }
    case 'P':
    {
        // Twelve gold stars in a circle on blue.
        draw->AddRectFilled(pos, max, IM_COL32(0, 51, 153, 255), rounding);
        const float radius = height * 0.30f, star = std::max(0.7f, height * 0.05f);
        for (int n = 0; n < 12; ++n)
        {
            const float angle = float(n) * 3.14159265f / 6.0f;
            draw->AddCircleFilled({center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius}, star,
                                  IM_COL32(255, 204, 0, 255), 6);
        }
        break;
    }
    case 'J':
        draw->AddRectFilled(pos, max, white, rounding);
        draw->AddCircleFilled(center, height * 0.30f, IM_COL32(188, 0, 45, 255));
        break;
    case 'K':
    {
        // The taegeuk (red over blue) and the four trigrams, simplified.
        draw->AddRectFilled(pos, max, white, rounding);
        const float radius = height * 0.24f;
        draw->PathArcTo(center, radius, 3.14159265f, 2.0f * 3.14159265f);
        draw->PathFillConvex(IM_COL32(205, 46, 58, 255));
        draw->PathArcTo(center, radius, 0.0f, 3.14159265f);
        draw->PathFillConvex(IM_COL32(0, 71, 160, 255));
        const ImU32 black = IM_COL32(20, 20, 20, 255);
        const float bar = std::max(1.0f, height * 0.08f);
        const float dx = width * 0.33f, dy = height * 0.30f;
        for (const float sx : {-1.0f, 1.0f})
            for (const float sy : {-1.0f, 1.0f})
            {
                const ImVec2 a{center.x + sx * dx, center.y + sy * dy};
                const ImVec2 along{-sy * height * 0.07f, sx * height * 0.07f};
                draw->AddLine({a.x - along.x, a.y - along.y}, {a.x + along.x, a.y + along.y}, black, bar);
            }
        break;
    }
    default:
        draw->AddRectFilled(pos, max, Col(color::dim), rounding);
        break;
    }
    draw->AddRect(pos, max, IM_COL32(0, 0, 0, 70), rounding, 0, 1.0f);
}

float Animate(ImGuiID id, bool target, float speed)
{
    const float goal = target ? 1.0f : 0.0f;
    float* value = ImGui::GetStateStorage()->GetFloatRef(id, goal);
    *value += (goal - *value) * std::min(1.0f, ImGui::GetIO().DeltaTime * speed);
    if (std::fabs(*value - goal) < 0.002f) *value = goal;
    return *value;
}

void TextColored(ImFont* font, const ImVec4& color, const char* text)
{
    ImGui::PushFont(font);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void SetTextGlows(ui::TextGlows* glows) { g_text_glows = glows; }

float TextGlowRoom(ImFont* font) { return std::ceil(3.0f * ui::kGlowSigmaPerPixel * FontSize(font)); }

void DrawLabelGlowing(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, ImU32 glow, const char* text)
{
    if (g_text_glows) g_text_glows->Draw(draw, font, FontSize(font), position, 0.0f, text, glow);
    DrawLabel(draw, font, position, color, text);
}


void TextWrappedColored(ImFont* font, const ImVec4& color, const char* text)
{
    ImGui::PushFont(font);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void DrawLabel(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text)
{
    draw->AddText(font, FontSize(font), position, color, text);
}

void DrawLabelShadowed(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float shadow)
{
    const float offset = Dp(shadow);
    ui::AddTextShade(draw, font, FontSize(font), Add(position, {offset, offset}), IM_COL32(0, 0, 0, 150), text);
    draw->AddText(font, FontSize(font), position, color, text);
}

ImVec2 TextSize(ImFont* font, const char* text)
{
    return font->CalcTextSizeA(FontSize(font), FLT_MAX, 0.0f, text);
}

bool ClickArea(const char* id, ImVec2 size, ImGuiButtonFlags flags)
{
    return ImGui::InvisibleButton(id, size, flags | ImGuiButtonFlags_EnableNav);
}

NavTarget LastNavTarget()
{
    return {ImGui::GetItemID(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
}

float Lean(float height) { return height * 0.25f; }

void FillLeaning(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float lean)
{
    if (lean < 0.0f) lean = Lean(max.y - min.y);
    lean = std::min(lean, max.x - min.x);
    const ImVec2 box[] = {{min.x + lean, min.y}, {max.x, min.y}, {max.x - lean, max.y}, {min.x, max.y}};
    draw->AddConvexPolyFilled(box, 4, color);
}

void OutlineLeaning(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float thickness, float lean)
{
    if (lean < 0.0f) lean = Lean(max.y - min.y);
    // The line stays inside the box, further in along its leaning sides.
    const float half = thickness * 0.5f, side = half * 1.28f;
    const ImVec2 box[] = {{min.x + lean + side, min.y + half}, {max.x - side, min.y + half},
                          {max.x - lean - side, max.y - half}, {min.x + side, max.y - half}};
    draw->AddPolyline(box, 4, color, ImDrawFlags_Closed, thickness);
}

void LeaningBox(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float shadow, float lean)
{
    const ImVec2 drop = Dp(shadow, shadow);
    if (shadow > 0.0f) FillLeaning(draw, Add(min, drop), Add(max, drop), Col(color::ink), lean);
    FillLeaning(draw, min, max, color, lean);
}

void FillCut(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float cut)
{
    const ImVec2 box[] = {min, {max.x - cut, min.y}, {max.x, min.y + cut}, max, {min.x, max.y}};
    draw->AddConvexPolyFilled(box, 5, color);
}

namespace
{
// The shape kept under `key`, else the one `make` makes (EdgedShape of what it
// draws, its place set). Those out of use are dropped once there are many.
template <typename Make> const Shape& FindShape(const std::string& key, Make make)
{
    const int frame = ImGui::GetFrameCount();
    auto found = sShapes.find(key);
    if (found == sShapes.end())
    {
        if (sShapes.size() >= 500)
            for (auto it = sShapes.begin(); it != sShapes.end();)
            {
                if (it->second.used >= frame - 1)
                {
                    ++it;
                    continue;
                }
                if (it->second.texture) sTextureFreer(sTextureContext, it->second.texture);
                it = sShapes.erase(it);
            }
        Shape shape;
        const std::vector<std::uint8_t> rgba = make(shape);
        if (!rgba.empty()) shape.texture = sTextureMaker(sTextureContext, shape.width, shape.height, rgba.data());
        found = sShapes.emplace(key, shape).first;
    }
    found->second.used = frame;
    return found->second;
}

// `shape` at `at`, a whole pixel of the screen.
void DrawShape(ImDrawList* draw, const Shape& shape, ImVec2 at, ImU32 color)
{
    if (!shape.texture) return;
    const float density = Density();
    const ImVec2 min{(at.x + float(shape.x)) / density, (at.y + float(shape.y)) / density};
    draw->AddImage(shape.texture, min, {min.x + float(shape.width) / density, min.y + float(shape.height) / density},
                   {0, 0}, {1, 1}, color);
}

// A shape about `size` big about its middle, with its edge: `cover(times,
// middle, size, mask)` draws it, all its measures `times` as large, into a
// mask. It is moved and sized by up to half a pixel, so that its lines lie on
// whole pixels. False where no texture can be made.
template <typename Cover>
bool DrawSmooth(ImDrawList* draw, const char* name, ImVec2 center, float size, ImU32 color, Edge edge, Cover cover)
{
    if (!sTextureMaker || !sTextureFreer) return false;
    const float density = Density(), pixels = std::round(size * density * 4.0f) * 0.25f;
    const float outline = Dp(edge.outline) * density, shadow = Dp(edge.shadow) * density;
    char key[64];
    std::snprintf(key, sizeof key, "%s %.2f %.2f %.2f", name, double(pixels), double(outline), double(shadow));
    const Shape& shape = FindShape(key, [&](Shape& made) {
        constexpr int times = 4;
        const int room = int(std::ceil(pixels * 0.66f + outline)) + 2;
        made.x = made.y = -room;
        made.width = made.height = 2 * room + 1 + int(std::ceil(shadow));
        const float middle = (float(room) + 0.5f) * float(times);
        ShapeMask best;
        float least = 0.0f;
        for (const float more : {0.0f, 0.25f, -0.25f, 0.5f, -0.5f})
        {
            ShapeMask mask(made.width * times, made.height * times);
            cover(float(times), ImVec2{middle, middle}, (pixels + more) * float(times), mask);
            const float blur = FitToGrid(mask, times);
            if (best.cover.empty() || blur < least * 0.97f)
            {
                least = blur;
                best = std::move(mask);
            }
            if (pixels > 28.0f) break; // (a large one is sharp enough)
        }
        return EdgedShape(best, times, outline, shadow);
    });
    DrawShape(draw, shape, {std::floor(center.x * density), std::floor(center.y * density)}, color);
    return true;
}

// Into `mask` what `paint(list)` draws in white.
template <typename Paint> void CoverDrawn(ShapeMask& mask, Paint paint)
{
    static const ui::Picture white{1, 1, {255, 255, 255, 255}};
    ImDrawList list(ImGui::GetDrawListSharedData());
    list._ResetForNewFrame();
    list.Flags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
    list.PushTextureID(ui::PictureTexture(white));
    list.PushClipRect({0.0f, 0.0f}, {float(mask.width), float(mask.height)});
    paint(&list);
    const ui::Picture picture = ui::Rasterize(list, mask.width, mask.height);
    for (std::size_t n = 0; n < mask.cover.size() && picture; ++n)
        mask.cover[n] = float(picture.rgba[n * 4 + 3]) / 255.0f;
}

// The letters DrawTracked draws, from `position` on, each on a whole `pixel`
// (between two, its sides would blur).
void PutLetters(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking,
                float size, float pixel);

// The edge of a label whose letters begin at `position`, a whole pixel.
void DrawLabelEdge(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking,
                   float size, Edge edge)
{
    if (!sTextureMaker || !sTextureFreer || !*text) return;
    const float density = Density(), outline = Dp(edge.outline) * density, shadow = Dp(edge.shadow) * density;
    char key[96];
    std::snprintf(key, sizeof key, "%p %.2f %.2f %.2f %.2f ", static_cast<void*>(font), double(size * density),
                  double(tracking * density), double(outline), double(shadow));
    const Shape& shape = FindShape(key + std::string(text), [&](Shape& made) -> std::vector<std::uint8_t> {
        constexpr int times = 4;
        const ImFontAtlas* atlas = font->ContainerAtlas;
        ImDrawList letters(ImGui::GetDrawListSharedData());
        letters._ResetForNewFrame();
        letters.PushTextureID(atlas->TexID);
        letters.PushClipRect({-1.0e6f, -1.0e6f}, {1.0e6f, 1.0e6f});
        PutLetters(&letters, font, {0.0f, 0.0f}, IM_COL32_WHITE, text, tracking * density * float(times),
                   size * density * float(times), float(times));
        if (letters.VtxBuffer.empty()) return {};
        ImVec2 min = letters.VtxBuffer[0].pos, max = min;
        for (const ImDrawVert& vertex : letters.VtxBuffer)
        {
            min = {std::min(min.x, vertex.pos.x), std::min(min.y, vertex.pos.y)};
            max = {std::max(max.x, vertex.pos.x), std::max(max.y, vertex.pos.y)};
        }
        const int room = int(std::ceil(outline)) + 1;
        made.x = int(std::floor(min.x / float(times))) - room;
        made.y = int(std::floor(min.y / float(times))) - room;
        made.width = int(std::ceil(max.x / float(times) + std::max(outline, shadow))) + 1 - made.x;
        made.height = int(std::ceil(max.y / float(times) + std::max(outline, shadow))) + 1 - made.y;
        ShapeMask mask(made.width * times, made.height * times);
        if (!ui::CoverLetters(letters, *atlas, made.x * times, made.y * times, mask.width, mask.height, mask.cover))
            return {};
        return EdgedShape(mask, times, outline, shadow, false);
    });
    DrawShape(draw, shape, {position.x * density, position.y * density}, color);
}

// A label in the menus' capitals as it fits into `room`.
struct Caps
{
    std::string text;
    ImFont* font = nullptr;
    float size = 0.0f;
    float tracking = 0.0f;
    float width = 0.0f;
};

Caps FitCaps(const char* label, ImFont* font, float tracking, float room)
{
    Caps caps{texts::Upper(label), font, FontSize(font), tracking, 0.0f};
    const auto measure = [&] { caps.width = TrackedWidth(caps.font, caps.text.c_str(), caps.tracking, caps.size); };
    measure();
    if (caps.width <= room) return caps;
    caps.tracking = 0.0f;
    measure();
    if (caps.width > room && font == g_fonts.caps)
    {
        caps.font = g_fonts.small_caps;
        caps.size = FontSize(caps.font);
        measure();
    }
    if (caps.width > room)
    {
        caps.size *= std::max(0.62f, room / caps.width);
        measure();
    }
    return caps;
}

void DrawFitted(ImDrawList* draw, const Caps& caps, ImVec2 position, ImU32 color, Edge edge)
{
    DrawCaps(draw, caps.font, position, color, caps.text.c_str(), caps.tracking, edge, caps.size);
}

// The font of a button's label, by the button's height.
ImFont* ButtonFont(float height) { return height >= Dp(34) ? g_fonts.caps : g_fonts.small_caps; }
float ButtonTracking() { return Dp(0.5f); }
float ButtonIcon(float height) { return height >= Dp(34) ? Dp(15) : Dp(13); }
float ButtonGap() { return Dp(10); }
// How far a button's shadow drops, in dp.
float ButtonShadow(float height) { return height >= Dp(34) ? 4.0f : 3.0f; }

// An icon and a label in the middle of a leaning box.
void DrawButtonLabel(ImDrawList* draw, ImVec2 min, ImVec2 size, const char* label, Icon icon, ImU32 ink, Edge edge)
{
    const float mark = icon == Icon::None ? 0.0f : ButtonIcon(size.y);
    const float gap = icon == Icon::None || !*label ? 0.0f : ButtonGap();
    const float room = std::max(Dp(8), size.x - 2.0f * Lean(size.y) - Dp(8) - mark - gap);
    const Caps caps = FitCaps(label, ButtonFont(size.y), ButtonTracking(), room);
    const float left = std::floor(min.x + (size.x - (caps.width + mark + gap)) * 0.5f), middle = min.y + size.y * 0.5f;
    if (icon != Icon::None) DrawIconEdged(draw, icon, {left + mark * 0.5f, middle}, mark, ink, edge);
    DrawFitted(draw, caps, {left + mark + gap, std::floor(middle - caps.size * 0.49f)}, ink, edge);
}

// A button's state this frame, its invisible button already made.
struct Press
{
    bool pressed, held;
    float hover;
    float reach; // how far it widens at each side, under the pointer and more while held
};
// `reach`: that far under the pointer, half as far again while held.
Press ButtonArea(const char* id, ImVec2 size, bool enabled, float reach = 0.0f)
{
    ImGui::BeginDisabled(!enabled);
    // The keyboard's and gamepads' frame leans as the button does.
    ImGui::PushStyleColor(ImGuiCol_NavCursor, 0);
    const bool pressed = ClickArea(id, size);
    ImGui::PopStyleColor();
    const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    const float hover = Animate(ImGui::GetID("##hover"), hovered && enabled, 12.0f);
    reach *= hover + 0.5f * Animate(ImGui::GetID("##held"), held && enabled, 18.0f);
    if (const ImGuiContext& g = *GImGui; g.NavId == ImGui::GetItemID() && g.NavCursorVisible)
    {
        // (Around the button's shadow too.)
        const ImVec2 room{Dp(8) + reach, Dp(6)}, min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        auto* draw = ImGui::GetWindowDrawList();
        const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
        draw->PushClipRect({clip.Min.x - room.x, clip.Min.y}, {clip.Max.x + room.x, clip.Max.y});
        OutlineLeaning(draw, {min.x - room.x, min.y - room.y}, {max.x + room.x, max.y + room.y},
                       ImGui::GetColorU32(ImGuiCol_NavCursor), Dp(2));
        draw->PopClipRect();
    }
    ImGui::EndDisabled();
    return {pressed && enabled, held && enabled, hover, reach};
}

// How far a button widens under the pointer.
float ButtonReach(float height) { return height >= Dp(34) ? Dp(6) : Dp(4); }

// Draws a button's box, wider by its reach, also past the window's contents.
template <typename Paint> void DrawWidened(ImDrawList* draw, ImVec2 pos, ImVec2 size, const Press& press, Paint paint)
{
    const ImRect clip = ImGui::GetCurrentWindow()->ClipRect;
    const float past = press.reach > 0.0f ? press.reach + Dp(5) : 0.0f;
    draw->PushClipRect({clip.Min.x - past, clip.Min.y}, {clip.Max.x + past, clip.Max.y});
    paint(ImVec2{pos.x - press.reach, pos.y}, ImVec2{pos.x + size.x + press.reach, pos.y + size.y});
    draw->PopClipRect();
}

// An accent box's colour under the pointer and pressed.
ImVec4 Lit(const ImVec4& fill, const Press& press)
{
    if (press.held) return Mix(fill, color::ink, 0.18f);
    return Mix(fill, ImVec4{1, 1, 1, 1}, 0.18f * press.hover);
}
} // namespace

void DrawCaps(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking,
              Edge edge, float size)
{
    if (size <= 0.0f) size = FontSize(font);
    if (edge.outline > 0.0f || edge.shadow > 0.0f)
    {
        const float density = Density();
        position = {std::round(position.x * density) / density, std::floor(position.y * density) / density};
        DrawLabelEdge(draw, font, position, color, text, tracking, size, edge);
    }
    DrawTracked(draw, font, position, color, text, tracking, size);
}

void DrawIconEdged(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color, Edge edge)
{
    if (icon == Icon::None || (color & IM_COL32_A_MASK) == 0) return;
    char name[16];
    std::snprintf(name, sizeof name, "icon %d", int(icon));
    const bool drawn = DrawSmooth(draw, name, center, size, color, edge, [&](float times, ImVec2 c, float s, ShapeMask& mask) {
        if (icon != Icon::Discord)
            return CoverDrawn(mask, [&](ImDrawList* list) { PaintIcon(list, icon, c, s, IM_COL32_WHITE, times); });
        const DiscordSymbolRaster mark = RasterizeDiscordSymbol(int(std::lround(s * kDiscordIcon)));
        const int left = int(std::lround(c.x)) - mark.width / 2, top = int(std::lround(c.y)) - mark.height / 2;
        for (int y = 0; y < mark.height; ++y)
            for (int x = 0; x < mark.width; ++x)
                mask.cover[std::size_t(top + y) * std::size_t(mask.width) + std::size_t(left + x)] =
                    float(mark.alpha[std::size_t(y) * std::size_t(mark.width) + std::size_t(x)]) / 255.0f;
    });
    if (!drawn) PaintIcon(draw, icon, center, size, color);
}

void DrawIcon(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color)
{
    DrawIconEdged(draw, icon, center, size, color, {});
}

void DrawStatus(ImDrawList* draw, ImVec2 center, const ImVec4& color, bool filled)
{
    const ImVec2 half = Dp(4.5f, 6), min = Sub(center, half), max = Add(center, half);
    const float lean = half.y * 0.6f;
    if (filled) LeaningBox(draw, min, max, Col(color), 1.5f, lean);
    else OutlineLeaning(draw, min, max, Col(color), Dp(1.5f), lean);
}

void DrawIconTile(ImDrawList* draw, ImVec2 center, ImVec2 size, Icon icon, float icon_size, const ImVec4& fill,
                  float alpha)
{
    const ImVec2 min{std::floor(center.x - size.x * 0.5f), std::floor(center.y - size.y * 0.5f)}, max = Add(min, size);
    const float lean = size.y * 0.185f, shadow = Dp(3);
    FillLeaning(draw, {min.x + shadow, min.y + shadow}, {max.x + shadow, max.y + shadow}, Col(color::ink, alpha), lean);
    FillLeaning(draw, min, max, Col(fill, alpha), lean);
    DrawIconEdged(draw, icon, {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f}, icon_size, Col(color::text, alpha),
                  kOnAccent);
}

bool LinkCard(const char* id, Icon icon, const char* title, const char* text, ImVec2 size)
{
    const auto& fonts = CurrentFonts();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos(), max = Add(pos, size), drop = Dp(4, 4);
    const bool pressed = ClickArea(id, size), held = ImGui::IsItemActive();
    const ImGuiID item = ImGui::GetItemID();
    const float hover = Animate(item, ImGui::IsItemHovered(), 12.0f);
    // Under the pointer it widens and lights up, as the buttons do.
    const Press press{pressed, held, hover,
                      ButtonReach(size.y) * (hover + 0.5f * Animate(ImHashStr("##held", 0, item), held, 18.0f))};
    DrawWidened(draw, pos, size, press, [&](ImVec2 from, ImVec2 to) {
        FillCut(draw, Add(from, drop), Add(to, drop), Col(color::ink), Dp(14));
        FillCut(draw, from, to, Col(Mix(color::card, color::raised, hover)), Dp(14));
    });
    const float middle = pos.y + size.y * 0.5f, left = pos.x + Dp(68), room = max.x - Dp(30) - left;
    DrawIconTile(draw, {pos.x + Dp(35), middle}, Dp(40, 38), icon, Dp(18), Lit(color::accent, press));
    const float line = FontSize(fonts.caption);
    const float lines = std::min(fonts.caption->CalcTextSizeA(line, FLT_MAX, room, text).y, line * 2.0f);
    const Caps caps = FitCaps(title, fonts.caps, ButtonTracking(), room);
    const float top = std::floor(middle - (caps.size + Dp(4) + lines) * 0.5f);
    DrawFitted(draw, caps, {left, top}, Col(color::text), kShadowed);
    const ImVec2 at{left, std::floor(top + caps.size + Dp(4))};
    const ImVec4 clip{at.x, at.y, max.x, at.y + line * 2.0f + Dp(1)};
    draw->AddText(fonts.caption, line, at, Col(Mix(color::soft, color::text, hover)), text, nullptr, room, &clip);
    DrawChevron(draw, {max.x - Dp(18) + Dp(2) * hover, middle}, Dp(10), Col(Mix(color::muted, color::text, hover)));
    return pressed;
}

namespace
{
// How far a sidebar button reaches out under the pointer.
float NavReach() { return Dp(13); }
// The width a sidebar button's state takes at its right end.
float NavStatus() { return Dp(11); }

// Two waves going out to both sides from behind an icon `size` big and fading,
// then a pause, over and over; `strength` (0..1) fades them all. They begin
// where the Live icon's own outer waves are.
void DrawWaves(ImDrawList* draw, ImVec2 center, float size, float strength)
{
    constexpr double kEvery = 2.2, kApart = 0.35, kLong = 1.1; // seconds
    const double now = std::fmod(ImGui::GetTime(), kEvery);
    for (const double start : {0.0, kApart})
    {
        const float part = float((now - start) / kLong);
        if (part <= 0.0f || part >= 1.0f) continue;
        const float gone = 1.0f - (1.0f - part) * (1.0f - part); // slower towards the end
        const float radius = size * (0.45f + 0.55f * gone);
        const ImU32 color = Col(color::text, strength * (1.0f - part * part));
        for (const float side : {0.0f, IM_PI})
        {
            draw->PathArcTo(center, radius, side - IM_PI * 0.28f, side + IM_PI * 0.28f, 16);
            draw->PathStroke(color, 0, std::max(1.5f, size * 0.11f));
        }
    }
}

// A sidebar button: an accent box that leaves the window's left edge and
// reaches out under the pointer. Its icon and name. `status`, when given, is
// the colour of its right end, a strip of its own. `waves`: how strongly its
// icon sends out waves.
void DrawNavButton(ImDrawList* draw, ImVec2 pos, ImVec2 size, const char* label, Icon icon, const Press& press,
                   bool enabled, float label_room, float* label_end, const ImVec4* status = nullptr, float waves = 0.0f)
{
    const float right = pos.x + size.x + press.reach, lean = size.y * 0.3f;
    // From `from` (the window's edge: upright there) to `to`, at the top.
    const auto part = [&](float from, float to, float by, ImU32 color) {
        const float left = from > pos.x ? lean : 0.0f;
        const ImVec2 box[] = {{from + by, pos.y + by}, {to + by, pos.y + by}, {to - lean + by, pos.y + size.y + by},
                              {from - left + by, pos.y + size.y + by}};
        draw->AddConvexPolyFilled(box, 4, color);
    };
    part(pos.x, right, Dp(4), Col(color::ink));
    const ImU32 fill = Col(enabled ? Lit(color::accent, press) : color::raised);
    if (!status) part(pos.x, right, 0.0f, fill);
    else
    {
        const float strip = right - NavStatus() + Dp(4);
        part(pos.x, right, 0.0f, Col(color::ink));
        part(pos.x, strip - Dp(4), 0.0f, fill);
        part(strip, right, 0.0f, Col(enabled ? Lit(*status, press) : color::border));
    }
    const ImU32 ink = Col(enabled ? color::text : color::muted);
    const Edge edge = enabled ? kOnAccent : kShadowed;
    const float middle = pos.y + size.y * 0.5f, left = pos.x + Dp(56);
    // (The play sign is a filled one: a little smaller beside the drawn ones.)
    if (waves > 0.0f) DrawWaves(draw, {pos.x + Dp(34), middle}, Dp(17), waves);
    DrawIconEdged(draw, icon, {pos.x + Dp(34), middle}, icon == Icon::Play ? Dp(15) : Dp(17), ink, edge);
    const Caps caps = FitCaps(label, g_fonts.caps, ButtonTracking(), label_room - left);
    DrawFitted(draw, caps, {left, std::floor(middle - caps.size * 0.49f)}, ink, edge);
    if (label_end) *label_end = left + caps.width;
}
} // namespace

bool NavItem(const char* label, Icon icon, float width, float height, bool pulse)
{
    ImGui::PushID(label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const Press press = ButtonArea("##nav", {width, height}, true, NavReach());
    DrawNavButton(ImGui::GetWindowDrawList(), pos, {width, height}, label, icon, press, true,
                  pos.x + width - height * 0.3f - Dp(6), nullptr, nullptr,
                  Animate(ImGui::GetID("##pulse"), pulse, 4.0f));
    ImGui::PopID();
    return press.pressed;
}

namespace
{
// An open group's rows in the sidebar, and the room over and under them.
float NavPageRow() { return Dp(30); }
float NavPagesTop() { return Dp(9); }
float NavPagesBottom() { return Dp(3); }
} // namespace

float NavGroupPagesHeight(std::size_t pages)
{
    return NavPagesTop() + NavPageRow() * float(pages) + NavPagesBottom();
}

int NavGroup(const char* label, Icon icon, bool open, const std::vector<NavPage>& pages, float width, float height,
             const ImVec4* status, NavTarget* rows)
{
    if (rows) std::fill(rows, rows + 1 + pages.size(), NavTarget{});
    ImGui::PushID(label);
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float shown = Animate(ImGui::GetID("##open"), open, 11.0f);
    const float below = pages.empty() ? 0.0f : NavGroupPagesHeight(pages.size()) * shown;
    const bool enabled = !(GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled);
    int clicked = -1;

    const Press press = ButtonArea("##group", {width, height}, true, NavReach());
    if (press.pressed) clicked = 0;
    if (rows) rows[0] = LastNavTarget();
    const float right = pos.x + width - height * 0.3f - (status ? NavStatus() : 0.0f), middle = pos.y + height * 0.5f;
    float end = 0.0f;
    DrawNavButton(draw, pos, {width, height}, label, icon, press, enabled, right - (pages.empty() ? Dp(6) : Dp(14)),
                  &end, status);
    if (!pages.empty())
    {
        // Down while folded, up while open; after the name, or further left
        // where there is room (in line with the others).
        const int turn = int(std::lround(8.0f * shown));
        char name[16];
        std::snprintf(name, sizeof name, "fold %d", turn);
        const ImVec2 at{std::max(right - Dp(19) + (status ? NavStatus() : 0.0f), end + Dp(17)), middle};
        DrawSmooth(draw, name, at, Dp(8), Col(color::text), kOnAccent,
                   [&](float, ImVec2 c, float s, ShapeMask& mask) {
                       const float y = 0.25f * s * (1.0f - float(turn) / 4.0f);
                       const ImVec2 points[] = {{c.x - s * 0.5f, c.y - y}, {c.x, c.y + y}, {c.x + s * 0.5f, c.y - y}};
                       CoverDrawn(mask, [&](ImDrawList* list) {
                           list->AddPolyline(points, 3, IM_COL32_WHITE, 0, s * 0.225f);
                       });
                   });
    }

    // The pages under the button, the one shown marked at its left.
    if (shown > 0.01f && !pages.empty())
    {
        const float top = pos.y + height;
        draw->PushClipRect({pos.x, top}, {pos.x + width + Dp(8), top + below}, true);
        int n = 0;
        for (const NavPage& page : pages)
        {
            const float y = top + NavPagesTop() + NavPageRow() * float(n++), line = y + NavPageRow() * 0.5f;
            const ImVec2 row{width - Dp(16), NavPageRow()};
            ImGui::SetCursorScreenPos({pos.x + Dp(16), y});
            ImGui::PushID(n);
            // The rows of a folding panel are for the mouse only.
            if (open ? ClickArea("##page", row) : ImGui::InvisibleButton("##page", row)) clicked = n;
            if (rows && open) rows[n] = LastNavTarget();
            const float over = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered() || page.selected, 12.0f);
            ImGui::PopID();
            if (page.selected)
                draw->AddRectFilled({pos.x + Dp(24), line - Dp(8)}, {pos.x + Dp(28), line + Dp(8)},
                                    Col(color::accent, shown));
            const ImU32 ink = Col(Mix(color::muted, color::text, over), shown);
            DrawIcon(draw, page.icon, {pos.x + Dp(48), line}, Dp(15), ink);
            const Caps caps = FitCaps(page.label, g_fonts.small_caps, Dp(0.6f), width - Dp(69));
            DrawFitted(draw, caps, {pos.x + Dp(69), std::floor(line - caps.size * 0.49f)}, ink, {});
        }
        draw->PopClipRect();
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({width, height + below});
    ImGui::PopID();
    return clicked;
}

float ButtonWidth(const char* label, Icon icon, float height)
{
    const float mark = icon == Icon::None ? 0.0f : ButtonIcon(height) + (*label ? ButtonGap() : 0.0f);
    return std::ceil(TrackedWidth(ButtonFont(height), texts::Upper(label).c_str(), ButtonTracking()) + mark
                     + 2.0f * Lean(height) + Dp(20));
}

bool PrimaryButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon, const ImVec4* fill)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const Press press = ButtonArea("##primary", size, enabled, ButtonReach(size.y));
    auto* draw = ImGui::GetWindowDrawList();
    DrawWidened(draw, pos, size, press, [&](ImVec2 min, ImVec2 max) {
        LeaningBox(draw, min, max, Col(enabled ? Lit(fill ? *fill : color::accent, press) : color::raised),
                   ButtonShadow(size.y));
    });
    DrawButtonLabel(draw, pos, size, label, icon, Col(enabled ? color::text : color::muted),
                    enabled ? kOnAccent : kShadowed);
    ImGui::PopID();
    return press.pressed;
}

bool SecondaryButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const Press press = ButtonArea("##secondary", size, enabled, ButtonReach(size.y));
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec4 fill = press.held ? Mix(color::card, color::accent, 0.35f)
                                   : Mix(color::card, color::raised, press.hover);
    DrawWidened(draw, pos, size, press, [&](ImVec2 min, ImVec2 max) {
        LeaningBox(draw, min, max, Col(fill), ButtonShadow(size.y));
        OutlineLeaning(draw, min, max, Col(enabled ? color::text : color::border),
                       Dp(size.y >= Dp(34) ? 2.0f : 1.5f));
    });
    DrawButtonLabel(draw, pos, size, label, icon, Col(enabled ? color::text : color::dim), kShadowed);
    ImGui::PopID();
    return press.pressed;
}

bool GhostButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const Press press = ButtonArea("##ghost", size, enabled, ButtonReach(size.y));
    auto* draw = ImGui::GetWindowDrawList();
    if (press.hover > 0.0f || press.held)
        DrawWidened(draw, pos, size, press, [&](ImVec2 min, ImVec2 max) {
            FillLeaning(draw, min, max, Col(color::raised, press.held ? 1.0f : 0.8f * press.hover));
        });
    DrawButtonLabel(draw, pos, size, label, icon,
                    Col(enabled ? Mix(color::soft, color::text, press.hover) : color::dim),
                    {});
    ImGui::PopID();
    return press.pressed;
}

namespace
{
ImVec2 Widened(const char* label, Icon icon, MinSize least)
{
    return {std::max(least.size.x, ButtonWidth(label, icon, least.size.y)), least.size.y};
}
} // namespace

bool PrimaryButton(const char* id, const char* label, MinSize size, bool enabled, Icon icon)
{
    return PrimaryButton(id, label, Widened(label, icon, size), enabled, icon);
}

bool SecondaryButton(const char* id, const char* label, MinSize size, bool enabled, Icon icon)
{
    return SecondaryButton(id, label, Widened(label, icon, size), enabled, icon);
}

bool GhostButton(const char* id, const char* label, MinSize size, bool enabled, Icon icon)
{
    return GhostButton(id, label, Widened(label, icon, size), enabled, icon);
}

bool ValueButton(const char* id, const char* action, float width, bool enabled,
                 const std::function<void(ImDrawList*, ImVec2, ImVec2)>& value, const ImVec4* tint)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos(), size{width, ImGui::GetFrameHeight()};
    const ImVec2 end{pos.x + size.x, pos.y + size.y};
    const Press press = ButtonArea("##value", size, enabled);
    if (enabled && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    auto* draw = ImGui::GetWindowDrawList();
    const float line = std::max(1.0f, Dp(1));
    draw->AddRectFilled(pos, end, Col(Mix(ImGui::GetStyleColorVec4(ImGuiCol_FrameBg),
                                          ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered), press.hover)));
    // The action's cell: one width for the short names, so boxes under each
    // other line up; wider for a long one, at most half the box.
    const float cell = std::min(std::max(ButtonWidth(action, Icon::None, size.y), Dp(122)), std::floor(width * 0.5f));
    const ImVec2 at{end.x - cell, pos.y};
    draw->AddRectFilled(at, end, Col(enabled ? Lit(tint ? *tint : color::accent, press) : color::raised));
    draw->AddRect(pos, end, Col(color::border), 0.0f, 0, line);
    DrawButtonLabel(draw, at, {cell, size.y}, action, Icon::None, Col(enabled ? color::text : color::muted),
                    enabled ? kOnAccent : kShadowed);
    const ImVec2 min{pos.x + Dp(12), pos.y}, max{at.x - Dp(10), end.y};
    draw->PushClipRect(min, max, true);
    value(draw, min, max);
    draw->PopClipRect();
    ImGui::PopID();
    return press.pressed;
}

bool PlayButton(const char* id, const char* label, ImVec2 size, bool enabled)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const Press press = ButtonArea("##play", size, enabled, Dp(8));
    auto* draw = ImGui::GetWindowDrawList();
    const float lean = size.y * 0.242f;
    DrawWidened(draw, pos, size, press, [&](ImVec2 min, ImVec2 max) {
        LeaningBox(draw, min, max, Col(enabled ? Lit(color::accent, press) : color::raised), 6.0f, lean);
    });
    // The play sign and the label, together in the middle.
    const ImU32 ink = Col(enabled ? color::text : color::muted);
    const Edge edge = enabled ? Edge{2.0f, 4.0f} : Edge{0.0f, 3.0f};
    const float sign = Dp(24), gap = Dp(12), middle = pos.y + size.y * 0.5f;
    const Caps caps = FitCaps(label, g_fonts.play, 0.0f, size.x - 2.0f * lean - Dp(8) - sign - gap);
    const float left = std::floor(pos.x + (size.x - (sign + gap + caps.width)) * 0.5f);
    DrawIconEdged(draw, Icon::Play, {left + sign * 0.5f, middle}, sign, ink, edge);
    DrawFitted(draw, caps, {left + sign + gap, std::floor(middle - caps.size * 0.49f)}, ink, edge);
    ImGui::PopID();
    return press.pressed;
}

float CheckboxWidth(const char* label, ImFont* font)
{
    return Dp(kCheckbox) + (label ? Dp(10) + TextSize(font ? font : g_fonts.body, label).x : 0.0f);
}

bool Checkbox(const char* id, bool* value, const char* label, ImFont* font)
{
    if (!font) font = g_fonts.body;
    ImGui::PushID(id);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float side = Dp(kCheckbox);
    const bool pressed = ClickArea("##box", {CheckboxWidth(label, font), side});
    if (pressed) *value = !*value;
    const float hover = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered(), 12.0f);
    const float on = Animate(ImGui::GetID("##on"), *value, 18.0f);
    auto* draw = ImGui::GetWindowDrawList();
    // Off, an empty field in a clear frame; on, an accent box with a tick.
    const ImVec2 pos{std::floor(at.x), std::floor(at.y)}, max{pos.x + side, pos.y + side};
    const float frame = Dp(2), shadow = Dp(2);
    const ImVec4 fill = Mix(color::accent, color::accent_hi, hover);
    // Its parts lie beside each other: disabled, one would show through another.
    const ImU32 edge = Col(Mix(Mix(color::muted, color::text, hover), fill, on)), ink = Col(color::ink, on);
    const ImVec2 in_min{pos.x + frame, pos.y + frame}, in_max{max.x - frame, max.y - frame};
    draw->AddRectFilled({pos.x + shadow, max.y}, {max.x + shadow, max.y + shadow}, ink);
    draw->AddRectFilled({max.x, pos.y + shadow}, {max.x + shadow, max.y}, ink);
    draw->AddRectFilled(pos, {max.x, in_min.y}, edge);
    draw->AddRectFilled({pos.x, in_max.y}, max, edge);
    draw->AddRectFilled({pos.x, in_min.y}, {in_min.x, in_max.y}, edge);
    draw->AddRectFilled({in_max.x, in_min.y}, {max.x, in_max.y}, edge);
    draw->AddRectFilled(in_min, in_max, Col(Mix(Mix(color::field, color::raised, hover), fill, on)));
    DrawIconEdged(draw, Icon::Check, {pos.x + side * 0.5f, pos.y + side * 0.5f}, Dp(16), Col(color::text, on),
                  kOnAccent);
    if (label)
        DrawLabel(draw, font, {max.x + Dp(10), pos.y + (side - FontSize(font)) * 0.5f}, Col(color::text), label);
    ImGui::PopID();
    return pressed;
}

bool MenuAction(const char* id, const char* label, float width)
{
    ImGui::PushID(id);
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size{width, Dp(38)};
    const bool pressed = ClickArea("##row", size);
    const float hover = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered(), 14.0f);
    auto* draw = ImGui::GetWindowDrawList();
    if (hover > 0.0f) draw->AddRectFilled(pos, Add(pos, size), Col(color::raised, 0.8f * hover));
    const ImU32 ink = Col(Mix(color::soft, color::text, hover));
    DrawLabel(draw, fonts.body, {pos.x + Dp(12), pos.y + (size.y - FontSize(fonts.body)) * 0.5f}, ink, label);
    DrawChevron(draw, {pos.x + width - Dp(18), pos.y + size.y * 0.5f}, Dp(12), ink);
    ImGui::PopID();
    return pressed;
}

void MenuSeparator(float width)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float height = Dp(9);
    ImGui::Dummy({width, height});
    // A filled hairline: long 1 px AddLine strokes break up in SDL's software renderer.
    ImGui::GetWindowDrawList()->AddRectFilled({pos.x + Dp(8), pos.y + height * 0.5f - Dp(0.5f)},
                                              {pos.x + width - Dp(8), pos.y + height * 0.5f + Dp(0.5f)},
                                              Col(color::border));
}

bool Segmented(const char* id, int* selected, std::initializer_list<const char*> items, float width)
{
    return Segmented(id, selected, std::vector<const char*>(items), width);
}

bool Segmented(const char* id, int* selected, const std::vector<const char*>& items, float width)
{
    std::vector<SegmentItem> segments;
    for (const char* label : items) segments.push_back({label, Icon::None, color::accent});
    return SegmentedIcons(id, selected, segments, {width, Dp(36)});
}

bool SegmentedIcons(const char* id, int* selected, const std::vector<SegmentItem>& items, ImVec2 size, int* pressed)
{
    if (pressed) *pressed = -1;
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const int count = int(items.size());
    const float lean = Lean(size.y);
    // The segments share their leaning sides. They are as wide as each other,
    // or with icons as their labels need, with the same room around them.
    const float icon_size = Dp(12), gap = Dp(11);
    std::vector<float> starts(std::size_t(count) + 1, pos.x);
    {
        const bool icons = std::any_of(items.begin(), items.end(),
                                       [](const SegmentItem& item) { return item.icon != Icon::None; });
        std::vector<float> widths(std::size_t(count), (size.x - lean) / float(std::max(count, 1)));
        if (icons)
        {
            float taken = 0.0f;
            for (int index = 0; index < count; ++index)
            {
                const SegmentItem& item = items[std::size_t(index)];
                widths[std::size_t(index)] = TrackedWidth(g_fonts.caps, texts::Upper(item.label).c_str(),
                                                          ButtonTracking())
                                           + (item.icon == Icon::None ? 0.0f : icon_size + gap)
                                           + (item.menu ? Dp(14) : 0.0f);
                taken += widths[std::size_t(index)];
            }
            const float rest = size.x - lean - taken;
            for (float& width : widths)
                width = rest >= 0.0f ? width + rest / float(count) : width * (size.x - lean) / taken;
        }
        for (int index = 0; index < count; ++index)
            starts[std::size_t(index) + 1] = starts[std::size_t(index)] + widths[std::size_t(index)];
    }
    const auto width_of = [&](int index) { return starts[std::size_t(index) + 1] - starts[std::size_t(index)]; };
    auto* draw = ImGui::GetWindowDrawList();
    LeaningBox(draw, pos, Add(pos, size), Col(color::raised), 4.0f, lean);
    float* slide = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("##slide"), float(*selected));
    if (*selected >= 0 && *selected < count)
    {
        *slide += (float(*selected) - *slide) * std::min(1.0f, ImGui::GetIO().DeltaTime * 16.0f);
        // The chosen one's box blends the tints while it slides.
        const int from = std::clamp(int(std::floor(*slide)), 0, count - 1), to = std::min(from + 1, count - 1);
        const ImVec4 tint = Mix(items[std::size_t(from)].tint, items[std::size_t(to)].tint, *slide - float(from));
        const float part = *slide - float(from);
        const float left = starts[std::size_t(from)] + width_of(from) * part;
        const float width = width_of(from) + (width_of(to) - width_of(from)) * part;
        FillLeaning(draw, {left, pos.y}, {left + width + lean, pos.y + size.y}, Col(tint), lean);
    }
    // One size for all the labels: the one the longest needs.
    Caps widest;
    float room = 0.0f;
    for (int index = 0; index < count; ++index)
    {
        const SegmentItem& item = items[std::size_t(index)];
        const float taken = (item.icon == Icon::None ? 0.0f : icon_size + gap) + (item.menu ? Dp(14) : 0.0f);
        const float free = width_of(index) - Dp(4) - taken;
        Caps caps = FitCaps(item.label, g_fonts.caps, ButtonTracking(), free);
        const float full = TrackedWidth(g_fonts.caps, caps.text.c_str(), ButtonTracking());
        if (!widest.font || full - free > room)
        {
            room = full - free;
            widest = std::move(caps);
        }
    }
    bool changed = false;
    for (int index = 0; index < count; ++index)
    {
        const SegmentItem& item = items[std::size_t(index)];
        const float left = starts[std::size_t(index)], segment = width_of(index);
        ImGui::SetCursorScreenPos({left + lean * 0.5f, pos.y});
        ImGui::PushID(index);
        if (ClickArea("##segment", {segment, size.y}))
        {
            if (pressed) *pressed = index;
            if (*selected != index)
            {
                *selected = index;
                changed = true;
            }
        }
        const float hover = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered(), 12.0f);
        ImGui::PopID();
        const bool active = index == *selected;
        Caps caps = widest;
        caps.text = texts::Upper(item.label);
        caps.width = TrackedWidth(caps.font, caps.text.c_str(), caps.tracking, caps.size);
        const float mark = item.icon == Icon::None ? 0.0f : icon_size + gap, chevron = item.menu ? Dp(14) : 0.0f;
        const float middle = pos.y + size.y * 0.5f;
        float x = std::floor(left + (segment + lean - (mark + caps.width + chevron)) * 0.5f);
        const ImU32 ink = Col(active ? color::text : Mix(color::muted, color::text, hover));
        const Edge edge = active ? kOnAccent : Edge{};
        if (item.icon != Icon::None) DrawIconEdged(draw, item.icon, {x + icon_size * 0.5f, middle}, icon_size, ink,
                                                   edge);
        x += mark;
        DrawFitted(draw, caps, {x, std::floor(middle - caps.size * 0.49f)}, ink, edge);
        if (item.menu) DrawChevronDown(draw, {x + caps.width + Dp(9), middle + Dp(1)}, Dp(10), ink);
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(size);
    ImGui::PopID();
    return changed;
}

bool BeginCombo(const char* id, const char* preview, ImGuiComboFlags flags)
{
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max{min.x + ImGui::CalcItemWidth(), min.y + ImGui::GetFrameHeight()};
    const bool open = ImGui::BeginCombo(id, preview, flags);
    // Over ImGui's own arrow button: the same field, a line and a triangle.
    const float cell = max.x - Dp(34), line = std::max(1.0f, Dp(1)), middle = (min.y + max.y) * 0.5f;
    const bool hovered = ImGui::IsMouseHoveringRect(min, max, false) && !open;
    const ImVec4 fill = ImGui::GetStyleColorVec4(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);
    draw->AddRectFilled({cell, min.y + line}, {max.x - line, max.y - line}, Col(fill));
    draw->AddRectFilled({cell, min.y}, {cell + line, max.y}, Col(color::border));
    const float x = (cell + line + max.x) * 0.5f;
    draw->AddTriangleFilled({x - Dp(5.5f), middle - Dp(3)}, {x + Dp(5.5f), middle - Dp(3)}, {x, middle + Dp(3.5f)},
                            Col(color::text));
    return open;
}

namespace
{
// A slider's block: white, leaning, with a black outline and shadow; taller
// under the pointer, in the accent while it is moved.
void DrawKnob(ImDrawList* draw, ImVec2 center, bool active, float lift)
{
    const ImVec2 half{Dp(6.5f), Dp(8.0f + 1.0f * lift)};
    const ImVec2 min = Sub(center, half), max = Add(center, half);
    const float edge = Dp(1.2f);
    FillLeaning(draw, Add(min, Dp(2, 2)), Add(max, Dp(2, 2)), Col(color::ink));
    FillLeaning(draw, {min.x - edge, min.y - edge}, {max.x + edge, max.y + edge}, Col(color::ink));
    FillLeaning(draw, min, max, Col(active ? color::accent_hi : color::text));
}
} // namespace

bool PercentSlider(const char* id, int* value, float width, const char* zero_label, int minimum, int maximum)
{
    ImGui::PushID(id);
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetFrameHeight();
    // A slim track with a round knob, and the value beside it. ImGui's slider
    // keeps the input (mouse, keys, gamepad) but draws nothing itself.
    const float label_width = TextSize(fonts.body, "100%").x + Dp(16);
    const float track_width = std::max(Dp(60), width - label_width);
    const float knob = Dp(16);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, knob);
    ImGui::SetNextItemWidth(track_width);
    const bool changed = ImGui::SliderInt("##slider", value, minimum, maximum, "", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    const bool active = ImGui::IsItemActive();
    const float lift = Animate(ImGui::GetID("##lift"), active || ImGui::IsItemHovered(), 14.0f);

    // ImGui centres its grab between 2 px of padding at each end; the knob follows it.
    auto* draw = ImGui::GetWindowDrawList();
    const float alpha = 1.0f; // (Col dims it while disabled, Mute's)
    const float left = pos.x + 2.0f + knob * 0.5f, right = pos.x + track_width - 2.0f - knob * 0.5f;
    const float x = left + (right - left)
        * std::clamp(float(*value - minimum) / float(std::max(1, maximum - minimum)), 0.0f, 1.0f);
    const float y = pos.y + height * 0.5f, half = Dp(2);
    draw->AddRectFilled({left, y - half}, {right, y + half}, Col(color::raised));
    if (x > left + 0.5f) draw->AddRectFilled({left, y - half}, {x, y + half}, Col(color::accent));
    DrawKnob(draw, {x, y}, active, lift);

    const std::string text = *value == 0 && zero_label ? zero_label : std::to_string(*value) + "%";
    const ImVec2 size = TextSize(fonts.body, text.c_str());
    DrawLabel(draw, fonts.body, {pos.x + width - size.x, y - size.y * 0.5f}, Col(color::text, 0.85f * alpha), text.c_str());
    ImGui::PopID();
    return changed;
}

bool StepSlider(const char* id, int* value, int minimum, int maximum, float width, const char* label, bool reversed)
{
    ImGui::PushID(id);
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetFrameHeight(), button = height;
    const float label_width = std::max(TextSize(fonts.body, label).x, Dp(28)) + Dp(12);
    const float track_width = std::max(Dp(60), width - label_width - 2 * button - Dp(16));
    auto* draw = ImGui::GetWindowDrawList();
    const float alpha = 1.0f; // (Col dims it while disabled)
    // Shown: the value as it reads left to right.
    int shown = reversed ? minimum + maximum - *value : *value;
    bool changed = false;
    // The minus and plus buttons: one step left or right as shown. For the
    // mouse only: the keyboard and gamepads step with the slider between them.
    const auto step = [&](const char* button_id, float x, int direction) {
        ImGui::SetCursorScreenPos({x, pos.y});
        const bool enabled = direction < 0 ? shown > minimum : shown < maximum;
        ImGui::BeginDisabled(!enabled);
        // Held, it repeats.
        ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
        const bool pressed = ImGui::InvisibleButton(button_id, {button, height});
        ImGui::PopItemFlag();
        const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered() && enabled, 14.0f);
        ImGui::EndDisabled();
        const ImVec2 center{x + button * 0.5f, pos.y + height * 0.5f};
        const float half_height = button * 0.36f;
        LeaningBox(draw, {x, center.y - half_height}, {x + button, center.y + half_height},
                   Col(Mix(color::raised, color::border, hover)), 2.0f);
        const ImU32 ink = Col(enabled ? Mix(color::soft, color::text, hover) : color::dim, alpha);
        const float arm = button * 0.16f;
        draw->AddLine({center.x - arm, center.y}, {center.x + arm, center.y}, ink, Dp(1.8f));
        if (direction > 0) draw->AddLine({center.x, center.y - arm}, {center.x, center.y + arm}, ink, Dp(1.8f));
        if (pressed && enabled)
        {
            shown += direction;
            changed = true;
        }
    };
    step("##less", pos.x, -1);

    // The track: ImGui's slider keeps the input, the knob is drawn here.
    const float left_edge = pos.x + button + Dp(8);
    ImGui::SetCursorScreenPos({left_edge, pos.y});
    const float knob = Dp(16);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, knob);
    ImGui::SetNextItemWidth(track_width);
    if (ImGui::SliderInt("##slider", &shown, minimum, maximum, "", ImGuiSliderFlags_AlwaysClamp)) changed = true;
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    const bool active = ImGui::IsItemActive();
    const float lift = Animate(ImGui::GetID("##lift"), active || ImGui::IsItemHovered(), 14.0f);
    const float left = left_edge + 2.0f + knob * 0.5f, right = left_edge + track_width - 2.0f - knob * 0.5f;
    const float x = left + (right - left) * std::clamp(float(shown - minimum) / float(std::max(1, maximum - minimum)),
                                                       0.0f, 1.0f);
    const float y = pos.y + height * 0.5f, half = Dp(2);
    draw->AddRectFilled({left, y - half}, {right, y + half}, Col(color::raised));
    // A tick per value when there are few, so steps can be counted.
    if (maximum - minimum <= 24)
        for (int v = minimum; v <= maximum; ++v)
        {
            const float tx = left + (right - left) * float(v - minimum) / float(std::max(1, maximum - minimum));
            draw->AddRectFilled({tx - Dp(0.75f), y - Dp(4)}, {tx + Dp(0.75f), y + Dp(4)}, Col(color::border));
        }
    DrawKnob(draw, {x, y}, active, lift);

    step("##more", left_edge + track_width + Dp(8), 1);
    const ImVec2 size = TextSize(fonts.body, label);
    DrawLabel(draw, fonts.body, {pos.x + width - size.x, y - size.y * 0.5f}, Col(color::text, 0.85f * alpha), label);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({width, height});
    ImGui::PopID();
    shown = std::clamp(shown, minimum, maximum);
    const int next = reversed ? minimum + maximum - shown : shown;
    changed = changed && next != *value;
    *value = next;
    return changed;
}

void Chip(const char* text, const ImVec4& tint, Icon icon)
{
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 label = TextSize(fonts.caption, text);
    const float icon_size = icon == Icon::None ? 0.0f : Dp(13);
    const float gap = icon == Icon::None ? 0.0f : Dp(6);
    const ImVec2 size{label.x + icon_size + gap + Dp(26), Dp(26)};
    auto* draw = ImGui::GetWindowDrawList();
    FillLeaning(draw, pos, Add(pos, size), Col(Mix(color::field, tint, 0.18f)));
    if (icon != Icon::None)
        DrawIcon(draw, icon, {pos.x + Dp(13) + icon_size * 0.5f, pos.y + size.y * 0.5f}, icon_size, Col(tint));
    DrawLabel(draw, fonts.caption, {pos.x + Dp(13) + icon_size + gap, pos.y + (size.y - label.y) * 0.5f}, Col(tint),
              text);
    ImGui::Dummy(size);
}

void BatteryIcon(int percent)
{
    percent = std::clamp(percent, 0, 100);
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 body{Dp(26), Dp(13)};
    const ImVec4 tint = percent > 50 ? color::success : percent >= 20 ? color::warning : color::danger;
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 top{pos.x, pos.y + Dp(6)};
    draw->AddRect(top, Add(top, body), Col(color::muted), 0, 0, Dp(1.5f));
    draw->AddRectFilled({top.x + body.x, top.y + Dp(4)}, {top.x + body.x + Dp(3), top.y + body.y - Dp(4)},
                        Col(color::muted));
    const float inner = (body.x - Dp(4)) * float(percent) / 100.0f;
    if (inner > 0.5f)
        draw->AddRectFilled({top.x + Dp(2), top.y + Dp(2)}, {top.x + Dp(2) + inner, top.y + body.y - Dp(2)},
                            Col(tint));
    const std::string text = std::to_string(percent) + "%";
    const ImVec2 label = TextSize(fonts.caption, text.c_str());
    DrawLabel(draw, fonts.caption, {top.x + body.x + Dp(9), pos.y + (Dp(25) - label.y) * 0.5f}, Col(color::text),
              text.c_str());
    ImGui::Dummy({body.x + Dp(9) + label.x, Dp(25)});
}

void KeyCap(const char* key)
{
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 label = TextSize(fonts.caption, key);
    const ImVec2 size{std::max(Dp(30), label.x + Dp(18)), Dp(28)};
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(Add(pos, Dp(2, 2)), Add(pos, {size.x + Dp(2), size.y + Dp(2)}), Col(color::ink));
    draw->AddRectFilled(pos, Add(pos, size), Col(color::raised));
    DrawLabel(draw, fonts.caption, {pos.x + (size.x - label.x) * 0.5f, pos.y + (size.y - label.y) * 0.5f},
             Col(color::text), key);
    ImGui::Dummy({size.x, size.y + Dp(2)});
}

bool KeyCapButton(const char* id, const char* key, bool waiting)
{
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 label = TextSize(fonts.caption, key);
    const ImVec2 size{std::max(Dp(30), label.x + Dp(18)), Dp(28)};
    const bool pressed = ClickArea(id, {size.x, size.y + Dp(2)});
    const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 12.0f);
    const float pulse = waiting ? 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 6.0f) : 0.0f;
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(Add(pos, Dp(2, 2)), Add(pos, {size.x + Dp(2), size.y + Dp(2)}), Col(color::ink));
    draw->AddRectFilled(pos, Add(pos, size),
                        Col(Mix(Mix(color::raised, color::border, hover), color::accent_dark, pulse)));
    if (waiting || hover > 0.0f)
        draw->AddRect(pos, Add(pos, size), Col(color::accent, waiting ? 0.4f + 0.6f * pulse : hover), 0, 0,
                      Dp(waiting ? 1.5f : 1.0f));
    DrawLabel(draw, fonts.caption, {pos.x + (size.x - label.x) * 0.5f, pos.y + (size.y - label.y) * 0.5f},
              Col(waiting ? color::accent : color::text), key);
    return pressed;
}

void DrawChevron(ImDrawList* draw, ImVec2 center, float size, ImU32 color)
{
    const ImVec2 points[] = {{center.x - size * 0.2f, center.y - size * 0.4f}, {center.x + size * 0.2f, center.y},
                             {center.x - size * 0.2f, center.y + size * 0.4f}};
    draw->AddPolyline(points, 3, color, 0, std::max(1.5f, size * 0.14f));
}

void DrawChevronDown(ImDrawList* draw, ImVec2 center, float size, ImU32 color)
{
    const ImVec2 points[] = {{center.x - size * 0.4f, center.y - size * 0.2f}, {center.x, center.y + size * 0.2f},
                             {center.x + size * 0.4f, center.y - size * 0.2f}};
    draw->AddPolyline(points, 3, color, 0, std::max(1.5f, size * 0.14f));
}

namespace
{
// Discord's logo made so far, by its width in pixels (0: it could not be made).
std::map<int, ImTextureID> sDiscordMarks;

// The logo's width in pixels for a wish of `pixels`: small ones as asked,
// larger ones down to steps 4 % apart, so a window being resized makes few
// textures (the game's overlay cannot free one).
int DiscordMarkPixels(float pixels)
{
    const int asked = std::max(8, int(pixels));
    if (asked < 48) return asked;
    const int steps = int(std::floor(std::log(float(asked) / 48.0f) / std::log(1.04f)));
    return std::min(asked, int(std::lround(48.0f * std::pow(1.04f, float(steps)))));
}
} // namespace

void SetTextureMaker(TextureMaker maker, void* context, TextureFreer freer)
{
    sTextureMaker = maker;
    sTextureFreer = freer;
    sTextureContext = context;
    sDiscordMarks.clear();
    sShapes.clear();
}

void DrawDiscordMark(ImDrawList* draw, ImVec2 center, float width, ImU32 color)
{
    // Drawn pixel for pixel: at its own size (the screen's pixels, not the
    // layout's), its corner on a pixel.
    const float density = Density();
    const int pixels = DiscordMarkPixels(width * density);
    auto made = sDiscordMarks.find(pixels);
    if (made == sDiscordMarks.end())
    {
        if (!sTextureMaker) return;
        const DiscordSymbolRaster raster = RasterizeDiscordSymbol(pixels);
        std::vector<unsigned char> rgba(raster.alpha.size() * 4, 255);
        for (std::size_t n = 0; n < raster.alpha.size(); ++n) rgba[n * 4 + 3] = raster.alpha[n];
        made = sDiscordMarks.emplace(pixels, sTextureMaker(sTextureContext, raster.width, raster.height, rgba.data()))
                   .first;
    }
    if (!made->second) return;
    const float w = float(pixels) / density;
    const float h = std::ceil(float(pixels) * 0.75f - 0.001f) / density;
    const ImVec2 min{std::round((center.x - w * 0.5f) * density) / density,
                     std::round((center.y - h * 0.5f) * density) / density};
    draw->AddImage(made->second, min, {min.x + w, min.y + h}, {0, 0}, {1, 1}, color);
}

bool DiscordButton(const char* id, const char* label, ImVec2 size, bool hero)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const Press press = ButtonArea("##discord", size, true, ButtonReach(size.y));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    auto* draw = ImGui::GetWindowDrawList();
    DrawWidened(draw, pos, size, press, [&](ImVec2 min, ImVec2 max) {
        LeaningBox(draw, min, max, Col(Lit(color::discord, press)), hero ? 5.0f : ButtonShadow(size.y));
    });
    const float mark = hero ? Dp(26) : std::min(Dp(20), size.y * 0.6f), gap = hero ? Dp(12) : Dp(9);
    const float room = std::max(Dp(8), size.x - 2.0f * Lean(size.y) - Dp(8) - mark - gap);
    const Caps caps = FitCaps(label, hero ? g_fonts.section : ButtonFont(size.y), ButtonTracking(), room);
    const float left = std::floor(pos.x + (size.x - (caps.width + mark + gap)) * 0.5f), middle = pos.y + size.y * 0.5f;
    DrawIconEdged(draw, Icon::Discord, {left + mark * 0.5f, middle}, mark / kDiscordIcon, Col(color::text), kShadowed);
    DrawFitted(draw, caps, {left + mark + gap, std::floor(middle - caps.size * 0.49f)}, Col(color::text), kOnAccent);
    ImGui::PopID();
    return press.pressed;
}

namespace
{
// A card: the title's band (its height, 0 without a title) and what is under
// it, the top right corner cut off. Drawn behind the card's contents, in its
// window's place of the frame before (a card is as tall as its contents).
void DrawCard(float band)
{
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImVec2 min = window->Pos, max = Add(window->Pos, window->Size);
    const float cut = Dp(22);
    ImDrawList* draw = window->DrawList;
    const ImRect clip = window->ParentWindow ? window->ParentWindow->ClipRect : ImRect(min, max);
    draw->PushClipRect(clip.Min, clip.Max, false);
    if (band > 0.0f)
    {
        FillCut(draw, min, {max.x, std::min(max.y, min.y + band)}, Col(color::card_head), cut);
        if (max.y > min.y + band) draw->AddRectFilled({min.x, min.y + band}, max, Col(color::card));
    }
    else FillCut(draw, min, max, Col(color::card), cut);
    draw->PopClipRect();
}
} // namespace

void BeginCard(const char* id, const char* title, const char* subtitle, Icon icon, float width, const ImVec4& tint)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(22, 22));
    // Flattened: the keyboard and gamepads move from card to card as on one
    // page, rather than entering each card with A and leaving it with B.
    ImGui::BeginChild(id, {width, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding
        | ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
    if (!title)
    {
        DrawCard(0.0f);
        return;
    }
    const auto& fonts = CurrentFonts();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos(), corner = ImGui::GetWindowPos();
    // The icon's tile, and beside it the title with its subtitle under it
    // (alone, the title is centred on the tile).
    const float tile = Dp(38), inset = Dp(15);
    const float text_x = pos.x + (icon != Icon::None ? Dp(54) : 0.0f);
    const float wrap = ImGui::GetContentRegionAvail().x - (text_x - pos.x) - Dp(8);
    const float caption = FontSize(fonts.caption), section = FontSize(fonts.section);
    const float lines = subtitle ? fonts.caption->CalcTextSizeA(caption, FLT_MAX, wrap, subtitle).y : 0.0f;
    const float band = std::max(inset * 2.0f + tile, subtitle ? Dp(39) + lines + Dp(15) : 0.0f);
    DrawCard(band);
    if (icon != Icon::None)
    {
        const ImVec2 size{Dp(40), tile};
        DrawIconTile(draw, {pos.x + size.x * 0.5f, corner.y + inset + size.y * 0.5f}, size, icon, Dp(16), tint);
    }
    const Caps caps = FitCaps(title, fonts.section, Dp(1), wrap);
    const float title_y = corner.y + (subtitle ? Dp(15) : std::floor(band * 0.5f - section * 0.49f));
    DrawFitted(draw, caps, {text_x, title_y}, Col(color::text), kShadowed);
    if (subtitle)
        draw->AddText(fonts.caption, caption, {text_x, corner.y + Dp(39)}, Col(color::soft), subtitle, nullptr, wrap);
    // The contents begin under the band.
    ImGui::SetCursorScreenPos({pos.x, corner.y + band + Dp(22)});
}

void EndCard()
{
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::Dummy({0, Dp(8)});
}

namespace
{
// The sub-rows being drawn, between BeginSubRows and EndSubRows.
struct SubRows
{
    ImGuiTable* table = nullptr;
    float parent_top = 0.0f; // the parent row's top
    float top = -1.0f;       // the first sub-row's top, once it has begun
};
SubRows g_sub_rows;
} // namespace

bool BeginRows(const char* id)
{
    const float available = ImGui::GetContentRegionAvail().x;
    const float control = std::clamp(available * 0.46f, Dp(220), Dp(380));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, Dp(0, 9));
    // The first row's text where the card's contents begin.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(9));
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_None))
    {
        ImGui::PopStyleVar();
        return false;
    }
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthFixed, control);
    return true;
}

void Row(const char* label, const char* description)
{
    const auto& fonts = CurrentFonts();
    ImGui::TableNextRow(ImGuiTableRowFlags_None, Dp(40));
    const bool sub = g_sub_rows.table && g_sub_rows.table == ImGui::GetCurrentTable();
    if (sub && g_sub_rows.top < 0.0f) g_sub_rows.top = g_sub_rows.table->RowPosY1;
    ImGui::TableSetColumnIndex(0);
    if (sub) ImGui::Indent(Dp(16));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - Dp(24));
    TextColored(fonts.label, color::text, label);
    if (description)
    {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(5));
        ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
        ImGui::TextWrapped("%s", description);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    ImGui::PopTextWrapPos();
    if (sub) ImGui::Unindent(Dp(16));
    ImGui::TableSetColumnIndex(1);
}

void BeginSubRows()
{
    ImGuiTable* table = ImGui::GetCurrentTable();
    IM_ASSERT(table && table->IsInsideRow && !g_sub_rows.table);
    g_sub_rows = {table, table->RowPosY1, -1.0f};
}

void EndSubRows()
{
    ImGuiTable* table = g_sub_rows.table;
    IM_ASSERT(table && table == ImGui::GetCurrentTable() && g_sub_rows.top >= 0.0f);
    // Ends the last sub-row now, so its height is known.
    ImGui::TableEndRow(table);
    // Drawn on the table's background channel, behind every cell, and clipped
    // to the card, so the panel and the line reach a little into its padding.
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const int channel = table->DrawSplitter->_Current;
    table->DrawSplitter->SetCurrentChannel(draw, 0);
    const ImRect clip = table->Bg0ClipRectForDrawCmd;
    draw->PushClipRect(clip.Min, clip.Max, false);
    const float left = table->WorkRect.Min.x;
    const ImVec2 min{left, g_sub_rows.top + Dp(3)};
    const ImVec2 max{std::min(table->WorkRect.Max.x + Dp(12), clip.Max.x - 1.0f), table->RowPosY2 - Dp(3)};
    draw->AddRectFilled(min, max, Col(color::field));
    const float rail = std::max(left - Dp(9), clip.Min.x + 1.0f);
    draw->AddRectFilled({rail, g_sub_rows.parent_top + Dp(10)}, {rail + Dp(3), max.y}, Col(color::accent));
    draw->PopClipRect();
    table->DrawSplitter->SetCurrentChannel(draw, channel);
    g_sub_rows = {};
}

void EndRows()
{
    ImGui::EndTable();
    ImGui::PopStyleVar();
    // What follows, and the card's end, nearer to the last row's text.
    auto& layout = ImGui::GetCurrentWindow()->DC;
    layout.CursorPos.y -= Dp(7);
    layout.CursorMaxPos.y -= Dp(7);
}

void SectionTitle(const char* title, const ImVec4& color, float width)
{
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const Caps caps = FitCaps(title, g_fonts.section, Dp(1),
                              width > 0.0f ? width : ImGui::GetContentRegionAvail().x - Dp(2));
    DrawFitted(ImGui::GetWindowDrawList(), caps, pos, Col(color), kShadowed);
    ImGui::Dummy({caps.width, FontSize(g_fonts.section)});
}

namespace
{
// A page's title and what it is under it, from `indent` right of the cursor
// to `reserve` clear of the right edge; the cursor ends under them.
void DrawPageTitle(const char* title, const char* description, float indent, float reserve)
{
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x - indent - reserve;
    const Caps caps = FitCaps(title, fonts.page, 0.0f, width);
    const float line = FontSize(fonts.page);
    auto* draw = ImGui::GetWindowDrawList();
    DrawFitted(draw, caps, {pos.x + indent, pos.y + (line - caps.size) * 0.5f}, Col(color::text), {0.0f, 3.0f});
    const float text_y = pos.y + line + Dp(5.5f), body = FontSize(fonts.body);
    draw->AddText(fonts.body, body, {pos.x + indent, text_y}, Col(color::soft), description, nullptr, width);
    const float text = fonts.body->CalcTextSizeA(body, FLT_MAX, width, description).y;

    // With the spacing after it: the cards begin 21 dp under the text.
    ImGui::Dummy({0, text_y + text - pos.y + Dp(21) - ImGui::GetStyle().ItemSpacing.y});
}
} // namespace

void PageHeader(const char* title, const char* description, float reserve)
{
    // Two leaning bars before the title: the accent's, and a thin white one.
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    const float top = pos.y + Dp(5), bottom = top + Dp(32), lean = Dp(6.5f);
    FillLeaning(draw, {pos.x, top}, {pos.x + Dp(20), bottom}, Col(color::accent), lean);
    FillLeaning(draw, {pos.x + Dp(24), top}, {pos.x + Dp(36), bottom}, Col(color::text), lean);
    DrawPageTitle(title, description, Dp(44), reserve);
}

bool EditorPageHeader(const char* id, const char* title, const char* description, const char* tooltip)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos(), size = Dp(48, 38);
    ImGui::SetCursorScreenPos({pos.x, pos.y + Dp(2)});
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const Press press = ButtonArea("##back", size, true);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
    auto* draw = ImGui::GetWindowDrawList();
    LeaningBox(draw, at, Add(at, size), Col(Lit(color::accent, press)), 4.0f);
    DrawIconEdged(draw, Icon::Back, {at.x + size.x * 0.5f, at.y + size.y * 0.5f}, Dp(17), Col(color::text), kOnAccent);
    ImGui::SetCursorScreenPos(pos);
    DrawPageTitle(title, description, size.x + Dp(16), 0.0f);
    ImGui::PopID();
    return press.pressed;
}

bool PageHeader(const char* title, const char* description, const char* label, const char* about, const char* id,
                bool* value)
{
    const auto& fonts = CurrentFonts();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float right = start.x + ImGui::GetContentRegionAvail().x;
    // The checkbox, centred on the title's line.
    const float width = CheckboxWidth(label, fonts.label);
    PageHeader(title, description, width + Dp(16));
    const ImVec2 below = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({right - width, start.y + Dp(8)});
    const bool switched = Checkbox(id, value, label, fonts.label);
    if (about && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", about);
    ImGui::SetCursorScreenPos(below);
    return switched;
}

void Spinner(ImVec2 center, float radius, ImU32 color)
{
    auto* draw = ImGui::GetWindowDrawList();
    const float start = float(ImGui::GetTime()) * 6.0f;
    draw->PathArcTo(center, radius, start, start + 4.2f, 24);
    draw->PathStroke(color, 0, std::max(1.5f, radius * 0.22f));
}

// Each letter is placed at its fractional position, as AddText places the
// letters of one string (the fonts are oversampled for it): AddText per
// letter would snap each one to the pixel and space them unevenly. Letters
// are UTF-8 characters, as the translated texts have them.
namespace
{
void PutLetters(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking,
                float size, float pixel)
{
    const float scale = size / font->FontSize;
    // Without FreeType the slanted fonts have upright letters: they are slanted here.
#ifdef IMGUI_ENABLE_FREETYPE
    constexpr float slant = 0.0f;
#else
    const bool slanted = font == g_fonts.small_caps || font == g_fonts.caps || font == g_fonts.section
        || font == g_fonts.page || font == g_fonts.play || font == g_fonts.brand;
    const float slant = slanted ? 0.2126f : 0.0f;
#endif
    float x = position.x;
    const float y = position.y;
    const float base = y + font->Ascent * scale;
    for (const char* c = text; *c;)
    {
        unsigned int letter = 0;
        c += ImTextCharFromUtf8(&letter, c, nullptr);
        const ImFontGlyph* glyph = font->FindGlyph(ImWchar(letter));
        if (!glyph) continue;
        // (An emoji keeps its own colours, as AddText draws it.)
        const ImU32 ink = glyph->Colored ? color | ~IM_COL32_A_MASK : color;
        if (glyph->Visible)
        {
            const float top = y + glyph->Y0 * scale, bottom = y + glyph->Y1 * scale;
            const float at = std::round(x / pixel) * pixel;
            const float left = at + glyph->X0 * scale, right = at + glyph->X1 * scale;
            const float upper = (base - top) * slant, lower = (base - bottom) * slant;
            draw->PrimReserve(6, 4);
            draw->PrimQuadUV({left + upper, top}, {right + upper, top}, {right + lower, bottom}, {left + lower, bottom},
                             {glyph->U0, glyph->V0}, {glyph->U1, glyph->V0}, {glyph->U1, glyph->V1},
                             {glyph->U0, glyph->V1}, ink);
        }
        x += glyph->AdvanceX * scale + tracking;
    }
}
} // namespace

void DrawTracked(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking,
                 float size)
{
    if ((color & IM_COL32_A_MASK) == 0) return;
    // (The baseline snaps, as with AddText.)
    PutLetters(draw, font, {position.x, std::floor(position.y * Density()) / Density()}, color, text, tracking,
               size > 0.0f ? size : FontSize(font), 1.0f / Density());
}


float TrackedWidth(ImFont* font, const char* text, float tracking, float size)
{
    if (size <= 0.0f) size = FontSize(font);
    float width = 0.0f;
    for (const char* c = text; *c;)
    {
        unsigned int letter = 0;
        const char* next = c + ImTextCharFromUtf8(&letter, c, nullptr);
        width += font->CalcTextSizeA(size, FLT_MAX, 0.0f, c, next).x + tracking;
        c = next;
    }
    return text[0] ? width - tracking : 0.0f;
}
} // namespace mscharged::launcher
