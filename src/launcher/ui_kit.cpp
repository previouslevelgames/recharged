#include "launcher/ui_kit.h"

#include "launcher/discord_symbol.h"
#include "launcher/fallback_fonts.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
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

Fonts LoadFonts(const std::string& ttf, float font_raster, float density)
{
    auto& io = ImGui::GetIO();
    io.Fonts->Clear();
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
    auto add = [&](float dp) {
        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 1;
        config.PixelSnapH = false;
        ImFont* font = io.Fonts->AddFontFromFileTTF(ttf.c_str(), std::round(dp * font_raster), &config, ranges.Data);
        if (!font) throw std::runtime_error("Cannot load the launcher font; rebuild to restore resources");
        MergeNameGlyphs(*io.Fonts, std::round(dp * font_raster));
        return font;
    };
    Fonts fonts;
    fonts.body = add(15.0f); // first font is the ImGui default
    fonts.caption = add(13.0f);
    fonts.label = add(16.5f);
    fonts.heading = add(20.0f);
    fonts.title = add(30.0f);
    fonts.button = add(22.0f);
    fonts.overline = add(21.0f);
    {
        static const ImWchar digits[] = {'0', '9', 0};
        ImFontConfig config;
        config.OversampleH = 1;
        config.OversampleV = 1;
        fonts.display = io.Fonts->AddFontFromFileTTF(ttf.c_str(), std::round(72.0f * font_raster), &config, digits);
        if (!fonts.display) throw std::runtime_error("Cannot load the launcher font; rebuild to restore resources");
    }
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
    style.FramePadding = {12, 8};
    style.ItemSpacing = {10, 10};
    style.ItemInnerSpacing = {8, 6};
    style.CellPadding = {6, 7};
    style.ScrollbarSize = 10;
    style.GrabMinSize = 14;
    style.WindowRounding = 0;
    style.ChildRounding = 14;
    style.FrameRounding = 10;
    style.PopupRounding = 12;
    style.ScrollbarRounding = 10;
    style.GrabRounding = 8;
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 1;
    style.PopupBorderSize = 1;
    style.FrameBorderSize = 0;
    style.SelectableTextAlign = {0.0f, 0.5f};
    auto* c = style.Colors;
    c[ImGuiCol_Text] = color::text;
    c[ImGuiCol_TextDisabled] = color::dim;
    c[ImGuiCol_WindowBg] = color::window;
    c[ImGuiCol_ChildBg] = {0, 0, 0, 0};
    c[ImGuiCol_PopupBg] = Mix(color::card, color::field, 0.5f);
    c[ImGuiCol_Border] = color::border;
    c[ImGuiCol_BorderShadow] = {0, 0, 0, 0};
    c[ImGuiCol_FrameBg] = color::field;
    c[ImGuiCol_FrameBgHovered] = Mix(color::field, color::border, 0.6f);
    c[ImGuiCol_FrameBgActive] = Mix(color::field, color::border, 0.9f);
    c[ImGuiCol_Button] = color::field;
    c[ImGuiCol_ButtonHovered] = Mix(color::field, color::border, 0.7f);
    c[ImGuiCol_ButtonActive] = Mix(color::field, color::accent, 0.25f);
    c[ImGuiCol_Header] = Mix(color::field, color::accent, 0.22f);
    c[ImGuiCol_HeaderHovered] = Mix(color::field, color::accent, 0.12f);
    c[ImGuiCol_HeaderActive] = Mix(color::field, color::accent, 0.30f);
    c[ImGuiCol_CheckMark] = color::accent;
    c[ImGuiCol_SliderGrab] = color::accent;
    c[ImGuiCol_SliderGrabActive] = color::accent_hi;
    c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    c[ImGuiCol_ScrollbarGrab] = color::border;
    c[ImGuiCol_ScrollbarGrabHovered] = Mix(color::border, color::muted, 0.4f);
    c[ImGuiCol_ScrollbarGrabActive] = color::muted;
    c[ImGuiCol_Separator] = color::border;
    c[ImGuiCol_NavCursor] = color::accent;
    c[ImGuiCol_TextSelectedBg] = {color::accent.x, color::accent.y, color::accent.z, 0.28f};
    c[ImGuiCol_ModalWindowDimBg] = {0.0f, 0.0f, 0.0f, 0.62f};
    c[ImGuiCol_TableRowBg] = {0, 0, 0, 0};
    c[ImGuiCol_TableRowBgAlt] = {0, 0, 0, 0};
    c[ImGuiCol_TableBorderLight] = {0, 0, 0, 0};
    c[ImGuiCol_TableBorderStrong] = {0, 0, 0, 0};
    style.ScaleAllSizes(ui);
    ImGui::GetStyle() = style;
}

