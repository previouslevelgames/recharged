#pragma once

// The game's menus Recharged stands in for (the development switch "Override
// retail menus", tweak patch 0070), as the game module hands them to the host.
//
// The game's own scene runs as always, only undrawn: the match's pause menu
// (its players point, hover, press and resume in it, with its sounds) and the
// front end's Options (whose camera, slides and way back stay the game's). The
// host draws Recharged's version of them from this snapshot, which the module
// fills after a game frame (charged_menu_snapshot) on the thread that runs
// the game's tasks; reading changes nothing in the game. What the host wants
// the game to do (resume, a sound, the game's own options) goes through
// charged_menu_command, done in the game's next frame.
//
// Positions are the front end's units, as the game's pointers and buttons use
// them: (0, 0) in the middle of the picture, y up, fe_height units from the
// bottom of the picture to its top.
struct ChargedMenuSnapshot
{
    // The game's menu on top now that Recharged stands in for (ChargedMenu);
    // CHARGED_MENU_NONE for none (or the switch off).
    int menu;
    // Its scene is set up and takes the players' input (the pause menu's
    // buttons are placed, the Options' slide has come in).
    int ready;
    // It is on its way out (resuming, quitting, to the Credits or back to the
    // main menu): the host's menu goes too.
    int leaving;
    // The front end's picture's height in its units (the screen's), and its
    // width (854 in widescreen, else the screen's): the picture's units are
    // not square in widescreen.
    float fe_height;
    float fe_width;
    // The pause menu's buttons by ePauseMenuAction (0 Resume, 1 Choose Sides,
    // 2 Audio Options, 3 Visual Options, 4 Statistics, 5 Quit, 6 Controller
    // Map): where a pointer selects them, whether one hovers over them, and
    // their texts as the game would show them, in its language (UTF-8, empty
    // when it has none).
    struct Button
    {
        float min_x, max_x, min_y, max_y;
        int hovered;
        char label[64];
    } buttons[7];
    // The menu's title ("PAUSED"), UTF-8; empty when the scene has none.
    char title[64];
    // The game's header picture behind the title (the orange bar with the
    // game's logo, cupscreenheader_default): its texture (0 for none) and the
    // rectangle the game gives it, centre and size in front end units.
    unsigned header_texture;
    float header_x, header_y, header_width, header_height;
    // Each player's pointer where the front end has it.
    float pointer_x[4], pointer_y[4];
    // The player whose pointer the front end's menus follow (the others wait),
    // -1 in a match (every player's).
    int controller;
    // The players' cursors as the game drew them this frame (its own
    // pictures and numbers, wiicursor.fen), in drawing order: each a textured
    // quad of a player's cursor (pad 0-3), corners in front end units (top
    // left, bottom left, bottom right, top right), its texture coordinates and
    // colour. The game leaves them out of its picture while Recharged's menu
    // shows; the host draws them on top.
    struct Quad
    {
        unsigned texture; // charged_menu_texture's key
        int pad;
        float x[4], y[4], u[4], v[4];
        unsigned char rgba[4];
    } quads[64];
    int quad_count;
    // The game left these cursors out of its picture (a page of Recharged's
    // shows, or CHARGED_MENU_CURSORS_ON_TOP): the host draws them.
    int quads_hidden;
    // The game's buttons Recharged's pages take instead of the game's own
    // pages (the pause menu's Audio and Visual Options, the main menu's
    // ONLINE): how many presses so far (it only grows), and the last one's
    // menu (ChargedMenu), button and player.
    unsigned taken;
    int taken_menu, taken_button, taken_pad;
    // The game's own options, as its save holds them: its volume bars (0-10,
    // full with Recharged's menus, whose sound levels take them over) and the
    // match camera (auto zoom, the zoom level 0-4).
    int music_volume, effects_volume, voice_volume;
    int auto_zoom, zoom_level;
    // The front end (the game's menus), not a match.
    int front_end;
    // A match is played, from its loading until the game unloads it; not the
    // title screen's demo (neither this nor front_end then).
    int match;
    // The main menu is the front end's top scene and takes a press (nothing
    // chosen on it yet), with Recharged's menus on: its OPTIONS can be pressed
    // (CHARGED_MENU_MAIN_OPTIONS) on the way to the Credits.
    int main_menu;
    // A match against another machine is running (ChargedNetworkMatch).
    // Nothing of Recharged's menus may then change the game (its sounds draw
    // the random numbers both machines share): charged_menu_command takes
    // only CHARGED_MENU_CURSORS(_ON_TOP) and CHARGED_MENU_FORFEIT then.
    int network_match;
    // The player forfeited it (CHARGED_MENU_FORFEIT): on the way out.
    int forfeiting;
    // The trophy room (CHARGED_MENU_TROPHY_ROOM): where the front end's
    // camera is on its way to or from the cut online tournament's trophy
    // (ChargedTrophyRoom).
    int trophy_room;
    // The game's online menu is on top at rest: the trophy room can be
    // entered now (its command would be taken).
    int online_menu;
    // The main menu is on top at rest and the room can be prepared: the way
    // into the trophy room from the main menu can start now (its command,
    // `value` 2, would be taken), Recharged's menus on or off.
    int room_walk;
    // The game's results screen of a game (CHARGED_MENU_GAME_RESULTS) is
    // up, over the trophy room: Recharged's pages wait under it.
    int game_results;
    // The match's pause menu is on top, at rest or on its way out, whether
    // Recharged draws it (`menu`) or the game does (Recharged's menus off):
    // the training page over its TRAINING OPTIONS stays until it goes.
    int pause_under;
    // The match is a training one (offline): its pause menu's Statistics are
    // TRAINING OPTIONS (tweak patch 0095), which Recharged's pause menu says.
    int training;
    // The game's LEADERBOARD is on top: it shows mariostrikers.gg's ladder
    // once the host gives it (charged_menu_ladder, tweak patch 0101).
    int leaderboard;
    // The game's online menu is on top and drawn (Recharged's menus off): it
    // tells the player's standing there once the host gives it
    // (charged_menu_hub, tweak patch 0102).
    int online_hub;
    // The main menu at rest (Recharged's menus on or off), as it takes its
    // player (the front end's controller, whom it alone follows) each update
    // (tweak patch 0110): where they point (both -9999 when nowhere, or the
    // main menu is not at rest), and their presses there, how many so far
    // (it only grows) and where the last one was. The host's own things on
    // the main menu (the community's badge) take them as its buttons do.
    float main_pointer_x, main_pointer_y;
    unsigned main_presses;
    float main_press_x, main_press_y;
    // The game's online menu is on top and at rest, undrawn, with Recharged's
    // menus on (issue #219, tweak patch 0122): Recharged's ONLINE stands in for
    // it, its BACK out to the main menu (CHARGED_MENU_BACK). Not while the
    // trophy room uses the menu, nor while a set or RANKED goes on from it.
    int online_stand_in;
    // How many times the game went to open one of its closed online scenes
    // (Recharged's menus on, issue #219, tweak patch 0123): its friendly
    // matches, FRIEND ROSTER, friends' invitations or LEADERBOARD. It only
    // grows; the module logs each, a development build stops (the host).
    unsigned legacy_refused;
    // Recharged's DOMINATION DRAFT stands in for the game's online draft
    // screen, a RANKED search and its draft (Recharged's menus on, tweak
    // patch 0140): the screen is on top, undrawn, and the page draws its
    // rows (charged_draft_rows) in the menus' TV. The game's countdown stays
    // where it is (the navigation's).
    int draft;
    // Its BACK leaves the search now (CHARGED_MENU_DRAFT_BACK), as the
    // screen's own would.
    int draft_can_cancel;
    // The screen's rows: the match's players (two in RANKED); in a search,
    // how many of them are connecting already (the player's own counts).
    int draft_slots, draft_connected;
    // The RANKED queue's match, its two games connected (tweak patch 0146):
    // `draft` stays set, with the search's rows, while its connection is
    // checked (1), or accepted and the opponent's answer still to come (2);
    // the game's own screen for it is undrawn. 0 otherwise.
    int draft_connection;
    // Its title as the game says it (DOMINATION DRAFT, CUP DRAFT), UTF-8.
    char draft_title[64];
};

