#pragma once

#include "platform/stadium_preferences.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mscharged::platform
{
class HttpCancel;

// The profile service of a Recharged WFC server (recharged-wfc-srv,
// docs/profiles.md): players who signed in with Discord, the friend codes
// their games proved theirs, the rule sets the server's admins keep, and test
// matches between two players. The launcher signs in and arranges matches;
// the game reports its login, readiness and results. Every call blocks.

// A server address as typed ("https://wfc.example.com", a trailing slash
// allowed) in its canonical form, or nullopt with `error` saying what is
// wrong. http:// is accepted only for this computer or a private network
// (a test server), as the token would otherwise cross the internet readable.
std::optional<std::string> ProfileServerAddress(std::string_view text, std::string* error = nullptr);

struct WfcProfile
{
    std::int64_t profile_id = 0;
    std::string game; // R4QE or R4QP
    std::string friend_code;
    std::string mii;
};

// A listed player's set still to be played, or playing (the lists' `set`,
// servers from 1.2.12 on).
struct ListedSet
{
    std::string stage;       // "invited", "open", "go" or "playing" (ProfileMatch::stage)
    bool challenger = false; // they sent the challenge
    std::string opponent;    // the opponent's name
    int games = 1;           // the games of its series
    int game = 0;            // the game their game plays, or last played; 0 when it doesn't say
};

// A season reward level on mariostrikers.gg (servers from 1.3.28): `number`
// 0 ("Unranked") during the placement matches, then 1 (Bronze) to 7
// (Strikers Titan), with the `wins` of the `required` ones it asks for.
struct MarioStrikersSeasonReward
{
    std::int64_t number = 0;
    std::string name;
    std::int64_t wins = 0, required = 0;

    bool operator==(const MarioStrikersSeasonReward&) const = default;
};

// A player's standing on mariostrikers.gg, the community's site for MSC's
// rated play (servers from 1.3.8): their rank of the season and the title
// they chose there (MSC's titles only). Discord players with a profile there only; empty
// otherwise.
struct MarioStrikersStanding
{
    std::string rank; // "Silver II"; "Unranked" before their placement matches
    std::string tier; // the rank's, "Silver"
    std::optional<std::int64_t> elo;
    // The placement matches played of those a rank needs (servers from
    // 1.3.9); 0 needed once they are played.
    std::int64_t placement_played = 0, placement_required = 0;
    std::optional<MarioStrikersSeasonReward> season_reward;
    std::string title;       // in capitals, "TOURNAMENT WINNER"
    std::string title_style; // its look on the site: "free", "season", "special", ...

    bool Empty() const { return rank.empty() && title.empty(); }
    bool operator==(const MarioStrikersStanding&) const = default;
    // The rank as shown: with the placement matches while they are played,
    // "Unranked (1/5)".
    std::string RankShown() const;
};

// Whoever a WFC profile plays for, as RANKED's rows show them
// (ProfileService::WfcStanding).
struct WfcPlayer
{
    // Their standing on mariostrikers.gg: none without one, and until the
    // server's site answered.
    std::optional<MarioStrikersStanding> standing;
    std::string country;    // their flag (CountryCode); empty for none (and servers before 1.3.24)
    std::string avatar_url; // their Discord picture; empty without Discord
    std::string name;       // their Discord username; empty without Discord (and servers before 1.3.28)
};

// A RANKED ticket (servers from 1.3.17): the server's signature of the
// player's own ELO, which their RANKED draft entry carries
// (platform/ranked_ticket.h), and the server's key that checks it.
struct SignedRankedTicket
{
    std::string ticket; // kRankedTicketBytes
    std::string key;    // kRankedTicketKeyBytes
};

// One of the signed-in player's own WFC profiles: their standing, and the
// RANKED ticket of their ELO. A server from 1.3.20 gives no ticket to a
// Discord player mariostrikers.gg has no profile for, which would not rate
// their RANKED ("ranked_blocked": "mariostrikers_profile").
struct OwnStanding
{
    std::optional<MarioStrikersStanding> standing;
    std::optional<SignedRankedTicket> ticket;
    bool needs_site_profile = false;
    // Their Discord picture (URL); empty without Discord, and from servers
    // that don't send it.
    std::string avatar_url;
};

// How mariostrikers.gg shows a title of a look (title_style): its colour and
// the glow about it (0xRRGGBB; no glow for none), as the site's
// player-popup.css. An unknown look is the plain one, grey.
// The titles a Discord player can pick on mariostrikers.gg in Recharged
// (servers from 1.3.28): MSC's, the Free Titles and those they won, in the
// site's order.
struct MarioStrikersTitle
{
    std::string code;        // what PickTitle sends
    std::string title;       // in capitals
    std::string title_style; // its look (TitleLookOf)

    bool operator==(const MarioStrikersTitle&) const = default;
};
struct MarioStrikersTitles
{
    std::string selected; // the code of the title shown; empty for none
    // While a moderator's title of shame keeps the player from picking (ISO
    // 8601, UTC); empty otherwise.
    std::string locked_until;
    std::vector<MarioStrikersTitle> titles;
};

// A player's XP on mariostrikers.gg (servers from 1.3.50): a level that their
// RANKED matches raise and no season takes back. The site counts it and says
// what a level takes; nobody gets another player's.
struct MarioStrikersXp
{
    std::int64_t level = 0;
    std::int64_t in_level = 0;             // of this level so far
    std::optional<std::int64_t> for_level; // what the level takes; none at the highest one
    // Today's RANKED matches: whether the next one also gives the day's bonus,
    // and how many more give double.
    bool daily_bonus = false;
    std::int64_t boosted_left = 0;

    bool operator==(const MarioStrikersXp&) const = default;
};
// What a RANKED match gave them.
struct MarioStrikersMatchXp
{
    std::string status; // "pending" (still to come), "awarded" or "none"
    std::int64_t gained = 0;
    // What it is made up of; `reduction` takes away (0 or below).
    std::int64_t match = 0, goals = 0, win = 0, boost = 0, reduction = 0, daily_bonus = 0;
    std::vector<std::string> reduced_by; // why: "same_opponent", "quick_match"
    std::string reason;                  // why it gave none: "forfeit", "too_short", "not_counted"
    std::int64_t level_before = 0, level_after = 0;
    std::optional<MarioStrikersTitle> title; // the one it unlocked

    bool Pending() const { return status == "pending"; }
    bool LevelUp() const { return level_after > level_before; }
    bool operator==(const MarioStrikersMatchXp&) const = default;
};
struct MarioStrikersXpAnswer
{
    std::optional<MarioStrikersXp> xp;         // none: nothing about XP is to be shown
    std::optional<MarioStrikersMatchXp> match; // of the match asked about; none: it gives none

    bool operator==(const MarioStrikersXpAnswer&) const = default;
};

struct MarioStrikersTitleLook
{
    std::uint32_t colour = 0xB6B6B6;
    std::optional<std::uint32_t> glow;

    bool operator==(const MarioStrikersTitleLook&) const = default;
};
MarioStrikersTitleLook TitleLookOf(std::string_view style);

struct ProfilePlayer
{
    std::int64_t id = 0;
    std::string name;    // as shown: the Discord display name at the last sign-in
    std::string discord; // the Discord username others challenge
    std::string avatar_url;
    // Their Mii (its 74-byte record, base64) for their picture in the game's
    // menus: of the WFC profile they played with last (servers from 1.2.22);
    // empty when their game never sent one.
    std::string mii_data;
    bool test = false; // a test server's player, signed in by name
    // How they signed in: "discord", "mii" (with a Mii's name, no Discord)
    // or "test"; empty from servers before Mii accounts (then Discord, or
    // test when `test`). MiiAccount() tells.
    std::string account;
    // A Mii player's friend code, once their game logged in to WFC (also in
    // `wfc`); empty otherwise.
    std::string friend_code;
    std::vector<WfcProfile> wfc; // the latest first
    // GET /api/v1/me only: the Discord account id (digits; empty for test
    // players), which never changes: the player's Mii is made from it.
    std::string discord_id;
    // In the lobby's lists: Recharged is open, and a set to play; when they
    // last had it open (Unix seconds); the player keeps them as a friend.
    bool online = false, busy = false;
    // While online, what their Recharged is doing: "launcher", "game" (the
    // game, outside a match) or "match" (a match in the game: nobody can
    // challenge them); empty from servers before 1.2.0.
    std::string activity;
    // In a match, its kind (MatchKindOf); empty from older games and from
    // servers before 1.2.5.
    std::string match_kind;
    // While online: the game their Recharged plays ("R4QE", "R4QP", ...),
    // when it says (servers from 1.2.8 on).
    std::string game;
    // The flag beside their name: a country's code (CountryCode), empty for
    // none (servers from 1.2.11 on).
    std::string country;
    // While online, outside a match: the screens their game shows (ScreenOf);
    // empty from older games and servers.
    std::string screen;
    // While online: they search for a random opponent, and their set to play
    // or playing (servers from 1.2.12 on).
    bool searching = false;
    std::optional<ListedSet> set;
    // GET /api/v1/me only: the country the server finds from where the
    // player connects (empty when unknown), and their choice for the flag:
    // "auto" (that one), "none" or a country's code.
    std::string country_detected, country_choice;
    std::optional<std::int64_t> last_online;
    // The two are friends: each keeps the other (servers from 1.3.12; before,
    // the player kept them).
    bool is_friend = false;
    // A friend request between the two, waiting for its answer: "sent" by the
    // player, "received" from them, empty for none (servers from 1.3.12).
    std::string request;
    // Both keep each other as friends: they can write each other; their
    // messages not read yet. With chat, discord_id is theirs (empty for test
    // players).
    bool chat = false;
    // GET /api/v1/me only: available for random games (servers from 1.2.1).
    bool available = false;
    // In the lists: they take no challenge from the player now (servers from
    // 1.3.3): from 1.3.12, only friends challenge each other; before, a
    // player on Do not disturb took challenges from their friends only. A
    // Discord friend's goes through anyway (ChallengePlayer).
    bool do_not_disturb = false;
    // In the lists: they have a full party (a partner, or a local player 2):
    // nobody can join it (servers with parties).
    bool party = false;
    int unread = 0;
    MarioStrikersStanding mariostrikers;

    bool MiiAccount() const { return account == "mii"; }
};

// A message between two friends (GET /api/v1/chat/<id>).
struct ChatMessage
{
    std::int64_t id = 0;
    bool mine = false; // sent by this player
    std::string body;
    std::int64_t sent_at = 0; // Unix seconds
};

struct ChatPage
{
    std::vector<ChatMessage> messages; // oldest first
    bool can_send = false;
};

// The game's RANKED leaderboards (GET /api/v1/leaderboard, servers from
// 1.2.1): a row of a board, as the game ranks it (equal points share a rank).
struct LeaderboardEntry
{
    int rank = 0;
    std::string mii;    // the Mii's name in the game's record
    std::string player; // the Recharged player whose profile it is, if a launcher proved it
    std::optional<int> wins, losses;
    int points = 0;
    int region = 0; // 1 JP, 2 US, 4 EU, 8 KR
    bool you = false;
};

// One board of the current season (or day): its days, everyone on it, the
// leaders, and the player's own best row.
struct LeaderboardBoard
{
    std::string first_day, last_day; // YYYY-MM-DD
    int players = 0;
    std::vector<LeaderboardEntry> top;
    std::optional<LeaderboardEntry> you;
};

// A player on mariostrikers.gg's MSC 1v1 ladder of the season (servers from
// 1.3.9 with a mariostrikers.gg key): their place, name there, rank (and its
// tier, for its colour), ELO and record this season.
struct LadderRow
{
    int position = 0;
    std::string name, rank, tier;
    int elo = 0, wins = 0, losses = 0;
    bool you = false;
};

// That ladder, whole: players without a rank yet are not on it. `season` is
// empty between two seasons.
struct Ladder
{
    std::string season, ends_at; // its name; its end, RFC 3339
    int players = 0;
    std::vector<LadderRow> rows;

    const LadderRow* You() const
    {
        for (const auto& row : rows)
            if (row.you) return &row;
        return nullptr;
    }
};

struct Leaderboard
{
    LeaderboardBoard season, daily;
    // mariostrikers.gg's ladder, which the menus show instead of the boards;
    // none on a server without it.
    std::optional<Ladder> mariostrikers;
};

// A Ranked Rush (GET /api/v1/rushes/current, servers from 1.3.37): a span of
// time in which RANKED makes a standings table of its own. A player's row:
// their place (0 while the standings aren't published; shared by those level
// on wins and losses), id (0 for one deleted since), name, wins and losses.
struct RushRow
{
    int place = 0;
    std::int64_t player_id = 0;
    std::string name;
    int wins = 0, losses = 0;
};

// The Rush to show: `stage` scheduled (to start), running, settling (ended,
// its last matches still played) or finished. Times are Unix seconds, `now`
// the server's clock then; `rule_set` its own rules' name, empty for the
// official ones. Its first places, how many have a row, and the player's own:
// until an admin published its standings, servers from 1.3.38 give the
// player's own row alone, without its place.
struct RankedRush
{
    std::int64_t id = 0;
    std::string name, stage, rule_set;
    std::int64_t starts_at = 0, ends_at = 0, now = 0;
    bool published = true;
    std::vector<RushRow> standings;
    int players = 0;
    std::optional<RushRow> me;
};

// A player of the game's own online mode without a Recharged launcher, by
// their Mii (servers from 1.2.1): never a friend code.
struct MiiProfile
{
    std::int32_t profile_id = 0;
    std::string mii;  // the Mii name of its last login
    std::string game; // R4QE, R4QP, R4QJ or R4QK
    std::string friend_code; // as the game shows it, "0868-9934-5920"
    bool online = false;
    std::string status; // online: menu, matchmaking or match
    // Matchmaking or in a match: "ranked" or "friends" (servers from 1.2.5).
    std::string match_kind;
    std::optional<std::int64_t> last_online; // the last login (Unix seconds)
    bool is_friend = false;
    std::string mii_data; // its Mii's record (base64) when its player's Recharged sent it (servers from 1.2.22)
    // The Recharged player whose profile it is (a Mii or Discord player), 0
    // for none or an older server; while that player's Recharged is open,
    // what it does ("launcher", "game", "match"). Servers from 1.2.22.
    std::int64_t player_id = 0;
    std::string player_activity;
};

// The signed-in player's records (GET /api/v1/me/stats, servers from 1.2.22)
// from the matches their games reported, over all their WFC profiles: by
// mode ("ranked", "friends"), all time, this RANKED season and today (UTC).
struct StatsRecord
{
    int series_played = 0, series_won = 0, series_lost = 0, series_drawn = 0;
    int games_played = 0, games_won = 0, games_lost = 0, games_drawn = 0, goals_for = 0, goals_against = 0;
};

struct ModeStats
{
    std::string mode;
    StatsRecord all, season, today;
};

struct PlayerStats
{
    std::string today, season_first_day, season_last_day; // YYYY-MM-DD
    std::vector<ModeStats> modes;
    // The mode's records, or null when the server has none for it.
    const ModeStats* Mode(std::string_view mode) const
    {
        for (const auto& stats : modes)
            if (stats.mode == mode) return &stats;
        return nullptr;
    }
};

// The lobby's lists (GET /api/v1/players).
// The players the server tells the player about: nobody else is named (who
// is online, or open to challenges, stays private; a search finds an
// opponent on the server).
struct PlayerLists
{
    // The last players a set was played with, each once, the latest first.
    std::vector<ProfilePlayer> recent;
    // The player's friends: online first, by name, then the last online first.
    std::vector<ProfilePlayer> friends;
    // Friend requests waiting for an answer, the latest first: sent to the
    // player, and sent by them (servers from 1.3.12).
    std::vector<ProfilePlayer> requests, requests_sent;
    // The players the player blocked, by name; none from a server that can't
    // block (before 1.3.41).
    std::optional<std::vector<ProfilePlayer>> blocked;
    // The Mii profiles the player keeps as friends (servers from 1.2.1).
    std::vector<MiiProfile> mii_friends;
    // How many others are open to challenges or search (servers from 1.3.3;
    // from older ones, the size of the list of them they sent).
    std::optional<int> available_count;
};

// A party of two (GET /api/v1/party, servers with parties): the player and a
// friend, or the player with a local player 2 (who held + on a second
// controller: `guest`), one team in 2v2. Its leader (the one who invited)
// starts its matches; a kick or a leave ends it for both, and so does a
// member who goes offline.
struct PartyInvite
{
    ProfilePlayer player; // who invites the player, or whom they invited
    int expires_in = 0;   // seconds until it ends unanswered
};
struct ProfileParty
{
    std::int64_t id = 0;     // 0: no party of two
    std::int64_t leader = 0; // the leader's player id (the player's own without a party)
    // The party's two members, the leader first; empty without a party of two.
    std::vector<ProfilePlayer> members;
    bool guest = false; // the player has a local player 2
    // Invites to the player and those the player sent, the latest first.
    std::vector<PartyInvite> invites, invites_sent;
    // The player's party ended since: by whom and why ("left", "kicked",
    // "offline"), when (Unix seconds); the server says so for two minutes.
    struct Ended
    {
        ProfilePlayer by;
        std::string why;
        std::int64_t at = 0;
    };
    std::optional<Ended> ended;

    bool InParty() const { return id != 0 || guest; }
};

// When a player last had Recharged open, for the friends list: "Last online 5
// minutes ago", "... yesterday", "... on 3 October"; `now` and `when` in Unix
// seconds.
std::string DescribeLastOnline(std::int64_t now, std::optional<std::int64_t> when);

// When a chat message was sent, in local time and the player's language:
// "14:05" today, "Yesterday 14:05", "3 October, 14:05", or with the year when
// it was another.
std::string DescribeChatTime(std::int64_t now, std::int64_t when);

// The rules a match is played by (docs/profiles.md, "Rules").
struct MatchRules
{
    std::vector<std::string> tweaks; // fast_terrain, no_mega_strikes, thunder_island_walls, mirror_match
    std::string skill;               // training, rookie, professional, superstar, legend
    std::string limit;               // time or goals
    int time = 0;                    // seconds
    int goals = 0;
    int games = 0;       // in the series: 1, 3, 5 or 7
    std::string stadium; // random, or a stadium's name
    // The game's cheats, by the names its settings screen shows ("none",
    // "field_tilt", "shells"...): the stadium's, the players' and the
    // power-ups'. Servers before 1.2.3 send none.
    std::string stadium_cheat = "none";
    std::string player_cheat = "none";
    std::string powerup_cheat = "none";
    bool operator==(const MatchRules&) const = default;
};
// The rules as the server reads them (docs/profiles.md, "Rules").
std::string RulesJson(const MatchRules& rules);

struct RuleSet
{
    std::int64_t id = 0;
    std::string name;
    MatchRules rules;
    std::string hash;
    // RANKED outside a set plays by it (servers from 1.3.9; at most one is).
    bool official = false;
};

// The player's search for a random opponent (docs/profiles.md, "Random
// opponents"): the rules' name and the rules, when it started (Unix seconds)
// and how many players it asked.
struct ProfileSearch
{
    std::string rule_set;
    MatchRules rules;
    std::int64_t since = 0;
    int asked = 0;
};

// The player's place in the RANKED queue (servers from 1.3.43): they wait
// for a RANKED opponent while doing something else, and the server puts the
// two who waited longest together in an offer both accept.
struct RankedQueueEntry
{
    std::int64_t since = 0; // when they joined (Unix seconds)
    std::string via;        // "game", "launcher" or "notice"
    std::string state;      // "waiting", "offered" (accept?) or "going" (both accepted)
    // The offer, while there is one: seconds left to answer it (offered) or
    // for the games to meet in RANKED (going), and who accepted it.
    bool offer = false;
    int expires_in = 0;
    bool accepted = false, opponent_accepted = false;
    // The player still waits and is asked whether they stay, until they join
    // again, leave or have the next offer: "already_gone" (a join with
    // "notice": whoever waited had left or found another match),
    // "opponent_gone" (the last offer's opponent declined, did not answer,
    // left or never reached RANKED), "turned_down" (the player turned the
    // match down on the way there) or "no_connection" (their games found no
    // connection, or lost it before the match); empty for none.
    std::string notice;
};

// Who waited already (`since`) when a player last said NOT NOW to an offer or
// left the queue (`refused`) isn't news to them for five minutes: neither the
// game nor the launcher tells them that someone waits.
inline bool RankedQueueWaiterRefused(std::chrono::steady_clock::time_point since,
                                     std::chrono::steady_clock::time_point refused,
                                     std::chrono::steady_clock::time_point now)
{
    return since < refused && now - refused < std::chrono::minutes(5);
}

// The server's answer to a game that is ready for the queue's offer.
struct RankedQueuePairing
{
    bool paired = false;            // the opponent's game is ready too
    unsigned opponent_profile = 0;  // and its WFC profile (0: not said)
};

// How the player's last stay in the RANKED queue ended, told for a minute:
// "played", "left", "declined", "unanswered", "gone" or "not_arrived"; what
// they left for (empty: nothing said).
struct RankedQueueEnded
{
    std::string outcome, left_for;
    int secs_ago = 0;
};

// The RANKED queue as the server tells it: the player's place, their last
// stay's end, and how many others wait (and since when the longest does).
struct RankedQueueStatus
{
    bool known = false; // the server has the queue (it said where the player stands)
    std::optional<RankedQueueEntry> entry;
    std::optional<RankedQueueEnded> ended;
    int others_waiting = 0;
    std::int64_t others_since = 0;
    // Others in the game's own RANKED search whom this program's game would
    // meet there (servers from 1.3.44, when its requests say how the game
    // would search: SetRankedSearch), and since when the longest of them
    // searches.
    int others_searching = 0;
    std::int64_t searching_since = 0;
};

// What the game's results screen shows of a team in one game besides its
// goals: shots on goal, Skillshots tried, hits, steals, Mega Strikes tried
// and scored, and the hundredths of a second it had the ball (servers from
// 1.3.16 keep them).
struct GameTeamStats
{
    int shots_on_goal = 0, skillshots = 0, hits = 0, steals = 0, mega_strikes = 0, mega_strike_goals = 0;
    int possession = 0;
};

// One game of a series, as one side saw it.
struct MatchGame
{
    int my_score = 0;
    int opponent_score = 0;
    std::string my_captain;
    std::string opponent_captain;
    std::string stadium;
    // The game broke off at this score (a lost connection, or out of sync):
    // the series' last game, with how much of its clock went (0 to 1). The
    // server counts it once a third was played (servers from 1.2.8 on).
    bool interrupted = false;
    float played = 0.0f;
    // Both teams' stats as the game counted them, or neither (the game's
    // record was missed).
    std::optional<GameTeamStats> my_stats, opponent_stats;
};

// A match as one of its players sees it.
// The tournament set a match plays (servers with tournaments; id 0: none).
// A tournament set's game that broke off, which the next goes on from: the
// stadium, the seconds on its clock, whether the player was at home, and
// each team as it was (captain, three sidekicks, goals).
struct TournamentResume
{
    std::string stadium;
    int seconds = 0;
    bool you_home = false;
    struct Team
    {
        std::string captain;
        std::vector<std::string> sidekicks;
        int score = 0;
    } you, opponent;
};

struct MatchTournament
{
    std::int64_t id = 0, set = 0;
    std::string name;
    std::string side; // winners, losers, grand_final, grand_final_reset or ash
    int round = 0;
    int games = 0;          // the set's best of
    int won = 0, lost = 0;  // the set's games won so far: the player's, the opponent's
    std::string state;      // the set's (TournamentSet::state)
    std::string winner;     // the set's once finished: "you" or "opponent"
    std::string home;       // who is at home in the set's next game: "you" or "opponent"
    std::optional<TournamentResume> resume; // the set's next game goes on from one that broke off
};

struct ProfileMatch
{
    std::int64_t id = 0;
    // challenged, accepted, declined, cancelled, expired, finished or disputed.
    std::string state;
    std::string side; // challenger or challenged
    ProfilePlayer opponent;
    // This player's own standing (the opponent's is opponent.mariostrikers).
    MarioStrikersStanding you_mariostrikers;
    // This player's flag, as opponent.country (servers from 1.3.24; empty
    // before).
    std::string you_country;
    std::string rule_set;
    MatchRules rules;
    std::string rules_hash;
    bool paired = false;   // both games are ready for it
    bool reported = false; // this player's game reported the result
    std::string winner;    // you, opponent or draw once finished
    std::vector<MatchGame> games; // this player's report
    std::int64_t created_at = 0;
    // Where the set is (docs/profiles.md of recharged-wfc-srv, "Sets"):
    // invited, open, go, playing, finished, disputed or dissolved (then
    // `reason` is the state). Empty from servers before sets.
    std::string stage, reason;
    bool you_ready = false, opponent_ready = false; // Ready to play!
    bool opponent_online = false; // the opponent has Recharged open
    std::int64_t go_at = 0, playing_at = 0; // unix seconds, 0: not yet
    std::int64_t rematch_of = 0; // the set this one plays again
    // The set's turn (servers from 1.3.3): "you" or "opponent", the player who
    // drafts first in its games and picked its stadium (a challenge's
    // challenger; each rematch the other player than the set before it).
    // Empty without turns (a tournament's set, an older server).
    std::string first_pick;
    bool random = false;         // a search sent it (a random opponent, servers 1.2.3 on)
    // A finished set one player gave up: "you" or "opponent"; empty without a
    // forfeit (and from servers before forfeits).
    std::string forfeited_by;
    MatchTournament tournament;
    // A set between parties (2v2) whose players need three or four computers
    // (servers from 1.3.30; absent for sets on two computers): `you` "leader"
    // or "partner" (empty: no such set); this player's online partner and the
    // opponent's (no id: none, or a local player 2 at the computer), and the
    // set's games, one a computer. `opponent` is the other party's leader.
    // Only the leaders challenge, report and forfeit.
    struct Team
    {
        std::string you;
        ProfilePlayer partner, opponent_partner;
        int games = 0;
    } team;

    // Two players against one (servers from 1.3.39): a party, or a player with
    // a local player 2, against one alone.
    bool uneven = false;

    // Friends' set anyone may watch, live and as a replay (servers from
    // 1.3.49): while it is a challenge, whoever sent it (and everybody who
    // answered) lets them; accepted, both sides do.
    bool viewable = false;

    // A co-op set (servers from 1.3.31): the player and their party's partner
    // on one team against the CPU at the rules' skill. `opponent` is the
    // other player of the party, `side` "challenger" for its leader, who
    // drafts and asks for the rematch.
    bool coop = false;

    // A partner's view of their party's set: the leaders' business.
    bool Partner() const { return team.you == "partner"; }
    // The partner's view of a co-op set: its leader asks for the rematch.
    // How a co-op set ended: "players", "cpu" or "draw" (empty before).
    std::string coop_result;
    bool CoopPartner() const { return coop && side == "challenged"; }

    // A ready check (servers from 1.3.33; `shown` false for a set without
    // one): every computer of the set says READY before it goes. `computers`
    // are the leaders' first, the starter's first, then the partners';
    // `team` "yours" or "theirs", `players` 2 with a local player 2, `answer`
    // "ready", "waiting" or "not_now". `ended_by`: whose NOT NOW or call-off
    // ended it (0: none).
    struct ReadyCheck
    {
        bool shown = false;
        std::int64_t started_by = 0, ended_by = 0;
        std::int64_t expires_at = 0;
        int expires_in = 0; // seconds it still waits (0 once it doesn't)
        struct Computer
        {
            std::int64_t player_id = 0;
            std::string team, answer;
            int players = 1;
        };
        std::vector<Computer> computers;
    } ready_check;

    // Still to be played: challenged or accepted.
    bool Open() const { return state == "challenged" || state == "accepted"; }
    // Keeps the player from another set: a challenge waiting for its answer,
    // or a set that goes or plays. A stopped set (stage "open") doesn't
    // (servers from 1.2.8 on; before them, every open match).
    bool Busy() const
    {
        return state == "challenged"
            || (state == "accepted" && (stage.empty() || stage == "go" || stage == "playing"));
    }
};

// A tournament the server runs (docs/tournaments.md of recharged-wfc-srv):
// a bracket of single or double elimination whose sets are matches.
struct ProfileTournament
{
    std::int64_t id = 0;
    std::string name;
    std::string format; // single or double
    std::string state;  // registration, running, finished or cancelled
    std::string rule_set;
    MatchRules rules;
    // The semifinals' best of: 0 from a server without it (the sets').
    int best_of = 0, semifinals_best_of = 0, finals_best_of = 0;
    int max_entrants = 0; // 0: no limit
    int entrants = 0;
    bool joined = false; // in the list, with a session
    int place = 0;       // the player's, from 1, once it ended (in the list, with a session)
    // Unix seconds, 0: none. Entries close at registration_ends_at (none:
    // when it starts); its sets are played from starts_at.
    std::int64_t registration_ends_at = 0, starts_at = 0, started_at = 0, ended_at = 0;
};

struct TournamentEntrant
{
    ProfilePlayer player; // id, name, avatar_url, mii_data, discord, account
    int seed = -1;        // from 0, once it started
    bool dropped = false; // left, or disqualified
    int place = 0;        // from 1, once it is over
};

// Where one of a tournament set's players comes from: a seed (from 0; past
// the entrants, a bye), or another set's winner or loser.
struct TournamentFrom
{
    enum class Kind { None, Seed, Winner, Loser } kind = Kind::None;
    std::int64_t value = 0; // the seed, or the set's id
};

// A game a tournament set played: each team's captain (the game's name)
// and goals, home and away as the set has them; `interrupted` when it broke
// off (or was forfeited) at this score; both teams' stats when its reports
// had them (servers from 1.3.16, games since Recharged sends them).
struct TournamentPlayedGame
{
    std::string home_captain, away_captain;
    int home_score = 0, away_score = 0;
    bool interrupted = false;
    std::optional<GameTeamStats> home_stats, away_stats;
};

struct TournamentSet
{
    std::int64_t id = 0;
    int index = 0;    // in the bracket's order
    std::string side; // winners, losers, grand_final, grand_final_reset or ash
    int round = 0, position = 0, games = 0;
    // pending, ready, playing, finished, disputed or void.
    std::string state;
    std::int64_t home = 0, away = 0, winner = 0; // player ids, 0: none
    std::string decided_by; // match, organizer or walkover
    int home_wins = -1, away_wins = -1; // -1: no score
    std::int64_t match = 0;
    // Who plays at home in its next game while ready or playing (0: none):
    // the players take turns (the lower seed first), the game swaps its
    // sides to follow.
    std::int64_t game_home = 0;
    TournamentFrom from[2];
    std::vector<TournamentPlayedGame> played; // in their order
};

// The player's own place in a tournament (with a session).
struct TournamentMe
{
    std::int64_t player = 0;
    bool entrant = false;
    // A player without Discord can't play: `reason` is then
    // "discord_required".
    bool eligible = false;
    std::string reason;
    bool dropped = false;
    int place = 0;
    std::int64_t set = 0; // their set to play now, else the next one waiting
};

struct TournamentPage
{
    ProfileTournament tournament;
    std::vector<TournamentEntrant> entrants; // by seed once it started
    std::vector<TournamentSet> sets;         // in the bracket's order
    std::optional<TournamentMe> me;
    int poll_interval = 5;

    const TournamentEntrant* Entrant(std::int64_t player) const
    {
        for (const auto& entrant : entrants)
            if (entrant.player.id == player) return &entrant;
        return nullptr;
    }
    const TournamentSet* Set(std::int64_t id) const
    {
        for (const auto& set : sets)
            if (set.id == id) return &set;
        return nullptr;
    }
};

struct ProfileServerInfo
{
    std::string version;
    bool discord = false; // Discord sign-in
    bool test = false;    // sign-in by name (test servers)
    bool mii = false;     // sign-in with a Mii's name, no Discord (servers from 1.2.4)
    // The Discord application the server signs in to (digits): the one the
    // launcher's Discord Social SDK uses. Empty without Discord sign-in, and
    // from servers before 1.2.0.
    std::string discord_application;
    // RANKED outside a set meets only Discord players (servers from 1.3.9).
    bool ranked_needs_discord = false;

    // Whether the server is `major`.`minor`.`patch` or later.
    bool AtLeast(int major, int minor, int patch) const;
    // One profile per player (servers from 1.3.0): unique names, a face of
    // its own, sign-in from the game save, Discord to connect and disconnect.
    bool Profiles() const { return AtLeast(1, 3, 0); }
};

// The Discord Social SDK's tokens, which the server trades for the launcher
// (docs/COMPETITIVE.md, "Discord friends").
struct DiscordTokens
{
    std::string access_token;
    std::string refresh_token;
    std::int64_t expires_in = 0; // seconds
};

struct SignInStart
{
    std::string id;
    std::string code; // shown in the launcher and on the browser page
    std::string url;  // the page the browser opens
    int expires_in = 600;
    int poll_interval = 2;
    // Started with a Mii player's session: the server joins Discord to that
    // profile (false from servers that can't, and without a session).
    bool link = false;
};

struct SignInResult
{
    // DiscordHasProfile: Discord was connected to a profile that has played,
    // and the Discord account has a profile of its own (`player`): the player
    // chooses whether the one signed in goes into it (TakeOver, `takeover`).
    enum class Status { Waiting, SignedIn, Refused, Expired, DiscordHasProfile };
    Status status = Status::Waiting;
    std::string token;
    ProfilePlayer player;
    std::string message; // why it was refused
    // A Discord sign-in that Discord granted the Social SDK's scopes (servers
    // from 1.2.1): the SDK's tokens, which link the Discord friends at once.
    std::optional<DiscordTokens> discord;
    // The sign-in made the player (a Discord account without a profile yet),
    // or switched to the Discord account's own profile, which the new one
    // went into (servers from 1.3.0).
    bool created = false;
    bool welcome_back = false;
    std::string takeover; // DiscordHasProfile
};

// A Mii of the player's game save for the server (POST /api/v1/me/miis): its
// WFC profile, its record, and its slot of the online save (servers from
// 1.3.0 keep it to restore it).
struct UploadedMii
{
    std::int32_t profile_id = 0;
    std::string record; // 74 bytes
    std::string slot;   // kOnlineSlotBytes, or empty
};

// What a fresh install needs to be the player again (GET /api/v1/me/restore):
// the profile's face and the online save slots of its WFC profiles, the
// latest bound first.
struct ProfileRestore
{
    struct Slot
    {
        std::int32_t profile_id = 0;
        std::string game; // R4QE, R4QP, R4QJ, R4QK
        std::string friend_code;
        std::string bytes;
    };
    std::string mii; // 74 bytes, or empty
    std::vector<Slot> slots;
};

struct ReadyAnswer
{
    bool paired = false;
    bool other_release = false; // both are ready, but on releases that can't play each other
    bool replaced = false;      // another game of this player took the set (server 1.2.9)
};

// A call the server refused (Status() its HTTP status, Message() its words)
// or one that got no answer (Status() 0).
class ProfileError : public std::runtime_error
{
public:
    ProfileError(const std::string& message, long status, bool cancelled = false, std::string code = {})
        : std::runtime_error(message), status_(status), cancelled_(cancelled), code_(std::move(code)) {}
    long Status() const { return status_; }
    bool SignedOut() const { return status_ == 401 && code_.empty(); }
    bool Cancelled() const { return cancelled_; }
    // The server's word for why, where it gives one ("locked", ...).
    const std::string& Code() const { return code_; }

private:
    long status_;
    bool cancelled_;
    std::string code_;
};

class ProfileService
{
public:
    // `server` as ProfileServerAddress returns it.
    explicit ProfileService(std::string server, std::string token = {});

    const std::string& Server() const { return server_; }
    void SetToken(std::string token) { token_ = std::move(token); }
    // Lets another thread stop the running call.
    void SetCancel(std::shared_ptr<HttpCancel> cancel) { cancel_ = std::move(cancel); }
    // The game's requests say what it is doing ("game" or "match", the
    // Recharged-Activity header), in a match its kind (MatchKindOf, the
    // Recharged-Match header), outside one its screens (ScreenOf, the
    // Recharged-Screen header) and in a set the game of its series it plays
    // or last played (Recharged-Set-Game, 0 for none); the launcher's say
    // nothing.
    void SetActivity(std::string activity, std::string match_kind = {}, std::string screen = {}, int set_game = 0)
    {
        activity_ = std::move(activity);
        match_kind_ = std::move(match_kind);
        screen_ = std::move(screen);
        set_game_ = set_game;
    }
    // Every request of this program says which game it plays (the
    // Recharged-Game header: the first four characters of the game's id, such
    // as R4QE): sets pair only players of one version, as RANKED does. Empty
    // says nothing (the launcher before its image is checked).
    static void SetPlayedGame(std::string game);
    // ...and from then on how its game would search RANKED (the
    // Recharged-Ranked-Search header): the online version word (the AP of its
    // matchmaking, kOnlineVersionWord) and the key of the rules it plays
    // RANKED by (RR, 0 the game's own). The server then says who searches
    // there whom that search would meet (RankedQueueStatus::others_searching).
    static void SetRankedSearch(std::uint32_t version, int rules);

    // Without a session. StartSignIn with the session of a Mii player
    // connects Discord to their profile; PollSignIn then refuses a Discord
    // account that has a profile of its own.
    ProfileServerInfo Info();
    SignInStart StartSignIn();
    SignInResult PollSignIn(const std::string& id);
    SignInResult TestSignIn(const std::string& name);
    // A player without Discord, by their profile name (1-32 characters): a
    // new profile each time (POST /api/v1/sign-in/mii). A ProfileError with
    // Status() 429 when the server takes no more for now.
    SignInResult MiiSignIn(const std::string& name);
    // Continue with a Mii of the game save that plays for a profile: what its
    // online slot proves (ReadOnlineSlot), as the game's WFC login does
    // (servers from 1.3.0).
    SignInResult SaveSignIn(std::uint64_t user_id, const std::string& gsbrcd);
    // Discord had a profile of its own: the one signed in goes into it, and
    // the result has its name, face and friend code.
    SignInResult TakeOver(const std::string& takeover);
    // Whether a player could take `name` now: only a hint while it is typed.
    bool NameFree(const std::string& name);
    // The player is called `name` from now on; a ProfileError of status 409
    // when another player is.
    ProfilePlayer Rename(const std::string& name);
    // The profile's own face (a 74-byte Mii record).
    ProfilePlayer ChooseMii(const std::string& record);
    // The player goes on without Discord; 409 while no Mii signs it in again.
    ProfilePlayer DisconnectDiscord();
    // An old save's Mii, imported: its profile goes into the signed-in one,
    // whose name, face and friend code then are its.
    ProfilePlayer TakeOverSave(std::uint64_t user_id, const std::string& gsbrcd);
    ProfileRestore Restore();
    // Of these WFC profiles (a game save's Miis, at most 32), those that play
    // for a profile already, and how it signs in again: "game" (that Mii,
    // SaveSignIn) or its account ("discord", "test"). No names. 404 from a
    // server before 1.2.4.
    std::vector<std::pair<std::uint32_t, std::string>> KnownWfc(const std::vector<std::uint32_t>& profile_ids);
    std::vector<RuleSet> RuleSets();

    // With the session's token.
    ProfilePlayer Me();
    void SignOut();
    ProfileMatch Challenge(const std::string& opponent, std::int64_t rule_set);
    // A challenge by rules of the player's own (servers 1.2.3 on): `name` is
    // the preset they come from, empty for none (the server calls it Custom).
    // `discord_friend`: the two are Discord friends, which takes the challenge
    // past their Do not disturb (servers from 1.3.3; older ones ignore it).
    // `ready_check`: every computer of the set says READY before it goes
    // (servers from 1.3.33; ProfileMatch::ReadyCheck). `viewable`, here, in a
    // rematch and in the answers: the player lets anyone watch the set
    // (ProfileMatch::viewable; older servers ignore it).
    ProfileMatch ChallengePlayer(std::int64_t opponent_id, const MatchRules& rules, const std::string& name,
                                 bool discord_friend = false, bool ready_check = false, bool viewable = false);
    // The same by the player's id, from the lobby's lists.
    ProfileMatch ChallengePlayer(std::int64_t opponent_id, std::int64_t rule_set, bool discord_friend = false,
                                 bool ready_check = false, bool viewable = false);
    // A co-op set against the CPU (servers from 1.3.31): the party's leader
    // and its online partner on one team, by the server's rule set or by
    // `rules` named `name` (rule_set 0); the rules' skill is the CPU's. It
    // goes at once.
    ProfileMatch Coop(std::int64_t rule_set, const MatchRules& rules, const std::string& name,
                      bool ready_check = false);
    // Tournaments (servers with them; 404 before): open for entries or
    // running, then the last that ended; one with its bracket; joining and
    // leaving (the page after); READY for the player's set, or taken back:
    // the set's match, none for a READY taken back before there was one. A
    // player without Discord gets a ProfileError with Status() 403.
    std::vector<ProfileTournament> Tournaments();
    TournamentPage Tournament(std::int64_t id);
    TournamentPage JoinTournament(std::int64_t id);
    TournamentPage LeaveTournament(std::int64_t id);
    std::optional<ProfileMatch> TournamentReady(std::int64_t id, std::int64_t set, bool ready);
    // Befriending a player (by player id or Discord username): accepts their
    // friend request, or sends them one (servers before 1.3.12 add them);
    // ending what is between the two: the friendship, for both, or a request
    // either way. The friends after it.
    std::vector<ProfilePlayer> AddFriend(std::int64_t player_id);
    // Available for random games, or not: the answer's value. 404 from a
    // server before 1.2.1.
    bool SetAvailable(bool available);
    // The player's party (ProfileParty); none from a server without parties
    // (404 or 405). The actions answer the party as it is then; a refusal is a
    // ProfileError with the server's code ("not_friends", "offline", "busy",
    // "in_party", "party_full", "too_many_invites", "invite_gone",
    // "not_leader", "not_member").
    std::optional<ProfileParty> Party();
    // `discord_friend`: the two are Discord friends, which the server takes
    // for friends here (from 1.3.42; older ones ignore it: "not_friends").
    ProfileParty InviteToParty(std::int64_t player, bool discord_friend = false);
    ProfileParty AcceptPartyInvite(std::int64_t player);
    // Declines the player's invite, or withdraws the one sent to them.
    ProfileParty EndPartyInvite(std::int64_t player);
    ProfileParty MakePartyLeader(std::int64_t player);
    ProfileParty KickFromParty(std::int64_t player);
    ProfileParty LeaveParty();
    // The local player 2 joins (true) or leaves the party.
    ProfileParty SetPartyGuest(bool guest);
    // The flag beside the player's name: "auto" (the country they connect
    // from), "none" or a country's code. Answers the flag shown (country),
    // the country found and the choice. 404 from a server before 1.2.11; one
    // before 1.3.48 refuses the home nations' codes.
    ProfilePlayer ChooseCountry(const std::string& choice);
    // The player's stadium preferences for RANKED, and them chosen anew, all
    // at once (the answer is what the server kept). 404 from a server before
    // 1.3.47.
    StadiumPreferences Stadiums();
    StadiumPreferences ChooseStadiums(const StadiumPreferences& preferences);
    // The stadium of a RANKED match against the player of WFC profile
    // `opponent_profile`, drawn by both players' preferences (StadiumKey's
    // name). For the game that hosts the draft, once a match.
    std::string RankedStadium(unsigned opponent_profile);
    // The Mii friends after adding or taking one off.
    std::vector<MiiProfile> AddMiiFriend(std::int32_t profile_id);
    std::vector<MiiProfile> RemoveMiiFriend(std::int32_t profile_id);
    std::vector<ProfilePlayer> AddFriend(const std::string& name);
    std::vector<ProfilePlayer> RemoveFriend(std::int64_t player_id);
    // Blocks a player, or no longer (servers from 1.3.41): no friend requests,
    // party invites or challenges from them. A block ends what is between the
    // two, the friendship and the party too; a ProfileError with the code
    // "in_set" while their party's set goes on.
    void BlockPlayer(std::int64_t player_id);
    void UnblockPlayer(std::int64_t player_id);
    // The messages with `player_id`, those after message `after` (0: the
    // latest 50); a message to them.
    ChatPage Chat(std::int64_t player_id, std::int64_t after);
    ChatMessage SendChat(std::int64_t player_id, const std::string& body);
    // The set still to be played, or the last one that ended; `poll_interval`
    // gets how soon (seconds) the server wants to be asked again.
    // `search`: the player's search for a random opponent (none when they
    // don't search), `server_time` the server's clock (Unix seconds).
    // `queue`: the RANKED queue (empty from a server without it).
    std::optional<ProfileMatch> CurrentMatch(int* poll_interval = nullptr,
                                             std::optional<ProfileSearch>* search = nullptr,
                                             std::int64_t* server_time = nullptr,
                                             RankedQueueStatus* queue = nullptr);
    // Search for a random opponent by one of the server's rule sets as it is
    // (`rule_set`), else by `rules` under `name`; `game` the first four
    // characters of the game's id (R4QE). And stop searching.
    ProfileSearch StartSearch(std::int64_t rule_set, const MatchRules& rules, const std::string& name,
                              const std::string& game);
    void StopSearch();
    // The RANKED queue (servers from 1.3.43): join it (`game` as for a
    // search, `via` where from: "game", "launcher" or "notice"; a
    // ProfileError with the code "ranked_needs_discord" or
    // "mariostrikers_profile" where RANKED needs them), leave it (`left_for`:
    // what for, "cup", "challenge", "local", or empty), answer its offer, and
    // say the game is online for the offer both accepted with its WFC login
    // `profile_id` (`met`: it is connected to the opponent's game).
    RankedQueueStatus JoinRankedQueue(const std::string& game, const std::string& via);
    void LeaveRankedQueue(const std::string& left_for);
    RankedQueueStatus AnswerRankedQueue(bool accept);
    RankedQueuePairing RankedQueueReady(unsigned profile_id, bool met);
    // The match of the offer both accepted fell through before it began:
    // `why` "declined", "opponent_declined", "unanswered",
    // "opponent_unanswered" (the connection's question) or "lost".
    RankedQueueStatus RankedQueueFailed(const std::string& why);
    PlayerLists Players();
    // 404 from a server before 1.2.1.
    Leaderboard RankedLeaderboard();
    // The player's records; 404 from a server before 1.2.22.
    PlayerStats Stats();
    // The Ranked Rush to show now, none without one; 404 from a server
    // before 1.3.37.
    std::optional<RankedRush> CurrentRush();
    // The Rushes the LEADERBOARD shows beside RANKED's own (each from its
    // start to a day past its end, or past when its standings were
    // published), without standings; 404 from a server
    // before 1.3.37.
    std::vector<RankedRush> BoardRushes();
    // Rush `id` with its whole standings; 404 for none.
    RankedRush RushStandings(std::int64_t id);
    // The Miis of the player's WFC profiles (profile id, the Mii's 74-byte
    // record), at most 32, for others' menus to draw them; the server keeps
    // those of profiles that are the player's. How many it kept; 404 from a
    // server before 1.2.22.
    int UploadMiis(const std::vector<UploadedMii>& miis);
    // The launcher's Ready to play! (or taking it back).
    ProfileMatch ReadyToPlay(std::int64_t match, bool ready);
    // The ended set again: the same opponent and rules. `stadium`: the one
    // the player picked, when the rematch is their turn (servers from 1.3.3;
    // empty: the ended set's). The accept of a rematch that is the player's
    // turn picks it the same way.
    ProfileMatch Rematch(std::int64_t match, const std::string& stadium = {}, bool ready_check = false,
                         bool viewable = false);
    ProfileMatch Accept(std::int64_t match, const std::string& stadium = {}, bool viewable = false);
    // The answer of the player's computer to a set's ready check: READY
    // (`stadium` as Accept's, for the challenged leader whose turn the
    // rematch is) or NOT NOW.
    ProfileMatch AnswerReadyCheck(std::int64_t match, bool ready, const std::string& stadium = {},
                                  bool viewable = false);
    ProfileMatch Decline(std::int64_t match);
    ProfileMatch Cancel(std::int64_t match);
    // The game's proof that it is logged in to WFC as `profile_id`.
    WfcProfile ProveWfcLogin(std::int64_t profile_id, const std::string& login_ticket);
    // The Discord Social SDK's tokens for the code of its authorization, or
    // for the refresh token of earlier ones. A ProfileError with Status() 400
    // means Discord refused: the link has to be made again.
    DiscordTokens DiscordToken(const std::string& code, const std::string& verifier, const std::string& redirect_uri);
    DiscordTokens RefreshDiscordToken(const std::string& refresh_token);
    // Which of these Discord accounts (the player's Discord friends) have
    // signed in to Recharged, as the lists show players, each with its
    // discord_id; at most 200 at once.
    std::vector<ProfilePlayer> PlayersByDiscord(const std::vector<std::string>& discord_ids);
    // The players a search for `name` finds (1 to 32 characters): by name,
    // Discord username or friend code, forgiving letter case, accents,
    // spaces, a part of the name and typos; as the lists show them, the best
    // matches first; at most 20 (servers from 1.3.8; 404 before).
    std::vector<ProfilePlayer> FindPlayers(const std::string& name);
    // Whoever the WFC profile `profile_id` plays for, as RANKED's rows show
    // them (servers from 1.3.9; 404 before).
    WfcPlayer WfcStanding(unsigned profile_id);
    // One of the signed-in player's own WFC profiles: its standing as
    // WfcStanding, and its RANKED ticket once the server's site answered for
    // the player (none before, and from servers before 1.3.17).
    OwnStanding WfcOwnStanding(unsigned profile_id);
    // The titles the signed-in Discord player can pick on mariostrikers.gg,
    // and their pick of `code` (empty for none) with their Discord access
    // token, which goes to the site with that one request: their standing
    // with it (servers from 1.3.28). A refusal's ProfileError::Code says why:
    // "discord_token" (Discord does not take the token), "locked" (a title of
    // shame), "not_available", "no_profile", "no_site", "unavailable".
    MarioStrikersTitles Titles();
    std::optional<MarioStrikersStanding> PickTitle(const std::string& discord_access_token, const std::string& code);
    // The signed-in player's own XP, and what the RANKED match `match` (its
    // number in the server's answer to its reports; 0: none) gave them. 404
    // from a server before 1.3.50, 503 while the site can't say.
    MarioStrikersXpAnswer Xp(std::int64_t match = 0);
    ReadyAnswer Ready(std::int64_t match, std::int64_t profile_id, const std::string& rules_hash);
    ProfileMatch Report(std::int64_t match, const std::vector<MatchGame>& games);
    // The player gives the set up while it plays: the games played to the end
    // before (none during the first). The set is finished with the opponent
    // as winner. 404 from a server without forfeits (before 1.2.21), 409 when
    // the set doesn't play (any more).
    ProfileMatch Forfeit(std::int64_t match, const std::vector<MatchGame>& games);

private:
    struct Answer;
    Answer Call(const char* method, const std::string& path, const std::string* body);

    std::string server_;
    std::string token_;
    std::string activity_, match_kind_, screen_;
    int set_game_ = 0;
    std::shared_ptr<HttpCancel> cancel_;
};

// The most Discord friends looked up: the first this many of the list.
inline constexpr std::size_t kDiscordFriendsLookedUp = 1000;

// Which of the player's Discord friends (their Discord account ids) play
// Recharged: PlayersByDiscord in parts as large as the server takes, online
// first, then by name. None from a server before 1.2.0, which can't tell.
std::vector<ProfilePlayer> FindDiscordPlayers(ProfileService& api, const std::vector<std::string>& discord_ids);

// The session a settings file signed in to, kept between runs: the server it
// belongs to (a token is never sent to another), the token and the player.
struct SavedProfileSession
{
    std::string server;
    std::string token;
    std::string player_name;
};

// <data folder>/online/<settings file name>.session: two settings files (a
// second game on one computer) sign in separately.
std::filesystem::path ProfileSessionFile(const std::filesystem::path& data_folder,
                                         const std::filesystem::path& config);
std::optional<SavedProfileSession> LoadProfileSession(const std::filesystem::path& file);
// Readable by this user only, where the system has such permissions.
void SaveProfileSession(const std::filesystem::path& file, const SavedProfileSession& session);
void ForgetProfileSession(const std::filesystem::path& file);

// The profiles that signed in with a settings file, remembered after signing
// out: the launcher offers one again (by name) for a Mii of the game save
// with one of its friend codes, instead of a second profile for that Mii.
struct KnownProfile
{
    std::string server;
    std::int64_t player_id = 0;
    std::string name;
    std::string account;                   // "mii", "discord" or "test"
    std::vector<std::string> friend_codes; // its WFC profiles', as shown ("0868-9934-5920")
};
// <data folder>/online/<settings file name>.profiles, the latest first.
std::filesystem::path KnownProfilesFile(const std::filesystem::path& data_folder,
                                        const std::filesystem::path& config);
std::vector<KnownProfile> LoadKnownProfiles(const std::filesystem::path& file);
void SaveKnownProfiles(const std::filesystem::path& file, const std::vector<KnownProfile>& profiles);

// The Discord friends' link of a settings file, kept between runs like the
// session: the server that traded the Discord Social SDK's tokens and the
// refresh token, which gets the next ones.
struct SavedDiscordLink
{
    std::string server;
    std::string refresh_token;
};

// <data folder>/online/<settings file name>.discord
std::filesystem::path DiscordLinkFile(const std::filesystem::path& data_folder, const std::filesystem::path& config);
std::optional<SavedDiscordLink> LoadDiscordLink(const std::filesystem::path& file);
// Readable by this user only, as the session; ForgetProfileSession removes it.
void SaveDiscordLink(const std::filesystem::path& file, const SavedDiscordLink& link);
// A Discord access token of the player's, from the link kept in `file` for
// `api`'s server: its refresh token traded through the server, the new one
// kept in its place. Empty without a link for that server. The token is for
// one request (a title pick); nobody else may trade the link meanwhile, as
// Discord ends the old refresh token.
std::string FreshDiscordAccessToken(ProfileService& api, const std::filesystem::path& file);
// Picks the title `code` (empty for none) with a Discord access token from
// the link in `discord_link` (FreshDiscordAccessToken): the player's standing
// with it. Without a link, a ProfileError whose code is "discord_token".
std::optional<MarioStrikersStanding> PickTitleLinked(ProfileService& api, const std::filesystem::path& discord_link,
                                                     const std::string& code);
// Why the titles or a pick did not come: the server's code ("locked",
// "discord_token", ... ; ProfileError::Code), "no_site" from a server without
// titles, "unavailable" for anything else.
std::string TitleErrorCode(const std::exception& error);
} // namespace mscharged::platform