void DrawIcon(ImDrawList* draw, Icon icon, ImVec2 c, float s, ImU32 color)
{
    const float t = std::max(1.5f, s * 0.09f);
    auto p = [&](float x, float y) { return ImVec2{c.x + x * s, c.y + y * s}; };
    switch (icon)
    {
    case Icon::None: break;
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
        // Ring, the four markers and the dot around one centre on a pixel's
        // middle, so that the small icon stays sharp.
        const ImVec2 m{std::floor(c.x) + 0.5f, std::floor(c.y) + 0.5f};
        const auto q = [&](float x, float y) { return ImVec2{m.x + x * s, m.y + y * s}; };
        draw->AddCircle(m, 0.30f * s, color, 0, t);
        draw->AddLine(q(0.0f, -0.52f), q(0.0f, -0.36f), color, t);
        draw->AddLine(q(0.0f, 0.36f), q(0.0f, 0.52f), color, t);
        draw->AddLine(q(-0.52f, 0.0f), q(-0.36f, 0.0f), color, t);
        draw->AddLine(q(0.36f, 0.0f), q(0.52f, 0.0f), color, t);
        draw->AddCircleFilled(m, std::max(1.2f, 0.08f * s), color);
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
        draw->PathArcTo(c, 0.36f * s, -0.4f, 4.4f);
        draw->PathStroke(color, 0, t);
        draw->AddTriangleFilled(p(0.18f, -0.42f), p(0.48f, -0.30f), p(0.24f, -0.06f), color);
        break;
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
        // A lab flask (test builds): a narrow neck widening into a cone, half full.
        const ImVec2 outline[] = {p(-0.12f, -0.42f), p(-0.12f, -0.12f), p(-0.40f, 0.34f), p(-0.34f, 0.44f),
                                  p(0.34f, 0.44f),   p(0.40f, 0.34f),   p(0.12f, -0.12f), p(0.12f, -0.42f)};
        draw->AddPolyline(outline, 8, color, 0, t);
        draw->AddLine(p(-0.21f, -0.43f), p(0.21f, -0.43f), color, t);
        const ImVec2 liquid[] = {p(-0.25f, 0.14f), p(0.25f, 0.14f), p(0.35f, 0.33f),
                                 p(0.30f, 0.39f),  p(-0.30f, 0.39f), p(-0.35f, 0.33f)};
        draw->AddConvexPolyFilled(liquid, 6, color);
        break;
    }
    case Icon::Tag:
    {
        // A label tag (releases), pointing left, with its hole.
        const ImVec2 outline[] = {p(-0.46f, 0.0f), p(-0.18f, -0.30f), p(0.44f, -0.30f), p(0.44f, 0.30f),
                                  p(-0.18f, 0.30f)};
        draw->AddPolyline(outline, 5, color, ImDrawFlags_Closed, t);
        draw->AddCircleFilled(p(-0.15f, 0.0f), 0.075f * s, color);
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
        // A filled gear: eight teeth around a thick ring.
        for (int i = 0; i < 8; ++i)
        {
            const float a = float(i) * 0.785398f;
            auto polar = [&](float angle, float radius) {
                return p(std::cos(angle) * radius, std::sin(angle) * radius);
            };
            const ImVec2 tooth[] = {polar(a - 0.21f, 0.28f), polar(a - 0.14f, 0.47f), polar(a + 0.14f, 0.47f),
                                    polar(a + 0.21f, 0.28f)};
            draw->AddConvexPolyFilled(tooth, 4, color);
        }
        draw->AddCircle(c, 0.25f * s, color, 0, 0.16f * s);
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
        const ImVec2 top[] = {p(0.0f, -0.44f), p(0.46f, -0.20f), p(0.0f, 0.04f), p(-0.46f, -0.20f)};
        draw->AddConvexPolyFilled(top, 4, color);
        for (int i = 1; i <= 2; ++i)
        {
            const float y = -0.20f + 0.20f * float(i);
            const ImVec2 edge[] = {p(-0.46f, y), p(0.0f, y + 0.24f), p(0.46f, y)};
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

void TextGlowing(ImFont* font, const ImVec4& color, const ImVec4& glow, const char* text)
{
    // The glow: the text about itself in two rings, the outer one fainter.
    ImGui::PushFont(font);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    for (const auto& [radius, part] : {std::pair{1.0f, 0.55f}, std::pair{2.2f, 0.22f}})
        for (int n = 0; n < 8; ++n)
        {
            const float angle = float(n) * 0.7853982f;
            draw->AddText({at.x + std::cos(angle) * radius, at.y + std::sin(angle) * radius},
                          ImGui::GetColorU32(ImVec4(glow.x, glow.y, glow.z, glow.w * part)), text);
        }
    ImGui::PopFont();
    TextColored(font, color, text);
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
    draw->AddText(font, FontSize(font), Add(position, {offset, offset}), IM_COL32(0, 0, 0, 150), text);
    draw->AddText(font, FontSize(font), position, color, text);
}

ImVec2 TextSize(ImFont* font, const char* text)
{
    return font->CalcTextSizeA(FontSize(font), FLT_MAX, 0.0f, text);
}

void FillGradient(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 first, ImU32 second, float rounding,
                  bool horizontal)
{
    const int start = draw->VtxBuffer.Size;
    draw->AddRectFilled(min, max, IM_COL32_WHITE, rounding);
    const int end = draw->VtxBuffer.Size;
    const ImVec2 to = horizontal ? ImVec2{max.x, min.y} : ImVec2{min.x, max.y};
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, start, end, min, to, first, second);
}

bool ClickArea(const char* id, ImVec2 size, ImGuiButtonFlags flags)
{
    return ImGui::InvisibleButton(id, size, flags | ImGuiButtonFlags_EnableNav);
}

NavTarget LastNavTarget()
{
    return {ImGui::GetItemID(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
}

bool NavItem(const char* label, Icon icon, bool selected, float width, float height)
{
    ImGui::PushID(label);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size{width, height > 0.0f ? height : Dp(44)};
    const bool pressed = ClickArea("##nav", size);
    const bool hovered = ImGui::IsItemHovered();
    const float hover = Animate(ImGui::GetID("##hover"), hovered || selected, 12.0f);
    const float active = Animate(ImGui::GetID("##active"), selected, 12.0f);
    auto* draw = ImGui::GetWindowDrawList();
    if (hover > 0.0f)
        draw->AddRectFilled(pos, Add(pos, size), Col(selected ? Mix(color::field, color::accent, 0.10f) : color::field,
                                                      hover), Dp(10));
    if (active > 0.0f)
        draw->AddRectFilled({pos.x, pos.y + size.y * 0.25f}, {pos.x + Dp(4), pos.y + size.y * 0.75f},
                            Col(color::accent, active), Dp(2));
    const ImVec4 tint = Mix(color::muted, selected ? color::accent : color::text, std::max(hover * 0.75f, active));
    DrawIcon(draw, icon, {pos.x + Dp(28), pos.y + size.y * 0.5f}, Dp(19), Col(tint));
    const auto& fonts = CurrentFonts();
    DrawLabel(draw, fonts.label, {pos.x + Dp(50), pos.y + (size.y - FontSize(fonts.label)) * 0.5f},
             Col(Mix(color::muted, color::text, std::max(hover, active))), label);
    ImGui::PopID();
    return pressed;
}

float NavGroupPagesHeight(std::size_t pages)
{
    // A top margin, the page rows 38 dp apart (each 36 dp high) and a bottom margin.
    return Dp(4) + Dp(38) * float(pages) - Dp(2) + Dp(10);
}

int NavGroup(const char* label, Icon icon, bool open, const std::vector<NavPage>& pages, float width,
             float row_height, const ImVec4* status, bool pulse, NavTarget* rows)
{
    if (rows) std::fill(rows, rows + 1 + pages.size(), NavTarget{});
    ImGui::PushID(label);
    auto* draw = ImGui::GetWindowDrawList();
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float row = row_height > 0.0f ? row_height : Dp(44), page_row = Dp(36), step = Dp(38), top = Dp(4);
    const float shown = Animate(ImGui::GetID("##open"), open, 11.0f);
    const float height = row + (pages.empty() ? 0.0f : NavGroupPagesHeight(pages.size()) * shown);
    const ImVec2 max{pos.x + width, pos.y + height};
    int clicked = -1;

    // The open group's raised panel, lit along its top edge like the About banner.
    if (shown > 0.0f)
    {
        draw->AddRectFilled(pos, max, Col(Mix(color::sidebar, color::card, 0.9f), shown), Dp(12));
        draw->AddRect(pos, max, Col(color::border, 0.6f * shown), Dp(12), 0, Dp(1));
        const float middle = pos.x + width * 0.5f;
        const ImU32 clear = Col(color::accent_hi, 0.0f), bright = Col(color::accent_hi, 0.35f * shown);
        draw->AddRectFilledMultiColor({pos.x + Dp(14), pos.y}, {middle, pos.y + Dp(1)}, clear, bright, bright, clear);
        draw->AddRectFilledMultiColor({middle, pos.y}, {max.x - Dp(14), pos.y + Dp(1)}, bright, clear, clear, bright);
    }

    // The group's row: its icon on a badge, tinted while open, and a chevron that turns.
    if (ClickArea("##group", {width, row})) clicked = 0;
    if (rows) rows[0] = LastNavTarget();
    const float hover = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered(), 12.0f);
    if (hover > 0.0f && shown < 1.0f)
        draw->AddRectFilled(pos, {max.x, pos.y + row}, Col(color::field, hover * (1.0f - shown)), Dp(10));
    const ImVec2 badge{pos.x + Dp(28), pos.y + row * 0.5f};
    const float half = Dp(14);
    draw->AddRectFilled({badge.x - half, badge.y - half}, {badge.x + half, badge.y + half},
                        Col(Mix(Mix(color::field, color::border, 0.5f * hover), Mix(color::field, color::accent, 0.22f),
                                shown)),
                        Dp(8));
    DrawIcon(draw, icon, badge, Dp(17), Col(Mix(Mix(color::muted, color::text, hover), color::accent, shown)));
    const float label_left = pos.x + Dp(54);
    DrawLabel(draw, fonts.label, {label_left, pos.y + (row - FontSize(fonts.label)) * 0.5f},
              Col(Mix(Mix(color::muted, color::text, hover), ImVec4{1, 1, 1, 1}, shown)), label);
    if (status)
    {
        // The status dot after the label: a soft halo, or for a live one a
        // ring that grows out of it and fades, every 1.8 s.
        const ImVec2 dot{label_left + TextSize(fonts.label, label).x + Dp(12), pos.y + row * 0.5f};
        if (pulse)
        {
            const float t = float(std::fmod(ImGui::GetTime(), 1.8) / 1.8);
            draw->AddCircleFilled(dot, Dp(4) + Dp(8) * t, Col(*status, 0.5f * (1.0f - t) * (1.0f - t)));
        }
        else
            draw->AddCircleFilled(dot, Dp(7), Col(*status, 0.18f));
        draw->AddCircleFilled(dot, Dp(4), Col(*status));
    }
    if (!pages.empty())
    {
        const float turn = 3.14159265f * shown, c = std::cos(turn), s = std::sin(turn), size = Dp(12);
        const ImVec2 at{max.x - Dp(20), pos.y + row * 0.5f};
        auto point = [&](float x, float y) {
            return ImVec2{at.x + (x * c - y * s) * size, at.y + (x * s + y * c) * size};
        };
        const ImVec2 chevron[] = {point(-0.32f, -0.16f), point(0.0f, 0.16f), point(0.32f, -0.16f)};
        draw->AddPolyline(chevron, 3, Col(Mix(color::dim, color::muted, std::max(hover, shown))), 0, Dp(1.8f));
    }

    // The pages, indented under the group's name; the panel groups them.
    if (shown > 0.01f)
    {
        draw->PushClipRect(pos, max, true);
        const float first = pos.y + row + top;
        int n = 0;
        for (const NavPage& page : pages)
        {
            ++n;
            const float y = first + step * float(n - 1), middle = y + page_row * 0.5f;
            ImGui::SetCursorScreenPos({pos.x, y});
            ImGui::PushID(n);
            // The rows of a folding panel are for the mouse only.
            if (open ? ClickArea("##page", {width, page_row}) : ImGui::InvisibleButton("##page", {width, page_row}))
                clicked = n;
            if (rows && open) rows[n] = LastNavTarget();
            const float over = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered() || page.selected, 12.0f);
            const float active = Animate(ImGui::GetID("##active"), page.selected, 12.0f);
            ImGui::PopID();
            const ImVec2 pill{pos.x + Dp(44), y + Dp(2)}, pill_max{max.x - Dp(8), y + page_row - Dp(2)};
            if (over > 0.0f)
            {
                if (page.selected)
                    FillGradient(draw, pill, pill_max, Col(Mix(color::field, color::accent, 0.26f), over * shown),
                                 Col(color::field, 0.3f * over * shown), Dp(9), true);
                else
                    draw->AddRectFilled(pill, pill_max, Col(color::field, over * shown), Dp(9));
            }
            DrawIcon(draw, page.icon, {pos.x + Dp(62), middle}, Dp(15),
                     Col(Mix(Mix(color::dim, color::muted, over), color::accent, active), shown));
            DrawLabel(draw, fonts.body, {pos.x + Dp(80), middle - FontSize(fonts.body) * 0.5f},
                      Col(Mix(Mix(color::muted, color::text, over), ImVec4{1, 1, 1, 1}, active), shown), page.label);
        }
        draw->PopClipRect();
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({width, height});
    ImGui::PopID();
    return clicked;
}

bool PrimaryButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon, bool glow)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ClickArea("##primary", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImGui::EndDisabled();
    const float hover = Animate(ImGui::GetID("##hover"), hovered && enabled, 10.0f);
    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = std::min(size.y * 0.5f, Dp(14));
    const ImVec2 max = Add(pos, size);
    if (glow && enabled)
    {
        const float pulse = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 2.2f);
        for (int i = 0; i < 6; ++i)
        {
            const float grow = Dp(2.0f + 2.6f * float(i));
            const float alpha = (0.085f - 0.012f * float(i)) * (0.55f + 0.30f * pulse + 0.45f * hover);
            draw->AddRectFilled(Sub(pos, {grow, grow}), Add(max, {grow, grow}), Col(color::accent, alpha),
                                rounding + grow);
        }
    }
    if (enabled)
    {
        const float light = held ? -0.10f : 0.12f * hover;
        const ImVec4 a = Mix(color::accent_hi, ImVec4{1, 1, 1, 1}, std::max(0.0f, light));
        const ImVec4 b = Mix(color::accent, light < 0 ? color::accent_dark : ImVec4{1, 1, 1, 1}, std::fabs(light));
        FillGradient(draw, pos, max, Col(a), Col(b), rounding, true);
        draw->AddRect(pos, max, IM_COL32(255, 255, 255, 46), rounding, 0, Dp(1));
    }
    else
    {
        draw->AddRectFilled(pos, max, Col(color::field), rounding);
        draw->AddRect(pos, max, Col(color::border), rounding, 0, Dp(1));
    }
    const auto& fonts = CurrentFonts();
    ImFont* font = size.y >= Dp(52) ? fonts.button : fonts.label;
    const ImVec2 text = TextSize(font, label);
    const float icon_size = icon == Icon::None ? 0.0f : FontSize(font) * 0.82f;
    const float gap = icon == Icon::None ? 0.0f : Dp(10);
    const float left = pos.x + (size.x - (text.x + icon_size + gap)) * 0.5f;
    const ImU32 ink = enabled ? Col(color::accent_ink) : Col(color::dim);
    if (icon != Icon::None)
        DrawIcon(draw, icon, {left + icon_size * 0.5f, pos.y + size.y * 0.5f}, icon_size, ink);
    DrawLabel(draw, font, {left + icon_size + gap, pos.y + (size.y - text.y) * 0.5f}, ink, label);
    ImGui::PopID();
    return pressed && enabled;
}

SplitPress SplitPrimaryButton(const char* id, const char* label, ImVec2 size, const SplitSegment& segment,
                              bool enabled, Icon icon, bool glow)
{
    ImGui::PushID(id);
    SplitPress result;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    result.button = ClickArea("##button", size) && enabled;
    result.button_hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const bool button_held = ImGui::IsItemActive();
    ImGui::EndDisabled();
    const float split = pos.x + size.x;
    ImGui::SetCursorScreenPos({split, pos.y});
    result.segment = ClickArea("##segment", {segment.width, size.y});
    result.segment_hovered = ImGui::IsItemHovered();
    const bool segment_held = ImGui::IsItemActive();
    const float button_hover = Animate(ImGui::GetID("##button_hover"), result.button_hovered && enabled, 10.0f);
    const float segment_hover = Animate(ImGui::GetID("##segment_hover"), result.segment_hovered || segment.open, 12.0f);

    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = std::min(size.y * 0.5f, Dp(14));
    const ImVec2 max{split + segment.width, pos.y + size.y};
    if (glow && enabled)
    {
        const float pulse = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 2.2f);
        for (int i = 0; i < 6; ++i)
        {
            const float grow = Dp(2.0f + 2.6f * float(i));
            const float alpha = (0.085f - 0.012f * float(i)) * (0.55f + 0.30f * pulse + 0.45f * button_hover);
            draw->AddRectFilled(Sub(pos, {grow, grow}), Add(max, {grow, grow}), Col(color::accent, alpha),
                                rounding + grow);
        }
    }
    // Hover lightens and a press darkens only the part under the pointer.
    auto shade = [&](ImVec2 a, ImVec2 b, bool held, float hover, ImDrawFlags corners) {
        if (held) draw->AddRectFilled(a, b, Col(color::accent_dark, 0.22f), rounding, corners);
        else if (hover > 0.0f) draw->AddRectFilled(a, b, Col(ImVec4{1, 1, 1, 1}, 0.14f * hover), rounding, corners);
    };
    const ImVec2 split_top{split, pos.y};
    const ImVec2 split_bottom{split, max.y};
    if (enabled)
    {
        FillGradient(draw, pos, max, Col(color::accent_hi), Col(color::accent), rounding, true);
        shade(pos, split_bottom, button_held, button_hover, ImDrawFlags_RoundCornersLeft);
        shade(split_top, max, segment_held, segment_hover, ImDrawFlags_RoundCornersRight);
        draw->AddRect(pos, max, IM_COL32(255, 255, 255, 46), rounding, 0, Dp(1));
        draw->AddRectFilled({split - Dp(0.5f), pos.y + Dp(12)}, {split + Dp(0.5f), max.y - Dp(12)},
                            Col(color::accent_dark, 0.45f));
    }
    else
    {
        draw->AddRectFilled(pos, max, Col(color::field), rounding);
        draw->AddRectFilled(split_top, max, Col(Mix(color::field, color::border, 0.9f), segment_hover), rounding,
                            ImDrawFlags_RoundCornersRight);
        draw->AddRect(pos, max, Col(color::border), rounding, 0, Dp(1));
        draw->AddRectFilled({split - Dp(0.5f), pos.y + Dp(12)}, {split + Dp(0.5f), max.y - Dp(12)}, Col(color::border));
    }
    if (segment.open)
    {
        const float inset = Dp(4);
        draw->AddRect(Add(split_top, {inset, inset}), Sub(max, {inset, inset}),
                      enabled ? IM_COL32(255, 255, 255, 170) : Col(color::accent, 0.8f), rounding - inset, 0, Dp(1.5f));
    }

    const auto& fonts = CurrentFonts();
    ImFont* font = size.y >= Dp(52) ? fonts.button : fonts.label;
    const ImVec2 text = TextSize(font, label);
    const float icon_size = icon == Icon::None ? 0.0f : FontSize(font) * 0.82f;
    const float gap = icon == Icon::None ? 0.0f : Dp(10);
    const float left = pos.x + (size.x - (text.x + icon_size + gap)) * 0.5f;
    const ImU32 ink = enabled ? Col(color::accent_ink) : Col(color::dim);
    if (icon != Icon::None)
        DrawIcon(draw, icon, {left + icon_size * 0.5f, pos.y + size.y * 0.5f}, icon_size, ink);
    DrawLabel(draw, font, {left + icon_size + gap, pos.y + (size.y - text.y) * 0.5f}, ink, label);

    const ImVec2 center{split + segment.width * 0.5f, pos.y + size.y * 0.5f};
    const float segment_icon = Dp(22);
    const ImU32 segment_ink = enabled ? ink : Col(Mix(color::muted, color::text, 0.6f + 0.4f * segment_hover));
    DrawIcon(draw, segment.icon, center, segment_icon, segment_ink);
    if (segment.marked)
    {
        // The dot sits in the corner beside the icon, outlined so it reads over the gear.
        const ImVec2 dot{center.x + segment_icon * 0.52f, center.y - segment_icon * 0.52f};
        draw->AddCircleFilled(dot, Dp(5), enabled ? Col(color::accent_hi) : Col(color::field));
        draw->AddCircleFilled(dot, Dp(3.5f), enabled ? ink : Col(color::accent));
    }
    ImGui::PopID();
    return result;
}

