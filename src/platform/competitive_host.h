#pragma once

#include "platform/competitive_rules.h"
#include "platform/online_match_snapshot.h"
#include "platform/presence_snapshot.h"
#include "platform/profile_service.h"
#include "platform/xp_asks.h"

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
#include <vector>

namespace mscharged::platform
{
// The game's side of competitive play, in the host: with the session the
// launcher signed in for this settings file, it proves the game's WFC login
// to the profile service, says the game is ready for the player's accepted
// match (the server then keeps it for the opponent in RANKED), gives the game
// module the match's rules and reports the series it played. Its calls run
// on a thread of their own; the game loop calls Observe() after a frame.
class CompetitiveHost
{
public:
    using Log = std::function<void(const std::string&)>;

    // Nothing without online.profile_server or a session for it (the reason
    // goes to `off`).
    static std::unique_ptr<CompetitiveHost> Start(const std::string& server_setting,
                                                  const std::filesystem::path& session_file, Log log,
                                                  std::string* off);
    ~CompetitiveHost();
    CompetitiveHost(const CompetitiveHost&) = delete;
    // The game powers off: the process ends without unwinding. The last calls
    // (a set called off, a series reported) get their time, then this waits
    // at most `wait` for the worker to end; one still busy (a call that
    // won't give up) is left to the process's end instead of being joined.
    // True when it ended.
    bool StopForExit(std::chrono::milliseconds wait);
    // The launcher opens again once the game has closed ([launcher]
    // reopen_after_game): a place in the RANKED queue that only waits stays
    // for it, which shows the search on and can leave it. Before Stop.
    void KeepQueueForLauncher(bool keep);
    CompetitiveHost& operator=(const CompetitiveHost&) = delete;

    const std::string& PlayerName() const { return player_; }

    // On the game's thread after a frame (once a second is enough): what the
    // game reports. True when the module's rules changed: `rules` is then
    // what it should have (nullopt: none, RANKED stays retail).
    bool Observe(const ChargedWfcSnapshot& wfc, const ChargedPresenceSnapshot* presence,
                 std::optional<ChargedCompetitiveRules>& rules);