// A row of mariostrikers.gg's ladder for the game's LEADERBOARD: its place,
// the player's name on the site (UTF-8), rating, wins and losses.
struct ChargedLadderRow
{
    int place;
    char name[64];
    int rating, wins, losses;
};

// The game's online menu's lines about the player on mariostrikers.gg: their
// rank and their rating as Recharged words them (UTF-8; empty: the game's
// own lines), and the end of the site's season (Unix seconds; 0: the game's
// own season). And why its RANKED MATCH finds nobody for the player (UTF-8;
// empty: RANKED goes), tweak patch 0103.
struct ChargedHubStanding
{
    char rank[64];
    char rating[64];
    long long season_end;
    char ranked_blocked[256];
};

enum ChargedMenu
{
    CHARGED_MENU_NONE = 0,
    CHARGED_MENU_PAUSE = 1,   // the match's pause menu (pausemenu_v3.fen; not Strikers 101's)
    CHARGED_MENU_OPTIONS = 2, // the front end's Options (options_main_menu.fen)
    CHARGED_MENU_MAIN = 3,    // the main menu (its wheel stays the game's; only a taken press names it)
};

enum ChargedNetworkMatch
{
    CHARGED_NETWORK_NONE = 0,
    CHARGED_NETWORK_LAN = 1,
    CHARGED_NETWORK_ONLINE = 2,
};