bool SecondaryButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ClickArea("##secondary", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImGui::EndDisabled();
    const float hover = Animate(ImGui::GetID("##hover"), hovered && enabled, 12.0f);
    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = std::min(size.y * 0.5f, Dp(10));
    const ImVec2 max = Add(pos, size);
    ImVec4 fill = Mix(color::field, Mix(color::field, color::border, 0.9f), hover);
    if (held) fill = Mix(color::field, color::accent, 0.18f);
    draw->AddRectFilled(pos, max, Col(fill, enabled ? 1.0f : 0.5f), rounding);
    draw->AddRect(pos, max, Col(Mix(color::border, color::muted, 0.4f * hover)), rounding, 0, Dp(1));
    const auto& fonts = CurrentFonts();
    const ImVec2 text = TextSize(fonts.body, label);
    const float icon_size = icon == Icon::None ? 0.0f : Dp(16);
    const float gap = icon == Icon::None || !*label ? 0.0f : Dp(8);
    const float left = pos.x + (size.x - (text.x + icon_size + gap)) * 0.5f;
    const ImU32 ink = Col(enabled ? Mix(color::muted, color::text, 0.6f + 0.4f * hover) : color::dim);
    if (icon != Icon::None) DrawIcon(draw, icon, {left + icon_size * 0.5f, pos.y + size.y * 0.5f}, icon_size, ink);
    DrawLabel(draw, fonts.body, {left + icon_size + gap, pos.y + (size.y - text.y) * 0.5f}, ink, label);
    ImGui::PopID();
    return pressed && enabled;
}

