#pragma once

// The rules of a competitive match as the game module applies them
// (charged_configure_competitive), made from a rule set of the profile
// service (platform/profile_service.h), and the names both sides use for
// captains and stadiums in reports. The game's own enums: eSkillLevel,
// eGameLimitType, eStadiumID, eTeamID.

struct ChargedCompetitiveRules
{
    unsigned tweaks; // gameplay tweak bits (GameTweak) both teams play with
    int skill;       // GameplaySettings::eSkillLevel
    int limit;       // GAME_LIMIT_TIME 0, GAME_LIMIT_GOALS 1
    int time;        // seconds
    int goals;
    int games;   // in the series
    int stadium; // eStadiumID, or -1: the host picks one, as in the game
    // The game's cheats: eEnvironmentCheat, ePlayerCheat, ePowerupCheat (0 none).
    int stadium_cheat;
    int player_cheat;
    int powerup_cheat;
    // The opponent's WFC profiles: the rules apply only to a RANKED match
    // against one of them.
    unsigned opponents[8];
    int opponent_count;
    // The set's turn (ProfileMatch::first_pick): 1 this player drafts first,
    // 0 the opponent, -1 the game's own. The player with the first pick plays
    // away: the home side wins ball contests (tweak patches 0079, 0081, 0084).
    // In a set of two parties, their parties.
    int first_pick;
    // A set of two parties (2v2) on three or four computers (ProfileMatch::
    // team; tweak patch 0131): its games, one a computer (0: a set on two
    // computers); the WFC profiles of this player's partner and of the
    // opponent's, where they play at their own computer (`opponents` are the
    // other party's leader's); whether this player leads their party. The
    // leaders draft.
    int team_games;
    unsigned partners[8];
    int partner_count;
    unsigned opponent_partners[8];
    int opponent_partner_count;
    int leader;
    // A co-op set (ProfileMatch::coop; tweak patch 0132): this player and
    // their party's partner, each at their own computer, on one team against
    // the CPU at `skill`. `opponents` are the other player's WFC profiles,
    // `leader` whether this player leads (and drafts both teams).
    int coop;
    // A set of two players against one (ProfileMatch::uneven). On two
    // computers one of them has a local player 2, so the games look for each
    // other whatever each one's player count, and start with each one's own.
    int uneven;
};

// The game's WFC login and competitive state, read by the host after a game
// frame (charged_wfc_snapshot).
struct ChargedWfcSnapshot
{
    int logged_in;         // logged in to WFC (GPCM)
    unsigned profile_id;   // the game's own WFC profile then
    char login_ticket[32]; // GPCM's login ticket (lt) of that login, NUL-terminated
    // The match set up last plays by competitive rules, and how many matches
    // did so since the game started (a new value: another match), and the
    // games of its series.
    int competitive;
    // A set's game (charged_configure_competitive_start): where its start is
    // (ChargedSetStage), and the popup that ended it (ePopupMenu, -1 none).
    int set_stage;
    int set_popup;
    unsigned competitive_setups;
    int competitive_games;
    // This machine's team in the online match: 0 home, 1 away, -1 unknown.
    // Online every machine's players have a side, so the presence snapshot's
    // human_sides has both.
    int local_side;
    // A set's game passes its menus unseen (tweak patch 0057): the host holds
    // the players' buttons meanwhile, so nobody steps into a screen they
    // cannot see. The ranked walk too.
    int set_unseen;
    // The ranked walk (charged_start_ranked): where it is (ChargedSetStage,
    // from BOOT to LOGIN; NONE once the RANKED search began or without one).
    int ranked_stage;
    // The game is in RANKED online (its search, its draft, its match; a set's
    // too), and the other machine's WFC profile in the draft, 0 none.
    int ranked_online;
    unsigned ranked_opponent;
    // This machine hosts a RANKED draft outside a set and picks the match's
    // stadium at random when it ends: the other machine's WFC profile, for
    // which the host may still give a stadium (charged_configure_ranked_stadium);
    // 0 otherwise, and once it was given.
    unsigned ranked_stadium_for;
    // RANKED searches the game left because the official rules changed while
    // they still searched (a new value: another one; tweak patch 0141).
    unsigned ranked_rules_left;
};

