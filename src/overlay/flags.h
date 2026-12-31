#pragma once

#include <string_view>
#include <vector>

// The flags beside players' names (a player's country, from the profile
// server). assets/flags/flags.png (its README) holds every ISO 3166-1
// country's flag and those of the United Kingdom's home nations, kFlagWidth x
// kFlagHeight pixels, kFlagColumns to a row, in the order of FlagCountries();
// tools/flag_atlas.py makes both.
namespace mscharged::overlay
{
inline constexpr int kFlagWidth = 32, kFlagHeight = 24, kFlagColumns = 16;
// A flag after a player's name, as Recharged's menus draw it (a list row's
// name of 39.5: its flag 28 tall, 14 after it, centred on the name's line):
// its height and the gap before it, in parts of the name's font size (its
// line height, ascent to descent). The game's own rows (RANKED's draft) size
// theirs alike.
inline constexpr float kFlagHeightPerNameSize = 28.0f / 39.5f;
inline constexpr float kFlagGapPerNameSize = 14.0f / 39.5f;
// The picture key (OverlayImages) the host answers with the atlas's texture.
inline constexpr std::string_view kFlagAtlas = "asset:flags";

struct FlagCountry
{
    const char* code; // two capital letters; a home nation's "GB-ENG", "GB-NIR", "GB-SCT" or "GB-WLS"
    const char* name; // in English, UTF-8
};

// Every country with a flag, by its code: the atlas's order.
const std::vector<FlagCountry>& FlagCountries();
// The atlas cell of `code`, or -1 for none. A part of a country without a
// flag here has its country's.
int FlagCell(std::string_view code);
// What stands for `code` where no flag can: its country's letters, or its
// part's ("CH", "ENG").
inline std::string_view FlagLetters(std::string_view code) { return code.substr(code.find('-') + 1); }
// The country's English name, or empty.
std::string_view FlagName(std::string_view code);

// Where a cell is in the atlas, as texture coordinates.
struct FlagUv
{
    float u0, v0, u1, v1;
};
FlagUv FlagCellUv(int cell);
} // namespace mscharged::overlay
