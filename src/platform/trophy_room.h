#pragma once

// The trophy room in the game module (CHARGED_MENU_TROPHY_ROOM): the front
// end's camera on the trophy of the game's cut online tournament, in its
// loop, over the game's online menu, which stays on the scene stack all the
// while. The room makes the calls of the cut tournament's fe_presentation
// functions for that (TransitionOnlineMenuToTournament and
// TransitionOnlineTournamentToMenu) itself, and cuts as they do. In the
// game's frame, between the host's commands.

// Whether the room can be entered from the online menu now: the game's
// online menu is the top scene at rest, the presentation idle, the cut
// tournament inactive, and no walk going through the online screens.
bool ChargedTrophyRoomCanEnter();
// Into the trophy room from the online menu with the trophy `persona`
// (eCupPersona; another value: the Mushroom trophy): the camera cuts to the
// trophy once it is loaded. False unless ChargedTrophyRoomCanEnter.
bool ChargedTrophyRoomEnter(int persona);
// Into the trophy room from the main menu (the walk to the online menu,
// ChargedCompetitiveRoomWalk, goes with it): the trophy loads at once, the
// camera cuts to it behind the main menu's doors as the main menu goes
// online, and the room is in once the online menu is at rest after the
// login. Gone again when the game goes back to the main menu meanwhile. False
// unless ChargedTrophyRoomCanPrepare.
bool ChargedTrophyRoomPrepare(int persona);
// The room is out, no walk is on and the cut tournament is inactive.
bool ChargedTrophyRoomCanPrepare();
// Out of the room (on the way in, once in): back to the online menu (a cut
// to its camera), or `to_main_menu` as the online menu's Back goes (the
// trophy stays in sight until the online menu is gone).
void ChargedTrophyRoomLeave(bool to_main_menu);
// After the game's frame: finishes the trophy's load, cuts the camera, and
// cleans up when the online menu left the scene stack meanwhile.
void ChargedTrophyRoomFrame();
// Where it is (ChargedTrophyRoom).
int ChargedTrophyRoomState();
// The game's online menu is not drawn: the camera is on the trophy, or on
// its way there from the main menu.
bool ChargedTrophyRoomHidesOnlineMenu();
