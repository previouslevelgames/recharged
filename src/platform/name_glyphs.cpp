#include "platform/name_glyphs.h"

#include "platform/utf8.h"

#include <algorithm>
#include <iterator>
#include <mutex>
#include <set>

namespace mscharged::platform
{
namespace
{
std::mutex gMutex;
std::set<std::uint32_t> gGlyphs;
std::uint64_t gVersion = 0;

struct Range
{
    std::uint32_t first, last;
};

template <std::size_t N> bool In(const Range (&ranges)[N], std::uint32_t c)
{
    return std::any_of(std::begin(ranges), std::end(ranges),
                       [c](const Range& range) { return c >= range.first && c <= range.last; });
}

// Without a picture of their own: joiners, direction marks, what an emoji's
// selector or a keycap's frame adds, blanks some use for an empty name.
bool Invisible(std::uint32_t c)
{
    static constexpr Range kInvisible[] = {
        {0xAD, 0xAD}, {0x34F, 0x34F}, {0x200B, 0x200F}, {0x2028, 0x202E}, {0x2060, 0x206F},
        {0x20D0, 0x20FF}, {0x2800, 0x2800}, {0x3164, 0x3164}, {0xFFA0, 0xFFA0},
    };
    return In(kInvisible, c);
}

// Unicode's Emoji_Presentation below U+10000: a coloured picture by itself.
bool Emoji(std::uint32_t c)
{
    static constexpr Range kEmoji[] = {
        {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3}, {0x25FD, 0x25FE}, {0x2614, 0x2615},
        {0x2648, 0x2653}, {0x267F, 0x267F}, {0x2693, 0x2693}, {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE},
        {0x26C4, 0x26C5}, {0x26CE, 0x26CE}, {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5},
        {0x26FA, 0x26FA}, {0x26FD, 0x26FD}, {0x2705, 0x2705}, {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C},
        {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797}, {0x27B0, 0x27B0}, {0x27BF, 0x27BF},
        {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55},
    };
    return In(kEmoji, c);
}

// What the shipped font or the system's fonts (launcher/fallback_fonts) draw.
bool InFonts(std::uint32_t c)
{
    static constexpr Range kFonts[] = {
        {0x20, 0x7E},     {0xA0, 0x52F},                       // Latin, its accents, Greek, Cyrillic
        {0x1D00, 0x1DCA}, {0x1E00, 0x1FFE},                    // small capitals, Vietnamese, old Greek
        {0x2000, 0x2BFF}, {0x2C60, 0x2C7F},                    // punctuation, symbols
        {0x3000, 0x30FF}, {0x3131, 0x318E}, {0x31F0, 0x9FFF},  // kana, Hangul, kanji
        {0xA717, 0xA721}, {0xAC00, 0xD7A3}, {0xF900, 0xFAFF}, {0xFB01, 0xFB02}, {0xFE30, 0xFE4F}, {0xFF01, 0xFFEE},
    };
    return In(kFonts, c);
}

// The plain letter or digit of a mathematical alphabet's or a boxed one, or 0.
char Plain(std::uint32_t c)
{
    if (c >= 0x1D400 && c <= 0x1D6A3)
    {
        const std::uint32_t letter = (c - 0x1D400) % 52;
        return char(letter < 26 ? 'A' + letter : 'a' + letter - 26);
    }
    if (c >= 0x1D7CE && c <= 0x1D7FF) return char('0' + (c - 0x1D7CE) % 10);
    for (const std::uint32_t box : {0x1F130u, 0x1F150u, 0x1F170u})
        if (c >= box && c < box + 26) return char('A' + (c - box));
    return 0;
}
} // namespace

bool PlainCharacter(std::uint32_t c) { return InFonts(c) && !Invisible(c) && !Emoji(c); }

std::string PlainText(std::string_view text)
{
    std::string kept;
    kept.reserve(text.size());
    bool removed = false;
    for (std::size_t at = 0; at < text.size();)
    {
        if (static_cast<unsigned char>(text[at]) < 0x80)
        {
            kept += text[at++];
            continue;
        }
        const std::size_t start = at;
        const auto c = NextCodepoint(text, at);
        if (!c) ++at;
        if (const char plain = c ? Plain(*c) : 0) kept += plain;
        else if (c && PlainCharacter(*c)) kept += text.substr(start, at - start);
        else removed = true;
    }
    if (!removed) return kept;
    std::string tidy;
    tidy.reserve(kept.size());
    for (const char c : kept)
        if (c != ' ' || (!tidy.empty() && tidy.back() != ' ')) tidy += c;
    if (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
    return tidy;
}

std::string PlainName(std::string_view name)
{
    std::string plain = PlainText(name);
    if (plain.empty() && !name.empty()) plain = "Player";
    return plain;
}

std::string PlainJsonText(std::string_view member, std::string text)
{
    // (Most of what the server sends is ASCII.)
    if (std::none_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; }))
        return text;
    return member == "name" ? PlainName(text) : PlainText(text);
}

bool EveryFontHas(std::uint32_t c)
{
    // What the shipped font has of the launcher's titles' ranges, the smallest:
    // Latin, Greek, Cyrillic and common punctuation.
    static constexpr Range kEvery[] = {
        {0x20, 0x7E}, {0xA0, 0x17F}, {0x370, 0x3FF}, {0x400, 0x45F}, {0x2010, 0x2010}, {0x2012, 0x2022}, {0x2026, 0x2026},
    };
    return In(kEvery, c);
}

void NoteNameGlyphs(std::string_view text)
{
    std::set<std::uint32_t> found;
    for (std::size_t at = 0; at < text.size();)
    {
        if (static_cast<unsigned char>(text[at]) < 0x80)
        {
            ++at;
            continue;
        }
        const auto c = NextCodepoint(text, at);
        if (!c) ++at;
        else if (PlainCharacter(*c) && !EveryFontHas(*c)) found.insert(*c);
    }
    if (found.empty()) return;
    std::lock_guard<std::mutex> lock(gMutex);
    bool added = false;
    for (const auto c : found)
    {
        if (gGlyphs.size() >= kMaxNameGlyphs) break;
        added |= gGlyphs.insert(c).second;
    }
    if (added) ++gVersion;
}

std::uint64_t NameGlyphsVersion()
{
    std::lock_guard<std::mutex> lock(gMutex);
    return gVersion;
}

std::vector<std::uint32_t> NameGlyphs()
{
    std::lock_guard<std::mutex> lock(gMutex);
    return {gGlyphs.begin(), gGlyphs.end()};
}
} // namespace mscharged::platform
