#pragma once

#include "overlay/console_profile_model.h"
#include "overlay/game_overlay.h"
#include "overlay/overlay_prompt.h"
#include "ui/draft_card.h"
#include "ui/replay_stats.h"
#include "ui/rui_kit.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// Recharged's pages in the UI kit's TV (rui_kit.h): the Recharged menu (HOME,
// F1); the OPTIONS hub (the main menu's OPTIONS, the Recharged menu's) with
// GAMEPLAY and SETTINGS (SETTINGS' SOUND and DISPLAY are what the pause menu's
// Audio and Visual Options open); the ONLINE hub (the main menu's globe, the
// Recharged menu's) with the player's set, PLAY (RANKED MATCH, PRIVATE MATCH
// with a challenge's setup), PROFILE (records and friends), LEADERBOARD,
// TOURNAMENT (over the trophy room) and FRIEND LIST (the friends and the
// party, with FIND A PLAYER and a player's page); and the prompt over everything (a challenge, a set's end). They draw from a
// model the host fills each frame (the overlay's: overlay/game_overlay.h) and
// say what the player did; the host applies it.
namespace mscharged::ui
{
enum class PageId
{
    Menu,        // the Recharged menu: ONLINE, OPTIONS, QUIT RECHARGED; in a match SETTINGS, QUIT RECHARGED
    Options,     // the hub: GAMEPLAY, SETTINGS (and the game's CREDITS in the menus)
    Gameplay,    // Recharged's gameplay options, by category
    Settings,    // the display (the game's match camera first), the sound, the controllers, the rest
    Quit,        // QUIT RECHARGED: are you sure?
    Online,      // the hub: the player's set, PLAY, PROFILE, LEADERBOARD, TOURNAMENT, FRIEND LIST
    Play,        // RANKED MATCH, PRIVATE MATCH (and REMATCH <name> after a set)
    Rematch,     // the last set this game played, asked for again
    PrivateMatch, // PRIVATE MATCH: challenges to answer, the friends online and the last opponents to challenge
    Friends,     // FRIEND LIST: the friends and the party, requests, ADD FRIEND, the blocked players
    Random,      // the search for an opponent, Do not disturb
    Profile,     // the player, their title, their records and all their friends
    Player,      // one player (the page's key): challenge, party, friend, block
    Setup,       // a challenge's rules (key: the player's), or a search's ("search")
    Ranked,      // Play RANKED, the player's place this season and today
    Stadiums,    // STADIUM PREFERENCES: the stadiums liked and disliked for RANKED
    Leaderboard, // the season's and today's leaders
    Prompt,      // a question over everything: a challenge, a set's end
    Match,       // an online match's menu (the game's pause; nothing pauses): CONTINUE, FORFEIT
    Forfeit,     // forfeit the online match? (then: on the way out)
    Tournaments, // over the trophy room: the newest tournament (or the player's) and the others, to open
    Tournament,  // over the trophy room: the tournament (key: its id, empty for the player's), the next set, READY and BRACKET
    Bracket,     // the tournament's bracket (the player's pool)
    Training,    // a training match's options (the pause menu's TRAINING OPTIONS)
    FindPlayer,  // FIND A PLAYER: a name typed, the players found, each to their page
    Controller,  // the controller that plays as a player (key: the player, "0"-"3")
    Bluetooth,   // Wii Remotes over Bluetooth (Windows): Sync, search, forget
    Keys,        // the keyboard & mouse keys, by action, each to its own page
    Key,         // an action's keys (key: its kKeyActions index): each waits for a new one
    Hotkeys,     // the hotkeys of the game window: each waits for its new keys
    OwnMusic,    // OWN MUSIC: the player's songs on or off, and the song of each place in the game
    MusicSong,   // a place's song (key: its kMusicPlaces key): the game's music or one of the music folder
    Gamepad,     // a gamepad's profile (key: the gamepad, "0"-"3"): sticks, dead zones, gyro
    PadProfile,  // its own profile (key: the gamepad): rename, delete
    PadCalibration, // its sticks' centre and range (key: the gamepad)
    PadButtons,  // a gamepad's buttons (key: the gamepad), by Wii action, each to its own page
    PadAction,   // an action's gamepad inputs (key: gamepad * kPadActionGroup + action): each waits for a press
    Titles,      // the player's title on mariostrikers.gg: those they can pick
    Party,       // one of the player's party (key: "me", "guest" or a player's row): from the party bar
    Draft,       // DOMINATION DRAFT: a RANKED search and its draft, in place of the game's screen
    Live,        // WATCH LIVE: the games being played online now, to watch (the main menu's button)
    Replays,     // REPLAYS: the player's own matches, to watch again (the main menu's button)
    TuneIn,      // watch this game (key: its LiveModel::Game::key)?
    Replay,      // a match of REPLAYS (its key): WATCH, and its match stats under it
    Watching,    // WATCH OPTIONS: a watched match's sound and picture, over it
    Account,     // the player's profile made in the game, and its Discord (a console, without the launcher)
};

// The categories of Settings (also where the pause menu's Audio and Visual
// Options open it).
enum SettingsCategory
{
    kSettingsDisplay = 0,
    kSettingsSound = 1,
    kSettingsControls = 2,
    kSettingsAdvanced = 3,
};

// The search setup's key (PageId::Setup).
inline constexpr const char* kSearchKey = overlay::kOnlinePanelSearchKey;
inline constexpr const char* kCoopKey = overlay::kOnlinePanelCoopKey;

// The tournament over the trophy room: its name and event, and the
// player's next set in it.
struct TournamentModel
{
    std::string name, event;
    std::string round;    // the next set's ("Winners Round 1")
    std::string opponent; // its opponent's name, and their initials for the picture
    std::string opponent_initials;
    int games = 3; // best of (0: not known)
    bool sample = false; // made up (no tournaments to show)
    bool has_set = false;        // the player has a next set (its card shows)
    bool opponent_known = false; // its opponent is decided (READY can be pressed)
    std::string score;           // the games so far ("1 - 0"), once reported
    std::string note;            // a line above: loading, the server failing, no set left
    // The profile server's tournaments: JOIN or LEAVE shows, and the player
    // pressed READY for their set (the button then takes it back).
    bool can_join = false, can_leave = false;
    bool you_ready = false;
    // The bracket of the player's pool (or the event's first), in the
    // event's order.
    std::vector<BracketSet> bracket;
    bool ash = false; // its lower section is the ash bracket, not the losers'
};

// The tournaments over the trophy room (TOURNAMENTS): one in a big card (the
// player's own, else the newest), the others still open or running, and the
// last that ended; each opens its page (TOURNAMENT, key: `key`).
struct TournamentEntry
{
    std::string key;    // its id
    std::string name;
    std::string initials; // the big card's picture
    std::string kicker; // its state ("OPEN FOR ENTRIES")
    std::string value;  // a short fact in its row ("3 of 8", "2nd")
    std::vector<std::string> lines; // the big card's
    Tone tone = Tone::Neutral;
};
struct TournamentListModel
{
    std::string note; // loading, the server failing, none
    std::optional<TournamentEntry> featured;
    std::vector<TournamentEntry> others, past;
};

// DOMINATION DRAFT (PageId::Draft): it stands in for the game's online draft
// screen of a RANKED search and its draft, which runs undrawn (tweak patch
// 0140); its countdown stays the game's, in the corner.
struct DraftModel
{
    std::string title; // the screen's, as the game says it (DOMINATION DRAFT)
    // The players' cards as the screen has its rows: in a search the
    // player's own alone, in the draft each player's.
    std::vector<DraftCardPaint> cards;
    // A draft of more players than teams: the cards a team at a time, each
    // under its header (none: the cards alone).
    std::vector<DraftTeam> teams;
    // A search: the match's players at all its computers (0: one a
    // computer); its rows compact, as the cards.
    int players = 0;
    bool search = false, compact = false;
    // In a search: the rows still to come (the match's other players), and
    // how many of them are connecting already.
    int waiting = 0, connecting = 0;
    // What a row still to come says instead of that it is searched for (the
    // RANKED queue's opponent, on the way), and one that is connecting instead
    // of that (the two games are connected: what is still to come); empty:
    // that.
    std::string coming, meeting;
    // The running Ranked Rush the match counts for (none: none), as PLAY
    // ONLINE shows it.
    std::optional<overlay::RankedModel::Rush> rush;
};

// WATCH LIVE: the RANKED matches and tournament sets being played now.
struct LiveModel
{
    struct Game
    {
        std::string key;
        List::LiveGame row;
    };
    std::string note; // loading, none, the server failing
    std::vector<Game> games;
};

// What a replay's key begins with (REPLAYS lists its matches in a LiveModel too).
inline constexpr std::string_view kReplayKey = "replay:";
inline bool IsReplayKey(std::string_view key) { return key.substr(0, kReplayKey.size()) == kReplayKey; }

// The game's own options, as its save holds them.
struct GameValues
{
    bool known = false; // read from the game (else not shown)
    bool auto_zoom = true;
    int zoom = 0; // the camera's zoom level, 0-4
};

struct PageModel
{
    // The settings, the gameplay options, Online and Ranked (the overlay's).
    overlay::GameOverlayModel overlay;
    GameValues game;
    bool front_end = false;  // the game's menus, not a match
    // A match is played (not the title screen's demo): the Recharged menu
    // has only what a match can use.
    bool in_match = false;
    bool credits = false;    // the game's Credits can be reached (its Options or its main menu shown)
    // Where TOURNAMENT (and a tournament set's TROPHY ROOM) goes from where
    // the game is now, the same whichever way the ONLINE hub opened (the
    // globe, F1 or HOME; issue #192).
    enum class TournamentReach {
        Elsewhere, // not from here (greyed): from the main menu
        Match,     // a match runs (greyed)
        // Into the trophy room: from the game's online menu at rest straight
        // in, from the main menu at rest through the game's online screens
        // unseen.
        Go,
        // The room's pages are under the Recharged menu, or the way into the
        // room is on: back to them.
        There,
    };
    TournamentReach tournament_reach = TournamentReach::Elsewhere;
    // The host's tournament pages' models, for this frame.
    const TournamentModel* tournament = nullptr;
    const TournamentListModel* tournaments = nullptr;
    std::string bracket_picked; // the BRACKET's set whose games are listed (its id)
    // A match against another machine runs: the game's own options stay as
    // they are (changing them would change the game on one machine only).
    bool network_match = false;
    bool forfeiting = false; // the player forfeited it: on the way out
    bool set_match = false;  // the online match is a set's (a forfeit gives the set up)
    bool tournament_match = false; // a tournament set's game (a forfeit gives that game up)
    // A picture's texture (a player's Mii: "mii:own", "miidata:<record>"), 0
    // for none; the host's, for this frame.
    const std::function<ImTextureID(const std::string&)>* image = nullptr;
    // The question the prompt page asks (the host's, for this frame).
    const overlay::OverlayPrompt* prompt = nullptr;
    // DOMINATION DRAFT, while it stands in for the game's draft screen.
    DraftModel draft;
    // WATCH LIVE's games, while it or its question shows.
    LiveModel live;
    // REPLAYS' matches, while it or one of them shows, and that one's match
    // stats (the host's, for this frame).
    const LiveModel* replays = nullptr;
    const ReplayStats* replay = nullptr;
    // ACCOUNT, where the player's profile is made in the game.
    overlay::ConsoleProfileModel account;
    // A text field's A on a console: the system's keyboard types into `text`
    // (at most `max` characters); false when it was left. None: a keyboard
    // types straight into the field.
    std::function<bool(const char* title, std::string& text, std::size_t max)> type_text;
};

// What the pages keep between frames besides their lists: the challenge
// being set up.
struct PageState
{
    overlay::OnlinePanelState online;
    // FIND A PLAYER: the name as typed, the part of it looked for (empty:
    // nothing yet) and when the typing last changed it (ImGui's clock).
    struct Find
    {
        std::string typed, looked_for;
        double changed = 0.0;
    } find;
    // A gamepad's PROFILE page: the name as typed (the profile's when the
    // page opens), the frame it was last drawn in (ImGui's count) and
    // whether DELETE was pressed once.
    struct PadProfile
    {
        std::string typed;
        int drawn = -1;
        bool confirm = false;
    } pad_profile;
    // A player's page: whether BLOCK PLAYER was pressed once, for whom, and
    // the frame the page was last drawn in (ImGui's count).
    struct Block
    {
        std::int64_t player = 0;
        int drawn = -1;
        bool confirm = false;
    } block;
    // ACCOUNT: whether SIGN OUT was pressed once, and the frame the page was
    // last drawn in (ImGui's count).
    struct Account
    {
        int drawn = -1;
        bool confirm = false;
        // The name as typed so far, and the profile's it started from.
        std::string typed, typed_from;
    } account;
    // The Ranked Rush whose standings the LEADERBOARD shows (its id; 0:
    // RANKED's own board), as it was drawn last.
    std::int64_t leaderboard_rush = 0;
};

// What the player did on a page this frame.
struct PageActions
{
    std::optional<overlay::GameSettingChange> setting;
    std::optional<overlay::GameOptionChange> option;
    std::optional<bool> auto_zoom;
    std::optional<int> zoom;
    std::optional<PageId> open; // a page over this one
    std::string open_key;       // its key (a player's)
    int open_category = 0;      // its category to show first
    bool credits = false;       // the game's Credits (the front end's Options)
    bool tournament = false;    // TOURNAMENT: into the trophy room
    bool tournament_own = false; // with `tournament`: on the player's own TOURNAMENT (their set's card)
    bool tournament_ready = false; // the tournament's READY (or its take-back, when you_ready)
    bool tournament_join = false, tournament_leave = false;
    std::optional<std::string> bracket_pick;     // the BRACKET's set (its id) whose games to list
    std::optional<BracketGame> game_results;      // a game's result on the game's results screen
    overlay::OnlinePanelActions online;
    overlay::RankedActions ranked;
    overlay::ConsoleProfileAction account;
    int answer = 0;    // the prompt: 1 its first button, 2 its second
    std::optional<std::string> prompt_stadium; // the prompt's stadium row stepped: its new key
    std::optional<std::string> watch; // the live game or replay to watch (its key), in a window of its own
    bool forfeit = false; // the online match is left
    bool close = false; // the Recharged menu closes
    bool back = false;  // back a page (CANCEL)
    std::optional<PageId> back_to; // back to the nearest such page under this one (none: a page, as `back`)
    bool quit = false;  // the game ends (QUIT RECHARGED)
};

// A page's title in its header.
std::string PageTitle(PageId id, const std::string& key, const PageModel& model);
// Its categories (in a column at its left), none for a page without; in the
// player's language.
std::vector<std::string> PageCategories(PageId id, const PageModel& model);
// Whether it is shown in the wide TV (those with categories, and the long ones).
bool PageWide(PageId id);
// Whether it takes text from the keyboard (FIND A PLAYER's name, a gamepad
// profile's): Input::typed
// and erase, and its keys don't go back or switch categories.
bool PageTakesText(PageId id);
// List::TextField, or where the host has its own way to type (type_text), A
// on it: true when the text was entered.
bool TypedField(const PageModel& model, List& list, const char* label, std::string& text, const char* placeholder,
                std::size_t max);
// ACCOUNT (rui_account.cpp).
void DrawAccount(const PageModel& model, PageState& state, List& list, PageActions& actions);
// Whether its TV is as short as its items (a question, the match menu), with
// no footer: its answers are on its screen, B is the way back.
bool PageCompact(PageId id);
// Its items in `list`: those of its category `category`.
void DrawPage(PageId id, int category, const std::string& key, const PageModel& model, PageState& state, List& list,
              PageActions& actions);
} // namespace mscharged::ui