bool GhostButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ClickArea("##ghost", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImGui::EndDisabled();
    const float hover = Animate(ImGui::GetID("##hover"), hovered && enabled, 12.0f);
    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = std::min(size.y * 0.5f, Dp(10));
    if (hover > 0.0f || held)
        draw->AddRectFilled(pos, Add(pos, size), Col(color::text, held ? 0.10f : 0.06f * hover), rounding);
    const auto& fonts = CurrentFonts();
    const ImVec2 text = TextSize(fonts.body, label);
    const float icon_size = icon == Icon::None ? 0.0f : Dp(16);
    const float gap = icon == Icon::None || !*label ? 0.0f : Dp(8);
    const float left = pos.x + (size.x - (text.x + icon_size + gap)) * 0.5f;
    const ImU32 ink = Col(enabled ? Mix(color::muted, color::text, 0.35f + 0.65f * hover) : color::dim);
    if (icon != Icon::None) DrawIcon(draw, icon, {left + icon_size * 0.5f, pos.y + size.y * 0.5f}, icon_size, ink);
    DrawLabel(draw, fonts.body, {left + icon_size + gap, pos.y + (size.y - text.y) * 0.5f}, ink, label);
    ImGui::PopID();
    return pressed && enabled;
}

namespace
{
// The switch of Toggle and MenuToggle; `on` and `hover` are animated 0..1.
void DrawSwitch(ImDrawList* draw, ImVec2 pos, ImVec2 size, float on, float hover)
{
    const ImVec4 off_track = Mix(color::field, color::border, 0.6f + 0.4f * hover);
    const ImVec4 on_track = Mix(color::accent, color::accent_hi, 0.25f * hover);
    draw->AddRectFilled(pos, Add(pos, size), Col(Mix(off_track, on_track, on)), size.y * 0.5f);
    const float radius = size.y * 0.5f - Dp(3.5f);
    const ImVec2 knob{pos.x + size.y * 0.5f + on * (size.x - size.y), pos.y + size.y * 0.5f};
    draw->AddCircleFilled({knob.x, knob.y + Dp(1)}, radius, IM_COL32(0, 0, 0, 70));
    draw->AddCircleFilled(knob, radius, Col(Mix(color::muted, ImVec4{1, 1, 1, 1}, std::max(on, 0.4f * hover))));
}
} // namespace

