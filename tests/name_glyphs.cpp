// The characters of names the shipped font lacks (platform/name_glyphs).
#include "platform/json.h"
#include "platform/name_glyphs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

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
void Same(const std::string& name, const std::string& shown)
{
    const std::string plain = PlainName(name);
    if (plain == shown) return;
    std::fprintf(stderr, "FAIL: \"%s\" is shown as \"%s\", not \"%s\"\n", name.c_str(), plain.c_str(), shown.c_str());
    ++failures;
}
bool Has(std::uint32_t c)
{
    const auto glyphs = NameGlyphs();
    return std::find(glyphs.begin(), glyphs.end(), c) != glyphs.end();
}
} // namespace

int main()
{
    Check(NameGlyphsVersion() == 0 && NameGlyphs().empty(), "nothing noted at first");
    // ASCII, Latin, Greek, Cyrillic and ’ are in every font.
    NoteNameGlyphs("Mario \xC5\x81\xC3\xA9 \xCE\xA9 \xD0\x96 \xE2\x80\x99 {\"name\":\"x\"}");
    Check(NameGlyphsVersion() == 0 && NameGlyphs().empty(), "every font's characters are not noted");
    // ★, マリオ, 마리오: noted once each, the version grows once.
    NoteNameGlyphs("\xE2\x98\x85 \xE3\x83\x9E\xE3\x83\xAA\xE3\x82\xAA \xEB\xA7\x88\xEB\xA6\xAC\xEC\x98\xA4 \xE2\x98\x85");
    Check(NameGlyphsVersion() == 1, "one new version for the new characters");
    Check(NameGlyphs().size() == 7, "seven characters");
    Check(Has(0x2605) && Has(0x30DE) && Has(0xB9C8), "star, katakana MA, Hangul MA");
    NoteNameGlyphs("\xE3\x83\x9E\xE2\x98\x85");
    Check(NameGlyphsVersion() == 1, "known characters change nothing");
    // Emoji (😀, ⚡, ✅), a zero-width joiner, U+FFFD, Arabic and broken bytes
    // are passed over.
    NoteNameGlyphs("\xF0\x9F\x98\x80 \xE2\x9A\xA1\xE2\x9C\x85\xE2\x80\x8D\xEF\xBF\xBD \xD8\xB3 \xE3\x83 \xFF abc");
    Check(NameGlyphsVersion() == 1 && NameGlyphs().size() == 7, "emoji and broken bytes are passed over");
    // ễ and ư: the shipped font has them, but not every font is built with them.
    NoteNameGlyphs("Nguy\xE1\xBB\x85n Ph\xC6\xB0\xC6\xA1ng");
    Check(NameGlyphsVersion() == 2 && Has(0x1EC5) && Has(0x01B0) && Has(0x01A1), "Vietnamese is noted");
    Check(EveryFontHas('A') && EveryFontHas(0x0141) && !EveryFontHas(0x01B0) && !EveryFontHas(0x2605), "EveryFontHas");

    // Names as they are shown.
    Same("Virt", "Virt");
    Same("  two  spaces ", "  two  spaces "); // nothing to leave out: as it is
    Same("\xF0\x9F\xA7\x8A" "Virt", "Virt"); // 🧊Virt
    Same("\xE2\x9A\xA1" "chrxss.ua \xE2\x9A\xA1", "chrxss.ua"); // ⚡chrxss.ua ⚡
    Same("Buubuu                  \xF0\x9F\x97\x95 \xF0\x9F\x97\x97 \xF0\x9F\x97\x99", "Buubuu"); // 🗕 🗗 🗙
    Same("Sam \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x9A\x80 Jones", "Sam Jones"); // a joined 👩‍🚀 between words
    Same("\xE2\x9D\xA4\xEF\xB8\x8F" "Bo", "\xE2\x9D\xA4" "Bo"); // ❤️: the symbol ❤ without its emoji selector
    Same("\xF0\x9F\x87\xA8\xF0\x9F\x87\xAD Yan", "Yan"); // the flag 🇨🇭
    Same("1\xEF\xB8\x8F\xE2\x83\xA3 Leo", "1 Leo"); // the keycap 1️⃣
    Same("Mat60\xE2\x9C\x9D", "Mat60\xE2\x9C\x9D"); // ✝ and ☆ are symbols the system's fonts have
    Same("Ethan \xE2\x98\x86", "Ethan \xE2\x98\x86");
    Same("\xE3\x83\x9E\xE3\x83\xAA\xE3\x82\xAA \xEB\xA7\x88", "\xE3\x83\x9E\xE3\x83\xAA\xE3\x82\xAA \xEB\xA7\x88");
    Same("J\xC3\xB6rg \xD0\x96", "J\xC3\xB6rg \xD0\x96");
    Same("\xF0\x9D\x93\xA5\xF0\x9D\x93\xB2\xF0\x9D\x93\xBB\xF0\x9D\x93\xBD \xF0\x9D\x9F\x97", "Virt 9"); // 𝓥𝓲𝓻𝓽 𝟗
    Same("\xF0\x9F\x85\xB0\xF0\x9F\x84\xB1" "C", "ABC"); // 🅰🄱C
    Same("\xEF\xBF\xBD" "Al\xEE\x81\x81" "f\xE3\x83", "Alf"); // U+FFFD, a Wii symbol, a cut byte
    Same("\xF0\x9F\x98\x80\xF0\x9F\x98\x80", "Player"); // nothing left
    Same("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", "Player"); // Arabic: no font of ours
    Same("", "");
    Check(PlainCharacter('A') && PlainCharacter(0x30DE) && !PlainCharacter(0x26A1) && !PlainCharacter(0xFFFD)
              && !PlainCharacter(0x1D4E5), "PlainCharacter");
    Check(PlainText("\xF0\x9F\x98\x80").empty(), "a text of emoji alone is empty");

    // In what a server sends: names, other texts, a member's own name.
    const auto json = ParseJson("{\"name\":\"\\ud83e\\uddcaVirt\",\"players\":[{\"name\":\"\xF0\x9F\x98\x80\"},"
                                "\"\xF0\x9F\x98\x80 hi\"],\"title\":\"\xF0\x9F\x98\x80\",\"n\":7,\"\xF0\x9F\x98\x80\":1}",
                                PlainJsonText);
    Check(json["name"].Text() == "Virt", "an escaped emoji in a name");
    Check(json["players"].Items()[0]["name"].Text() == "Player", "a name of emoji alone in a list");
    Check(json["players"].Items()[1].Text() == "hi" && json["title"].Text().empty(), "other texts");
    Check(json["n"].Integer() == 7 && json["\xF0\x9F\x98\x80"].Integer() == 1, "numbers and members' names stay");
    Check(ParseJson("{\"name\":\"\xF0\x9F\x98\x80\"}")["name"].Text() == "\xF0\x9F\x98\x80", "unfiltered without one");
    if (failures) return EXIT_FAILURE;
    std::puts("name glyphs: ok");
    return EXIT_SUCCESS;
}
