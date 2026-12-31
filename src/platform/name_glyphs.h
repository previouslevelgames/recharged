#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

// Characters of players' names that the fonts Recharged ships lack: Japanese,
// Korean, symbols such as ★♥♪, emoji. The text the profile server sends (names
// of players and Miis, leaderboards, chats) is noted here, and the launcher's
// and the game overlay's fonts add these characters from the system's fonts
// and the emoji font (launcher/fallback_fonts) when they build. Thread-safe.
namespace mscharged::platform
{
// Characters the shipped font lacks, by how they are drawn; each in order.
struct GlyphSet
{
    std::vector<std::uint32_t> letters; // in the text's colour: scripts, symbols
    std::vector<std::uint32_t> emoji;   // coloured pictures
    // Drawn as nothing, without a width: what joins or changes the characters
    // beside it (an emoji's variation selector and skin tone, joiners).
    std::vector<std::uint32_t> invisible;

    bool Empty() const { return letters.empty() && emoji.empty() && invisible.empty(); }
    std::size_t Size() const { return letters.size() + emoji.size() + invisible.size(); }
};

// The characters of `utf8` the shipped font lacks. Broken bytes are passed
// over. A symbol is an emoji when Unicode shows it as one by itself (⚡), or
// with the variation selector that asks for it behind it (❤️).
GlyphSet MissingGlyphs(std::string_view utf8);

// Notes the characters of `utf8` the shipped font lacks (at most
// kMaxNameGlyphs in all).
void NoteNameGlyphs(std::string_view utf8);
// Grows by one each time a new character is noted: fonts built for an older
// value miss some.
std::uint64_t NameGlyphsVersion();
// The characters noted.
GlyphSet NameGlyphs();
// Whether the shipped font has `codepoint` (in the ranges the fonts are built
// with).
bool ShippedFontHas(std::uint32_t codepoint);

inline constexpr std::size_t kMaxNameGlyphs = 4096;
} // namespace mscharged::platform
