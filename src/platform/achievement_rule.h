#pragma once

#include "bootstrap/game_tweaks.h"

namespace mscharged::platform
{
// When RetroAchievements count: in what the original game offers offline,
// played by its own rules. Game options that change how a match plays pause
// them. Those that only change the look, the menus or what is unlocked do not.
inline constexpr unsigned kTweaksPausingAchievements = GameTweakBit(GameTweak::NoMegaStrikes)
    | GameTweakBit(GameTweak::CpuVsCpu) | GameTweakBit(GameTweak::FastTerrain)
    | GameTweakBit(GameTweak::ThunderIslandWalls) | GameTweakBit(GameTweak::SecureStadiums);

class AchievementRule
{
public:
    enum class Verdict
    {
        Counts,
        Elsewhere, // online, LAN, training or the demo match
        Options,   // a game option that changes play is on
        Helped,    // something else plays or changes the match (`helped`)
    };

    // The verdict now, once a frame. A match that did not count at any time
    // does not until it is over.
    Verdict Judge(bool offline, bool in_match, unsigned tweaks, bool helped)
    {
        Verdict now = Verdict::Counts;
        if (!offline) now = Verdict::Elsewhere;
        else if (tweaks & kTweaksPausingAchievements) now = Verdict::Options;
        else if (helped) now = Verdict::Helped;
        if (now != Verdict::Counts) held_ = now;
        else if (!in_match) held_ = Verdict::Counts;
        return held_;
    }

private:
    Verdict held_ = Verdict::Counts;
};
}