// The cursor's A (over a button: the hand's texture key), which the hand at
// the mouse shows only over an item.
#define CHARGED_MENU_CURSOR_A_TEXTURE 0x97BF18BCu

// The pause menu's buttons from top to bottom, as the game's scene places
// them (Controller Map above Quit), by ePauseMenuAction.
inline constexpr int kChargedPauseMenuOrder[7] = {0, 1, 2, 3, 4, 6, 5};

// What the host asks the game's menus to do, in the game's next frame.
enum ChargedMenuCommandKind
{
    CHARGED_MENU_SOUND = 1,     // the front end's sound `which` (ChargedMenuSound)
    // (2 was a voice at the game's voice volume: gone with its bars, issue #257.)
    CHARGED_MENU_VOLUME = 3,    // the game's volume bar `which` (0 music, 1 effects, 2 voices) to `value` (0-10)
    CHARGED_MENU_AUTO_ZOOM = 4, // the match camera's auto zoom on (`value` 1) or off
    CHARGED_MENU_ZOOM = 5,      // the match camera's zoom level (`value` 0-4)
    CHARGED_MENU_SAVE = 6,      // the game saves its options (as its SAVE button)
    CHARGED_MENU_RESUME = 7,    // the pause menu resumes the match (as its Resume)
    CHARGED_MENU_PRESS = 8,     // the Options' button `which` is pressed (2: Credits)
    CHARGED_MENU_BACK = 9,      // the Options go back to the main menu (as its BACK); the online menu
                                // Recharged's ONLINE stands in for too (as its Log Out)
    // (10 was the main menu's ONLINE the game's way, WII ONLINE (LEGACY): gone with issue #219.)
    CHARGED_MENU_CURSORS = 11,  // the game hands its players' cursors over (`value` 1) or draws them (0)
    CHARGED_MENU_FORFEIT = 12,  // the online match is left, as the game leaves it when the disc lid opens
    CHARGED_MENU_MAIN_OPTIONS = 13, // the main menu's OPTIONS is pressed (the way to the Credits from there)
    CHARGED_MENU_TROPHY_ROOM = 14, // into the trophy room with the trophy `which` (eCupPersona): from the
                                   // game's online menu (`value` 1) or from the main menu (`value` 2, through
                                   // the online screens unseen); or back out of it (`value` 0) to the online
                                   // menu (`which` 0) or the main menu (`which` 1)
    CHARGED_MENU_GAME_RESULTS = 15, // in the trophy room, a game's result on the cup's results screen: the
                                    // captains in `which` (eTeamID, home | away << 8), the goals in `value`
                                    // (home | away << 16)
    CHARGED_MENU_TRAINING = 16, // a training match's options changed (the TRAINING page): `which` 0 the
                                // opponent's skill counts at once, 1 the new item replaces the one held
    CHARGED_MENU_CURSORS_ON_TOP = 17, // the game hands its players' cursors over (`value` 1) for the host to
                                      // draw over its own things on the game's menus (the community's
                                      // badge), its menus left as they are; or draws them (0)
    CHARGED_MENU_GAME_STATS = 18, // before CHARGED_MENU_GAME_RESULTS: a team's stats for its results screen,
                                  // side and part in `which` (side * 2 + part), the part in `value`
                                  // (ChargedMenuGameStatsPart0/1); without all four parts it shows noughts
    CHARGED_MENU_DRAFT_BACK = 19, // Recharged's DOMINATION DRAFT's BACK: the search is left, as the online
                                  // draft screen's own BACK leaves it (when it can: draft_can_cancel);
                                  // `value` 1: on to the main menu (the RANKED queue's offer fell through)
    CHARGED_MENU_QUIT_MATCH = 20, // the paused offline match is quit, as its pause menu's QUIT and the
                                  // question's YES: a friendly match or a Strikers 101 lesson the player
                                  // leaves for the RANKED match the queue found (not a cup's or a
                                  // challenge's); only while the pause menu is at rest (pause_under)
    CHARGED_MENU_QUEUE_ASKS = 21, // the player waits in Recharged's RANKED queue (`value` 1) or not (0): the
                                  // main menu's ROAD TO THE STRIKER CUP and STRIKER CHALLENGES are taken
                                  // then (`taken_menu` CHARGED_MENU_MAIN, `taken_button` the item), for
                                  // the host to ask first (tweak patch 0143)
    CHARGED_MENU_MAIN_ITEM = 22,  // the main menu's item `which` (2 the cup, 3 the Striker Challenges) is
                                  // pressed as its player pressed it, let through: the player left the
                                  // queue for it; only while the main menu is at rest
};

