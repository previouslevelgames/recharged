#pragma once

// Players' numbers by party in a set with a party (tweak patch 0133), inside
// the original game module: the match numbers its players this way
// (competitive_match.cpp), and its replay keeps how (match_replay.cpp,
// Setup::party_numbers), so that a replay and a live stream show the same.

// competitive_match.cpp: whether the match about to be recorded numbers its
// players by party, and in `leaders` the machines whose first player leads
// their party (a bit each; the same on every machine of the match).
bool ChargedPartyLeaders(unsigned& leaders);

// match_replay.cpp: a player's number in the replay that plays (0 to 3 for P1
// to P4), by their machine and channel; -1 for the game's own number (no
// replay, or one without numbers by party).
int ChargedReplayPlayerNumber(int machine, int channel);
