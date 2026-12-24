#pragma once

// What the game is doing, for the Discord status (issue #71). The game module
// fills it (charged_presence_snapshot); the host reads it after a game frame,
// on the thread that runs the game's tasks. Numbers are the game's own enums.
struct ChargedPresenceSnapshot
{
    // The menu screens on the game's scene stack, top first (SceneList); the
    // rest are -2. In a match the stack holds the pause menu while it is open.
    int scenes[8];
    int scene_count;
    // GameInfoManager::eGameMode: 0 Domination, 1 online tournament, 2 the
    // title screen's demo match, 3 Road to the Striker Cup, 4 Striker
    // Challenges; -1 before the game set one up.
    int mode;
    int online;      // GameInfoManager::mIsOnlineMode
    int ranked;      // an online RANKED match, not a Recharged set's
    int strikers101; // a Strikers 101 lesson
    // A training match (Strikers 101's FREE PLAY, the launcher's Start
    // training), which runs as a Domination one (tweak patch 0038).
    int training;
    // A match exists (from match loading until it is unloaded).
    int in_match;
    int game_state;      // cGame eGameState, -1 outside matches
    int teams[2];        // eTeamID of the home and away captain, -1 unknown
    int stadium;         // eStadiumID, -1 unknown
    int scores[2];       // goals of home and away
    float game_time;     // seconds on the match clock
    float game_duration; // the match length in seconds
    // Bit 0: a player on this machine plays the home team, bit 1: the away
    // team (none: the computer plays both).
    int human_sides;
    // A match's own menu is open: its pause menu, or a network error over it
    // (FrontEnd::m_bInPauseMenuState). The scenes above do not show it.
    int match_menu;
    // Each controller of this computer (WPAD channel): the side its player
    // plays in the match, or has joined on a Choose Sides screen on top; -1
    // for none.
    int pad_sides[4];
    // A Choose Sides screen is on top, before a match or in its pause menu.
    int choosing_sides;
    // The players' hands that wait (bit n: controller n's): the menu on top
    // does not take that player's pointer.
    unsigned hands_waiting;
    // The task manager's state (Game/Task/GameTaskState.h): the loading ones
    // (TASK_BOOT_TO_FE, TASK_FE_TO_GAME...) run only a loading screen.
    unsigned task_state;
};

// Whether a match is there to see: loaded, and not on its way in or out (the
// boot's, the menus' and the loading states of Game/Task/GameTaskState.h).
inline bool ChargedMatchOnScreen(const ChargedPresenceSnapshot& game)
{
    const unsigned elsewhere = 0x4u | 0x10000u | 0x80000u | 0x100000u | 0x200000u | 0x400000u | 0x800000u;
    return game.in_match && !(game.task_state & elsewhere);
}

#ifdef __cplusplus
extern "C" {
#endif
// Game module entry: fills `snapshot` when `size` matches this build's
// struct; false otherwise.
typedef bool (*ChargedPresenceSnapshotFunction)(ChargedPresenceSnapshot* snapshot, unsigned size);
#ifdef __cplusplus
}
#endif