    // This game is set `set`'s (the launcher's Ready to play!, or a
    // TakeSetStart): it starts itself into the set's RANKED search (the
    // module's set stages). A set it leaves without a result goes back to
    // waiting for Ready to play!.
    void PlaySet(std::int64_t set);
    // On the game's thread after Observe: a set that went (both are ready:
    // the card's accept, a rematch) while this game is in its menus and
    // plays none. The caller hands the module the player's Mii and calls
    // PlaySet: the game goes on into RANKED without closing. Once per go.
    struct SetStart
    {
        std::int64_t match = 0;
        std::string opponent;
        bool random = false; // a search found the opponent (not a friend's set)
        bool coop = false;   // with `opponent` against the CPU
        bool viewable = false; // anyone can watch it (ProfileMatch::viewable)
    };
    std::optional<SetStart> TakeSetStart();
    // On the game's thread after Observe: the set this game played is done
    // (the series is over and reported, the set failed, or the server called
    // it off); the game is no set's any more and stays where it is (the
    // caller ends the module's set). Once.
    struct SetEnd
    {
        enum class How
        {
            Over,         // the series was played
            NoResult,     // back from the match without a game played (one left)
            Failed,       // a popup ended it (`popup`)
            CalledOff,    // the set stopped waiting for this game
            Left,         // this player left its search (Back)
            OpponentLeft, // the opponent left its search or took their Ready to play! back
            OpponentGone, // the opponent closed Recharged
            Replaced,     // another game of this player took the set
            Forfeited,    // this player gave the set up in its match (Forfeit)
            OpponentForfeited // the opponent gave it up: this player won the set
        };
        std::int64_t match = 0;
        std::string opponent;
        std::string opponent_avatar; // their Discord picture (URL), or empty
        std::string opponent_mii;    // their Mii's record (base64) when they have no Discord picture, or empty
        int won = 0, lost = 0, games = 0; // the games this game counted
        How how = How::Over;
        int popup = -1;
        // Failed because the connection to the opponent was lost (the game's
        // popup for it, POPUP_NETWORK_CONNECTION_LOST).
        bool ConnectionLost() const { return how == How::Failed && popup == 96; }
        bool can_play_again = false; // the server keeps it open for Ready to play!
        // A partner's set (2v2): their leader's name, who answers for both
        // (no rematch, Ready to play! or call-off from this game); empty: the
        // player's own set.
        std::string leader;
        // A co-op set against the CPU (`opponent` the party's partner) and
        // the CPU's skill (MatchRules::skill).
        bool coop = false;
        std::string cpu_skill;
        // A rematch's turn (servers from 1.3.3): 1 the player's, who picks
        // its stadium (from `stadium`, the set's) and drafts first; 0 the
        // opponent's; -1 without turns.
        int rematch_turn = -1;
        std::string stadium;
        std::string rules; // "Competitive: 3 minutes, best of 3, random stadium"
    };
    std::optional<SetEnd> TakeSetEnd();
    // After a SetEnd: the same set again. `rematch`: a new set by its rules
    // (the opponent's game asks its player), on `stadium` when the rematch is
    // the player's turn (empty: the set's), against `opponent` (their name,
    // for PendingRematch until the server answers); otherwise the player's
    // Ready to play! again for a set that stopped.
    // `ready_check`: a party's rematch, which every computer of it says
    // READY to before it goes (CurrentReadyCheck).
    void PlayAgain(std::int64_t match, bool rematch, const std::string& stadium = {},
                   const std::string& opponent = {}, bool ready_check = false);
    // [online] challenge_viewable: the player lets anyone watch the sets they
    // ask for (a challenge, a rematch) and answer (their accept, their READY)
    // from now on. A set is open to spectators once both sides let them
    // (ProfileMatch::viewable, servers from 1.3.49).
    void LetWatch(bool on);
    // A challenge the player sends from the Recharged Game Menu (a friend or
    // a recent opponent), with its rules as OnlinePanelFeed's: it waits for
    // the opponent's answer as a rematch does (PendingRequest). `opponent`:
    // their name, until the server answers.
    struct ChallengeRequest
    {
        std::int64_t player = 0;
        std::int64_t rule_set = 0; // the server's rule set, or 0 for `rules` named `name`
        MatchRules rules;
        std::string name;
        bool discord_friend = false;
        std::string opponent;
        // A co-op set against the CPU with the party's partner (`opponent`
        // their name; `player` unused): it goes at once.
        bool coop = false;
        // A party's set: every computer of it says READY before it goes
        // (CurrentReadyCheck); a co-op set then waits for the partner's.
        bool ready_check = false;
    };
    void Challenge(ChallengeRequest request);
    // The player's search for a random opponent (UNRANKED MATCH): it
    // runs until it finds one (the set goes: TakeSetStart), is cancelled or
    // stops on the server.
    struct SearchRequest
    {
        std::int64_t rule_set = 0;
        MatchRules rules;
        std::string name;
        std::string game; // the game's id, first four characters (R4QE)
        bool make_available = false; // open to challenges first (give and take)
    };
    void Search(SearchRequest request);
    // What the player asked for in this game and waits for (the host shows it
    // in a lasting box with CANCEL, and on QUICK PLAY): a rematch or a
    // challenge until the opponent's answer, at most a minute (then the game
    // calls it off), or a search until it finds an opponent. It ends with the
    // opponent's accept or the search's find (the set goes: TakeSetStart),
    // their decline, the wait, the player's cancel (CancelRequest), a match
    // this game starts (Observe sees it load, CallOffRequest for one on its
    // way) or the game's close; each end but the accept, the find and the
    // close leaves a notice (TakeNotice).
    enum class RequestKind
    {
        Rematch,
        Challenge,
        Search,
    };
    struct PendingAsk
    {
        RequestKind kind = RequestKind::Rematch;
        std::int64_t match = 0; // a rematch's or challenge's set, once the server took it
        std::string opponent;   // none for a search
        std::chrono::steady_clock::time_point since{};
        // When the game calls it off unanswered; a search has none (max).
        std::chrono::steady_clock::time_point deadline{};
    };
    std::optional<PendingAsk> PendingRequest();
    // The player calls off what they wait for (the box's CANCEL, QUICK
    // PLAY's): a challenge or rematch is withdrawn, a search stops.
    void CancelRequest();
    // The player goes on to another match (the Game Menu's Play RANKED): what
    // they wait for is called off.
    void CallOffRequest();
    // After a SetEnd: the player doesn't play a stopped set again now; the
    // server calls it off, so neither player keeps it.
    void CallOff(std::int64_t match);