#ifdef __cplusplus
// A team's stats on the game's results screen in the values of its two
// CHARGED_MENU_GAME_STATS commands, each number as far as it fits: part 0 its
// shots on goal, Skillshots tried, hits and steals, a byte each; part 1 its
// Mega Strikes tried and scored, a byte each, and the tenths of a second it
// had the ball (from hundredths) in the high 16 bits.
inline unsigned ChargedMenuStatByte(int n) { return unsigned(n < 0 ? 0 : n > 255 ? 255 : n); }
inline int ChargedMenuGameStatsPart0(int shots_on_goal, int skillshots, int hits, int steals)
{
    return int(ChargedMenuStatByte(shots_on_goal) | ChargedMenuStatByte(skillshots) << 8
               | ChargedMenuStatByte(hits) << 16 | ChargedMenuStatByte(steals) << 24);
}
inline int ChargedMenuGameStatsPart1(int mega_strikes, int mega_strike_goals, int possession)
{
    const unsigned tenths = possession < 0 ? 0u : possession / 10 > 0xFFFF ? 0xFFFFu : unsigned(possession / 10);
    return int(ChargedMenuStatByte(mega_strikes) | ChargedMenuStatByte(mega_strike_goals) << 8 | tenths << 16);
}
#endif

// The trophy room: the front end's camera on the trophy of the game's cut
// online tournament (its fe_presentation script, as NetTournManager calls it),
// over the game's online menu, which stays on the scene stack: entered from
// it, or from the main menu while the game logs in on its way there.
enum ChargedTrophyRoom
{
    CHARGED_TROPHY_ROOM_OUT = 0,      // the online menu's own camera (or no online menu)
    CHARGED_TROPHY_ROOM_ENTERING = 1, // from the online menu: the trophy loading, then the camera cuts to it
    CHARGED_TROPHY_ROOM_IN = 2,       // the camera on the trophy, in its loop
    CHARGED_TROPHY_ROOM_LEAVING = 3,  // back to the main menu: the online menu on its way out
    CHARGED_TROPHY_ROOM_ARRIVING = 4, // from the main menu: the trophy loading, the camera cut to it behind
                                      // the main menu's doors, the game logging in on its way to the online menu
};

// The game's own menu sounds (CHARGED_MENU_SOUND): a button lit, pressed,
// a page left, a bar's step (its Audio Options), a switch (its camera's zoom
// mode).
enum ChargedMenuSound
{
    CHARGED_SOUND_HOVER = 0,
    CHARGED_SOUND_SELECT = 1,
    CHARGED_SOUND_BACK = 2,
    CHARGED_SOUND_STEP = 3,
    CHARGED_SOUND_SWITCH = 4,
};

