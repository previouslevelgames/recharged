#pragma once

#include "platform/profile_service.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace mscharged::platform
{
// The game's online panel (F1 or HOME, src/online_panel): the player, their
// lists, their Discord friends who play and their set from the profile
// service, with the session the launcher signed in for this settings file.
// Its calls run on a thread of their own, so the game never waits for the
// server: while the panel is open it asks every few seconds (at once when it
// opens), and the panel's actions go out there; the next answer shows their
// result. Closed, it asks for the lists alone now and then (not during a
// match), so that the game hears of friend requests and accepted ones.
class OnlinePanelFeed
{
public:
    using Log = std::function<void(const std::string&)>;

    // Nothing without online.profile_server or a session for it (the reason
    // goes to `off`). `challenge_rules`: [online] challenge_rules, the rule
    // set a challenge plays by (its name; empty or unknown: the first).
    // `discord_friends`: the Discord account ids of the player's Discord
    // friends, as the launcher knows them (the game has no Discord SDK);
    // which of them play Recharged is asked with the lists. `log` gets a
    // line when that fails (once until it works again), on the feed's thread.
    static std::unique_ptr<OnlinePanelFeed> Start(const std::string& server_setting,
                                                  const std::filesystem::path& session_file,
                                                  std::string challenge_rules,
                                                  std::vector<std::string> discord_friends, Log log,
                                                  std::string* off);
    ~OnlinePanelFeed();
    OnlinePanelFeed(const OnlinePanelFeed&) = delete;
    OnlinePanelFeed& operator=(const OnlinePanelFeed&) = delete;

    // The panel opened or closed: it asks the server only while open.
    void SetOpen(bool open);
    // The Ranked tab is shown: the leaderboards come with the lists (at once
    // when it opens, when they are more than a minute old).
    void WantLeaderboard(bool want);
    // The player's profile is shown: their records come with the lists (at
    // once when it opens).
    void WantStats(bool want);
    // PLAY ONLINE or the RANKED search is shown: the Ranked Rush to show comes
    // with the lists (at once when they open, when it is more than 30 seconds
    // old).
    void WantRush(bool want);
    // The LEADERBOARD shows Rush `id`'s standings (0: none): they come with
    // the lists, at once when it changes and every 30 seconds.
    void WantRushStandings(std::int64_t id);
    // The TITLE page is shown: the titles the player can pick on
    // mariostrikers.gg come with the lists (once each time it opens).
    void WantTitles(bool want);
    // STADIUM PREFERENCES or how many are chosen shows: the player's come
    // with the lists (once each time it opens; the first time with the first
    // answer).
    void WantStadiums(bool want);
    // The player's preferences chosen anew (Snapshot::stadiums has them at
    // once); several in a row go out as the last one.
    void ChooseStadiums(StadiumPreferences preferences);
    // The FIND A PLAYER page's search, a name as typed: its players come
    // with the lists, asked again with each (at once when it changes);
    // empty: none.
    void FindPlayers(std::string name);
    // The Miis of the player's WFC profiles (profile id, the Mii's 74-byte
    // record), sent to the server once with the next answers, so others'
    // menus show them; a server without Miis (before 1.2.22) is not asked again.
    void SetOwnMiis(std::vector<UploadedMii> miis);
    // What the game does, for the server's lists ("game" or "match"), and
    // in a match its kind (MatchKindOf).
    void SetActivity(std::string activity, std::string match_kind = {});

    // The last answers. `loaded` once the first arrived; `version` grows with
    // each, so the caller can tell a new one.
    struct Snapshot
    {
        bool loaded = false;
        std::uint64_t version = 0;
        ProfilePlayer me;
        PlayerLists lists;
        std::optional<ProfileMatch> match;
        // The player's search for a random opponent, and the server's clock
        // when the feed last asked (Unix seconds) and the feed's then.
        std::optional<ProfileSearch> search;
        std::int64_t server_time = 0;
        std::chrono::steady_clock::time_point fetched{};
        // The Discord friends who play Recharged (FindDiscordPlayers); the
        // last list while the server can't say.
        std::vector<ProfilePlayer> discord_friends;
        std::vector<RuleSet> rule_sets;
        std::string server_version;
        // The server's RANKED outside a set meets only Discord players.
        bool ranked_needs_discord = false;
        std::string error; // the last call that failed, for the panel's footer
        // The game's RANKED leaderboards: once with the first answer (there
        // before `loaded`), then while the Ranked tab wants them (asked at
        // most once a minute); `leaderboard_missing` for a server without
        // them (before 1.2.1).
        std::optional<Leaderboard> leaderboard;
        bool leaderboard_missing = false;
        std::chrono::steady_clock::time_point leaderboard_fetched{};
        // The player's records, while the profile wants them (asked at most
        // once a minute); `stats_missing` for a server without them (before 1.2.22).
        std::optional<PlayerStats> stats;
        bool stats_missing = false;
        std::chrono::steady_clock::time_point stats_fetched{};
        // The Ranked Rush to show (none: none now), while WantRush; `rush_missing` for a server without Rushes
        // (before 1.3.37). `rush_fetched`: when, by the feed's clock, the
        // server's was its `now`.
        std::optional<RankedRush> rush;
        bool rush_missing = false;
        std::chrono::steady_clock::time_point rush_fetched{};
        // The Rushes the LEADERBOARD shows beside RANKED's own, with the
        // leaderboards (at most once a minute), and the one it shows with
        // its whole standings (WantRushStandings).
        std::vector<RankedRush> board_rushes;
        std::chrono::steady_clock::time_point board_rushes_fetched{};
        std::optional<RankedRush> rush_standings;
        std::chrono::steady_clock::time_point rush_standings_fetched{};
        // FindPlayers' players and the name they were found by (empty before
        // the first answer); `found_missing` for a server that can't find
        // players (before 1.3.8).
        std::string found_name;
        std::vector<ProfilePlayer> found;
        bool found_missing = false;
        // The titles the player can pick (WantTitles), and why the last ask
        // or pick (PickTitle) failed: the server's code (ProfileService::
        // PickTitle; "discord_token" too without a Discord link here).
        std::optional<MarioStrikersTitles> titles;
        std::string titles_error;
        bool title_picking = false;
        // The player's stadium preferences for RANKED (none: not known yet),
        // or a server without them (before 1.3.47).
        std::optional<StadiumPreferences> stadiums;
        bool stadiums_missing = false;
        // The player's party (asked every two seconds outside a match, the
        // invites to the player too); `party_missing` for a server without
        // parties.
        std::optional<ProfileParty> party;
        bool party_missing = false;
    };
    Snapshot Latest();
    // Latest()'s Ranked Rush to show and when it came (Snapshot::rush,
    // rush_fetched), without copying the rest: asked each frame.
    std::pair<std::optional<RankedRush>, std::chrono::steady_clock::time_point> LatestRush();
    // The last answers' version alone (Snapshot::version).
    std::uint64_t Version();

    // The rule set the next challenges play by (its name; empty or unknown:
    // the server's first), as the player chooses it in the panel. From any thread.
    void SetChallengeRules(std::string challenge_rules);
    std::string ChallengeRules();

    // The panel's actions, sent in turn on the feed's thread. A challenge
    // plays by one of the server's rule sets as it is (`rule_set`), else by
    // `rules`, under `name` (the preset they come from); `viewable`: the
    // player lets anyone watch it (ProfileMatch::viewable).
    void Challenge(std::int64_t player, std::int64_t rule_set, MatchRules rules, std::string name,
                   bool discord_friend, bool viewable = false);
    // The lists show a friend request sent (or one of theirs accepted) at
    // once, as the server will (for a player they or FIND A PLAYER name).
    void AddFriend(std::int64_t player);
    void RemoveFriend(std::int64_t player);
    // Blocks a player (or no longer): their friendship, requests and party
    // with the player end.
    void Block(std::int64_t player, bool block);
    void AddMiiFriend(std::int32_t profile);
    void RemoveMiiFriend(std::int32_t profile);
    void SetAvailable(bool available);
    void ReadyToPlay(std::int64_t match, bool ready);
    void Cancel(std::int64_t match);
    // Search for a random opponent (as Challenge, without a player; `game`
    // the first four characters of the game's id), and stop searching.
    void StartSearch(std::int64_t rule_set, MatchRules rules, std::string name, std::string game);
    void StopSearch();
    // The party (ProfileService's party calls): invite a friend, answer an
    // invite (accept, or decline it), withdraw one sent, hand the lead over,
    // kick the partner, leave, and the local player 2 in or out.
    void InviteToParty(std::int64_t player, bool discord_friend);
    void AnswerPartyInvite(std::int64_t player, bool accept);
    void WithdrawPartyInvite(std::int64_t player);
    void MakePartyLeader(std::int64_t player);
    void KickFromParty(std::int64_t player);
    void LeaveParty();
    void SetPartyGuest(bool guest);
    // What the server answered to the last SetPartyGuest: whether P2 is in its
    // party now (false: refused or not through), once.
    std::optional<bool> TakeGuestAnswer();
    // The player's title on mariostrikers.gg (`code`, empty: none), with a
    // Discord token from the link kept in `discord_link` (platform::
    // FreshDiscordAccessToken; the launcher is closed meanwhile).
    void PickTitle(std::string code, std::filesystem::path discord_link);
    // A short message for the player about an action the server did not
    // take, once.
    std::optional<std::string> TakeNotice();

private:
    OnlinePanelFeed(std::string server, std::string token, std::string challenge_rules,
                    std::vector<std::string> discord_friends, Log log);
    void Run();
    void Fetch(ProfileService& api);
    // The lists alone, into the last answers (the panel closed).
    void FetchLists(ProfileService& api);
    void FetchDiscordFriends(ProfileService& api, std::vector<ProfilePlayer>& players);
    // The party alone, into the last answers; and into a fresh snapshot.
    void FetchParty(ProfileService& api);
    static void AskParty(ProfileService& api, Snapshot& snapshot);
    // A party action: the answer is the party as it is then.
    void SendParty(std::function<ProfileParty(ProfileService&)> action, std::string what);
    void Send(std::function<void(ProfileService&)> action, std::string what);

    const std::string server_, token_;
    const std::vector<std::string> discord_ids_;
    const Log log_;
    bool discord_failed_ = false; // the feed's thread only
    std::mutex mutex_;
    std::optional<bool> guest_answer_;
    std::condition_variable wake_;
    bool stop_ = false, open_ = false, due_ = false, want_leaderboard_ = false, want_stats_ = false, want_rush_ = false;
    bool want_titles_ = false, titles_due_ = false, want_stadiums_ = false, stadiums_due_ = true;
    std::optional<StadiumPreferences> choosing_; // chosen, not yet sent
    std::int64_t want_rush_standings_ = 0;
    // The player's Miis to send, until sent (or the server has no Miis).
    std::vector<UploadedMii> own_miis_;
    std::string activity_ = "game", match_kind_;
    std::string find_name_; // what FindPlayers looks for
    std::string challenge_rules_;
    std::shared_ptr<class HttpCancel> cancel_;
    struct Pending
    {
        std::function<void(ProfileService&)> action;
        std::string what;
    };
    std::vector<Pending> actions_;
    Snapshot snapshot_;
    // The players AddFriend befriended whose requests the answers may not
    // have yet (until their actions are taken), as the lists show them.
    std::vector<ProfilePlayer> befriending_;
    std::optional<std::string> notice_;
    std::thread worker_;
};
} // namespace mscharged::platform
