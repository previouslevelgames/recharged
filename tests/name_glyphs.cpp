// The characters of names the shipped font lacks (platform/name_glyphs).
#include "platform/name_glyphs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace mscharged::platform;

namespace
{
int failures = 0;
void Check(bool ok, const char* what)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}
bool In(const std::vector<std::uint32_t>& glyphs, std::uint32_t c)
{
    return std::find(glyphs.begin(), glyphs.end(), c) != glyphs.end();
}
} // namespace

int main()
{
    Check(NameGlyphsVersion() == 0 && NameGlyphs().Empty(), "nothing noted at first");
    // ASCII, Latin, Greek, Cyrillic and ™ are the shipped font's.
    NoteNameGlyphs("Mario \xC5\x81\xC3\xA9 \xCE\xA9 \xD0\x96 \xE2\x84\xA2 {\"name\":\"x\"}");
    Check(NameGlyphsVersion() == 0 && NameGlyphs().Empty(), "the shipped font's characters are not noted");
    // ★, マリオ, 마리오: noted once each, the version grows once.
    NoteNameGlyphs("\xE2\x98\x85 \xE3\x83\x9E\xE3\x83\xAA\xE3\x82\xAA \xEB\xA7\x88\xEB\xA6\xAC\xEC\x98\xA4 \xE2\x98\x85");
    Check(NameGlyphsVersion() == 1, "one new version for the new characters");
    Check(NameGlyphs().Size() == 7 && NameGlyphs().letters.size() == 7, "seven characters");
    const auto letters = NameGlyphs().letters;
    Check(In(letters, 0x2605) && In(letters, 0x30DE) && In(letters, 0xB9C8), "star, katakana MA, Hangul MA");
    NoteNameGlyphs("\xE3\x83\x9E\xE2\x98\x85");
    Check(NameGlyphsVersion() == 1, "known characters change nothing");
    // Broken bytes are passed over: a cut character, one too large, a
    // surrogate, one longer than it has to be.
    NoteNameGlyphs("\xE3\x83 \xFF abc \xF0\x9F\xA7 \xF4\x90\x80\x80 \xED\xA0\x80 \xF0\x80\x80\xAA \xF0\x9F");
    Check(NameGlyphsVersion() == 1 && NameGlyphs().Size() == 7, "broken bytes are passed over");

    // 🧊Virt, ⚡: emoji by themselves.
    NoteNameGlyphs("\xF0\x9F\xA7\x8AVirt \xE2\x9A\xA1");
    auto noted = NameGlyphs();
    Check(NameGlyphsVersion() == 2 && noted.emoji.size() == 2 && In(noted.emoji, 0x1F9CA) && In(noted.emoji, 0x26A1),
          "the ice cube and the lightning are emoji");
    Check(noted.letters.size() == 7 && noted.invisible.empty(), "and nothing else");
    // ❤ alone is a symbol in the text's colour; with its selector an emoji,
    // for every text from then on.
    NoteNameGlyphs("\xE2\x9D\xA4");
    Check(In(NameGlyphs().letters, 0x2764), "the heart alone is a symbol");
    NoteNameGlyphs("\xE2\x9D\xA4\xEF\xB8\x8F");
    noted = NameGlyphs();
    Check(NameGlyphsVersion() == 4 && In(noted.emoji, 0x2764) && !In(noted.letters, 0x2764), "with its selector an emoji");
    Check(noted.invisible.size() == 1 && In(noted.invisible, 0xFE0F), "the selector is invisible");
    NoteNameGlyphs("\xE2\x9D\xA4 \xE2\x9D\xA4\xEF\xB8\x8F");
    Check(NameGlyphsVersion() == 4 && In(NameGlyphs().emoji, 0x2764), "the heart alone changes nothing back");

    // A text by itself: 👍🏽 (a skin tone), 👨‍💻 (joined), ‧ (punctuation the
    // shipped font lacks).
    const auto text = MissingGlyphs("\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD \xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x92\xBB \xE2\x80\xA7 A");
    Check(text.emoji == std::vector<std::uint32_t>({0x1F44D, 0x1F468, 0x1F4BB}), "three emoji");
    Check(text.invisible == std::vector<std::uint32_t>({0x200D, 0x1F3FD}), "the joiner and the skin tone are invisible");
    Check(text.letters == std::vector<std::uint32_t>({0x2027}), "the hyphenation point is another font's");
    Check(NameGlyphsVersion() == 4, "which notes nothing");
    Check(ShippedFontHas('A') && ShippedFontHas(0x0141) && !ShippedFontHas(0x2605)
              && ShippedFontHas(0x2026) && !ShippedFontHas(0x2027) && !ShippedFontHas(0x1F9CA),
          "ShippedFontHas");
    if (failures) return EXIT_FAILURE;
    std::puts("name glyphs: ok");
    return EXIT_SUCCESS;
}