    // The RANKED queue (servers from 1.3.43): Play RANKED puts the player in
    // it and leaves them where they are. The server offers the two who
    // waited longest to each other (who took a notice that someone waits has
    // accepted with that); once both accepted, the game goes to
    // RANKED (TakeQueueGo) and the server lists the two games only to each
    // other there. A place in the queue taken elsewhere (the launcher, or
    // before this game started) shows here too.
    struct QueueStatus
    {
        // Joining: sent, the server's answer still to come; Waiting; Offered
        // (an opponent found: accept?); Going (both accepted: on the way).
        enum class State { Joining, Waiting, Offered, Going } state = State::Joining;
        std::chrono::steady_clock::time_point since{};
        // Offered: until when to answer; Going: until when the games meet.
        std::chrono::steady_clock::time_point deadline{};
        bool accepted = false, opponent_accepted = false;
        // Going: both games reached RANKED's search, which puts them together;
        // the WFC profile of the opponent's (0 until then).
        bool paired = false;
        unsigned opponent = 0;
    };
    std::optional<QueueStatus> CurrentQueue();
    // Joins the queue; `game` the first four characters of the game's id,
    // `via` where from ("game": Play RANKED; "notice": TAKE IT, the player's
    // yes to the match with the one who waits as well).
    void JoinQueue(const std::string& game, const std::string& via = "game");
    // Leaves it; `left_for`: what for, as the server keeps it ("cup",
    // "challenge", "local"; empty: only left).
    void LeaveQueue(const std::string& left_for = {});
    // The answer to its offer: NOT NOW leaves the queue.
    void AnswerQueue(bool accept);
    // On the game's thread: both accepted the offer, the game goes to RANKED
    // now (true once an offer).
    bool TakeQueueGo();
    // On the game's thread, while the game is on its way: it is connected to
    // the opponent's, so the match may take as long as the teams need.
    void QueueMet();
    // On the game's thread: the match fell through on the way there. `why`:
    // this player turned it down ("declined"), the opponent did
    // ("opponent_declined"), one of them didn't answer in time
    // ("unanswered", "opponent_unanswered"), or the connection was lost
    // ("lost"). The player waits again at once, keeping their place, and
    // TakeQueueNotice says what to ask them; who didn't answer in time leaves
    // the queue.
    void QueueFailed(const std::string& why);
    // On the game's thread, once each: there is no match (any more), and the
    // player, who still waits and keeps their place, is asked whether they
    // stay in the queue (StayInQueue) or leave it (LeaveQueue):
    // "already_gone" (they took a notice that someone waits, who had left or
    // found another match), "opponent_gone" (the opponent declined, didn't
    // answer, closed Recharged or never reached RANKED), "turned_down" (this
    // player turned it down on the way) or "no_connection".
    std::optional<std::string> TakeQueueNotice();
    // They stay.
    void StayInQueue(const std::string& game);
    // Outside the queue: others wait in it for an opponent (how many, and
    // since when the longest of them does), as the server said it last;
    // none while nobody waits, while the player is in it, or for a while
    // whom they said no to (RankedQueueWaiterRefused).
    struct QueueWaiting
    {
        int count = 0;
        std::chrono::steady_clock::time_point since{};
        std::int64_t started = 0; // since when, by the server's clock (unix seconds): who it is
    };
    std::optional<QueueWaiting> OthersWaiting();
    // Others in the game's own RANKED search whom the player's game would
    // meet there (servers from 1.3.44: older Recharged's players, or anyone
    // who searches RANKED from the game's menus), as the server said it
    // last: how many and since when the longest of them searches. Also
    // while the player waits in the queue, not while they have an offer or
    // are on the way to its match, nor for a while whom they said no to.
    std::optional<QueueWaiting> OthersSearching();
    // The server has the RANKED queue (it said so in a match check).
    bool QueueServer();
    // On the game's thread: the player gives up the set this game plays, in
    // its match (the match menu's FORFEIT), before the game leaves the match:
    // the server books the set for the opponent with the games played to the
    // end so far. False outside a set's series (the caller leaves at once).
    bool Forfeit();
    // The server answered the forfeit (or gave no answer in time to wait
    // for): the game can leave its match now.
    bool ForfeitAnswered();
    // On the game's thread, before Observe: the game's online series
    // (charged_online_match_snapshot), for a game that broke off.
    void ObserveOnline(const ChargedOnlineMatchSnapshot& online);