struct ChargedMenuCommand
{
    int kind; // ChargedMenuCommandKind
    int which;
    int value;
};

#ifdef __cplusplus
extern "C" {
#endif
// Game module entry: fills `snapshot` when `size` matches this build's
// struct; false otherwise, and with the switch off.
typedef bool (*ChargedMenuSnapshotFunction)(struct ChargedMenuSnapshot* snapshot, unsigned size);
// Game module entry: the picture of a quad's texture as 8-bit RGBA rows, top
// to bottom: its size in *width and *height, its GX format (the game's
// eGXTextureFormat) in *format, and with `rgba` and enough `capacity`
// (width * height * 4 bytes) its texels. False for a texture the game does not
// have or a format it cannot decode.
typedef bool (*ChargedMenuTextureFunction)(unsigned texture, int* width, int* height, int* format,
                                           unsigned char* rgba, unsigned capacity);
// Game module entry: the game's own GX objects of a quad's texture, its
// GXTexObj in *tex_obj and, when it is paletted, its GXTlutObj in *tlut_obj
// (else null), as the game draws it: a texture pack's replacement of it is
// looked up by them (aurora_imgui_texture_replacement). False for a texture
// the game does not have. They stay valid while the game keeps the texture.
typedef bool (*ChargedMenuTextureObjectsFunction)(unsigned texture, const void** tex_obj, const void** tlut_obj);
// Game module entry: queues `command` for the game's next frame; false when
// `size` does not match or the queue is full.
typedef bool (*ChargedMenuCommandFunction)(const struct ChargedMenuCommand* command, unsigned size);
// Game module entry: the ladder the game's LEADERBOARD shows from now on,
// its `count` rows copied, the player's own `you` (-1: not on it); a negative
// `count` gives the game its own boards again. False when `size` does not
// match this build's row.
typedef bool (*ChargedMenuLadderFunction)(const struct ChargedLadderRow* rows, int count, int you, unsigned size);
// Game module entry: what the game's online menu tells of the player from
// now on (copied). False when `size` does not match this build's struct.
typedef bool (*ChargedMenuHubFunction)(const struct ChargedHubStanding* standing, unsigned size);
#ifdef __cplusplus
}

// Game module (competitive_match.cpp's popup hook): whether Recharged's menus
// answer the game's popup `popup_type` themselves (ePopupMenu: the network
// popup after the player forfeited, its only button).
bool ChargedMenuAnswersPopup(int popup_type);
// Game module (competitive_match.cpp): a set's or Play RANKED's walk through
// the game's online screens is on; its own press of the main menu's ONLINE
// goes the game's way.
bool ChargedCompetitiveWalking();
// Game module (competitive_match.cpp): the RANKED search being made is one a
// set's or Play RANKED's walk went into from the login or the game's online
// menu, past the RANKED screen: its way back is the online menu (tweak patch
// 0109). The first answer of a search says so in the log.
bool ChargedCompetitiveSearchBackToOnlineMenu();
// Game module (competitive_match.cpp): Recharged's TOURNAMENT from the main
// menu. The walk presses the main menu's ONLINE at its next update, and the
// game passes the Mii list and its card unseen with the player's own Mii
// (charged_configure_own_mii; else the Mii online last; neither on this
// computer: the player chooses), logs in and ends in its online menu. Its
// popups as Play RANKED's: the harmless ones answered, any other stops the
// walk for the player. False while another walk is on its way.
bool ChargedCompetitiveRoomWalk();
// That walk stops where it is (the screens are the player's again).
void ChargedCompetitiveRoomWalkStop();
// Game module (competitive_match.cpp): the game's draft is a set's between
// two parties on three or four computers, which drafts on the friends' draft
// screen (tweak patch 0131).
bool ChargedCompetitiveTeamDraft();
// The game's online menu, at rest, leaves for the main menu as its Back
// does (`why`, a static text for the log). Nothing while a walk is on.
void ChargedCompetitiveLeaveOnline(const char* why);
#endif
