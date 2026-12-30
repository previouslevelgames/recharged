#pragma once

// RetroAchievements: the game's values its achievements look at. Their
// conditions name places in the Wii's memory (the USA disc's, revision 1);
// the port has no such memory, so the game module hands over the same values
// with the places they had there, whichever disc plays
// (charged_achievement_values), and the host puts them into a stand-in
// (platform/achievement_memory.h). Read after a game frame, on the thread
// that runs the game's tasks. The game is unchanged.
struct ChargedAchievementValue
{
    unsigned address; // on the console, e.g. 0x80C6079C
    unsigned value;
    unsigned size;    // in bytes: 1, 2 or 4
};

struct ChargedAchievementValues
{
    enum { kMost = 160 };
    // Achievements count only in what the original game offers one player's
    // console: 0 in online and LAN play, in the online menus' sessions, in the
    // demo match and in training matches.
    int offline;
    int in_match; // a match exists (from match loading until it is unloaded)
    unsigned count;
    ChargedAchievementValue values[kMost];
};

#ifdef __cplusplus
extern "C" {
#endif
// Game module entry: fills `values` when `size` matches this build's struct;
// false otherwise, and until the game has set itself up.
typedef bool (*ChargedAchievementValuesFunction)(ChargedAchievementValues* values, unsigned size);
#ifdef __cplusplus
}
#endif