    // On the game's thread after Observe: the set this game plays, for the
    // Discord status: the opponent, the games won and lost so far and how
    // many the series has, and both players' standings on mariostrikers.gg
    // and flags (two capital letters, empty for none; for its RANKED
    // screens) and Discord pictures (URLs, empty for none; for its RANKED
    // rows); none outside a set's game.
    struct SetStatus
    {
        std::string opponent;
        int won = 0, lost = 0, games = 0;
        MarioStrikersStanding own_standing, opponent_standing;
        std::string own_country, opponent_country;
        std::string own_avatar, opponent_avatar;
        // A set between parties: this player's partner and the opponent's
        // (no name: none, or a local player 2), for its draft's cards.
        struct Member
        {
            std::string name, country, avatar;
            MarioStrikersStanding standing;
        };
        Member partner, opponent_partner;
        // The set's players at all its computers, local players 2 included,
        // by its ready check (0: none to tell).
        int players = 0;
        // This player's party is led by its other player (`partner`; in a
        // co-op set `opponent`): this player is the partner.
        bool led = false;
        // A co-op set: this player and `opponent`, their party's other
        // player, against the CPU.
        bool coop = false;
    };
    std::optional<SetStatus> CurrentSet();

    // On the game's thread after Observe: outside a set while the game is in
    // RANKED, the opponent (their WFC profile in the draft, 0 before it) and
    // the players' standings on mariostrikers.gg, flags and Discord pictures
    // (as SetStatus's) and Discord usernames, once the server answered; none
    // before or without.
    struct RankedStandings
    {
        unsigned opponent = 0;
        MarioStrikersStanding own, theirs;
        std::string own_country, their_country;
        std::string own_avatar, their_avatar;
        std::string own_name, their_name;
        bool operator==(const RankedStandings&) const = default;
    };
    std::optional<RankedStandings> CurrentRanked();
    // The server's official rules for RANKED outside a set (asked once a
    // minute), for the module (charged_configure_ranked_rules): the rule
    // set's name, the module's rules and their matchmaking key. On the game's
    // thread: true when they changed since the last call; `rules` is then
    // what the module should have (nullopt: none, or rules this build does
    // not know; RANKED stays retail).
    struct RankedRules
    {
        std::string name;
        ChargedCompetitiveRules rules{};
        int key = 0;
        std::string about; // DescribeRules: "First to 10 goals, best of 3, …"
    };
    bool TakeRankedRules(std::optional<RankedRules>& rules);
    // On the game's thread after Observe: the stadium the server drew for the
    // RANKED match whose draft this game hosts (by both players' stadium
    // preferences), against WFC profile `opponent`; once.
    struct RankedStadium
    {
        unsigned opponent = 0;
        int stadium = 0; // eStadiumID
    };
    std::optional<RankedStadium> TakeRankedStadium();
    // The player's ELO on mariostrikers.gg (asked once a minute, and as the
    // game goes into RANKED), for the module (charged_configure_ranked_elo),
    // by which RANKED drafts sort the players. On the game's thread: true
    // when it changed since the last call; `elo` is then what the module
    // should have (nullopt: none).
    bool TakeOwnElo(std::optional<std::int64_t>& elo);
    // The player's RANKED ticket, asked with their ELO (every 30 seconds in
    // RANKED), for the module (charged_configure_ranked_ticket), whose
    // RANKED draft entry carries it. On the game's thread: true when there is
    // a newer one since the last call; `ticket` is then what the module
    // should have (nullopt: none).
    bool TakeOwnTicket(std::optional<SignedRankedTicket>& ticket);
    // The player's XP on mariostrikers.gg (servers from 1.3.50), as a page
    // shows it (each frame; it is asked for while it does), and what their
    // last RANKED match gave them, until the next match (XpAsks::Known).
    XpAsks::Known ShowXp();
    // On the game's thread: that match is over, `match` its number on the
    // server (OnlineReplayAnswers::TakeRankedEnded).
    void RankedEnded(std::int64_t match);
    // On the game's thread: what a RANKED match gave the player that no page
    // showed yet, for a card; once.
    std::optional<XpAsks::Known> TakeXpNews();
    // The game is logged in to WFC and the server gave no RANKED ticket for
    // its profile yet (the site hasn't answered, or a server before 1.3.17):
    // a RANKED draft outside a set would end at once.
    bool RankedTicketMissing();
    // No ticket because mariostrikers.gg has no profile for the player's
    // Discord account, which RANKED needs there (the login of their Discord
    // sign-in never reached it): the launcher's next start or a new Discord
    // sign-in makes it.
    bool RankedNeedsSiteProfile();

