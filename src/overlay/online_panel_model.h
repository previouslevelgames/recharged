#pragma once

#include "platform/profile_service.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The online panel the game opens over its blurred picture (F1, or the Wii
// Remote's HOME button): where the player plays online. The player and the
// switch for random games, their set when there is one, the friends online
// now (and how many are offline) and the last players they played a set
// with; a player's screen to challenge them or keep them as a friend. Nobody
// else is listed: who is online or open to challenges stays private. This is
// its data, made from what the profile service answers and without any
// drawing types; online_panel.h draws it with ImGui.
namespace mscharged::overlay
{
// The colour a status line is drawn in.
enum class Tone
{
    Neutral, // muted text
    Good,    // green: free to play, a set won, ready
    Busy,    // amber: in a set or a match, waiting
    Away,    // dim: offline
    Bad,     // red: a set lost or failed
    Solo,    // yellow-orange: playing offline
    Ranked,  // bright red: in a ranked match
    Private, // strong orange: in a private match
    Party,   // blue: in a party
};

// A player's standing on mariostrikers.gg as their screen shows it: the line
// of their rank (and ELO), and their title in its look; empty for none.
struct OnlinePanelStanding
{
    std::string rank; // as a line shows it: the rank (with its placement) and the ELO
    std::string title;
    platform::MarioStrikersTitleLook title_look;
    // As the site says it, for the profile's card.
    platform::MarioStrikersStanding site;

