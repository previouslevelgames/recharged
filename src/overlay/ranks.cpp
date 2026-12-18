#include "overlay/ranks.h"

#include "bootstrap/texts.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <utility>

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

std::string SeasonLogoFile(std::string_view season)
{
    // One of the name's words: only these are ever a file's name.
    const std::string name = Lower(season);
    const auto letter = [&](std::size_t at) { return at < name.size() && std::isalpha(static_cast<unsigned char>(name[at])); };
    for (const std::string_view known : {"rise", "burst", "dusk", "chill"})
        for (std::size_t at = name.find(known); at != std::string::npos; at = name.find(known, at + 1))
            if ((at == 0 || !letter(at - 1)) && !letter(at + known.size())) return std::string(known) + ".png";
    return {};
}

std::string RushLogoFile(std::string_view rush)
{
    // Its words in order, whatever comes between them (a number, a dash).
    const std::string name = Lower(rush);
    for (const auto& [words, file] : {std::pair<std::string_view, std::string_view>{"hot saturday", "hot_saturday.png"}})
    {
        std::size_t at = 0;
        bool all = true;
        for (std::size_t from = 0; from < words.size();)
        {
            const std::size_t space = std::min(words.find(' ', from), words.size());
            const std::string_view word = words.substr(from, space - from);
            at = name.find(word, at);
            if (at == std::string::npos)
            {
                all = false;
                break;
            }
            at += word.size();
            from = space + 1;
        }
        if (all) return std::string(file);
    }
    return {};
}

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

std::string SeasonRewardCount(const platform::MarioStrikersStanding& standing)
{
    const auto& reward = standing.season_reward;
    if (standing.placement_required > 0 && (!reward || reward->number == 0))
        return texts::T("menus.profile.placement", {{"played", std::to_string(standing.placement_played)},
                                                     {"required", std::to_string(standing.placement_required)}});
    if (!reward) return {};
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

namespace
{
// A cell's tier: 0 Unranked, 1 Bronze to 7 Strikers Titan.
int CellTier(int cell)
{
    if (cell <= 0) return 0;
    return cell < kRankCells ? (cell - 1) / 3 + 1 : cell - kRankCells + 1;
}
} // namespace

RankInk RankCellInk(int cell)
{
    // By tier, as tools/rank_atlas.py prints them; a season reward's picture
    // differs from its ranks' in three tiers.
    static constexpr RankInk kRanks[]{{25, 21, 148, 148}, {20, 22, 147, 145}, {21, 27, 147, 142}, {20, 29, 148, 139},
                                      {36, 21, 131, 145}, {24, 39, 147, 135}, {20, 26, 143, 136}, {21, 26, 147, 142}};
    static constexpr RankInk kRewards[]{{20, 22, 147, 145}, {21, 27, 147, 142}, {20, 29, 148, 139}, {36, 22, 131, 146},
                                        {20, 33, 148, 134}, {20, 26, 148, 140}, {21, 26, 147, 142}};
    const int tier = CellTier(cell);
    return cell < kRankCells ? kRanks[tier] : kRewards[std::min(tier, kSeasonRewardCells) - 1];
}

std::uint32_t RankTierColour(int cell)
{
    static constexpr std::uint32_t kColours[]{0xD0D0D4, 0xD47A2D, 0xDCEAF2, 0xF2B832,
                                              0x65DCE4, 0x82D8FF, 0xA77CFF, 0xFF0000};
    return kColours[std::min(CellTier(cell), kSeasonRewardCells)];
}
} // namespace mscharged::overlay