    // A challenge to this player while the game is in its menus (not in a
    // match, not a set's game): what the host's card asks, or none.
    struct Invitation
    {
        std::int64_t match = 0;
        std::string from;  // the challenger's name
        std::string avatar; // the challenger's Discord picture (URL), or empty
        std::string mii;    // their Mii's record (base64) when they have no Discord picture, or empty
        std::string rules; // the rule set and what it plays by
        bool rematch = false; // the set they played last, again
        bool random = false;  // their search for a random opponent asks this player
        // The set's turn (servers from 1.3.3): 1 the player's, 0 the
        // challenger's (who picked the stadium), -1 not said. A rematch that
        // is the player's turn: their accept picks its stadium, from
        // `stadium` (the set's).
        int turn = -1;
        std::string stadium;
        // The challenger lets anyone watch the set: the player's accept says
        // whether they do too (LetWatch).
        bool viewable = false;
    };
    std::optional<Invitation> PendingInvitation();
    // The card's answer. An accept is also the player's Ready to play!: the
    // set then goes, and TakeSetStart() starts it in this game. `stadium`:
    // the one picked for a rematch that is the player's turn (empty: none).
    void Answer(std::int64_t match, bool accept, const std::string& stadium = {});

    // A party's set that waits for every computer's READY (its ready check,
    // ProfileMatch::ReadyCheck) while this game is in its menus: who is in
    // it and how each answered, for the host's card; and, for a few seconds
    // after, how it ended. None outside one.
    struct ReadyCheck
    {
        std::int64_t match = 0;
        bool coop = false, rematch = false, random = false;
        std::string rules;     // as Invitation::rules
        std::string cpu_skill; // a co-op set's CPU (MatchRules::skill)
        // A computer of the set: its player (a leader or an online partner)
        // and, with `players` 2, their local player 2, who has no answer of
        // their own.
        struct Computer
        {
            std::int64_t player = 0;
            std::string name, avatar, mii, country;
            bool you = false;
            int players = 1;
            std::string answer; // "ready", "waiting" or "not_now"
        };
        // The side that started it, on top, and the other one (none in a
        // co-op set: the CPU); `top_yours`: the top side is the player's.
        std::vector<Computer> top, bottom;
        bool top_yours = false;
        std::string starter; // who started it
        bool you_started = false;
        // The player's computer still owes its answer (READY or NOT NOW).
        bool you_answer = false;
        // Everybody so far lets anyone watch the set: the player's READY says
        // whether they do too (LetWatch).
        bool viewable = false;
        // The challenged leader of a rematch that is their turn: their READY
        // picks its stadium (from `stadium`, the set's).
        bool pick = false;
        std::string stadium;
        // When it stops waiting.
        std::chrono::steady_clock::time_point deadline{};
        // How it ended, empty while it waits: "go", "declined", "expired" or
        // "cancelled"; by whom (a NOT NOW or a call-off; empty: nobody's, its
        // parties changed or it ran out).
        std::string ended;
        std::string ended_by;
        std::int64_t ended_by_id = 0;
        bool ended_by_you = false;
    };
    std::optional<ReadyCheck> CurrentReadyCheck();
    // The player's computer's answer to the ready check: READY (`stadium`
    // as Answer's) or NOT NOW. The starter calls it off with CancelRequest.
    void AnswerReadyCheck(std::int64_t match, bool ready, const std::string& stadium = {});
    // On the game's thread: the game plays a match (no cards or reminders).
    bool InMatch();
    // What the host shows in a message (an answer the server did not take),
    // once.
    std::optional<std::string> TakeNotice();

private:
    CompetitiveHost(std::string server, std::string token, std::string player, Log log);
    void Run();
    void Work(ProfileService& api);
    void AskRankedStandings(ProfileService& api, std::chrono::steady_clock::time_point now);
    void AskRankedRules(ProfileService& api, std::chrono::steady_clock::time_point now);
    void AskRankedStadium(ProfileService& api, std::chrono::steady_clock::time_point now);
    void AskOwnElo(ProfileService& api, std::chrono::steady_clock::time_point now);
    void AskXp(ProfileService& api, std::chrono::steady_clock::time_point now);
    // When the next ask after a rated RANKED series is due (none: max).
    std::chrono::steady_clock::time_point RatedDue() const;
    // That ask came: the player's ELO, and in RANKED the standings, are
    // asked now.
    void TakeRatedAsk(std::chrono::steady_clock::time_point now);
    void Said(const std::string& line);
    // Wakes the worker for new work (no wake-up gets lost while it works).
    void Kick();
    // With mutex_ held: the game is due to say it is ready for match_.
    bool ReadyDue() const;

