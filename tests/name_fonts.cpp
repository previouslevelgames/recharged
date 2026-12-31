// Emoji in players' names (launcher/fallback_fonts): the shipped font's atlas
// with the emoji font's coloured pictures, what joins them without a width,
// and a text's shadow in one colour (ui/text_shade).
#include "launcher/fallback_fonts.h"
#include "platform/name_glyphs.h"
#include "ui/text_shade.h"

#include <imgui_internal.h>

#include <cfloat>
#include <cstdio>
#include <string>

using namespace mscharged;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "name_fonts.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

constexpr float kSize = 24.0f;
const std::string kIce = "\xF0\x9F\xA7\x8A"; // 🧊
const std::string kName = kIce + "Virt";

float Width(ImFont* font, const std::string& text) { return font->CalcTextSizeA(kSize, FLT_MAX, 0.0f, text.c_str()).x; }

ImFont* Add(ImFontAtlas& atlas)
{
    static const std::string file = std::string(MSCHARGED_TEST_ASSETS) + "/launcher/LiberationSans-Bold.ttf";
    return atlas.AddFontFromFileTTF(file.c_str(), kSize);
}

// The picture of a glyph: whether it has pixels, and more than one colour.
void CheckPicture(ImFontAtlas& atlas, const ImFontGlyph* glyph)
{
    CHECK(glyph && glyph->Visible && glyph->Colored);
    if (!glyph) return;
    unsigned char* bytes = nullptr;
    int width = 0, height = 0;
    atlas.GetTexDataAsRGBA32(&bytes, &width, &height);
    const auto* pixels = reinterpret_cast<const ImU32*>(bytes);
    int solid = 0, grey = 0;
    for (int y = int(glyph->V0 * float(height)); y < int(glyph->V1 * float(height)); ++y)
        for (int x = int(glyph->U0 * float(width)); x < int(glyph->U1 * float(width)); ++x)
        {
            const ImU32 c = pixels[y * width + x];
            if ((c >> IM_COL32_A_SHIFT & 0xFF) < 200) continue;
            ++solid;
            const ImU32 r = c >> IM_COL32_R_SHIFT & 0xFF, g = c >> IM_COL32_G_SHIFT & 0xFF, b = c >> IM_COL32_B_SHIFT & 0xFF;
            grey += r == g && g == b;
        }
    CHECK(solid > 100);
    CHECK(grey < solid / 2);
}

void TestNoted()
{
    // Nothing noted: "?" in its place, as wide as the font's.
    ImFontAtlas plain;
    ImFont* without = Add(plain);
    launcher::PrepareNameGlyphs();
    launcher::MergeNameGlyphs(plain, kSize);
    CHECK(plain.Build() && !without->FindGlyphNoFallback(ImWchar(0x1F9CA)));

    platform::NoteNameGlyphs(kName + " \xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD \xE2\x9D\xA4\xEF\xB8\x8F"); // 👍🏽 ❤️
    CHECK(launcher::NameGlyphsBuilt() != platform::NameGlyphsVersion());
    ImFontAtlas atlas;
    ImFont* font = Add(atlas);
    launcher::PrepareNameGlyphs();
    CHECK(launcher::NameGlyphsBuilt() == platform::NameGlyphsVersion());
    launcher::MergeNameGlyphs(atlas, kSize);
    CHECK(atlas.Build());
    for (const unsigned c : {0x1F9CAu, 0x1F44Du, 0x2764u}) CheckPicture(atlas, font->FindGlyphNoFallback(ImWchar(c)));
    // As tall as the line, and before the letters: they keep their places.
    const ImFontGlyph* ice = font->FindGlyphNoFallback(ImWchar(0x1F9CA));
    CHECK(ice && ice->Y0 >= -1.0f && ice->Y1 <= kSize + 1.0f);
    CHECK(ice && ice->AdvanceX > kSize * 0.7f && ice->AdvanceX < kSize * 1.1f);
    CHECK(ice && Width(font, kName) == Width(font, "Virt") + ice->AdvanceX);
    // The skin tone and the variation selector take no room.
    CHECK(Width(font, "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD") == Width(font, "\xF0\x9F\x91\x8D"));
    CHECK(Width(font, "\xE2\x9D\xA4\xEF\xB8\x8F") == Width(font, "\xE2\x9D\xA4"));
    const ImFontGlyph* letter = font->FindGlyphNoFallback('V');
    CHECK(letter && !letter->Colored);

    // White, gold or dark, the emoji keeps its colours; its shadow is dark.
    ImDrawListSharedData shared;
    shared.Font = font;
    shared.FontSize = kSize;
    shared.ClipRectFullscreen = {0.0f, 0.0f, 1.0e4f, 1.0e4f};
    ImDrawList draw(&shared);
    draw._ResetForNewFrame();
    draw.PushTextureID(atlas.TexID);
    draw.PushClipRectFullScreen();
    const ImU32 dark = IM_COL32(0, 0, 0, 200);
    draw.AddText(font, kSize, {10.0f, 10.0f}, dark, kName.c_str());
    CHECK(draw.VtxBuffer.Size == 5 * 4);
    CHECK(draw.VtxBuffer[0].col == IM_COL32(255, 255, 255, 200) && draw.VtxBuffer[4].col == dark);
    ui::AddTextShade(&draw, font, kSize, {12.0f, 12.0f}, dark, kName.c_str());
    CHECK(draw.VtxBuffer.Size == 10 * 4);
    for (int n = 20; n < draw.VtxBuffer.Size; ++n) CHECK(draw.VtxBuffer[n].col == dark);
}

void TestText()
{
    // A font of one text (the draft's cards): its characters alone.
    const ImVector<ImWchar> ranges = launcher::RangesOf("BAC" + kIce);
    CHECK(ranges.Size == 7 && ranges[0] == ' ' && ranges[1] == ' ' && ranges[2] == 'A' && ranges[3] == 'C'
          && ranges[4] == ImWchar(0x1F9CA) && ranges[5] == ImWchar(0x1F9CA) && ranges[6] == 0);
    ImFontAtlas atlas;
    ImFont* font = Add(atlas);
    launcher::MergeGlyphsOf(atlas, kSize, "\xF0\x9F\x8D\x95"); // 🍕, not noted
    CHECK(atlas.Build());
    CheckPicture(atlas, font->FindGlyphNoFallback(ImWchar(0x1F355)));
    CHECK(!font->FindGlyphNoFallback(ImWchar(0x1F9CA)));
}
} // namespace

int main()
{
    ImGui::CreateContext();
    launcher::UseEmojiFont(std::string(MSCHARGED_TEST_ASSETS) + "/launcher");
#ifdef IMGUI_ENABLE_FREETYPE
    TestNoted();
    TestText();
#endif
    ImGui::DestroyContext();
    if (failures) return 1;
    std::puts("name_fonts: ok");
    return 0;
}