    bool operator==(const OnlinePanelStanding&) const = default;
};

// The dot on a player's picture.
enum class Presence
{
    Free,    // online, free to play
    Busy,    // online, in a set or a match: no challenge now
    Offline, // closed (a set's opponent, the profile's friends)
};

// One player in a list.
struct OnlinePanelRow
{
    enum class Kind
    {
        Player, // a Recharged player (player_id)
        Mii,    // a player of the game's online mode, by their Mii (mii_profile)
    };
    Kind kind = Kind::Player;
    std::int64_t player_id = 0;
    std::int32_t mii_profile = 0;
    // Unique in the panel ("p<player id>", "m<Mii profile>"): the row's ImGui
    // id, and which player a player's screen shows.
    std::string key;
    std::string name;
    // The picture: the player's Discord picture (its URL), else their Mii
    // (PictureKey); empty for neither. Without a texture for it the menus
    // draw `initials` on a colour picked by `tint_seed`.
    std::string image;
    std::string initials; // the name's first character, in capitals
    std::int64_t tint_seed = 0;
    Presence presence = Presence::Free;
    // What they are doing: in one of a few words for the lists ("Main Menu",
    // "In a Ranked Match"), and in detail for their own screen ("Domination ·
    // choosing teams", "Set vs Mario · game 2 of 3"), both in the tone.
    std::string state;
    std::string status;
    Tone tone = Tone::Good;
    std::string detail;    // "@discord username", or a Mii's friend code
    bool discord = false;  // a Discord friend: Discord's logo after the name
    bool is_friend = false;
    // A friend request between the two, waiting for its answer.
    enum class Request
    {
        None,
        Sent,     // by the player: WITHDRAW REQUEST
        Received, // from them: ACCEPT or DECLINE
    };
    Request request = Request::None;
    // A Recharged player who is no friend of any kind: only friends challenge
    // each other, so their screen has no CHALLENGE, only the friend request.
    bool stranger = false;
    // The friend buttons on their screen (a request's, REMOVE FRIEND, SEND
    // FRIEND REQUEST; ADD or REMOVE FRIEND for a Mii). Discord friends have
    // none: they are friends already.
    bool can_befriend = false;
    // The player blocked them: nothing but UNBLOCK on their screen. Else
    // BLOCK PLAYER, where the server can (`can_block`).
    bool is_blocked = false;
    bool can_block = false;
    bool can_challenge = false; // to a set, by the player's rules
    // No challenge now: why ("In a set", "Finish your set first"; a Mii's
    // is about the game's online mode).
    std::string blocked;
    // Another version of the game than the player's ("EU", "US", "JP",
    // "KR"): a set with them plays by the European version.
    std::string version;
    // The flag beside the name: a country's code (overlay/flags.h),
    // empty for none.
    std::string country;
    // Their standing on mariostrikers.gg, for their screen.
    OnlinePanelStanding standing;
    // The player's party (2v2) and them: in a party of two already (with
    // someone else), in the player's own party, an invite of theirs to answer
    // or one of the player's to them waiting. Their screen's INVITE TO PARTY,
    // for friends and Discord friends, greyed with why not (`party_blocked`)
    // when it can't go now.
    bool in_party = false;
    bool party_member = false;
    bool party_invites_you = false, party_invited = false;
    bool can_party_invite = false;
    std::string party_blocked;
};

struct OnlinePanelSection
{
    enum class Id
    {
        Online,   // friends, Discord friends and Mii friends online now
        Recent,   // the last opponents of a set who aren't friends, online or not
        Friends,  // all of the friends, online first, then the requests the player sent
        Requests, // the friend requests sent to the player, the latest first
        Blocked,  // the players the player blocked, by name
        Found,    // FIND A PLAYER's players, found by name: anyone, online or not
    };
    Id id = Id::Online;
    std::string title; // "ONLINE NOW"
    std::vector<OnlinePanelRow> rows; // free first, then busy, by name
    std::string empty; // what shows without rows
    std::string hint;  // under it, smaller
    std::string aside; // at the right of its heading, quiet: "3 friends offline"
};

// The player's set (competitive series): the one still to be played, or the
// last one that ended.
struct OnlinePanelSet
{
    enum class Stage
    {
        None,       // no set (or one that ended without a result)
        Challenged, // the opponent challenges the player: accept or decline
        Waiting,    // the player's challenge, waiting for the opponent's answer
        Ready,      // accepted: both say Ready to play!
        Starting,   // both are ready: the games start
        Playing,    // the games play it
        Ended,      // finished, with a result
    };
    Stage stage = Stage::None;
    std::int64_t match = 0; // the set's id, for the actions
    OnlinePanelRow opponent;
    std::string title;  // "Mario challenges you", "Your set against Mario", "You won the set"
    std::string status; // what happens now
    Tone tone = Tone::Neutral;
    std::string rules;  // "Competitive: 3 minutes, best of 3, random stadium"
    // The games won and lost so far, of a series of `games` (best of; 0 shows no score).
    int won = 0, lost = 0, games = 0;
    // What the player can do now (OnlinePanelActions).
    bool can_accept = false, can_decline = false, can_ready = false, can_cancel = false, can_rematch = false;
    // The accept (of a rematch) or the rematch is the player's turn: they
    // pick its stadium, from `stadium` (the set's), and draft first.
    bool you_pick = false;
    std::string stadium;
    std::string watch; // who may watch it ("Anyone can watch this set."), or empty
    // The accept (of a challenge that asks to let anyone watch) or the
    // rematch says whether the player does (OnlinePanelModel::viewable):
    // ANYONE CAN WATCH under it, with this line; empty: no switch.
    std::string viewable_about;
    // A tournament set's: it goes on from the trophy room (the card's
    // TOURNAMENT goes there, to the player's tournament).
    bool trophy_room = false;
    std::string cancel_label; // "Withdraw" or "Cancel set"
};

// The picture key of a Mii's record as the server sends it (base64), empty
// for none: the host draws the head ("miidata:<base64>").
inline std::string MiiImageKey(const std::string& mii_data)
{
    return mii_data.empty() ? std::string() : "miidata:" + mii_data;
}

// A player's picture: their Discord picture (its URL) when they have one,
// else their Mii.
inline std::string PictureKey(const std::string& avatar_url, const std::string& mii_data)
{
    return !avatar_url.empty() ? avatar_url : MiiImageKey(mii_data);
}

struct OnlinePanelPlayer
{
    std::string name;
    std::string detail; // "@discord username"
    std::string image;  // as a row's (the host's "mii:own" for the player's own Mii)
    std::string initials;
    std::int64_t tint_seed = 0;
    std::string country;            // the flag beside the name, as a row's
    bool available = false;         // open to challenges
    bool can_set_available = false; // the server knows random games (1.2.1)
    OnlinePanelStanding standing;   // as a row's
};

// What a challenge can start from: one of the server's rule sets or one of
// the player's own presets (the launcher's Match rules page).
struct OnlinePanelPreset
{
    std::string name;
    platform::MatchRules rules;
    std::int64_t rule_set = 0; // the server's rule set's id; 0 for the player's own
    bool official = false;     // the server's official rules for RANKED
};

// The player's search for a random opponent, as their card shows it.
struct OnlinePanelSearch
{
    bool active = false;
    std::string rules; // the rules' name
    int seconds = 0;   // how long it searches
    int asked = 0;     // players asked so far
};

// Online play waits for an update (enforced updates, launcher/online_gate.h):
// an official release that is not the newest one or could not check, or
// whose check still runs. Nothing goes online from this game then: no
// challenge, search, accept, Ready, rematch or the game's own online;
// declining and withdrawing stay.
enum class UpdateLock
{
    None,
    Checking,
    Outdated,
    Unchecked,
};

// What the player asked for from this game and waits for (a rematch, a
// challenge or a search; CompetitiveHost::PendingRequest): QUICK PLAY shows
// it on top with its cancel, as the box in the corner does over the game.
struct OnlinePanelRequest
{
    bool waiting = false;
    bool search = false;
    std::string kicker; // "CHALLENGE SENT"
    std::string status; // "Waiting for Mario's answer · 42 s"
    OnlinePanelRow opponent; // a rematch's or challenge's (none for a search)
};

// The last set this game played with a result (not a tournament's): QUICK
// PLAY offers REMATCH <name>, which opens its page.
struct OnlinePanelRematch
{
    bool shown = false;
    std::int64_t match = 0; // the set played again
    OnlinePanelRow opponent;
    std::string title;  // "You won the set"
    std::string status; // "Against Mario"
    std::string rules;  // "Competitive: 3 minutes, best of 3, random stadium"
    Tone tone = Tone::Neutral;
    int won = 0, lost = 0, games = 0;
    // The rematch is the player's turn: they pick its stadium, from
    // `stadium` (the set's), and draft first.
    bool you_pick = false;
    std::string stadium;
    std::string viewable_about; // as OnlinePanelSet's
    bool can = true;     // it can be asked now
    std::string blocked; // else why not
};

// The player's party for 2v2: two players who play on one team, an online
// friend or a second player at this computer (a local "P2", who needs no
// profile). The one who made it leads (a crown): only they start matches.
struct OnlinePanelParty
{
    // The server knows parties (the 2v2 servers); else nothing of this shows.
    bool known = false;
    struct Member
    {
        OnlinePanelRow row; // the member as a row ("me" for the player, "guest" for P2)
        bool you = false;
        bool guest = false;
        bool leader = false;
    };
    // The player first, then their partner or P2; only the player without a party.
    std::vector<Member> members;
    bool full() const { return members.size() >= 2; }
    bool you_lead = true; // the player leads (or has no party)
    bool guest = false;   // P2 plays at this computer
    // Holding + on a second controller makes P2 join now; else why not
    // ("Not with an online friend in your party"), empty when the bar shows
    // no free slot at all.
    bool can_guest = false;
    std::string guest_blocked;
    // Party invites to the player, waiting for ACCEPT or DECLINE (the
    // latest first), and the player's own still waiting.
    std::vector<OnlinePanelRow> invites;
    std::vector<OnlinePanelRow> invites_sent;
    // A match starts from here: by the leader, as a 2v2 when the party has
    // two; else why not ("The leader starts matches").
    bool two_vs_two = false;
    std::string start_blocked;
    // CO-OP VS CPU (servers from 1.3.31): the party with an online partner
    // plays a set together against the CPU. `coop` shows it, its leader
    // starts it (`can_coop`), else why not (`coop_blocked`).
    bool coop = false;
    bool can_coop = false;
    std::string coop_blocked;
    std::string coop_partner; // their name
};

struct OnlinePanelModel
{
    OnlinePanelPlayer me;
    // Online play waits for an update: the ONLINE hub says why
    // (UpdateLockNote), and its WII ONLINE stays closed.
    UpdateLock update_lock = UpdateLock::None;
    OnlinePanelSet set;
    // A line over the lists while nobody can be challenged from this game.
    std::string note;
    std::vector<OnlinePanelSection> sections;
    // The friends and Discord friends with Recharged who are offline (the
    // online section's aside says so; none while the lists load).
    int friends_offline = 0;
    // The friend requests waiting for the player's answer: the menus' ONLINE
    // and FRIEND LIST say how many.
    int friend_requests = 0;
    // What a challenge can start from (the server's rule sets, then the
    // player's presets) and the one its setup opens with: the last one used.
    std::vector<OnlinePanelPreset> presets;
    int chosen_preset = 0;
    // The player lets anyone watch their friends' sets, live and as replays
    // ([online] challenge_viewable; ANYONE CAN WATCH wherever a challenge
    // goes out or is answered). None from a server that knows no such sets.
    std::optional<bool> viewable;
    // Searching for a random opponent, or whether the player can start.
    OnlinePanelSearch search;
    bool can_search = false;
    // Why not, where the reason is not the party's or a set's.
    std::string search_blocked;
    // How many others are open to challenges or search; none while the lists
    // load or from a server that doesn't say.
    std::optional<int> available_count;
    // For the footer: what the player should know (an action the server
    // refused, the server out of reach).
    std::string message;
    Tone message_tone = Tone::Neutral;
    // No player profile: the tab says what one brings and where to make it.
    bool signed_out = false;
    // The player's records for their profile (the host's, while it shows);
    // `stats_missing` for a server without them.
    std::optional<platform::PlayerStats> stats;
    bool stats_missing = false;
    // The titles the player can pick on mariostrikers.gg (the host's, while
    // TITLE shows), why the last ask or pick failed (the server's code), and
    // a pick on its way.
    std::optional<platform::MarioStrikersTitles> titles;
    std::string titles_error;
    bool title_picking = false;
    // The host's: what the player waits for, and the set to play again.
    OnlinePanelRequest request;
    OnlinePanelRematch rematch;
    // The player's party (2v2).
    OnlinePanelParty party;
};

// What the game knows besides the server's lists and set.
struct OnlinePanelContext
{
    // The signed-in player (GET /api/v1/me; at least the name): name, Discord
    // username, avatar and whether they are open to challenges.
    platform::ProfilePlayer me;
    // The game this computer plays ("R4QE", ...): players of another version
    // carry its tag. Empty: not known.
    std::string game;
    // Recharged players who are the player's Discord friends, as POST
    // /api/v1/players/discord answers: those online join the friends, with
    // Discord's logo. The game has no Discord Social SDK: whatever list of
    // them the server gives it.
    std::vector<platform::ProfilePlayer> discord_friends;
    // The running set's games as this game counted them
    // (CompetitiveHost::CurrentSet); without it the server's report counts.
    struct Score
    {
        int won = 0, lost = 0;
    };
    std::optional<Score> score;
    // This game plays a match (or a set's game): nobody can be challenged from it now.
    bool in_match = false;
    // Online play waits for an update (UpdateLock).
    UpdateLock update_lock = UpdateLock::None;
    // There are rules to challenge by (the server has a rule set).
    bool can_challenge = true;
    // The server's rule sets and the player's own presets (the launcher's
    // Match rules page), and the one a challenge's setup opens with
    // ([online] challenge_rules, its name; empty or unknown: the first).
    std::vector<platform::RuleSet> rule_sets;
    std::vector<OnlinePanelPreset> my_presets;
    // The built-in presets (Retail ranked): always first, as
    // they are; a server's rule set of the same name gives its id when its
    // rules are the same, and doesn't show itself.
    std::vector<OnlinePanelPreset> built_in_presets;
    std::string chosen_rules;
    // OnlinePanelModel::viewable: the player's setting, on a server from 1.3.49.
    std::optional<bool> viewable;
    // The server knows searches for a random opponent (1.2.4), the player's
    // search and how long it runs.
    bool searches = false;
    std::optional<platform::ProfileSearch> search;
    int search_seconds = 0;
    // The server knows random games (1.2.1): the switch in the panel.
    bool random_games = true;
    // The lists haven't come yet: they say "Loading...".
    bool loading = false;
    // FIND A PLAYER: the name it looks for (empty: nothing yet),
    // the players found by it once the answer is for that name
    // (`found_answered`), and a server that can't find players (before 1.3.8).
    std::string find_name;
    std::vector<platform::ProfilePlayer> found;
    bool found_answered = false;
    bool found_missing = false;
    // For the footer (the feed's notice or error); `error` draws it in red.
    std::string message;
    bool error = false;
    // No player profile on this computer (the launcher's Player profile
    // page makes one): nothing but what one brings.
    bool signed_out = false;
    // The player's party as the server has it (none: a server without
    // parties), and P2 at this computer as the host has them (its hold of +
    // may run ahead of the server's answer).
    std::optional<platform::ProfileParty> party;
    bool guest_here = false;
    // The server takes party invites between Discord friends (1.3.42).
    bool discord_party = true;
};

// The panel's data from the lobby's lists (ProfileService::Players()) and the
// player's set (ProfileService::CurrentMatch()).
OnlinePanelModel MakeOnlinePanelModel(const platform::PlayerLists& lists,
                                      const std::optional<platform::ProfileMatch>& match,
                                      const OnlinePanelContext& context);

// Why online play waits for an update, in a few words (a row's, a button's;
// "Update Recharged first"), and as the lists' note; empty without the lock.
std::string UpdateLockReason(UpdateLock lock);
std::string UpdateLockNote(UpdateLock lock);

// What waits for the player in the panel: a challenge to answer, their Ready
// to give for a set. The overlay's Online tab shows it as a badge.
int OnlinePanelWaiting(const OnlinePanelModel& model);

// The row of `key` in the lists (or the set's opponent), for a player's screen; null when gone.
const OnlinePanelRow* FindRow(const OnlinePanelModel& model, const std::string& key);

// A name's first character in capitals (a whole UTF-8 character), "?" for none.
std::string Initials(const std::string& name);

// What the corner's box tells about friends while the menus are closed: the
// player's friend requests accepted since this game started, then the friend
// requests waiting for the player's answer, until FRIEND LIST shows them.
// Fed each answer of the lists as it comes (ProfileService::Players()).
class FriendNews
{
public:
    // A new answer of the lists. The first one brings only the requests
    // waiting: what was accepted before it is not known.
    void Update(const platform::PlayerLists& lists);
    // FRIEND LIST showed (it lists them all): the news so far is seen; a
    // request that comes later, or one sent again, is news again.
    void Seen();

    struct Box
    {
        bool accepted = false; // requests of the player's accepted; else requests to answer
        std::string title, text;
        bool operator==(const Box&) const = default;
    };
    // None without news.
    std::optional<Box> Shown() const;

private:
    struct Name
    {
        std::int64_t id = 0;
        std::string name;
    };
    bool answered_ = false;
    std::vector<std::int64_t> sent_; // the player's requests in the last answer
    std::vector<std::int64_t> seen_; // requests waiting that FRIEND LIST showed
    std::vector<Name> waiting_;      // requests waiting, not seen; the latest first
    std::vector<Name> accepted_;     // the player's requests accepted, not seen; the first first
};
} // namespace mscharged::overlay