    const std::string server_, token_, player_;
    const Log log_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false, kick_ = false;
    // The game closes while its set waits for it: the worker's last call calls
    // the set off; during its match, its last call reports the series with
    // the game in play as broken off (withdrawn_ once they are through).
    bool withdraw_on_stop_ = false, withdrawn_ = false;
    bool finished_ = false; // the worker is done
    // Stops the worker: its last calls go out (or time out); no join.
    void Stop();
    std::shared_ptr<class HttpCancel> cancel_;
    std::thread worker_;

    // Shared with the worker.
    std::optional<ProfileMatch> match_; // the accepted match, as the server knows it
    std::optional<ChargedCompetitiveRules> rules_;
    std::uint64_t rules_version_ = 0;
    unsigned login_profile_ = 0; // the game's WFC login
    std::string login_ticket_;
    unsigned proven_profile_ = 0; // the login the server took as proof
    std::string proven_ticket_, refused_ticket_;
    bool paired_ = false;
    // What the game is doing, for the server's lists: "game", or "match"
    // from a match's loading until it is unloaded (no challenges then).
    std::string activity_ = "game";
    std::string match_kind_; // in a match: its kind (MatchKindOf)
    std::string screen_;     // outside one: the screens it shows (ScreenOf)
    // In a set: the game of its series being played, or last played between
    // two; 0 outside a set's series.
    int set_game_ = 0;
    // A challenge to answer in the game's menus, the card's answer still to
    // send and the last one sent.
    std::optional<Invitation> invitation_;
    bool let_watch_ = false; // LetWatch
    std::int64_t answer_match_ = 0, answered_match_ = 0;
    bool answer_accept_ = false;
    bool answer_ready_check_ = false; // the answer is to a ready check
    // The ready check the server shows for the player's set, the end of the
    // last one this game showed (until ready_check_until_) and the set whose
    // ready check this computer answered.
    std::optional<ReadyCheck> ready_check_;
    std::chrono::steady_clock::time_point ready_check_until_{};
    std::int64_t ready_check_answered_ = 0;
    bool ready_check_ready_ = false; // that answer: READY (else NOT NOW)
    std::string answer_stadium_;
    // A set that went for this game to start (TakeSetStart), the last go
    // started (go_at, or the set's id), and a PlayAgain still to send.
    std::optional<SetStart> set_start_;
    std::int64_t started_go_ = 0;
    std::int64_t again_match_ = 0;
    bool again_rematch_ = false, again_ready_check_ = false;
    std::string again_stadium_;
    std::int64_t call_off_match_ = 0; // CallOff still to send
    // What the player asked for in this game and waits for (PendingRequest):
    // its kind, its set (a rematch's or challenge's, 0 until the server took
    // it), the opponent, since and until when, whether a match this game
    // started calls it off, and whether the player cancelled it.
    struct Ask
    {
        RequestKind kind = RequestKind::Rematch;
        std::int64_t match = 0;
        std::string opponent;
        std::chrono::steady_clock::time_point since{}, deadline{};
        bool match_started = false;
        bool cancelled = false;
    };
    std::optional<Ask> ask_;
    // A challenge and a search still to send.
    std::optional<ChallengeRequest> challenge_send_;
    std::optional<SearchRequest> search_send_;
    // The game closes while it waits: the worker's last call calls it off
    // (the challenge or rematch; a search stops).
    std::int64_t withdraw_ask_ = 0;
    bool stop_search_on_stop_ = false;
    // The RANKED queue: the player's place as the server said it last, what
    // is still to send (a join or a stay with the game's id, a leave with
    // what for, an answer, why the match fell through), a go and a notice for
    // the game (and the notice the server still has, told already), when to
    // say the game is ready next, whether it met the opponent's, whether the
    // server paired the games and the opponent's profile; the game closes in
    // it: the last call leaves it.
    std::optional<QueueStatus> queue_;
    std::optional<std::string> queue_join_, queue_stay_, queue_leave_, queue_failed_;
    std::string queue_via_;
    std::optional<bool> queue_answer_;
    bool queue_go_ = false;
    std::optional<std::string> queue_notice_;
    std::string queue_told_;
    std::chrono::steady_clock::time_point next_queue_ready_{};
    bool queue_met_ = false;
    unsigned queue_opponent_ = 0;
    std::optional<QueueWaiting> others_waiting_, others_searching_;
    std::chrono::steady_clock::time_point queue_refused_{}; // the last NOT NOW or leave
    bool queue_server_ = false;
    bool queue_paired_ = false;
    bool leave_queue_on_stop_ = false, keep_queue_for_launcher_ = false;
    // With mutex_ held: the server's word on the queue (an answer of its
    // own, or the match check's: `server_time` its clock, 0 none).
    void TakeQueue(const RankedQueueStatus& status, std::int64_t server_time);
    void QueueCalls(ProfileService& api);
    std::optional<std::string> notice_;
    struct Report
    {
        std::int64_t match = 0;
        std::vector<MatchGame> games;
    };
    std::vector<Report> reports_; // series played, to report
    std::string last_said_;
    std::chrono::steady_clock::time_point next_match_{}, next_ready_{};
    // RANKED outside a set: whether the game is in it, the opponent's WFC
    // profile in the draft (0 none yet), the standings the server gave, how
    // often it was asked and when next (until it knows them, a few times).
    bool ranked_on_ = false;
    unsigned ranked_opponent_ = 0;
    unsigned ranked_own_ = 0; // the player's WFC profile in RANKED: the login's, 0 before it
    std::optional<RankedStandings> ranked_;
    int ranked_asks_ = 0;
    std::chrono::steady_clock::time_point next_ranked_{};
    // The RANKED draft this game hosts and whose stadium is left to chance:
    // the opponent's WFC profile (0 none), how often the server was asked for
    // its stadium and when next, and the stadium it drew (eStadiumID), for
    // the game to take. Never asked again on a server without preferences.
    unsigned stadium_for_ = 0;
    int stadium_asks_ = 0;
    std::chrono::steady_clock::time_point next_stadium_{};
    std::optional<int> stadium_;
    bool stadium_unasked_ = false;
    // The official RANKED rules the server gave last, their version (each
    // change) and the one the game took; when to ask again.
    std::optional<RankedRules> official_;
    unsigned official_version_ = 0, official_taken_ = 0;
    std::chrono::steady_clock::time_point next_official_{};
    // The player's ELO as the server gave it last (for the game's WFC
    // login), its version and the one the game took; when to ask again
    // (never, on a server before 1.3.9).
    std::optional<std::int64_t> own_elo_;
    // And the player's Discord picture (URL, empty for none) with it, for a
    // set's RANKED rows.
    std::string own_avatar_;
    unsigned own_elo_profile_ = 0, own_elo_version_ = 0, own_elo_taken_ = 0;
    std::chrono::steady_clock::time_point next_own_elo_{};
    bool own_elo_unasked_ = false;
    // A RANKED series this game saw end outside a set (its module's count,
    // game thread only), when, and how many of the asks after it
    // (kRatedAfter) went: the site rates it within seconds.
    unsigned rated_series_ = 0;
    std::chrono::steady_clock::time_point rated_from_{};
    std::size_t rated_asks_ = 0;
    XpAsks xp_;
    // The player's latest RANKED ticket (asked with their ELO), its version
    // and the one the game took; whether the log said there is none.
    std::optional<SignedRankedTicket> own_ticket_;
    unsigned own_ticket_version_ = 0, own_ticket_taken_ = 0;
    bool own_ticket_missing_said_ = false;
    // The server's last answer: no ticket for want of a mariostrikers.gg
    // profile (for own_elo_profile_).
    bool own_needs_site_profile_ = false;

