#pragma once

#include "platform/profile_service.h"

#include <cstdint>
#include <string>
#include <string_view>

// The rank icons of mariostrikers.gg's MSC 1v1 ladder, which the site made
// for Recharged. assets/ranks/ranks.png (its README) holds them in
// kRankCell-pixel squares, kRankColumns to a row: Unranked, Bronze I to
// Master III, Strikers Titan, then the season rewards' icons, Bronze to
// Strikers Titan. tools/rank_atlas.py makes it. Each icon is kRankIcon pixels
// with kRankRoom about it for its tier's glow: a cell is drawn kRankCellSide
// times as large as the icon is to be.
namespace mscharged::overlay
{
inline constexpr int kRankIcon = 128, kRankRoom = 20, kRankCell = kRankIcon + 2 * kRankRoom, kRankColumns = 8;
inline constexpr float kRankCellSide = float(kRankCell) / float(kRankIcon);
inline constexpr int kRankCells = 20, kSeasonRewardCells = 7;
// The picture key (OverlayImages) the host answers with the atlas's texture.
inline constexpr std::string_view kRankAtlas = "asset:ranks";

// The key of a season's logo: this, then the season's name.
inline constexpr std::string_view kSeasonLogo = "season:";
// The logo's picture in assets/seasons for the season the site names so ("Chill
// Season 2026": chill.png; the four seasons come back each year),
// kSeasonLogoSide times as wide as it is tall with the logo at its left end;
// empty for a season without one.
std::string SeasonLogoFile(std::string_view season);
inline constexpr float kSeasonLogoSide = 2.1f;

// A Ranked Rush's logo for overlay images: kRushLogo + its name. The file of
// assets/rushes/ the name's words choose ("Hot Saturday #3": the Hot Saturday
// logo), empty for none. Each is kRushLogoAspect times as wide as it is tall,
// its logo in the middle.
inline constexpr std::string_view kRushLogo = "rush:";
std::string RushLogoFile(std::string_view rush);
inline constexpr float kRushLogoAspect = 1.25f;

// The cell of a rank as the site names it ("Silver II", "Unranked",
// "Strikers Titan"), by its tier ("Silver") when that is given; -1 for a
// name it doesn't know.
int RankCell(std::string_view rank, std::string_view tier = {});
// The cell of season reward level `level` (1 Bronze to 7 Strikers Titan;
// 0, during the placement matches, Unranked's), or -1.
int SeasonRewardCell(int level);

// Where a cell is in the atlas, as texture coordinates.
struct RankUv
{
    float u0, v0, u1, v1;
};
RankUv RankCellUv(int cell);

// Where the icon itself is in its cell, in the cell's pixels (the atlas fits
// each picture's longer side to kRankIcon, so a wide one is less tall): for
// an icon drawn at a given height, or ending at a given edge.
struct RankInk
{
    float left, top, right, bottom;
    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
};
RankInk RankCellInk(int cell);

// The colour of the cell's tier (0xRRGGBB), as the season reward level's name
// has it: Bronze to Strikers Titan; light grey for Unranked (and -1).
std::uint32_t RankTierColour(int cell);

// The texts of mariostrikers.gg's profile card, the launcher's and the
// game's alike. The season reward level's count: its wins, or during the
// placement matches (level 0) those played.
std::string SeasonRewardCount(const platform::MarioStrikersStanding& standing);
// A title's error (platform::TitleErrorCode) in the player's words.
const char* TitleErrorText(std::string_view code);
} // namespace mscharged::overlay
