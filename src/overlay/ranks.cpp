#include "overlay/ranks.h"

#include <array>
#include <cctype>
#include <string>

namespace mscharged::overlay
{
namespace
{
std::string Lower(std::string_view text)
{
    std::string lower(text);
    for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
    return lower;
}
} // namespace

int RankCell(std::string_view rank, std::string_view tier)
{
    const std::string name = Lower(rank);
    if (name.find("unranked") != std::string::npos) return 0;
    const std::string shown = Lower(tier.empty() ? rank : tier);
    if (shown.find("titan") != std::string::npos) return kRankCells - 1;
    static constexpr std::array<std::string_view, 6> kTiers{"bronze", "silver", "gold", "platinum", "diamond",
                                                            "master"};
    int found = -1;
    for (std::size_t n = 0; n < kTiers.size(); ++n)
        if (shown.find(kTiers[n]) != std::string::npos) found = int(n);
    if (found < 0) return -1;
    // The step: the Roman numeral that ends the name.
    const std::size_t space = name.find_last_of(' ');
    const std::string_view step = space == std::string::npos ? std::string_view() : std::string_view(name).substr(space + 1);
    const int number = step == "i" ? 1 : step == "ii" ? 2 : step == "iii" ? 3 : 0;
    if (number == 0) return -1;
    return 1 + found * 3 + (number - 1);
}

int SeasonRewardCell(int level)
{
    return level >= 1 && level <= kSeasonRewardCells ? kRankCells + level - 1 : -1;
}

RankUv RankCellUv(int cell)
{
    const int rows = (kRankCells + kSeasonRewardCells + kRankColumns - 1) / kRankColumns;
    // kRankColumns cells across, as many rows as the cells need.
    const float width = float(kRankColumns * kRankCell), height = float(rows * kRankCell);
    const int column = cell % kRankColumns, row = cell / kRankColumns;
    return {float(column * kRankCell) / width, float(row * kRankCell) / height,
            float((column + 1) * kRankCell) / width, float((row + 1) * kRankCell) / height};
}
} // namespace mscharged::overlay