bool Toggle(const char* id, bool* value)
{
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size = Dp(48, 28);
    const bool pressed = ClickArea("##toggle", size);
    if (pressed) *value = !*value;
    const bool hovered = ImGui::IsItemHovered();
    const float on = Animate(ImGui::GetID("##on"), *value, 14.0f);
    const float hover = Animate(ImGui::GetID("##hover"), hovered, 12.0f);
    DrawSwitch(ImGui::GetWindowDrawList(), pos, size, on, hover);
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
    if (hover > 0.0f) draw->AddRectFilled(pos, Add(pos, size), Col(color::text, 0.06f * hover), Dp(7));
    const ImU32 ink = Col(Mix(Mix(color::muted, color::text, 0.7f), color::text, hover));
    DrawLabel(draw, fonts.label, {pos.x + Dp(12), pos.y + (size.y - FontSize(fonts.label)) * 0.5f}, ink, label);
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
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float height = Dp(38);
    const int count = int(items.size());
    const float segment = width / float(std::max(count, 1));
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(pos, {pos.x + width, pos.y + height}, Col(color::field), Dp(11));
    float* slide = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("##slide"), float(*selected));
    if (*selected >= 0)
    {
        *slide += (float(*selected) - *slide) * std::min(1.0f, ImGui::GetIO().DeltaTime * 16.0f);
        const ImVec2 a{pos.x + *slide * segment + Dp(3), pos.y + Dp(3)};
        const ImVec2 b{a.x + segment - Dp(6), pos.y + height - Dp(3)};
        draw->AddRectFilled(a, b, Col(Mix(color::card, color::accent, 0.16f)), Dp(8));
        draw->AddRect(a, b, Col(color::accent, 0.55f), Dp(8), 0, Dp(1));
    }
    bool changed = false;
    int index = 0;
    const auto& fonts = CurrentFonts();
    for (const char* label : items)
    {
        ImGui::SetCursorScreenPos({pos.x + segment * float(index), pos.y});
        ImGui::PushID(index);
        if (ClickArea("##segment", {segment, height}) && *selected != index)
        {
            *selected = index;
            changed = true;
        }
        const float hover = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered(), 12.0f);
        const ImVec2 text = TextSize(fonts.body, label);
        const ImVec4 ink = index == *selected ? color::text : Mix(color::muted, color::text, hover * 0.7f);
        DrawLabel(draw, fonts.body, {pos.x + segment * float(index) + (segment - text.x) * 0.5f,
                                    pos.y + (height - text.y) * 0.5f}, Col(ink), label);
        ImGui::PopID();
        ++index;
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({width, height});
    ImGui::PopID();
    return changed;
}

