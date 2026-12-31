#pragma once

#include <imgui.h>

#include <cstdint>
#include <filesystem>
#include <string_view>

// The characters of players' names the shipped font lacks
// (platform/name_glyphs), merged into the fonts from the system's fonts:
// Japanese and Korean (Yu Gothic, Meiryo, MS Gothic, Malgun Gothic on
// Windows; Hiragino and Apple SD Gothic Neo on macOS; Noto Sans CJK on
// Linux) and symbols (Segoe UI Symbol, Apple Symbols, Noto Sans Symbols 2,
// DejaVu Sans). A system without them keeps showing "?". Emoji come, coloured,
// from the font Recharged ships (Twemoji), the same on every system.
namespace mscharged::launcher
{
// The folder with the emoji font (the program's assets/launcher): before the
// first font build. Without it emoji show as "?".
void UseEmojiFont(const std::filesystem::path& folder);
// Before a font build: takes the characters noted so far (their version, for
// NameGlyphsBuilt) for the MergeNameGlyphs calls of this build.
void PrepareNameGlyphs();
// Right after adding a font of `pixels` to `atlas`: merges the prepared
// characters into it from the system's fonts (read once, when first needed).
void MergeNameGlyphs(ImFontAtlas& atlas, float pixels);
// The same for the characters of `utf8` only, noted or not: for a font of a
// few texts.
void MergeGlyphsOf(ImFontAtlas& atlas, float pixels, std::string_view utf8);
// The characters of `utf8` and a space, as the glyph ranges of a font (pairs,
// ended by 0): ImFontGlyphRangesBuilder looks through all of Unicode for them.
ImVector<ImWchar> RangesOf(std::string_view utf8);
// The noted characters' version the last PrepareNameGlyphs took.
std::uint64_t NameGlyphsBuilt();

// The menus' font: the computer's own Arial Bold where it is installed
// (Windows and macOS have it), else Liberation Sans Bold from `folder` (the
// program's assets/launcher), which has the same widths.
std::filesystem::path MenuFont(const std::filesystem::path& folder);
} // namespace mscharged::launcher
