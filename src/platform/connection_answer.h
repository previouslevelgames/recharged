#pragma once

// A match needs both players' ACCEPT (issue #249, tweak patch 0137): what the
// host reads of it (netplay_snapshot.cpp), after a game frame, on the thread
// that runs the game's tasks.
namespace mscharged::connection_answer {

// How often the connection quality screen has asked this player so far (a
// set's game answers for its player: not counted).
unsigned Questions();
// How often this player's RANKED search went on because the other player, who
// didn't answer in time, wasn't there.
unsigned SearchesOn();

} // namespace mscharged::connection_answer