bool SegmentedIcons(const char* id, int* selected, std::initializer_list<SegmentItem> items, ImVec2 size, bool glass,
                    int* pressed)
{
    if (pressed) *pressed = -1;
    ImGui::PushID(id);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const int count = int(items.size());
    const float segment = size.x / float(std::max(count, 1));
    const float rounding = size.y * 0.5f;
    auto* draw = ImGui::GetWindowDrawList();
    const bool enabled = !(GImGui->CurrentItemFlags & ImGuiItemFlags_Disabled);
    if (glass)
    {
        draw->AddRectFilled(pos, Add(pos, size), Col(Mix(color::window, color::card, 0.55f), 0.88f), rounding);
        draw->AddRect(pos, Add(pos, size), Col(color::border, 0.95f), rounding, 0, Dp(1));
    }
    else draw->AddRectFilled(pos, Add(pos, size), Col(color::field), rounding);
    float* slide = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("##slide"), float(*selected));
    const SegmentItem* items_begin = items.begin();
    if (*selected >= 0 && *selected < count)
    {
        *slide += (float(*selected) - *slide) * std::min(1.0f, ImGui::GetIO().DeltaTime * 16.0f);
        // The indicator blends the tints while it slides.
        const int from = std::clamp(int(std::floor(*slide)), 0, count - 1), to = std::min(from + 1, count - 1);
        const ImVec4 tint = Mix(items_begin[from].tint, items_begin[to].tint, *slide - float(from));
        const ImVec2 a{pos.x + *slide * segment + Dp(3), pos.y + Dp(3)};
        const ImVec2 b{a.x + segment - Dp(6), pos.y + size.y - Dp(3)};
        draw->AddRectFilled(a, b, Col(Mix(color::card, tint, 0.20f), enabled ? 1.0f : 0.6f), rounding - Dp(3));
        draw->AddRect(a, b, Col(tint, enabled ? 0.65f : 0.3f), rounding - Dp(3), 0, Dp(1));
    }
    bool changed = false;
    const auto& fonts = CurrentFonts();
    const float icon_size = Dp(15), gap = Dp(7);
    for (int index = 0; index < count; ++index)
    {
        const SegmentItem& item = items_begin[index];
        ImGui::SetCursorScreenPos({pos.x + segment * float(index), pos.y});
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
        const float hover = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered() && enabled, 12.0f);
        const bool active = index == *selected;
        const ImVec2 text = TextSize(fonts.body, item.label);
        const float chevron = item.menu ? Dp(14) : 0.0f;
        const float left = pos.x + segment * float(index) + (segment - (icon_size + gap + text.x + chevron)) * 0.5f;
        const float middle = pos.y + size.y * 0.5f;
        const ImVec4 ink = active ? color::text : Mix(color::muted, color::text, hover * 0.7f);
        DrawIcon(draw, item.icon, {left + icon_size * 0.5f, middle}, icon_size,
                 Col(active ? item.tint : Mix(color::dim, color::muted, 0.5f + 0.5f * hover), enabled ? 1.0f : 0.6f));
        DrawLabel(draw, fonts.body, {left + icon_size + gap, middle - text.y * 0.5f}, Col(ink, enabled ? 1.0f : 0.6f),
                  item.label);
        if (item.menu)
            DrawChevronDown(draw, {left + icon_size + gap + text.x + Dp(9), middle + Dp(1)}, Dp(10),
                            Col(active ? Mix(item.tint, color::text, 0.3f) : color::muted, enabled ? 1.0f : 0.6f));
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(size);
    ImGui::PopID();
    return changed;
}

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
    draw->AddRectFilled({left, y - half}, {right, y + half}, Col(color::text, 0.12f * alpha), half);
    if (x > left + 0.5f)
        FillGradient(draw, {left, y - half}, {x, y + half}, Col(Mix(color::accent_dark, color::accent, 0.6f), alpha),
                     Col(color::accent, alpha), half, true);
    const float radius = knob * 0.5f * (1.0f + 0.12f * lift);
    if (lift > 0.01f) draw->AddCircleFilled({x, y}, radius + Dp(5), Col(color::accent, 0.16f * lift * alpha));
    draw->AddCircleFilled({x, y + Dp(1)}, radius, Col(ImVec4{0, 0, 0, 1}, 0.35f * alpha));
    draw->AddCircleFilled({x, y}, radius, Col(active ? color::accent_hi : color::text, alpha));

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
        draw->AddCircleFilled(center, button * 0.42f, Col(Mix(color::field, color::card_hover, hover), alpha));
        draw->AddCircle(center, button * 0.42f, Col(color::border, (enabled ? 1.0f : 0.5f) * alpha), 0, Dp(1));
        const ImU32 ink = Col(enabled ? Mix(color::muted, color::text, 0.4f + 0.6f * hover) : color::dim, alpha);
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
    draw->AddRectFilled({left, y - half}, {right, y + half}, Col(color::text, 0.12f * alpha), half);
    // A tick per value when there are few, so steps can be counted.
    if (maximum - minimum <= 24)
        for (int v = minimum; v <= maximum; ++v)
        {
            const float tx = left + (right - left) * float(v - minimum) / float(std::max(1, maximum - minimum));
            draw->AddCircleFilled({tx, y}, Dp(1.6f), Col(color::text, 0.22f * alpha));
        }
    const float radius = knob * 0.5f * (1.0f + 0.12f * lift);
    if (lift > 0.01f) draw->AddCircleFilled({x, y}, radius + Dp(5), Col(color::accent, 0.16f * lift * alpha));
    draw->AddCircleFilled({x, y + Dp(1)}, radius, Col(ImVec4{0, 0, 0, 1}, 0.35f * alpha));
    draw->AddCircleFilled({x, y}, radius, Col(active ? color::accent_hi : color::text, alpha));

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
    const ImVec2 size{label.x + icon_size + gap + Dp(20), Dp(26)};
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(pos, Add(pos, size), Col(tint, 0.14f), size.y * 0.5f);
    draw->AddRect(pos, Add(pos, size), Col(tint, 0.35f), size.y * 0.5f, 0, Dp(1));
    if (icon != Icon::None)
        DrawIcon(draw, icon, {pos.x + Dp(10) + icon_size * 0.5f, pos.y + size.y * 0.5f}, icon_size, Col(tint));
    DrawLabel(draw, fonts.caption, {pos.x + Dp(10) + icon_size + gap, pos.y + (size.y - label.y) * 0.5f}, Col(tint), text);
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
    draw->AddRect(top, Add(top, body), Col(color::muted), Dp(3), 0, Dp(1.5f));
    draw->AddRectFilled({top.x + body.x, top.y + Dp(4)}, {top.x + body.x + Dp(3), top.y + body.y - Dp(4)},
                        Col(color::muted), Dp(1));
    const float inner = (body.x - Dp(4)) * float(percent) / 100.0f;
    if (inner > 0.5f)
        draw->AddRectFilled({top.x + Dp(2), top.y + Dp(2)}, {top.x + Dp(2) + inner, top.y + body.y - Dp(2)},
                            Col(tint), Dp(1.5f));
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
    draw->AddRectFilled({pos.x, pos.y + Dp(2)}, Add(pos, {size.x, size.y + Dp(2)}), Col(color::window), Dp(7));
    draw->AddRectFilled(pos, Add(pos, size), Col(Mix(color::field, color::border, 0.5f)), Dp(7));
    draw->AddRect(pos, Add(pos, size), Col(color::border), Dp(7), 0, Dp(1));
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
    draw->AddRectFilled({pos.x, pos.y + Dp(2)}, Add(pos, {size.x, size.y + Dp(2)}), Col(color::window), Dp(7));
    draw->AddRectFilled(pos, Add(pos, size),
                        Col(Mix(Mix(color::field, color::border, 0.5f + 0.3f * hover), color::accent_dark, pulse)), Dp(7));
    draw->AddRect(pos, Add(pos, size), Col(waiting ? Mix(color::border, color::accent, 0.4f + 0.6f * pulse)
                                                   : Mix(color::border, color::accent, 0.6f * hover)),
                  Dp(7), 0, Dp(waiting ? 1.5f : 1.0f));
    DrawLabel(draw, fonts.caption, {pos.x + (size.x - label.x) * 0.5f, pos.y + (size.y - label.y) * 0.5f},
              Col(waiting ? color::accent : color::text), key);
    return pressed;
}

