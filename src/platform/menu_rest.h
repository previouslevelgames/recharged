#pragma once

// The main menu is the front end's top scene and rests: its save is read and
// written, its pictures are loaded and nothing is chosen on it
// (menu_snapshot.cpp; asked by match_replay.cpp before a match to watch starts
// from it).
bool ChargedMainMenuRests();
