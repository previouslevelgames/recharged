#include "overlay/ranks.h"

#include "bootstrap/texts.h"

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
    if (level == 0) return 0;
    return level >= 1 && level <= kSeasonRewardCells ? kRankCells + level - 1 : -1;
}

std::string RankBoxText(const platform::MarioStrikersStanding& standing)
{
    if (standing.placement_required <= 0) return texts::Upper(standing.rank);
    return texts::T("menus.profile.placement", {{"played", std::to_string(standing.placement_played)},
                                                 {"required", std::to_string(standing.placement_required)}});
}

std::string SeasonRewardCount(const platform::MarioStrikersStanding& standing)
{
    const auto& reward = standing.season_reward;
    if (!reward) return {};
    if (reward->number == 0 && standing.placement_required > 0) return RankBoxText(standing);
    return texts::T("menus.profile.season_wins",
                    {{"wins", std::to_string(reward->wins)}, {"required", std::to_string(reward->required)}});
}

const char* TitleErrorText(std::string_view code)
{
    if (code == "discord_token" || code == "discord_application") return texts::T("menus.titles.discord_again");
    if (code == "locked") return texts::T("menus.titles.locked");
    if (code == "no_profile") return texts::T("menus.titles.no_profile");
    if (code == "not_available") return texts::T("menus.titles.not_available");
    if (code == "no_site") return texts::T("menus.titles.no_site");
    return texts::T("menus.titles.unavailable");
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
