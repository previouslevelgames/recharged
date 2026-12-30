#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace mscharged::platform
{
// The player's stadium preferences for RANKED (issue #278): up to three
// stadiums they would like to meet more often and three less often, by the
// server's names (StadiumKey). The server keeps them and draws a RANKED
// match's stadium by both players' (ProfileService::RankedStadium).
struct StadiumPreferences
{
    std::vector<std::string> liked, disliked;
    bool operator==(const StadiumPreferences& other) const
    {
        return liked == other.liked && disliked == other.disliked;
    }
};
constexpr std::size_t kStadiumPreferencesMost = 3; // of each

enum class StadiumChoice
{
    Neutral,
    Liked,
    Disliked
};
StadiumChoice ChoiceOf(const StadiumPreferences& preferences, std::string_view stadium);
// A press on `stadium`: neutral becomes liked, liked disliked, and disliked
// neutral. A full list is passed over; with both full a neutral stadium
// stays (false: nothing changed).
bool SwitchStadium(StadiumPreferences& preferences, const std::string& stadium);

// The stadiums as the game's own stadium screen lists them.
struct PreferenceStadium
{
    std::string_view key;   // StadiumKey, "the_classroom" for the one below
    const char* name;       // its name's text
    std::string_view movie; // its preview on the disc, art/movies/stad_<movie>.thp
    bool in_ranked;         // The Classroom isn't in RANKED (yet)
};
const std::vector<PreferenceStadium>& PreferenceStadiums();
} // namespace mscharged::platform