    // A set's game: the set, the module's stage of it (ChargedSetStage), the
    // series reports not out yet, whether the set was called off or its
    // Ready to play! taken back, and since when it is done.
    std::int64_t set_ = 0;
    int set_stage_ = 0;
    int set_popup_ = -1;
    int unsent_ = 0;
    // The set this player plays as their party's partner (2v2): its
    // leader reports it and calls it off.
    std::int64_t partner_set_ = 0;
    // The set of two parties the log named last.
    std::int64_t team_said_ = 0;
    // The last set of two against one (the worker's): its rematch asks every
    // computer READY, whoever asks for it.
    std::int64_t uneven_set_ = 0;
    bool set_called_off_ = false, set_unready_ = false;
    // Why it was called off, as the server showed the opponent then.
    SetEnd::How called_off_how_ = SetEnd::How::CalledOff;
    // The set's opponent and series length, kept once the server has gone
    // on from the set (for the Discord status of its last screens).
    std::string set_opponent_;
    std::string set_opponent_avatar_, set_opponent_mii_;
    std::string set_leader_; // a partner's set: their leader's name
    // A co-op set against the CPU: 1 this player leads it, 2 they are its
    // partner (whose leader asks for the rematch), 0 none; the CPU's skill.
    int set_coop_ = 0;
    std::string set_cpu_skill_;
    MarioStrikersStanding set_own_standing_, set_opponent_standing_;
    std::string set_own_country_, set_opponent_country_;
    SetStatus::Member set_partner_, set_opponent_partner_;
    int set_players_ = 0;
    int set_games_ = 0;
    // Its turn and stadium (ProfileMatch::first_pick, MatchRules::stadium),
    // for the rematch's.
    std::string set_first_pick_, set_stadium_;
    std::string set_rules_; // SetEnd::rules
    std::chrono::steady_clock::time_point set_done_{};