bool KeyComboButton(const char* id, const std::vector<std::string>& keys, bool waiting)
{
    const auto& fonts = CurrentFonts();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float gap = Dp(6);
    const ImVec2 plus = TextSize(fonts.label, "+");
    std::vector<float> widths;
    float width = 0.0f;
    for (const auto& key : keys)
    {
        widths.push_back(std::max(Dp(30), TextSize(fonts.caption, key.c_str()).x + Dp(18)));
        width += widths.back() + (widths.size() > 1 ? gap * 2 + plus.x : 0.0f);
    }
    const float height = Dp(28);
    const bool pressed = ClickArea(id, {std::max(width, Dp(30)), height + Dp(2)});
    const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 12.0f);
    const float pulse = waiting ? 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 6.0f) : 0.0f;
    auto* draw = ImGui::GetWindowDrawList();
    float x = pos.x;
    for (std::size_t n = 0; n < keys.size(); ++n)
    {
        if (n > 0)
        {
            DrawLabel(draw, fonts.label, {x + gap, pos.y + (height - plus.y) * 0.5f}, Col(color::muted), "+");
            x += gap * 2 + plus.x;
        }
        const ImVec2 min{x, pos.y}, max{x + widths[n], pos.y + height};
        draw->AddRectFilled({min.x, min.y + Dp(2)}, {max.x, max.y + Dp(2)}, Col(color::window), Dp(7));
        draw->AddRectFilled(min, max,
                            Col(Mix(Mix(color::field, color::border, 0.5f + 0.3f * hover), color::accent_dark, pulse)),
                            Dp(7));
        draw->AddRect(min, max, Col(waiting ? Mix(color::border, color::accent, 0.4f + 0.6f * pulse)
                                            : Mix(color::border, color::accent, 0.6f * hover)),
                      Dp(7), 0, Dp(waiting ? 1.5f : 1.0f));
        const ImVec2 label = TextSize(fonts.caption, keys[n].c_str());
        DrawLabel(draw, fonts.caption, {x + (widths[n] - label.x) * 0.5f, pos.y + (height - label.y) * 0.5f},
                  Col(waiting ? color::accent : color::text), keys[n].c_str());
        x = max.x;
    }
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
TextureMaker sTextureMaker = nullptr;
void* sTextureContext = nullptr;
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

void SetTextureMaker(TextureMaker maker, void* context)
{
    sTextureMaker = maker;
    sTextureContext = context;
    sDiscordMarks.clear();
}

void DrawDiscordMark(ImDrawList* draw, ImVec2 center, float width, ImU32 color)
{
    // Drawn pixel for pixel: at its own size (the screen's pixels, not the
    // layout's), its corner on a pixel.
    const float density = ImGui::GetIO().DisplayFramebufferScale.x > 0.0f ? ImGui::GetIO().DisplayFramebufferScale.x
                                                                           : 1.0f;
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
    const bool pressed = ClickArea("##discord", size);
    const bool held = ImGui::IsItemActive();
    const float hover = Animate(ImGui::GetID("##hover"), ImGui::IsItemHovered(), 12.0f);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = hero ? size.y * 0.5f : std::min(size.y * 0.5f, Dp(10));
    const ImVec2 max = Add(pos, size);
    const ImVec4 white{1, 1, 1, 1};
    const ImVec4 fill = held ? Mix(color::discord, color::window, 0.15f) : Mix(color::discord, white, 0.10f * hover);
    // A soft glow, as the Play button's: while hovered, and always (stronger
    // under the pointer) for the hero.
    const float glow = hero ? 0.55f + 0.45f * hover : hover;
    if (glow > 0.0f)
        for (int i = 0; i < 4; ++i)
        {
            const float grow = Dp(1.5f + 3.0f * float(i));
            draw->AddRectFilled({pos.x - grow, pos.y - grow}, {max.x + grow, max.y + grow},
                                Col(color::discord, (0.11f - 0.025f * float(i)) * glow), rounding + grow);
        }
    FillGradient(draw, pos, max, Col(Mix(fill, white, hero ? 0.16f : 0.06f)), Col(fill), rounding, false);
    const auto& fonts = CurrentFonts();
    ImFont* font = hero ? fonts.heading : fonts.body;
    const ImVec2 text = TextSize(font, label);
    const float mark = hero ? Dp(26) : Dp(20), gap = hero ? Dp(12) : Dp(10);
    const float left = pos.x + (size.x - (text.x + mark + gap)) * 0.5f;
    DrawDiscordMark(draw, {left + mark * 0.5f, pos.y + size.y * 0.5f}, mark, IM_COL32_WHITE);
    const ImVec2 at{left + mark + gap, pos.y + (size.y - text.y) * 0.5f};
    if (hero)
    {
        // Bold: the only font is a medium weight, so the label is drawn twice
        // a little apart, over a soft shadow.
        DrawLabel(draw, font, {at.x, at.y + Dp(1.5f)}, Col(color::window, 0.35f), label);
        DrawLabel(draw, font, at, IM_COL32_WHITE, label);
        DrawLabel(draw, font, {at.x + Dp(0.7f), at.y}, IM_COL32_WHITE, label);
    }
    else
        DrawLabel(draw, font, at, IM_COL32_WHITE, label);
    ImGui::PopID();
    return pressed;
}

