#pragma once

// Recharged's HUD (tweak patch 0152): what the match's scoreboard shows, read
// by the host after a game frame (charged_hud_snapshot) and drawn as
// Recharged's own (ui/rui_hud.h). The game's HUD runs as always, undrawn.

// An item a team holds, as the scoreboard shows it.
struct ChargedHudItem
{
    unsigned texture; // the game's texture of its picture (its handle), 0 for no item
    int count;        // how many (the scoreboard says x3, x5 for 3 and 5)
    int fresh;        // it just came: the game's flash plays on its pad
};

struct ChargedHudSnapshot
{
    // A match's scoreboard exists (from its scene's creation until it goes).
    int present;
    // How many times FERender would have drawn it: while it changes the
    // scoreboard is on the screen (not with "No HUD", not in cut-scenes).
    unsigned drawn;
    // Its "Slide1" is on (in place); else its "out" (gone off the screen at a
    // goal, a Mega Strike, the end of the match).
    int slid_in;
    int teams[2];  // eTeamID of the home and away captains, -1 unknown
    int scores[2]; // the score as the game's numbers show it (counted up after a goal)
    // The clock's place: GAME_LIMIT_TIME 0 (the seconds left), GAME_LIMIT_GOALS
    // 1 (the goals to reach), with a training match's TRAINING, or nothing
    // (Strikers 101).
    int limit;
    int goal_limit;
    int training;
    int clock_hidden;
    float remaining;  // seconds on the clock (below 0 after the whistle)
    int overtime;     // the time is over and the score level: SUDDEN DEATH
    int match_point;  // a goals match with both teams one goal away: SUDDEN DEATH too
    ChargedHudItem items[2][2]; // by team, then slot (0 the one used first)
    // A captain's super ability running (Bowser's, Wario's, Waluigi's,
    // Petey's): how much of its tank is left, 0..1; below 0 none.
    float meter[2];
    // The series the match is a game of (its settings' NumGames: 1, 3, 5,
    // 7) and the games each side won in it before this one (StatsTracker). A
    // cup's games are single ones but its championship, a best of 3.
    int games;
    int wins[2];
    // The captains' icons as the scoreboard loaded them (captain_icons_<team>:
    // texture handles, 0 until they came; a handle is the game's pick for
    // this match, not the picture's) and whether it shows one mirrored.
    unsigned heads[2];
    int heads_mirrored[2];
    // The side wears its away kit, as the game dresses the teams: against a
    // captain of its colours ranked above it, and Mirror match's and Blue
    // Peach's; with the kit's colour (0xRRGGBB) when the port makes it (Mario,
    // Luigi, Wario and Waluigi have none on the disc), else 0.
    int away_kit[2];
    unsigned made_away_colour[2];
};

#ifdef __cplusplus
extern "C" {
#endif
// Game module entry: fills `snapshot` when `size` matches this build's struct;
// false otherwise.
typedef bool (*ChargedHudSnapshotFunction)(struct ChargedHudSnapshot* snapshot, unsigned size);
// Game module entry, between frames: whether the host draws Recharged's HUD
// (it has Recharged's menus); with them on, the game's scoreboard stands
// aside. Off: the game's own.
typedef void (*ChargedConfigureHudFunction)(bool on);
#ifdef __cplusplus
}
#endif
