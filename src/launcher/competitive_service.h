#pragma once

#include "platform/profile_service.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace mscharged::launcher
{
// The launcher's side of competitive play, on a background thread: signing in
// to the WFC server's profile service (online.profile_server), the player's
// rule sets and current match, the answers to challenges, and cancellations.
// The launcher polls Snapshot() every frame; requests run one at a time.
class CompetitiveService
{
public:
    enum class State
    {
        NoServer,    // online.profile_server is empty
        Connecting,  // asking the server what it offers, or resuming the saved session
        Unavailable, // no answer, or no profile service there (error says why); tried again later
        SignedOut,
        SigningIn, // the browser page is open (code, url)
        SignedIn,
    };

    struct Status
    {
        State state = State::NoServer;
        std::string server;
        platform::ProfileServerInfo info;
        std::string error;           // the last failure, for a notice
        std::uint64_t error_serial = 0;
        std::string code, url;       // SigningIn: the code both screens show, the page
        std::uint64_t sign_in = 0;   // a new value: a new page to open in the browser
        // Signed in with a Mii: Discord being connected to the profile (code
        // and url as for SigningIn), and why the last try didn't (a Discord
        // account with a profile of its own).
        bool connecting_discord = false;
        std::string connect_error;
        // Why the last Mii sign-in failed (the server takes no more for now,
        // no answer...), for the page that asked; empty after a new one.
        std::string mii_error;
        platform::ProfilePlayer player;
        // Where RANKED needs a mariostrikers.gg profile and the site has none
        // for the player (its answer for one of their WFC profiles, servers
        // from 1.3.20): the RANKED queue would refuse them.
        bool needs_site_profile = false;
        std::vector<platform::RuleSet> rule_sets;
        std::optional<platform::ProfileMatch> match;
        // The RANKED queue (servers from 1.3.43, `queue_server`): the
        // player's place in it (its `notice`: there was no match, the player
        // says whether they stay, JoinQueue, or leave), since when they wait
        // and until when its offer runs (this computer's clock), and how many
        // others wait, the longest since `others_since`; `queue_refused`: when
        // the player last said NOT NOW or left (RankedQueueWaiterRefused).
        // Told once each (their serials change): how the player's stay ended
        // when it wasn't their doing (`queue_ended`, its outcome), and why a
        // join failed.
        bool queue_server = false;
        std::optional<platform::RankedQueueEntry> queue;
        std::chrono::steady_clock::time_point queue_since{}, queue_deadline{}, others_since{}, queue_refused{};
        int others_waiting = 0;
        std::int64_t others_since_at = 0; // the longest waiter's since by the server's clock (who it is)
        // Others in the game's own RANKED search (games before the queue,
        // servers from 1.3.44) whom this player's game would meet there, the
        // longest since `searching_since` (by the server's clock too).
        int others_searching = 0;
        std::chrono::steady_clock::time_point searching_since{};
        std::int64_t searching_since_at = 0;
        std::string queue_ended, queue_error;
        std::uint64_t queue_ended_serial = 0, queue_error_serial = 0;
        // The Discord friends (SetDiscordFriends) who have signed in to
        // Recharged, by name.
        std::vector<platform::ProfilePlayer> discord_players;
        // Signed out (LookUpMiis): which of the game save's Miis (their WFC
        // profiles, `known_asked`: the list answered) play for a profile
        // already, and how it signs in again ("game", "discord", "test").
        // No answer (`known_asked` empty) from a server before 1.2.4.
        std::vector<std::pair<std::uint32_t, std::string>> known_miis;
        std::vector<std::uint32_t> known_asked;
        // The last sign-in made the profile (a Discord account new here),
        // or brought back the one the Discord account had (a profile made a
        // moment ago went into it): `sign_ins` counts them, so the page reacts
        // to each once.
        bool created = false, welcome_back = false;
        std::uint64_t sign_ins = 0;
        // Connecting Discord found that the Discord account has a profile of
        // its own and the one signed in has played: the player chooses
        // (TakeOver, or DropDiscordChoice to keep things as they are).
        struct DiscordChoice
        {
            platform::ProfilePlayer player; // the Discord account's profile
            std::string takeover;
        };
        std::optional<DiscordChoice> discord_choice;
        // What brings the signed-in profile back on this computer (servers
        // from 1.3.0, asked at each sign-in): its face and its Miis' online
        // slots. `restore_serial` changes with each answer.
        platform::ProfileRestore restore;
        std::uint64_t restore_serial = 0;
        // CheckName's last answer: whether `name` is free (nullopt: not known).
        std::string checked_name;
        std::optional<bool> name_free;
        // Why the last change of the profile failed (a taken name...), for the
        // page; `profile_serial` changes with every finished one.
        std::string profile_error;
        std::uint64_t profile_serial = 0;
        // The player's titles on mariostrikers.gg (LoadTitles; none before
        // they came), and why the last load or pick (PickTitle) failed, for
        // the title's list; `titles_serial` changes with every finished one.
        std::optional<platform::MarioStrikersTitles> titles;
        bool titles_loading = false, title_picking = false;
        std::string title_error;
        std::uint64_t titles_serial = 0;
        // The player's XP on mariostrikers.gg, theirs alone (LoadXp; none
        // before it came, and without any).
        std::optional<platform::MarioStrikersXp> xp;
        // The player's stadium preferences for RANKED (LoadStadiums; none
        // before they came, and from a server without them).
        std::optional<platform::StadiumPreferences> stadiums;
        bool busy = false;           // an action is running
        std::uint64_t serial = 0;    // changes with every change
    };

    // `session_file`: where the session of this settings file is kept;
    // `discord_link_file`: where a Discord sign-in's tokens link the Discord
    // friends (platform::DiscordLinkFile), before it counts as signed in.
    CompetitiveService(std::filesystem::path session_file, std::filesystem::path discord_link_file);
    ~CompetitiveService();
    CompetitiveService(const CompetitiveService&) = delete;
    CompetitiveService& operator=(const CompetitiveService&) = delete;

    // The server to use, as online.profile_server has it; a different one
    // starts again (its own saved session, if any).
    void SetServer(const std::string& server);
    // Signed out: the Discord sign-in. Signed in with a Mii: connects
    // Discord to that profile (the sign-in with its session), which stays
    // signed in meanwhile.
    void SignIn();
    void TestSignIn(const std::string& name);
    // Without Discord: a new profile by `name` (1-32 characters), for the
    // Mii the player chose; a failure goes to Status::mii_error.
    void MiiSignIn(const std::string& name);
    // Continue with a Mii of the game save that plays for a profile: its
    // online slot's login (platform::ReadOnlineSlot). A failure goes to
    // Status::mii_error.
    void SaveSignIn(std::uint64_t user_id, std::string gsbrcd);
    // The answer to Status::discord_choice: the profile signed in goes into
    // the Discord account's, whose name, face and friend code it gets; or
    // nothing changes.
    void TakeOver();
    void DropDiscordChoice();
    // Whether `name` is free now (Status::name_free), for the hint while it is typed.
    void CheckName(std::string name);
    // The profile's name and face; a failure goes to Status::profile_error.
    void Rename(std::string name);
    void ChooseMii(std::string record);
    // The profile goes on without Discord.
    void DisconnectDiscord();
    // An old save's Mii, imported while signed in: its profile goes into this one.
    void TakeOverSave(std::uint64_t user_id, std::string gsbrcd);
    void StopSignIn();
    void SignOut();
    // The player's Discord friends (DiscordFriends): who of them plays
    // Recharged is looked up now and then.
    void SetDiscordFriends(std::vector<std::string> discord_ids);
    // Signed out: asks which of these WFC profiles (the game save's Miis)
    // play for a profile already (Status::known_miis), once per list.
    void LookUpMiis(std::vector<std::uint32_t> profile_ids);
    // Trades the Discord Social SDK's code (with its verifier and redirect)
    // or refresh token for its tokens; `done` gets them on the worker, or
    // the failure's words and whether Discord refused (the link has to be
    // made again). Dropped with a change of server (not by signing out).
    using DiscordTraded =
        std::function<void(const platform::DiscordTokens& tokens, const std::string& error, bool refused)>;
    void TradeDiscordToken(std::string code, std::string verifier, std::string redirect_uri,
                           std::string refresh_token, DiscordTraded done);
    // The set's Ready to play! (or taking it back): once more after its game
    // could not start. These act on the match `match_id` (the one the player
    // saw), and do nothing when another one is current by the time they run.
    void ReadyToPlay(std::int64_t match_id, bool ready);
    // `stadium`: picked for a rematch that is the player's turn (empty: none).
    // `viewable`: the player lets anyone watch it too (ProfileMatch::viewable).
    void Accept(std::int64_t match_id, const std::string& stadium = {}, bool viewable = false);
    void Decline(std::int64_t match_id);
    void CancelMatch(std::int64_t match_id);
    // The flag beside the player's name: "auto", "none" or a country's two
    // capital letters (ProfileService::ChooseCountry).
    void ChooseCountry(std::string choice);
    // The RANKED queue: join it (`game`: the image's first four characters,
    // `via`: "launcher", or "notice" for the TAKE IT of someone waiting; a
    // failure goes to Status::queue_error), answer its offer, leave it
    // (`left_for`: what for, as the server keeps it; empty: only left).
    void JoinQueue(std::string game, std::string via);
    void AnswerQueue(bool accept);
    void LeaveQueue(std::string left_for = {});
    // The launcher closes for good (the game, started instead, keeps the
    // place): the player's place in the RANKED queue is left, so nobody
    // is offered a match against them. Waits at most `wait`.
    void LeaveQueueForExit(std::chrono::milliseconds wait);
    // The titles the player can pick on mariostrikers.gg (Status::titles),
    // and their pick of `code` (empty: no title) with a Discord token from
    // the link this computer keeps (platform::FreshDiscordAccessToken).
    void LoadTitles();
    void PickTitle(std::string code);
    // The player's XP (Status::xp).
    void LoadXp();
    // The stadium preferences (Status::stadiums), and the player's change of
    // them: shown at once, and the server's again when it refuses them.
    void LoadStadiums();
    void ChooseStadiums(platform::StadiumPreferences preferences);
    Status Snapshot() const;

private:
    using Task = std::function<void(platform::ProfileService&)>;
    // Runs `task` on the worker with the API of the current server and
    // session, unless SetServer chose another server first; `action` shows
    // the page busy meanwhile.
    void Post(Task task, bool action);
    void Run();
    void Poll(platform::ProfileService& api);
    // Whether the sign-in `id` is still the one waited for (not stopped).
    bool SignInStillAsked(const std::string& id) const;
    void Connect(platform::ProfileService& api);
    void Signed(platform::ProfileService& api, const std::string& token, const platform::ProfilePlayer& player,
                bool created = false, bool welcome_back = false);
    // Runs `change` (a call that changes the profile) as an action: its player
    // goes to Status::player, its failure to Status::profile_error.
    void ChangeProfile(std::function<platform::ProfilePlayer(platform::ProfileService&)> change);
    void Fail(const std::exception& error);
    void SignedOutHere(const char* reason);
    void Change(const std::function<void(Status&)>& change);
    // The queue as the server told it (`server_time`: its clock, 0 when the
    // answer has none) into `status`.
    static void TakeQueue(Status& status, const platform::RankedQueueStatus& queue, std::int64_t server_time);

    const std::filesystem::path session_file_;
    const std::filesystem::path discord_link_file_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    struct Queued
    {
        std::uint64_t generation;
        Task task;
        bool action;
    };
    std::deque<Queued> tasks_;
    Status status_;
    std::string token_;
    std::vector<std::uint32_t> known_asking_; // LookUpMiis' list, asked or being asked
    std::optional<platform::StadiumPreferences> choosing_; // ChooseStadiums', not on its way yet
    std::uint64_t generation_ = 0; // SetServer starts a new one; older work is dropped
    std::uint64_t running_ = 0;    // the generation of the task the worker runs
    std::string sign_in_id_;       // the sign-in being waited for
    int poll_interval_ = 2;        // seconds between asks while signing in
    std::chrono::steady_clock::time_point next_poll_{};
    std::chrono::steady_clock::time_point next_me_{}, next_discord_{};
    std::vector<std::string> discord_ids_; // SetDiscordFriends
    std::shared_ptr<platform::HttpCancel> cancel_; // the running call's
    bool stop_ = false;
    std::thread worker_;
};
} // namespace mscharged::launcher
