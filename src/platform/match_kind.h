#pragma once

#include "platform/presence_snapshot.h"

#include <string_view>

namespace mscharged::platform
{
// The kind of match the game is in, as the profile service's lists show it
// (the Recharged-Match header, recharged-wfc-srv docs/profiles.md,
// "Activity"); nullptr outside a match and in the title screen's demo.
inline const char* MatchKindOf(const ChargedPresenceSnapshot& s)
{
    // GameInfoManager::eGameMode, as ChargedPresenceSnapshot::mode has it.
    constexpr int kOnlineTournament = 1, kDemo = 2, kCup = 3, kChallenge = 4;
    if (!s.in_match || s.mode == kDemo) return nullptr;
    if (s.strikers101 || s.training) return "training";
    if (s.online) return s.ranked ? "ranked" : s.mode == kOnlineTournament ? "tournament" : "friends";
    if (s.mode == kCup) return "cup";
    if (s.mode == kChallenge) return "challenge";
    // Domination: players on both teams at this computer, or the computer
    // against one team (or both).
    return s.human_sides == 3 ? "local" : "cpu";
}

// A Road to the Striker Cup or Striker Challenges run is under way: one of
// their matches, or one of their screens on the scene stack (SceneList). The
// RANKED queue cannot take the player out of it, so its TAKE IT and joining
// wait until the player is back in the main menu.
inline bool CupOrChallengeUnderWay(const ChargedPresenceSnapshot& s)
{
    if (s.in_match)
    {
        const char* kind = MatchKindOf(s);
        return kind && (std::string_view(kind) == "cup" || std::string_view(kind) == "challenge");
    }
    if (s.online) return false;
    // SCENE_CHOOSE_CAPTAINS_STRIKER_CUP .. SCENE_CUP_CHEATER, SCENE_ROAD_TO_STRIKERS_CUP
    // .. SCENE_CUP_NEWS, SCENE_CHALLENGE_SELECT, SCENE_CHALLENGE_NEWS.
    for (int i = 0; i < s.scene_count && i < 8; ++i)
    {
        const int scene = s.scenes[i];
        if ((scene >= 6 && scene <= 9) || (scene >= 31 && scene <= 39) || scene == 75 || scene == 77) return true;
    }
    return false;
}
} // namespace mscharged::platform
