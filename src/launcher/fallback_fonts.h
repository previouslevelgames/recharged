#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

struct ImFontAtlas;

// The characters of players' names not every font has (platform/name_glyphs),
// merged into the fonts from the shipped font, which has more than it is loaded
// with (Vietnamese), and from the system's fonts: Japanese and Korean (Yu
// Gothic, Meiryo, MS Gothic, Malgun Gothic on Windows; Hiragino and Apple SD
// Gothic Neo on macOS; Noto Sans CJK on Linux) and symbols (Segoe UI Symbol,
// Apple Symbols, Noto Sans Symbols 2, DejaVu Sans). What none of them has
// leaves no mark and no gap in a text: no box and no "?".
namespace mscharged::launcher
{
// Before a font build: takes the characters noted so far (their version, for
// NameGlyphsBuilt) for the MergeNameGlyphs calls of this build.
void PrepareNameGlyphs();
// Right after adding a font of `pixels` to `atlas`: merges the prepared
// characters into it from the font itself and the system's fonts (read once,
// when first needed).
void MergeNameGlyphs(ImFontAtlas& atlas, float pixels);
// The same for the characters of `utf8` only, noted or not: for a font of a
// few texts.
void MergeGlyphsOf(ImFontAtlas& atlas, float pixels, std::string_view utf8);
// The noted characters' version the last PrepareNameGlyphs took.
std::uint64_t NameGlyphsBuilt();

// The menus' font: the computer's own Arial Bold where it is installed
// (Windows and macOS have it), else Liberation Sans Bold from `folder` (the
// program's assets/launcher), which has the same widths.
std::filesystem::path MenuFont(const std::filesystem::path& folder);
} // namespace mscharged::launcher