void BeginCard(const char* id, const char* title, const char* subtitle, Icon icon, float width)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color::card);
    ImGui::PushStyleColor(ImGuiCol_Border, color::border);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, Dp(16));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(22, 20));
    // Flattened: the keyboard and gamepads move from card to card as on one
    // page, rather than entering each card with A and leaving it with B.
    ImGui::BeginChild(id, {width, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY
        | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
    const auto& fonts = CurrentFonts();
    if (title)
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float box = icon != Icon::None ? Dp(34) : 0.0f;
        const float indent = icon != Icon::None ? box + Dp(14) : 0.0f;
        // The icon and the title (with its subtitle) are centred on each
        // other, whichever is taller.
        float block = FontSize(fonts.heading);
        if (subtitle)
        {
            const float wrap = ImGui::GetContentRegionAvail().x - indent;
            block += ImGui::GetStyle().ItemSpacing.y - Dp(6)
                + fonts.caption->CalcTextSizeA(FontSize(fonts.caption), FLT_MAX, wrap, subtitle).y;
        }
        if (icon != Icon::None)
        {
            auto* draw = ImGui::GetWindowDrawList();
            const ImVec2 at{pos.x, pos.y + std::max(0.0f, (block - box) * 0.5f)};
            draw->AddRectFilled(at, {at.x + box, at.y + box}, Col(color::accent, 0.12f), Dp(10));
            DrawIcon(draw, icon, {at.x + box * 0.5f, at.y + box * 0.5f}, Dp(18), Col(color::accent));
        }
        ImGui::SetCursorScreenPos({pos.x + indent, pos.y + std::max(0.0f, (box - block) * 0.5f)});
        ImGui::BeginGroup();
        TextColored(fonts.heading, color::text, title);
        if (subtitle)
        {
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(6));
            TextWrappedColored(fonts.caption, color::muted, subtitle);
        }
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos({pos.x, std::max(ImGui::GetCursorScreenPos().y, pos.y + box + ImGui::GetStyle().ItemSpacing.y)});
        ImGui::Dummy({0, Dp(6)});
    }
}

void EndCard()
{
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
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
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(6));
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
    draw->AddRectFilled(min, max, Col(color::field), Dp(12));
    draw->AddRect(min, max, Col(color::border, 0.7f), Dp(12));
    const float rail = std::max(left - Dp(9), clip.Min.x + 1.0f);
    draw->AddRectFilled({rail, g_sub_rows.parent_top + Dp(10)}, {rail + Dp(3), max.y}, Col(color::accent, 0.9f),
                        Dp(1.5f));
    draw->PopClipRect();
    table->DrawSplitter->SetCurrentChannel(draw, channel);
    g_sub_rows = {};
}

void EndRows()
{
    ImGui::EndTable();
    ImGui::PopStyleVar();
}

void PageHeader(const char* title, const char* description)
{
    const auto& fonts = CurrentFonts();
    TextColored(fonts.title, color::text, title);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(4));
    TextWrappedColored(fonts.body, color::muted, description);
    ImGui::Dummy({0, Dp(8)});
}

bool PageHeader(const char* title, const char* description, const char* label, const char* about, const char* id,
                bool* value)
{
    const auto& fonts = CurrentFonts();
    const ImVec2 start = ImGui::GetCursorPos();
    const float right = start.x + ImGui::GetContentRegionAvail().x;
    TextColored(fonts.title, color::text, title);
    const float below = ImGui::GetCursorPosY();
    // The switch, centred on the title's line, and its label left of it.
    const ImVec2 size = Dp(48, 28);
    ImGui::SetCursorPos({right - size.x, start.y + (FontSize(fonts.title) - size.y) * 0.5f});
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool switched = Toggle(id, value);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 text = TextSize(fonts.label, label);
    const ImVec2 label_at{at.x - Dp(12) - text.x, at.y + (size.y - text.y) * 0.5f};
    DrawLabel(ImGui::GetWindowDrawList(), fonts.label, label_at, Col(Mix(color::muted, color::text, 0.7f)), label);
    if (about && (hovered || ImGui::IsMouseHoveringRect(label_at, Add(label_at, text))))
        ImGui::SetTooltip("%s", about);
    ImGui::SetCursorPos({start.x, below});
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(4));
    TextWrappedColored(fonts.body, color::muted, description);
    ImGui::Dummy({0, Dp(8)});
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
void DrawTracked(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking)
{
    if ((color & IM_COL32_A_MASK) == 0) return;
    const float size = FontSize(font), scale = size / font->FontSize;
    float x = position.x;
    const float y = std::floor(position.y); // the baseline snaps, as with AddText
    for (const char* c = text; *c;)
    {
        unsigned int letter = 0;
        c += ImTextCharFromUtf8(&letter, c, nullptr);
        const ImFontGlyph* glyph = font->FindGlyph(ImWchar(letter));
        if (!glyph) continue;
        if (glyph->Visible)
        {
            draw->PrimReserve(6, 4);
            draw->PrimRectUV({x + glyph->X0 * scale, y + glyph->Y0 * scale}, {x + glyph->X1 * scale, y + glyph->Y1 * scale},
                             {glyph->U0, glyph->V0}, {glyph->U1, glyph->V1}, color);
        }
        x += glyph->AdvanceX * scale + tracking;
    }
}

float TrackedWidth(ImFont* font, const char* text, float tracking)
{
    const float size = FontSize(font);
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
