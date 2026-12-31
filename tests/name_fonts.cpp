// Players' names in the launcher's and the overlay's fonts
// (launcher/fallback_fonts): what the font has beyond the ranges it is built
// with, and characters no font has, which leave no mark and no gap.
#include "launcher/fallback_fonts.h"
#include "platform/name_glyphs.h"

#include <imgui.h>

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

float Width(ImFont* font, const std::string& text) { return font->CalcTextSizeA(kSize, FLT_MAX, 0.0f, text.c_str()).x; }

ImFont* Add(ImFontAtlas& atlas)
{
    static const std::string file = std::string(MSCHARGED_TEST_ASSETS) + "/launcher/LiberationSans-Bold.ttf";
    static const ImWchar kLatin[] = {0x20, 0x7E, 0xA0, 0x17F, 0};
    return atlas.AddFontFromFileTTF(file.c_str(), kSize, nullptr, kLatin);
}

// `text` in pixels: whether anything of it is drawn.
bool Marks(ImFontAtlas& atlas, ImFont* font, ImWchar c)
{
    const ImFontGlyph* glyph = font->FindGlyph(c);
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    atlas.GetTexDataAsAlpha8(&pixels, &width, &height);
    for (int y = int(glyph->V0 * float(height)); y < int(glyph->V1 * float(height)); ++y)
        for (int x = int(glyph->U0 * float(width)); x < int(glyph->U1 * float(width)); ++x)
            if (pixels[y * width + x]) return true;
    return false;
}

// 🧊, U+FFFD and Arabic SEEN in a name: as wide as without them, nothing drawn.
void CheckMissing(ImFontAtlas& atlas, ImFont* font)
{
    const float plain = Width(font, "Virt");
    CHECK(plain > 0.0f);
    for (const char* missing : {"\xF0\x9F\xA7\x8A", "\xEF\xBF\xBD", "\xD8\xB3", "\xEE\x80\x80", "\xFF"})
    {
        CHECK(Width(font, std::string(missing) + "Virt") == plain);
        CHECK(Width(font, std::string("Vi") + missing + "rt") == plain);
    }
    for (const ImWchar c : {ImWchar(0xFFFD), ImWchar(0x0633), ImWchar(0xE000)}) CHECK(!Marks(atlas, font, c));
    CHECK(Marks(atlas, font, '?') && Width(font, "?") > 0.0f); // a "?" someone wrote stays
}
} // namespace

int main()
{
    ImGui::CreateContext();
    {
        // Nothing noted.
        ImFontAtlas atlas;
        ImFont* font = Add(atlas);
        launcher::PrepareNameGlyphs();
        launcher::MergeNameGlyphs(atlas, kSize);
        CHECK(atlas.Build());
        CheckMissing(atlas, font);
        CHECK(!font->FindGlyphNoFallback(ImWchar(0x1EC5)));
    }
    {
        // Nguyễn Phương: from the font's own shapes.
        platform::NoteNameGlyphs("Nguy\xE1\xBB\x85n Ph\xC6\xB0\xC6\xA1ng");
        CHECK(launcher::NameGlyphsBuilt() != platform::NameGlyphsVersion());
        ImFontAtlas atlas, whole;
        ImFont* font = Add(atlas);
        launcher::PrepareNameGlyphs();
        CHECK(launcher::NameGlyphsBuilt() == platform::NameGlyphsVersion());
        launcher::MergeNameGlyphs(atlas, kSize);
        CHECK(atlas.Build());
        static const ImWchar kAll[] = {0x20, 0x1EFF, 0};
        ImFont* reference = whole.AddFontFromFileTTF(
            (std::string(MSCHARGED_TEST_ASSETS) + "/launcher/LiberationSans-Bold.ttf").c_str(), kSize, nullptr, kAll);
        CHECK(whole.Build());
        for (const ImWchar c : {ImWchar(0x1EC5), ImWchar(0x01B0), ImWchar(0x01A1)})
        {
            const ImFontGlyph* glyph = font->FindGlyphNoFallback(c);
            const ImFontGlyph* own = reference->FindGlyphNoFallback(c);
            CHECK(glyph && own && glyph->AdvanceX == own->AdvanceX && Marks(atlas, font, c));
        }
        CheckMissing(atlas, font);
    }
    {
        // A font of one text (the draft's cards).
        ImFontAtlas atlas;
        ImFont* font = Add(atlas);
        launcher::MergeGlyphsOf(atlas, kSize, "Virt");
        CHECK(atlas.Build());
        CheckMissing(atlas, font);
        ImFontAtlas other;
        font = Add(other);
        launcher::MergeGlyphsOf(other, kSize, "Nguy\xE1\xBB\x85n");
        CHECK(other.Build());
        CHECK(font->FindGlyphNoFallback(ImWchar(0x1EC5)));
        CheckMissing(other, font);
    }
    ImGui::DestroyContext();
    if (failures) return 1;
    std::puts("name fonts: ok");
    return 0;
}
