#include "platform/stadium_preferences.h"

#include <algorithm>

namespace mscharged::platform
{
StadiumChoice ChoiceOf(const StadiumPreferences& preferences, std::string_view stadium)
{
    const auto has = [&](const std::vector<std::string>& list) {
        return std::find(list.begin(), list.end(), stadium) != list.end();
    };
    return has(preferences.liked) ? StadiumChoice::Liked
        : has(preferences.disliked) ? StadiumChoice::Disliked
                                    : StadiumChoice::Neutral;
}

bool SwitchStadium(StadiumPreferences& preferences, const std::string& stadium)
{
    const StadiumChoice now = ChoiceOf(preferences, stadium);
    const auto full = [](const std::vector<std::string>& list) { return list.size() >= kStadiumPreferencesMost; };
    for (auto* list : {&preferences.liked, &preferences.disliked})
        list->erase(std::remove(list->begin(), list->end(), stadium), list->end());
    if (now == StadiumChoice::Neutral && !full(preferences.liked)) preferences.liked.push_back(stadium);
    else if (now != StadiumChoice::Disliked && !full(preferences.disliked)) preferences.disliked.push_back(stadium);
    return ChoiceOf(preferences, stadium) != now;
}

const std::vector<PreferenceStadium>& PreferenceStadiums()
{
    // STADIUM_ORDER (SHStadiumSelect.cpp).
    static const std::vector<PreferenceStadium> list{
        {"the_vice", "launcher.names.stadiums.the_vice", "vice", true},
        {"thunder_island", "launcher.names.stadiums.thunder_island", "thunderisland", true},
        {"sand_tomb", "launcher.names.stadiums.the_sand_tomb", "sandtomb", true},
        {"the_classroom", "launcher.names.stadiums.the_classroom", "classroom", false},
        {"lava_pit", "launcher.names.stadiums.the_lava_pit", "lavapit", true},
        {"the_wastelands", "launcher.names.stadiums.the_wastelands", "wastelands", true},
        {"crystal_canyon", "launcher.names.stadiums.crystal_canyon", "crystalcanyon", true},
        {"the_dump", "launcher.names.stadiums.the_dump", "dump", true},
        {"storm_ship", "launcher.names.stadiums.stormship_stadium", "stormship", true},
        {"galactic_stadium", "launcher.names.stadiums.galactic_stadium", "galactic", true},
        {"battle_dome", "launcher.names.stadiums.battle_dome", "battledome", true},
        {"bowser_stadium", "launcher.names.stadiums.bowser_stadium", "bowserstadium", true},
        {"crater_field", "launcher.names.stadiums.crater_field", "craterfield", true},
        {"konga_coliseum", "launcher.names.stadiums.konga_coliseum", "kongacoliseum", true},
        {"the_palace", "launcher.names.stadiums.the_palace", "thepalace", true},
        {"pipeline_central", "launcher.names.stadiums.pipeline_central", "pipelinecentral", true},
        {"the_underground", "launcher.names.stadiums.the_underground", "underground", true},
    };
    return list;
}
} // namespace mscharged::platform
