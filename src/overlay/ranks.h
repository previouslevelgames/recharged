#pragma once

#include <string_view>

// The rank icons of mariostrikers.gg's MSC 1v1 ladder, which the site made
// for Recharged. assets/ranks/ranks.png (its README) holds them in
// kRankCell-pixel squares, kRankColumns to a row: Unranked, Bronze I to
// Master III, Strikers Titan, then the season rewards' icons, Bronze to
// Strikers Titan. tools/rank_atlas.py makes it.
namespace mscharged::overlay
{
inline constexpr int kRankCell = 128, kRankColumns = 8;
inline constexpr int kRankCells = 20, kSeasonRewardCells = 7;
// The picture key (OverlayImages) the host answers with the atlas's texture.
inline constexpr std::string_view kRankAtlas = "asset:ranks";

// The cell of a rank as the site names it ("Silver II", "Unranked",
// "Strikers Titan"), by its tier ("Silver") when that is given; -1 for a
// name it doesn't know.
int RankCell(std::string_view rank, std::string_view tier = {});
// The cell of season reward level `level` (1 Bronze to 7 Strikers Titan), or
// -1.
int SeasonRewardCell(int level);

// Where a cell is in the atlas, as texture coordinates.
struct RankUv
{
    float u0, v0, u1, v1;
};
RankUv RankCellUv(int cell);
} // namespace mscharged::overlay
