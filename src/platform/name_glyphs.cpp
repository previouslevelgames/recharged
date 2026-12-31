#include "platform/name_glyphs.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <mutex>

namespace mscharged::platform
{
namespace
{
enum class Kind
{
    Letter,
    Emoji,
    Invisible,
};

std::mutex gMutex;
std::map<std::uint32_t, Kind> gGlyphs;
std::uint64_t gVersion = 0;

constexpr std::uint32_t kEmojiSelector = 0xFE0F; // the symbol before it is an emoji

struct Range
{
    std::uint32_t first, last;
};

template <std::size_t N> bool In(const Range (&ranges)[N], std::uint32_t c)
{
    return std::any_of(std::begin(ranges), std::end(ranges),
                       [c](const Range& range) { return c >= range.first && c <= range.last; });
}

// Joiners and marks without a picture of their own; and the skin tones, which
// change the emoji before them (it keeps its own colour here).
bool Invisible(std::uint32_t c)
{
    static constexpr Range kInvisible[] = {
        {0x200B, 0x200F}, {0x2028, 0x202E}, {0x2060, 0x206F}, {0x20E3, 0x20E3}, {0xFE00, 0xFE0F},
        {0xFEFF, 0xFEFF}, {0x1F3FB, 0x1F3FF}, {0xE0000, 0xE01EF},
    };
    return In(kInvisible, c);
}

// Unicode's Emoji_Presentation: a picture by itself.
bool Emoji(std::uint32_t c)
{
    static constexpr Range kEmoji[] = {
        {0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3}, {0x25FD, 0x25FE}, {0x2614, 0x2615},
        {0x2648, 0x2653}, {0x267F, 0x267F}, {0x2693, 0x2693}, {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE},
        {0x26C4, 0x26C5}, {0x26CE, 0x26CE}, {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5},
        {0x26FA, 0x26FA}, {0x26FD, 0x26FD}, {0x2705, 0x2705}, {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C},
        {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797}, {0x27B0, 0x27B0}, {0x27BF, 0x27BF},
        {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55},
        // (The emoji font has emoji alone of these; the rest are symbols'.)
        {0x1F000, 0x1FAFF},
    };
    return In(kEmoji, c);
}

// The character at `at` of `text`, which moves past it: 0 for a broken byte.
std::uint32_t Next(std::string_view text, std::size_t& at)
{
    const auto byte = static_cast<unsigned char>(text[at]);
    std::uint32_t c = byte;
    std::size_t length = 1;
    if (byte >= 0x80)
    {
        if ((byte & 0xE0) == 0xC0) { c = byte & 0x1F; length = 2; }
        else if ((byte & 0xF0) == 0xE0) { c = byte & 0x0F; length = 3; }
        else if ((byte & 0xF8) == 0xF0) { c = byte & 0x07; length = 4; }
        else { ++at; return 0; }
    }
    for (std::size_t n = 1; n < length; ++n)
    {
        const auto next = at + n < text.size() ? static_cast<unsigned char>(text[at + n]) : 0;
        if ((next & 0xC0) != 0x80) { ++at; return 0; }
        c = (c << 6) | (next & 0x3F);
    }
    static constexpr std::uint32_t kLeast[] = {0, 0, 0x80, 0x800, 0x10000};
    const bool valid = c >= kLeast[length] && c <= 0x10FFFF && !(c >= 0xD800 && c <= 0xDFFF);
    at += valid ? length : 1;
    return valid ? c : 0;
}

std::map<std::uint32_t, Kind> Missing(std::string_view text)
{
    std::map<std::uint32_t, Kind> found;
    for (std::size_t at = 0; at < text.size();)
    {
        // (Most of what the server sends is ASCII.)
        if (static_cast<unsigned char>(text[at]) < 0x80) { ++at; continue; }
        const std::uint32_t c = Next(text, at);
        if (c < 0xA0) continue;
        if (Invisible(c)) { found[c] = Kind::Invisible; continue; }
        if (ShippedFontHas(c)) continue;
        std::size_t behind = at;
        const bool emoji = Emoji(c) || (at < text.size() && Next(text, behind) == kEmojiSelector);
        Kind& kind = found.emplace(c, Kind::Letter).first->second;
        if (emoji) kind = Kind::Emoji;
    }
    return found;
}

GlyphSet SetOf(const std::map<std::uint32_t, Kind>& glyphs)
{
    GlyphSet set;
    for (const auto& [c, kind] : glyphs)
        (kind == Kind::Letter ? set.letters : kind == Kind::Emoji ? set.emoji : set.invisible).push_back(c);
    return set;
}
} // namespace

bool ShippedFontHas(std::uint32_t c)
{
    // What Liberation Sans Bold has of the ranges the fonts are built with:
    // Latin-1 and Latin Extended, Greek, Cyrillic, the general punctuation,
    // currency and letterlike symbols.
    static constexpr Range kShipped[] = {
        {0x20, 0x7E}, {0xA0, 0x24F}, {0x370, 0x3FF}, {0x400, 0x52F}, {0x2000, 0x2010}, {0x2012, 0x2022},
        {0x2026, 0x2026}, {0x202A, 0x2030}, {0x2032, 0x2034}, {0x2039, 0x203A}, {0x203C, 0x203C}, {0x203E, 0x203E},
        {0x2044, 0x2044}, {0x205E, 0x205E}, {0x206A, 0x206F}, {0x20A0, 0x20B5}, {0x20BF, 0x20BF}, {0x2105, 0x2105},
        {0x2113, 0x2113}, {0x2116, 0x2117}, {0x2122, 0x2122}, {0x2126, 0x2126}, {0x212E, 0x212E}, {0x214D, 0x214E},
    };
    return In(kShipped, c);
}

GlyphSet MissingGlyphs(std::string_view utf8) { return SetOf(Missing(utf8)); }

void NoteNameGlyphs(std::string_view utf8)
{
    const auto found = Missing(utf8);
    if (found.empty()) return;
    std::lock_guard<std::mutex> lock(gMutex);
    bool added = false;
    for (const auto& [c, kind] : found)
    {
        if (const auto known = gGlyphs.find(c); known != gGlyphs.end())
        {
            // (Asked for as an emoji once: one for all texts.)
            if (kind != Kind::Emoji || known->second == Kind::Emoji) continue;
            known->second = Kind::Emoji;
        }
        else if (gGlyphs.size() >= kMaxNameGlyphs) continue;
        else gGlyphs.emplace(c, kind);
        added = true;
    }
    if (added) ++gVersion;
}

std::uint64_t NameGlyphsVersion()
{
    std::lock_guard<std::mutex> lock(gMutex);
    return gVersion;
}

GlyphSet NameGlyphs()
{
    std::lock_guard<std::mutex> lock(gMutex);
    return SetOf(gGlyphs);
}
} // namespace mscharged::platform