    // The game's thread only.
    std::uint64_t rules_seen_ = 0;
    unsigned series_setup_ = 0; // ChargedWfcSnapshot::competitive_setups of the series
    std::int64_t series_match_ = 0;
    int series_games_ = 0;
    std::vector<MatchGame> series_;
    bool game_recorded_ = false, series_done_ = true;
    // The series' game length (a time limit), for a game that broke off.
    int series_time_ = 0;
    // The series' game in play as the last Observe saw it (score, clock):
    // broken off if this game closes during it.
    std::optional<MatchGame> playing_;
    // A forfeit to send (its set and games), whether the server answered it,
    // and the set it booked: this player's, or the opponent's (the server
    // showed it).
    std::int64_t forfeit_ = 0;
    std::vector<MatchGame> forfeit_games_;
    bool forfeit_answered_ = false;
    std::int64_t forfeited_ = 0, opponent_forfeited_ = 0;
    // The game's online series (ObserveOnline): how each game ended.
    ChargedOnlineMatchSnapshot online_{};
    bool online_known_ = false;
    // Its number when this series was set up: this series' is a later one.
    unsigned series_online_before_ = 0;
    // With the series about to be reported: its games as the game reported
    // each end (its online series), when that holds at least the games
    // counted here. This host looks once a second and can miss a game's end
    // screen (a sync error right after the whistle unloads the match within
    // it); the last game is broken off when it ended by a lost connection or
    // out of sync.
    void TakeOnlineGames();
};
} // namespace mscharged::platform
