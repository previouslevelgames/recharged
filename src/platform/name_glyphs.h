#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The characters of players' names. Emoji and what no font of ours has are
// left out of them (PlainName, PlainJsonText). What the launcher's and the game
// overlay's fonts are not always built with, Vietnamese, Japanese, Korean,
// symbols such as ★♥♪, is noted from the text the profile server sends (names
// of players and Miis, leaderboards, chats) and added when they build
// (launcher/fallback_fonts). Thread-safe.
namespace mscharged::platform
{
// `utf8` without emoji and what joins them, invisible and private-use
// characters (a Mii name's Wii symbols), scripts none of the fonts has and
// broken bytes. The spaces they leave at the ends and beside each other go
// too; a text without any stays as it is. Letters of the mathematical
// alphabets and in boxes (𝓥, 🅥), which some write their name in, become plain.
std::string PlainText(std::string_view utf8);
// A player's name so; "Player" when nothing of it is left.
std::string PlainName(std::string_view utf8);
// For ParseJson: PlainName for a "name", PlainText for the other texts.
std::string PlainJsonText(std::string_view member, std::string text);

// Whether PlainText keeps `codepoint` as it is.
bool PlainCharacter(std::uint32_t codepoint);

// Notes the characters of `utf8` not every font has (at most kMaxNameGlyphs in
// all); what PlainText leaves out is passed over.
void NoteNameGlyphs(std::string_view utf8);
// Grows by one each time a new character is noted: fonts built for an older
// value miss some.
std::uint64_t NameGlyphsVersion();
// The characters noted, in order.
std::vector<std::uint32_t> NameGlyphs();
// Whether every font that shows names is built with `codepoint`.
bool EveryFontHas(std::uint32_t codepoint);

inline constexpr std::size_t kMaxNameGlyphs = 4096;
} // namespace mscharged::platform