// How far a set's game got: booting (title, main menu), choosing the Mii and
// logging in, searching RANKED for the opponent, playing; over (back from the
// game), failed (a popup that is not harmless; set_popup says which) or left
// (the player's Back left the search).
enum ChargedSetStage
{
    CHARGED_SET_NONE,
    CHARGED_SET_BOOT,
    CHARGED_SET_MII,
    CHARGED_SET_OVERLAY,
    CHARGED_SET_LOGIN,
    CHARGED_SET_SEARCH,
    CHARGED_SET_PLAYING,
    CHARGED_SET_OVER,
    CHARGED_SET_FAILED,
    CHARGED_SET_LEFT,
};

#ifdef __cplusplus
extern "C" {
#endif
// Game module entry, before original main or between frames: this game is a
// set's, with the player's own Mii (`mii`: its 8-byte create ID; false when
// `size` is not 8).
typedef bool (*ChargedConfigureCompetitiveStartFunction)(const unsigned char* mii, unsigned size);
// Game module entry, between frames: the set is done and the host has
// finished with it; the game's popups and menus are the player's again.
typedef void (*ChargedCompetitiveEndSetFunction)(void);
// Game module entry, between frames: the player asked for a rematch after a
// set. Back in the online menu (or there now), the game leaves it for the main
// menu, where it waits for the answer; an accepted rematch goes on into
// RANKED from there, as any set that goes while the game is in its menus.
// Nothing while a set's game is on its way, or outside the online menus.
typedef void (*ChargedCompetitiveLeaveOnlineFunction)(void);
// Game module entry, between frames: the Recharged Game Menu's Play RANKED.
// The game goes by itself into a retail RANKED search against anybody, as
// a set's game does into its set's: from the title, the main menu or the
// online menu, whichever comes up next. `mii` is the Mii that plays (its
// 8-byte create ID), or null for the player to choose it on the online Mii
// menu. False while a set's game starts, or for another `size`.
typedef bool (*ChargedStartRankedFunction)(const unsigned char* mii, unsigned size);
// Game module entry, between frames: the ranked walk stops where it is; the
// screens are the player's again.
typedef void (*ChargedStopRankedFunction)(void);
// Game module entry, before original main: the player's own Mii on this
// computer, their profile's (its 8-byte create ID), which TOURNAMENT's way
// from the main menu logs in with. False for another `size`.
typedef bool (*ChargedConfigureOwnMiiFunction)(const unsigned char* mii, unsigned size);
// The party's second player at this computer (2v2): the WPAD channel of
// their controller, -1 for none (competitive_match.cpp).
typedef void (*ChargedConfigureCompetitiveGuestFunction)(int pad);
// Game module entry, between frames: the set's players' profile names
// (UTF-16, ScreenName) for its RANKED screens, this player's and the
// opponent's (null or empty: the Mii name stays); both null: none.
typedef void (*ChargedConfigureDisplayNamesFunction)(const unsigned short* own, const unsigned short* opponent);
// Game module entry, between frames: the set's sides by their players' profile
// names (UTF-16, ScreenName) for its replays' stats: this player's side's
// leader and second player, then the other side's (null or empty: none, a
// local player 2, the CPU); all null: none.
typedef void (*ChargedConfigureDisplayTeamsFunction)(const unsigned short* own_leader, const unsigned short* own_partner,
                                                     const unsigned short* other_leader,
                                                     const unsigned short* other_partner);
// Game module entry, between frames: the set's players' rank and title on
// mariostrikers.gg (UTF-16, ScreenName) and the title's colour and glow there
// (0xRRGGBB, kChargedNoTitleGlow for no glow), this player's and the
// opponent's (null or empty: none), which its RANKED screens show in place of
// RANKED's rank and record; all null: none.
constexpr unsigned kChargedNoTitleGlow = 0xFFFFFFFF;
typedef void (*ChargedConfigureDisplayStandingsFunction)(
    const unsigned short* own_rank, const unsigned short* own_title, unsigned own_title_colour, unsigned own_title_glow,
    const unsigned short* opponent_rank, const unsigned short* opponent_title, unsigned opponent_title_colour,
    unsigned opponent_title_glow);
// Game module entry, between frames: `ranked`, the standings given are
// RANKED's outside a set (this player's from the search on, the opponent's
// for WFC profile `opponent` once the draft has it; 0 none yet); else a
// set's, or none.
typedef void (*ChargedConfigureRankedOpponentFunction)(int ranked, unsigned opponent);
// Game module entry, between frames: the stadium (eStadiumID, 0 to 15) of the
// RANKED match against WFC profile `opponent` whose draft this machine hosts
// (ChargedWfcSnapshot::ranked_stadium_for), in place of its own random pick.
// False when no such draft waits for one.
typedef bool (*ChargedConfigureRankedStadiumFunction)(unsigned opponent, int stadium);
// Game module entry, between frames: the flags of the players whose standings
// were given (this player's and the opponent's), as RGBA pixels of
// kChargedDisplayFlagWidth x kChargedDisplayFlagHeight, row by row; null: no
// flag. The RANKED rows show each after the player's name.
constexpr unsigned kChargedDisplayFlagWidth = 32, kChargedDisplayFlagHeight = 24;
typedef void (*ChargedConfigureDisplayFlagsFunction)(const unsigned char* own_rgba, const unsigned char* opponent_rgba,
                                                     unsigned width, unsigned height);
// Game module entry, between frames: the Discord pictures of the set's or
// RANKED's players for its rows (tweak patch 0127), this player's and the
// opponent's, each 128 x 128 RGBA (FitRowPicture); null: none, the Mii stays.
typedef void (*ChargedConfigureDisplayPicturesFunction)(const unsigned char* own, const unsigned char* opponent);
// Game module entry, between frames: the tournament trophy (a cup persona,
// 0 to 9; -1 none) whose ceremony ends this set's game when its win ends the
// tournament: this player's win (own_wins), the opponent's (opponent_wins)
// (tweak patch 0076). Both false or -1: the usual end. The ceremony's panel
// says `title` (UTF-16, null-terminated, at most 127 units kept) over
// `own_text` or `opponent_text`, by who won (null: the game's own texts).
typedef void (*ChargedConfigureTournamentTrophyFunction)(int persona, bool own_wins, bool opponent_wins,
                                                         const unsigned short* title, const unsigned short* own_text,
                                                         const unsigned short* opponent_text);
// Game module entry, between frames: this player's side in the set's game
// about to start, 0 home or 1 away (-1: the game's own, by its draft): the
// game swaps its sides to follow it: the draft host's side decides it for
// every machine (tweak patch 0079). The set's end clears it.
typedef void (*ChargedConfigureSetSideFunction)(int side);
// A tournament set's game that goes on from one that broke off (tweak
// patch 0080): this player's team and the opponent's (eTeamID; eSidekickID
// each), their goals then, and the seconds on its clock then.
struct ChargedSetResume
{
    int own_captain;
    int own_sidekicks[3];
    int opponent_captain;
    int opponent_sidekicks[3];
    int own_score, opponent_score;
    float seconds;
};
// Game module entry, between frames: the set's next game goes on from
// `resume` (null: from the start). The game skips its draft with these
// teams; its draft host starts it from these goals and clock for both
// machines. The set's end clears it.
typedef void (*ChargedConfigureSetResumeFunction)(const ChargedSetResume* resume, unsigned size);
// Game module entry ([advanced] log_level = debug): DWC's reports of the WFC
// login, matchmaking and NAT negotiation go to the game's output (the log).
typedef void (*ChargedConfigureDwcReportFunction)(bool on);
// Game module entry: fills `snapshot` when `size` matches this build's
// struct; false otherwise.
typedef bool (*ChargedWfcSnapshotFunction)(ChargedWfcSnapshot* snapshot, unsigned size);
// Game module entry: `rules` for the next RANKED matches against the
// opponent, or null for none (retail RANKED); false when `size` is not this
// build's struct. A match keeps the rules it started with.
typedef bool (*ChargedConfigureCompetitiveFunction)(const ChargedCompetitiveRules* rules, unsigned size);
// Game module entry, between frames: the server's official rules (no
// opponents, no turn) for RANKED outside a set, and `key`, the first 31 bits
// of their hash (not 0), which a RANKED search says in matchmaking; null for
// none (RANKED stays retail). A search takes the rules there are as it
// starts, and its match keeps them. False when `size` is not this build's
// struct or the key is not above 0.
typedef bool (*ChargedConfigureRankedRulesFunction)(const ChargedCompetitiveRules* rules, unsigned size, int key);
// Game module entry, between frames: the player's ELO on mariostrikers.gg
// (below 0: none). A RANKED draft sorts the players by the one they have as
// it begins (the lower drafts first); a player without one counts 500, the
// site's ELO before a first match.
typedef bool (*ChargedConfigureRankedEloFunction)(int elo);
// The player's RANKED ticket (platform/ranked_ticket.h): the server's
// signature of their ELO, which their RANKED draft entry carries, and the
// server's key, which checks the opponent's.
struct ChargedRankedTicket
{
    unsigned char ticket[76];
    unsigned char key[32];
};
// Game module entry, between frames: the player's latest RANKED ticket, or
// null for none. False when `size` is not this build's struct.
typedef bool (*ChargedConfigureRankedTicketFunction)(const struct ChargedRankedTicket* ticket, unsigned size);
#ifdef __cplusplus
}

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mscharged::platform
{
struct MatchRules;
struct ProfileMatch;
struct ProfilePlayer;
struct RuleSet;

// The module's rules for a match against `opponent`, or nullopt with `error`
// naming a rule this build does not know (the server is newer). Without a
// turn (first_pick -1).
std::optional<ChargedCompetitiveRules> ModuleRules(const MatchRules& rules, const ProfilePlayer& opponent,
                                                   std::string* error = nullptr);
// The key a RANKED search by rules with `hash` (lowercase hex SHA-256) says
// in matchmaking (charged_configure_ranked_rules): the hash's first 31 bits,
// 1 for none of them set; 0 for a hash that isn't one.
int RankedRulesKey(std::string_view hash);
// The key a RANKED search by this build's game says (RR, 0 the game's own
// rules): the official rule set's among `sets`, when this build knows all of
// its rules and the server gave its hash, as CompetitiveHost gives the game
// module (charged_configure_ranked_rules).
int OfficialRankedKey(const std::vector<RuleSet>& sets);
// The set's turn for ChargedCompetitiveRules::first_pick: 1 the player's, 0
// the opponent's, -1 none (a tournament's set, whose bracket gives the side,
// or a server before turns).
int FirstPickOf(const ProfileMatch& match);
// A set of two parties on three or four computers (`match.team`): its games
// and the partners' WFC profiles into `module`; false for a set that has no
// such team (`module` unchanged).
bool AddTeam(ChargedCompetitiveRules& module, const ProfileMatch& match);
// A co-op set against the CPU (`match.coop`): marks `module` so, with whether
// this player leads; false for any other set (`module` unchanged).
bool AddCoop(ChargedCompetitiveRules& module, const ProfileMatch& match);
// "3 minutes, best of 3, random stadium, No Mega Strikes, Field Tilt" (the
// skill only matters against the CPU, so it isn't said).
std::string DescribeRules(const MatchRules& rules);
// What a rule offers: the server's key and the name players see, in the
// game's order (the cheats' first is "none").
struct RuleChoice
{
    const char* key;
    const char* label;
};
const std::vector<RuleChoice>& StadiumChoices(); // "random" first
const std::vector<RuleChoice>& StadiumCheatChoices();
const std::vector<RuleChoice>& PlayerCheatChoices();
const std::vector<RuleChoice>& PowerupCheatChoices();
// The CPU's skill in a co-op set: rookie, professional, superstar, legend.
const std::vector<RuleChoice>& CpuSkillChoices();
// The name players see for `key` among `choices` (the key itself for one not
// there).
std::string RuleChoiceLabel(const std::vector<RuleChoice>& choices, const std::string& key);
// The key `step` places from `key` among `choices`, round at the ends (the
// first for a key not there).
std::string StepRuleChoice(const std::vector<RuleChoice>& choices, const std::string& key, int step);
// The tweaks a set's rules may switch on (fast_terrain, no_mega_strikes, thunder_island_walls,
// mirror_match), with their names.
const std::vector<RuleChoice>& RuleTweakChoices();
// The server's names (lowercase, '_' between words): eTeamID and eStadiumID,
// empty for unknown values.
std::string CaptainKey(int team);
// The other way: a captain's eTeamID, a sidekick's eSidekickID, by their
// names; -1 for none.
int CaptainIndex(std::string_view key);
int SidekickIndex(std::string_view key);
std::string StadiumKey(int stadium);
int StadiumIndex(std::string_view key); // -1 for none
// "the_palace" as shown: "The Palace".
std::string NameLabel(std::string_view name);
// A profile name as the game's screens can show it: UTF-16 of the basic
// plane without control, private-use and invisible characters (emoji and
// other characters outside it are left out), runs of spaces as one, at most
// 32 units; empty for none (or invalid UTF-8).
std::u16string ScreenName(std::string_view name);
} // namespace mscharged::platform
#endif
