#include "platform/competitive_host.h"

#include "bootstrap/texts.h"

#include "platform/game_release.h"
#include "platform/http_client.h"
#include "platform/game_screen.h"
#include "platform/match_kind.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <tuple>
#include <utility>

namespace mscharged::platform
{
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace
{
// The server keeps a ready game for 30 seconds; the game says it every 10.
constexpr auto kReadyEvery = 10s;
constexpr auto kMatchEvery = 10s;
// In the game's menus a challenge reaches the card sooner.
constexpr auto kMenuMatchEvery = 4s;
// A set's game on its way to the opponent's checks the set often: when the
// opponent leaves it, this game leaves it within seconds.
constexpr auto kSetWaitEvery = 2s;
// How often a game on its way to RANKED for the queue's offer says it is
// online for it.
constexpr auto kQueueReadyEvery = 5s;
// A closing game takes this long at most to take the player's Ready to play!
// back.
constexpr auto kWithdrawWait = 2s;
constexpr auto kRetry = 15s;
// A RANKED match's standings the server doesn't know yet (it asks the site
// in the background, which can take a while: after the server starts, for a
// player it has not seen): asked kRankedSoonAsks times kRankedAgain apart,
// then kRankedLater apart, about two minutes in all (the draft's time).
constexpr int kRankedSoonAsks = 5, kRankedAsks = kRankedSoonAsks + 12;
constexpr auto kRankedAgain = 3s, kRankedLater = 10s;
// A hosted draft's stadium: asked again this often after a failure.
constexpr int kStadiumAsks = 5;
constexpr auto kStadiumAgain = 3s;
// The official RANKED rules change rarely: asked this often.
constexpr auto kOfficialEvery = 60s;
// How often the player's own ELO is asked; in RANKED with their RANKED
// ticket, so that the one their draft sends is at most this old (a draft
// takes two tickets signed at most two minutes apart).
constexpr auto kOwnEloEvery = 60s;
constexpr auto kOwnTicketEvery = 30s;
// After a RANKED series outside a set: the server sends it to mariostrikers.gg
// as both games end and asks the players' standings again 5, 15 and 45
// seconds after the site took it, so they are asked here a little after.
constexpr std::array kRatedAfter{8s, 20s, 50s};
// cGame's eGameState.
constexpr int kGamePreGame = 0, kGameKickoff = 1, kGameEnd = 3, kGameUnloading = 4, kGamePlay = 5;
// GameInfoManager::eGameMode: the title screen's demo match.
constexpr int kModeDemo = 2;
// A set's game waits this long for its last report before it ends the set
// anyway.
constexpr auto kEndWait = 20s;
// A rematch or challenge the player asked for waits this long for the
// opponent's answer; then the game calls it off (the server would keep a
// rematch for 10 minutes, a challenge for 2 hours).
constexpr auto kRematchWait = 60s;
// How a ready check ended stays on its card this long.
constexpr auto kReadyCheckEndShown = 3s;

// How a rematch or challenge the player asked for ended, as its notice.
enum class AskEnd
{
    Declined,
    NoAnswer,
    OpponentGone,
    CalledOff,
    MatchStarted,
    Cancelled,
};

std::string AskNotice(bool challenge, AskEnd end, const std::string& name)
{
    const texts::Arg who{"name", name};
    switch (end)
    {
    case AskEnd::Declined:
        return challenge ? texts::T("menus.messages.your_challenge_declined", {who})
                         : texts::T("menus.messages.rematch_declined", {who});
    case AskEnd::NoAnswer:
        return challenge ? texts::T("menus.messages.your_challenge_no_answer", {who})
                         : texts::T("menus.messages.rematch_no_answer", {who});
    case AskEnd::OpponentGone:
        return challenge ? texts::T("menus.messages.your_challenge_opponent_gone", {who})
                         : texts::T("menus.messages.rematch_opponent_gone", {who});
    case AskEnd::MatchStarted:
        return challenge ? texts::T("menus.messages.your_challenge_match_started", {who})
                         : texts::T("menus.messages.rematch_match_started", {who});
    case AskEnd::Cancelled:
        return challenge ? texts::T("menus.messages.your_challenge_cancelled", {who})
                         : texts::T("menus.messages.rematch_cancelled", {who});
    case AskEnd::CalledOff: break;
    }
    return challenge ? texts::T("menus.messages.your_challenge_called_off", {who})
                     : texts::T("menus.messages.rematch_called_off", {who});
}

// A set's rules as its cards say them: the rule set and what it plays by.
std::string SetRules(const ProfileMatch& match)
{
    return texts::T("menus.sets.rules", {{"rule_set", match.rule_set}, {"rules", DescribeRules(match.rules)}});
}

// The log's words for why the game calls it off.
const char* AskEndWhy(AskEnd end)
{
    return end == AskEnd::Cancelled ? "the player cancelled it"
         : end == AskEnd::MatchStarted ? "the player started another match"
                                       : "no answer in time";
}

// A set's ready check as the host's card shows it: each computer's player
// by name (the player's own is the one the set names nobody else for), the
// starter's side on top.
CompetitiveHost::ReadyCheck MakeReadyCheck(const ProfileMatch& match, const std::string& own_name,
                                           std::chrono::steady_clock::time_point now)
{
    using Check = CompetitiveHost::ReadyCheck;
    const auto& ready = match.ready_check;
    Check check;
    check.match = match.id;
    check.coop = match.coop;
    check.rematch = match.rematch_of != 0;
    check.random = match.random;
    check.rules = texts::T("menus.sets.rules", {{"rule_set", match.rule_set}, {"rules", DescribeRules(match.rules)}});
    check.cpu_skill = match.rules.skill;
    const ProfilePlayer* others[] = {&match.opponent, &match.team.partner, &match.team.opponent_partner};
    const auto seat = [&](const ProfileMatch::ReadyCheck::Computer& computer) {
        Check::Computer made;
        made.player = computer.player_id;
        made.players = std::max(1, computer.players);
        made.answer = computer.answer;
        const ProfilePlayer* who = nullptr;
        for (const ProfilePlayer* other : others)
            if (other->id != 0 && other->id == computer.player_id) who = other;
        if (who)
        {
            made.name = who->name.empty() ? who->discord : who->name;
            made.avatar = who->avatar_url;
            made.mii = who->mii_data;
            made.country = who->country;
        }
        else
        {
            made.you = true;
            made.name = own_name;
            made.country = match.you_country;
        }
        return made;
    };
    std::string starter_team = "yours";
    for (const auto& computer : ready.computers)
        if (computer.player_id == ready.started_by) starter_team = computer.team;
    check.top_yours = starter_team == "yours";
    for (const auto& computer : ready.computers)
    {
        Check::Computer made = seat(computer);
        if (computer.player_id == ready.started_by)
        {
            check.starter = made.name;
            check.you_started = made.you;
        }
        if (computer.player_id == ready.ended_by)
        {
            check.ended_by = made.name;
            check.ended_by_id = computer.player_id;
            check.ended_by_you = made.you;
        }
        if (made.you && made.answer == "waiting" && match.state == "challenged" && computer.player_id != ready.started_by)
            check.you_answer = true;
        (computer.team == starter_team ? check.top : check.bottom).push_back(std::move(made));
    }
    check.viewable = match.viewable;
    check.pick = match.state == "challenged" && match.side == "challenged" && !match.Partner() && !match.coop
              && match.rematch_of != 0 && match.first_pick == "you" && match.tournament.id == 0;
    check.stadium = match.rules.stadium;
    check.deadline = now + std::chrono::seconds(ready.expires_in);
    check.ended = match.state == "challenged" ? std::string()
                : match.state == "accepted"   ? std::string("go")
                : match.state == "declined"   ? std::string("declined")
                : match.state == "expired"    ? std::string("expired")
                                              : std::string("cancelled");
    return check;
}

// The launcher's GoKey: each go of a set (it can go again after a Ready to
// play! taken back) has its own.
std::int64_t GoKey(const ProfileMatch& match) { return match.go_at ? match.go_at : match.id; }

// The log's words for a set's stage (ChargedSetStage).
std::string StageText(int stage, int popup)
{
    switch (stage)
    {
    case CHARGED_SET_BOOT: return "on its way (title, main menu or online menu)";
    case CHARGED_SET_MII: return "the main menu went online";
    case CHARGED_SET_OVERLAY: return "the Mii is chosen";
    case CHARGED_SET_LOGIN: return "logging in to WFC";
    case CHARGED_SET_SEARCH: return "searching RANKED for the opponent";
    case CHARGED_SET_PLAYING: return "the match is set up";
    case CHARGED_SET_OVER: return "back from the match";
    case CHARGED_SET_FAILED: return "stopped at popup " + std::to_string(popup);
    case CHARGED_SET_LEFT: return "the player left the search (Back)";
    default: return "stage " + std::to_string(stage);
    }
}

bool SameRules(const std::optional<ChargedCompetitiveRules>& a, const std::optional<ChargedCompetitiveRules>& b)
{
    if (a.has_value() != b.has_value()) return false;
    return !a || std::memcmp(&*a, &*b, sizeof *a) == 0;
}

bool SameRanked(const std::optional<CompetitiveHost::RankedRules>& a,
                const std::optional<CompetitiveHost::RankedRules>& b)
{
    if (a.has_value() != b.has_value()) return false;
    return !a || (a->name == b->name && a->key == b->key && a->about == b->about && SameRules(a->rules, b->rules));
}

GameTeamStats TeamStatsOf(const ChargedTeamStats& stats)
{
    GameTeamStats out;
    out.shots_on_goal = stats.shots_on_goal;
    out.skillshots = stats.skillshots;
    out.hits = stats.hits;
    out.steals = stats.steals;
    out.mega_strikes = stats.mega_strikes;
    out.mega_strike_goals = stats.mega_strike_goals;
    out.possession = stats.possession;
    return out;
}

// A server before 1.3.16 refuses games' stats (422 for the unknown fields):
// the games without them. False when they had none.
bool DropStats(std::vector<MatchGame>& games)
{
    bool dropped = false;
    for (auto& game : games)
        if (game.my_stats || game.opponent_stats)
        {
            game.my_stats = game.opponent_stats = std::nullopt;
            dropped = true;
        }
    return dropped;
}
} // namespace

std::unique_ptr<CompetitiveHost> CompetitiveHost::Start(const std::string& server_setting,
                                                        const std::filesystem::path& session_file, Log log,
                                                        std::string* off)
{
    auto fail = [off](const std::string& reason) -> std::unique_ptr<CompetitiveHost> {
        if (off) *off = reason;
        return nullptr;
    };
    if (server_setting.empty()) return fail("no profile server (online.profile_server)");
    std::string error;
    const auto server = ProfileServerAddress(server_setting, &error);
    if (!server) return fail("online.profile_server: " + error);
    const auto session = LoadProfileSession(session_file);
    if (!session || session->server != *server) return fail("not signed in (the launcher's Online pages)");
    return std::unique_ptr<CompetitiveHost>(
        new CompetitiveHost(*server, session->token, session->player_name, std::move(log)));
}

CompetitiveHost::CompetitiveHost(std::string server, std::string token, std::string player, Log log)
    : server_(std::move(server)), token_(std::move(token)), player_(std::move(player)), log_(std::move(log))
{
    worker_ = std::thread([this] { Run(); });
}

CompetitiveHost::~CompetitiveHost()
{
    Stop();
    worker_.join();
}

bool CompetitiveHost::StopForExit(std::chrono::milliseconds wait)
{
    Stop();
    std::unique_lock<std::mutex> lock(mutex_);
    return wake_.wait_for(lock, wait, [this] { return finished_; });
}

void CompetitiveHost::KeepQueueForLauncher(bool keep)
{
    std::lock_guard<std::mutex> lock(mutex_);
    keep_queue_for_launcher_ = keep;
}

void CompetitiveHost::Stop()
{
    bool kept = false;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (stop_) return;
        stop_ = true;
        // A set still waiting for this game: the opponent's game hears at once
        // that this one is gone, not only once the server gives up on it.
        withdraw_on_stop_ = set_ && !set_unready_ && set_stage_ != CHARGED_SET_PLAYING && set_stage_ != CHARGED_SET_OVER;
        // A rematch or challenge still waiting for the opponent's answer:
        // called off, so their game drops its question at once; a search
        // stops.
        withdraw_ask_ = ask_ && ask_->kind != RequestKind::Search ? ask_->match : 0;
        stop_search_on_stop_ = ask_ && ask_->kind == RequestKind::Search;
        // A place in the RANKED queue: left, so nobody is offered a game
        // that has gone; one that only waits stays for the launcher when it
        // opens again (it shows the search on). An offer or a match on its
        // way is left: its opponent waits again at once.
        kept = keep_queue_for_launcher_ && queue_ && !queue_join_ && !queue_leave_
            && queue_->state == QueueStatus::State::Waiting;
        leave_queue_on_stop_ = queue_.has_value() && !queue_join_ && !kept;
        // During its match: the series with the game in play broken off, so
        // the server settles the set now and both players are free.
        if (!series_done_ && series_match_ != 0 && playing_)
        {
            auto games = series_;
            games.push_back(*playing_);
            reports_.push_back({series_match_, games});
            series_done_ = true;
        }
        if (withdraw_on_stop_ || withdraw_ask_ || stop_search_on_stop_ || leave_queue_on_stop_ || !reports_.empty())
        {
            wake_.notify_all();
            wake_.wait_for(lock, kWithdrawWait, [this] { return withdrawn_; });
        }
        if (cancel_) cancel_->Cancel();
    }
    wake_.notify_all();
    if (kept) Said("the game closes; its place in the RANKED queue stays for the launcher");
}

void CompetitiveHost::Kick()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        kick_ = true;
    }
    wake_.notify_all();
}

void CompetitiveHost::Said(const std::string& line)
{
    // Each different line once in a row: a server that stays away is not a flood.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (line == last_said_) return;
        last_said_ = line;
    }
    if (log_) log_("Competitive: " + line);
}

bool CompetitiveHost::Observe(const ChargedWfcSnapshot& wfc, const ChargedPresenceSnapshot* presence,
                              std::optional<ChargedCompetitiveRules>& rules)
{
    std::unique_lock<std::mutex> lock(mutex_);
    // The game's login: a new one (another ticket) is proven again.
    const std::string ticket = wfc.logged_in ? std::string(wfc.login_ticket) : std::string();
    const unsigned profile = wfc.logged_in ? wfc.profile_id : 0;
    bool wake = false;
    if (profile != login_profile_ || ticket != login_ticket_)
    {
        login_profile_ = profile;
        login_ticket_ = ticket;
        wake = true;
    }
    // RANKED outside a set: the player's standing is asked, and the
    // opponent's once the draft names them. The player is the login's
    // profile: none before it (the game goes into RANKED from the main menu
    // a moment before it logs in again).
    const bool ranked_on = !set_ && wfc.ranked_online;
    const unsigned ranked = ranked_on ? wfc.ranked_opponent : 0;
    const unsigned own = ranked_on ? profile : 0;
    if (ranked_on != ranked_on_ || ranked != ranked_opponent_ || own != ranked_own_)
    {
        if (!ranked_on || own != ranked_own_) ranked_.reset();
        // Going into RANKED: the player's ELO is asked now, for its draft.
        if (ranked_on && !ranked_on_) next_own_elo_ = {};
        ranked_on_ = ranked_on;
        ranked_opponent_ = ranked;
        ranked_own_ = own;
        ranked_asks_ = 0;
        next_ranked_ = {};
        wake = wake || ranked_on;
    }
    // The draft this game hosts: its stadium is asked at once.
    if (const unsigned stadium_for = set_ ? 0 : wfc.ranked_stadium_for; stadium_for != stadium_for_)
    {
        stadium_for_ = stadium_for;
        stadium_asks_ = 0;
        next_stadium_ = {};
        stadium_.reset();
        wake = wake || stadium_for;
    }

    // The games of a series played by competitive rules, each counted when it
    // ends; the series is reported once one side has won it, or when the
    // match ends before (a player left). A set's games meet in RANKED, which
    // the presence snapshot's `ranked` leaves out (they are unranked): the
    // module's own RANKED flag counts them.
    const bool in_series = presence && wfc.competitive && presence->in_match && wfc.ranked_online;
    if (in_series && wfc.competitive_setups != series_setup_)
    {
        series_setup_ = wfc.competitive_setups;
        series_.clear();
        series_match_ = match_ ? match_->id : 0;
        series_games_ = wfc.competitive_games;
        series_time_ = rules_ && rules_->limit == 0 ? rules_->time : 0;
        game_recorded_ = false;
        series_done_ = series_match_ == 0 || series_games_ < 1;
        playing_.reset();
        series_online_before_ = online_known_ ? online_.series : 0;
    }
    if (in_series && !series_done_)
    {
        const int state = presence->game_state;
        if (state != kGameEnd && state >= 0 && state != kGameUnloading && (wfc.local_side == 0 || wfc.local_side == 1))
        {
            const int mine = wfc.local_side, theirs = 1 - mine;
            MatchGame game;
            game.my_score = presence->scores[mine];
            game.opponent_score = presence->scores[theirs];
            game.my_captain = CaptainKey(presence->teams[mine]);
            game.opponent_captain = CaptainKey(presence->teams[theirs]);
            game.stadium = StadiumKey(presence->stadium);
            game.interrupted = true;
            game.played = series_time_ > 0 ? std::clamp(presence->game_time / float(series_time_), 0.0f, 1.0f) : 0.0f;
            if (!game.my_captain.empty() && !game.opponent_captain.empty() && !game.stadium.empty()) playing_ = game;
        }
        if (state == kGameEnd && !game_recorded_ && (wfc.local_side == 0 || wfc.local_side == 1))
        {
            playing_.reset();
            const int mine = wfc.local_side, theirs = 1 - mine;
            MatchGame game;
            game.my_score = presence->scores[mine];
            game.opponent_score = presence->scores[theirs];
            game.my_captain = CaptainKey(presence->teams[mine]);
            game.opponent_captain = CaptainKey(presence->teams[theirs]);
            game.stadium = StadiumKey(presence->stadium);
            game_recorded_ = true;
            if (!game.my_captain.empty() && !game.opponent_captain.empty() && !game.stadium.empty())
            {
                series_.push_back(game);
                int won = 0, lost = 0;
                for (const auto& played : series_)
                {
                    won += played.my_score > played.opponent_score;
                    lost += played.my_score < played.opponent_score;
                }
                const int needed = series_games_ / 2 + 1;
                if (won >= needed || lost >= needed || int(series_.size()) >= series_games_)
                {
                    TakeOnlineGames();
                    reports_.push_back({series_match_, series_});
                    ++unsent_;
                    series_done_ = true;
                    wake = true;
                }
            }
        }
        else if (state == kGamePreGame || state == kGameKickoff || state == kGamePlay)
            game_recorded_ = false; // the series' next game
    }
    else if (!series_done_ && !(presence && presence->in_match))
    {
        // Left before the series ended (or its last end screen went by
        // unseen): what was played, if anything, and a game that broke off.
        TakeOnlineGames();
        if (!series_.empty())
        {
            reports_.push_back({series_match_, series_});
            ++unsent_;
        }
        series_done_ = true;
        wake = true;
    }

    // A match (not the title screen's demo) keeps challenges away: the
    // server hears of it at once.
    if (presence)
    {
        const char* activity = presence->in_match && presence->mode != kModeDemo ? "match" : "game";
        const char* kind = MatchKindOf(*presence);
        if (activity_ != activity)
        {
            activity_ = activity;
            next_match_ = {};
            wake = true;
            // A match of this game's (not the set the rematch asked for, which
            // goes only once the server shows it accepted) calls the rematch off.
            if (activity_ == "match" && ask_) ask_->match_started = true;
            if (activity_ == "match") xp_.Began(kind && std::string_view(kind) == "ranked");
        }
        // A new kind, screen or game of a set says so with the next heartbeat.
        match_kind_ = kind ? kind : "";
        const char* screen = ScreenOf(*presence);
        screen_ = screen ? screen : "";
    }
    // The set's game: the games counted so far, and the one being played.
    if (!series_done_ && series_match_ != 0)
        set_game_ = int(series_.size()) + (in_series && !game_recorded_ ? 1 : 0);
    else
        set_game_ = 0;

    const bool changed = rules_version_ != rules_seen_;
    if (changed)
    {
        rules_seen_ = rules_version_;
        rules = rules_;
    }

    // A set's game: done once over, failed or called off.
    std::string stage_line;
    if (set_)
    {
        if (wfc.set_stage != set_stage_)
        {
            set_stage_ = wfc.set_stage;
            set_popup_ = wfc.set_popup;
            wake = true;
            stage_line = "set " + std::to_string(set_) + ": " + StageText(set_stage_, set_popup_);
        }
        const bool done = set_stage_ == CHARGED_SET_OVER || set_stage_ == CHARGED_SET_FAILED
                       || set_stage_ == CHARGED_SET_LEFT || set_called_off_;
        if (done && set_done_ == Clock::time_point{})
        {
            set_done_ = Clock::now();
            wake = true;
        }
    }
    lock.unlock();
    if (wake) Kick();
    if (!stage_line.empty()) Said(stage_line);
    return changed;
}

void CompetitiveHost::PlaySet(std::int64_t set)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        set_ = set;
        set_first_pick_.clear();
        set_stadium_.clear();
        next_match_ = {};
    }
    Kick();
    Said("set " + std::to_string(set) + ": the game goes straight to RANKED against the set's opponent");
}

std::optional<CompetitiveHost::RankedStandings> CompetitiveHost::CurrentRanked()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ranked_on_ || !ranked_) return std::nullopt;
    // Asked before the draft named the opponent: the player's own meanwhile.
    if (ranked_->opponent != ranked_opponent_)
    {
        RankedStandings own;
        own.own = ranked_->own;
        own.own_country = ranked_->own_country;
        own.own_avatar = ranked_->own_avatar;
        own.own_name = ranked_->own_name;
        return own;
    }
    return ranked_;
}

std::optional<CompetitiveHost::RankedStadium> CompetitiveHost::TakeRankedStadium()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!stadium_ || !stadium_for_) return std::nullopt;
    return RankedStadium{stadium_for_, *std::exchange(stadium_, std::nullopt)};
}

bool CompetitiveHost::TakeRankedRules(std::optional<RankedRules>& rules)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (official_taken_ == official_version_) return false;
    official_taken_ = official_version_;
    rules = official_;
    return true;
}

bool CompetitiveHost::TakeOwnElo(std::optional<std::int64_t>& elo)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (own_elo_taken_ == own_elo_version_) return false;
    own_elo_taken_ = own_elo_version_;
    elo = own_elo_;
    return true;
}

bool CompetitiveHost::TakeOwnTicket(std::optional<SignedRankedTicket>& ticket)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (own_ticket_taken_ == own_ticket_version_) return false;
    own_ticket_taken_ = own_ticket_version_;
    ticket = own_ticket_;
    return true;
}

bool CompetitiveHost::RankedTicketMissing()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return login_profile_ && (!own_ticket_ || own_elo_profile_ != login_profile_);
}

bool CompetitiveHost::RankedNeedsSiteProfile()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return login_profile_ && own_elo_profile_ == login_profile_ && own_needs_site_profile_;
}

XpAsks::Known CompetitiveHost::ShowXp()
{
    const auto now = Clock::now();
    XpAsks::Known known;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        known = xp_.Show(now);
        if (xp_.Due(now) > now) return known;
        kick_ = true;
    }
    wake_.notify_all();
    return known;
}

void CompetitiveHost::RankedEnded(std::int64_t match)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (set_) return; // the site rates no set
        xp_.Ended(match, Clock::now());
        kick_ = true;
    }
    wake_.notify_all();
}

std::optional<XpAsks::Known> CompetitiveHost::TakeXpNews()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return xp_.TakeNews(Clock::now());
}

std::optional<CompetitiveHost::SetStatus> CompetitiveHost::CurrentSet()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!set_) return std::nullopt;
    if (match_ && match_->id == set_)
    {
        set_opponent_ = match_->opponent.name;
        set_opponent_avatar_ = match_->opponent.avatar_url;
        set_opponent_mii_ = match_->opponent.mii_data;
        set_leader_ = match_->Partner()       ? match_->team.partner.name
                    : match_->CoopPartner() ? match_->opponent.name
                                            : std::string();
        set_coop_ = !match_->coop ? 0 : match_->CoopPartner() ? 2 : 1;
        set_cpu_skill_ = match_->rules.skill;
        set_own_standing_ = match_->you_mariostrikers;
        set_opponent_standing_ = match_->opponent.mariostrikers;
        set_own_country_ = match_->you_country;
        set_opponent_country_ = match_->opponent.country;
        const auto member = [](const ProfilePlayer& player) {
            return SetStatus::Member{player.name, player.country, player.avatar_url, player.mariostrikers};
        };
        set_partner_ = member(match_->team.partner);
        set_opponent_partner_ = member(match_->team.opponent_partner);
        set_players_ = 0;
        if (match_->ready_check.shown)
            for (const auto& computer : match_->ready_check.computers) set_players_ += std::max(1, computer.players);
        set_games_ = match_->rules.games;
        set_first_pick_ = match_->tournament.id ? std::string() : match_->first_pick;
        set_stadium_ = match_->rules.stadium;
        set_rules_ = SetRules(*match_);
    }
    if (set_opponent_.empty()) return std::nullopt;
    SetStatus status;
    status.opponent = set_opponent_;
    status.own_standing = set_own_standing_;
    status.opponent_standing = set_opponent_standing_;
    status.own_country = set_own_country_;
    status.opponent_country = set_opponent_country_;
    status.own_avatar = own_avatar_;
    status.opponent_avatar = set_opponent_avatar_;
    status.partner = set_partner_;
    status.opponent_partner = set_opponent_partner_;
    status.players = set_players_;
    status.led = !set_leader_.empty();
    status.coop = set_coop_ != 0;
    status.games = set_games_;
    // The games this game counted (the game's thread keeps them).
    if (series_match_ == set_)
        for (const auto& game : series_)
        {
            status.won += game.my_score > game.opponent_score;
            status.lost += game.my_score < game.opponent_score;
        }
    return status;
}

std::optional<CompetitiveHost::SetEnd> CompetitiveHost::TakeSetEnd()
{
    SetEnd end;
    std::string why;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!set_ || set_done_ == Clock::time_point{}) return std::nullopt;
        // The last report out, and a set left without one waiting again.
        const bool reported = unsent_ == 0 && reports_.empty();
        // A played series: also the server's result (both reports), so a
        // rematch can be asked at once.
        const bool final = !match_ || match_->id != set_ || match_->state != "accepted";
        const bool settled = set_stage_ == CHARGED_SET_OVER ? reported && final
                           : set_unready_ || (set_called_off_ && called_off_how_ == SetEnd::How::Replaced);
        if (!settled && Clock::now() - set_done_ < kEndWait) return std::nullopt;
        if (match_ && match_->id == set_)
        {
            set_opponent_ = match_->opponent.name;
            set_opponent_avatar_ = match_->opponent.avatar_url;
            set_opponent_mii_ = match_->opponent.mii_data;
            set_leader_ = match_->Partner()       ? match_->team.partner.name
                        : match_->CoopPartner() ? match_->opponent.name
                                                : std::string();
            set_coop_ = !match_->coop ? 0 : match_->CoopPartner() ? 2 : 1;
            set_cpu_skill_ = match_->rules.skill;
            set_games_ = match_->rules.games;
            set_first_pick_ = match_->tournament.id ? std::string() : match_->first_pick;
            set_stadium_ = match_->rules.stadium;
            set_rules_ = SetRules(*match_);
        }
        end.match = set_;
        end.rules = set_rules_;
        // The rematch is the other player's turn; a co-op set's its leader's.
        end.rematch_turn = set_coop_ == 1           ? 1
                         : set_first_pick_ == "opponent" ? 1
                         : set_first_pick_ == "you"      ? 0
                                                         : -1;
        end.coop = set_coop_ != 0;
        end.cpu_skill = set_coop_ ? set_cpu_skill_ : std::string();
        end.stadium = set_stadium_;
        end.opponent = set_opponent_;
        end.opponent_avatar = set_opponent_avatar_;
        end.opponent_mii = set_opponent_mii_;
        end.games = set_games_;
        if (series_match_ == set_)
            for (const auto& game : series_)
            {
                end.won += game.my_score > game.opponent_score;
                end.lost += game.my_score < game.opponent_score;
            }
        // Back from the match with no game played: the server dissolves it.
        const bool played = series_match_ == set_ && !series_.empty();
        end.how = forfeited_ == set_                 ? SetEnd::How::Forfeited
                : opponent_forfeited_ == set_        ? SetEnd::How::OpponentForfeited
                : set_stage_ == CHARGED_SET_OVER   ? (played ? SetEnd::How::Over : SetEnd::How::NoResult)
                : set_stage_ == CHARGED_SET_FAILED ? SetEnd::How::Failed
                : set_stage_ == CHARGED_SET_LEFT   ? SetEnd::How::Left
                                                   : called_off_how_;
        end.popup = set_popup_;
        // Ready to play! again only for a set the server keeps open.
        // A co-op set's partner: its leader asks for the rematch of a set
        // with a result; a stopped one waits for each player's Ready to play!.
        const bool result = end.how == SetEnd::How::Over || end.how == SetEnd::How::Forfeited
                         || end.how == SetEnd::How::OpponentForfeited;
        end.leader = set_ == partner_set_ || (set_coop_ == 2 && result) ? set_leader_ : std::string();
        end.can_play_again = match_ && match_->id == set_ && match_->stage == "open" && end.leader.empty();
        why = end.how == SetEnd::How::Over         ? "the series is over"
            : end.how == SetEnd::How::NoResult     ? "the match ended without a game played"
            : end.how == SetEnd::How::Failed       ? "it stopped at popup " + std::to_string(set_popup_)
            : end.how == SetEnd::How::Left         ? "the player left its search"
            : end.how == SetEnd::How::OpponentLeft ? "the opponent left it"
            : end.how == SetEnd::How::OpponentGone ? "the opponent closed Recharged"
            : end.how == SetEnd::How::Replaced     ? "another game of this player took it"
            : end.how == SetEnd::How::Forfeited    ? "the player forfeited it"
            : end.how == SetEnd::How::OpponentForfeited ? "the opponent forfeited it"
                                                   : "the set was called off";
        // No set's game any more: challenges reach the card again.
        set_ = 0;
        set_coop_ = 0;
        set_stage_ = CHARGED_SET_NONE;
        set_popup_ = -1;
        set_called_off_ = set_unready_ = false;
        called_off_how_ = SetEnd::How::CalledOff;
        set_done_ = {};
        paired_ = false;
        next_match_ = {};
    }
    Kick();
    Said("set " + std::to_string(end.match) + " is done, " + why + "; the game stays open");
    return end;
}

bool CompetitiveHost::Forfeit()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!set_ || series_done_ || series_match_ != set_ || forfeit_ == set_) return false;
        // A co-op set has nobody to give it to: leaving breaks the match off.
        if (match_ && match_->id == set_ && match_->coop) return false;
        forfeit_ = set_;
        forfeit_games_ = series_;
        forfeit_answered_ = false;
        // The forfeit's games are this game's report: none other follows.
        series_done_ = true;
        playing_.reset();
    }
    Kick();
    return true;
}

bool CompetitiveHost::ForfeitAnswered()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return forfeit_answered_;
}

std::optional<CompetitiveHost::SetStart> CompetitiveHost::TakeSetStart()
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto start = std::move(set_start_);
    set_start_.reset();
    // A set this game already plays (the launcher's).
    if (set_) return std::nullopt;
    return start;
}

void CompetitiveHost::ObserveOnline(const ChargedOnlineMatchSnapshot& online)
{
    online_ = online;
    online_known_ = true;
    // A RANKED series over: its new ELO is asked for in a few seconds.
    if (!online.ranked || !online.ended || !online.series || online.series == rated_series_) return;
    rated_series_ = online.series;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (set_) return; // a set's series is not rated on the site
        rated_from_ = Clock::now();
        rated_asks_ = 0;
        kick_ = true;
    }
    wake_.notify_all();
}

Clock::time_point CompetitiveHost::RatedDue() const
{
    return rated_asks_ < kRatedAfter.size() ? rated_from_ + kRatedAfter[rated_asks_] : Clock::time_point::max();
}

void CompetitiveHost::TakeRatedAsk(Clock::time_point now)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (now < RatedDue()) return;
    while (now >= RatedDue()) ++rated_asks_;
    next_own_elo_ = {};
    // The standings RANKED shows (rank, placement): asked once more.
    if (ranked_on_)
    {
        ranked_asks_ = std::min(ranked_asks_, kRankedAsks - 1);
        next_ranked_ = {};
    }
}

void CompetitiveHost::TakeOnlineGames()
{
    // This series' own record: begun after it was set up, holding at least
    // the games counted here.
    if (!online_known_ || online_.series <= series_online_before_ || online_.games < 1
        || online_.games > int(std::size(online_.game)) || std::size_t(online_.games) < series_.size())
        return;
    const int mine = online_.side == 1 ? 1 : 0, theirs = 1 - mine;
    std::vector<MatchGame> games;
    for (int index = 0; index < online_.games; ++index)
    {
        const ChargedOnlineGame& seen = online_.game[index];
        MatchGame game;
        game.my_score = seen.scores[mine];
        game.opponent_score = seen.scores[theirs];
        game.my_captain = CaptainKey(seen.captains[mine]);
        game.opponent_captain = CaptainKey(seen.captains[theirs]);
        game.stadium = StadiumKey(seen.stadium);
        if (game.my_captain.empty() || game.opponent_captain.empty() || game.stadium.empty()) return;
        if (seen.stats_known)
        {
            game.my_stats = TeamStatsOf(seen.stats[mine]);
            game.opponent_stats = TeamStatsOf(seen.stats[theirs]);
        }
        if (seen.ending == 2 || seen.ending == 4)
        {
            // Only the last game can have broken off.
            if (index != online_.games - 1) return;
            game.interrupted = true;
            game.played = series_time_ > 0 ? std::clamp(seen.seconds / float(series_time_), 0.0f, 1.0f) : 0.0f;
        }
        games.push_back(game);
    }
    for (std::size_t index = 0; index < games.size() && log_; ++index)
    {
        const MatchGame& game = games[index];
        const std::string score = std::to_string(game.my_score) + "-" + std::to_string(game.opponent_score);
        if (game.interrupted)
            log_("Competitive: the series' game " + std::to_string(index + 1) + " broke off at " + score + " ("
                 + std::to_string(int(game.played * 100.0f + 0.5f)) + "% of its clock)");
        else if (index >= series_.size())
            log_("Competitive: the series' game " + std::to_string(index + 1) + " ended " + score
                 + " (its end screen went by unseen)");
    }
    series_ = std::move(games);
}

void CompetitiveHost::CallOff(std::int64_t match)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        call_off_match_ = match;
    }
    Kick();
}

void CompetitiveHost::PlayAgain(std::int64_t match, bool rematch, const std::string& stadium,
                                const std::string& opponent, bool ready_check)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        again_match_ = match;
        again_rematch_ = rematch;
        again_ready_check_ = rematch && ready_check;
        again_stadium_ = rematch ? stadium : std::string();
        // The ask waits from now; the worker learns its set from the answer.
        if (rematch)
        {
            const auto now = Clock::now();
            ask_ = Ask{RequestKind::Rematch, 0, opponent, now, now + kRematchWait};
        }
    }
    Kick();
}

void CompetitiveHost::LetWatch(bool on)
{
    std::lock_guard<std::mutex> lock(mutex_);
    let_watch_ = on;
}

void CompetitiveHost::Challenge(ChallengeRequest request)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = Clock::now();
        ask_ = Ask{RequestKind::Challenge, 0, request.opponent, now, now + kRematchWait};
        challenge_send_ = std::move(request);
        search_send_.reset();
    }
    Kick();
}

void CompetitiveHost::Search(SearchRequest request)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ask_ = Ask{RequestKind::Search, 0, {}, Clock::now(), Clock::time_point::max()};
        search_send_ = std::move(request);
        challenge_send_.reset();
    }
    Kick();
}

std::optional<CompetitiveHost::QueueStatus> CompetitiveHost::CurrentQueue()
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto queue = queue_;
    if (queue && queue->state == QueueStatus::State::Going)
    {
        queue->paired = queue_paired_;
        queue->opponent = queue_opponent_;
    }
    return queue;
}

void CompetitiveHost::JoinQueue(const std::string& game, const std::string& via)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_) return;
        queue_ = QueueStatus{};
        queue_->since = Clock::now();
        // They want an opponent again: whoever waited already is news too.
        queue_refused_ = {};
        queue_join_ = game;
        queue_via_ = via;
        queue_leave_.reset();
        queue_answer_.reset();
        queue_go_ = false;
        queue_notice_.reset();
        queue_told_.clear();
        next_match_ = {};
    }
    Kick();
}

void CompetitiveHost::LeaveQueue(const std::string& left_for)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!queue_) return;
        queue_.reset();
        // (For RANKED's own search it is their yes to who searches there.)
        if (left_for != "ranked") queue_refused_ = Clock::now();
        queue_go_ = false;
        queue_answer_.reset();
        queue_stay_.reset();
        queue_notice_.reset();
        // Not on the server yet: nothing to leave.
        if (queue_join_) queue_join_.reset();
        else queue_leave_ = left_for;
        next_match_ = {};
    }
    Kick();
}

void CompetitiveHost::AnswerQueue(bool accept)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!queue_ || queue_->state != QueueStatus::State::Offered) return;
        queue_answer_ = accept;
        // NOT NOW leaves the queue (no word of its end needed).
        if (accept) queue_->accepted = true;
        else
        {
            queue_.reset();
            queue_refused_ = Clock::now();
        }
        next_match_ = {};
    }
    Kick();
}

bool CompetitiveHost::TakeQueueGo()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return std::exchange(queue_go_, false);
}

std::optional<std::string> CompetitiveHost::TakeQueueNotice()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return std::exchange(queue_notice_, std::nullopt);
}

void CompetitiveHost::QueueMet()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!queue_ || queue_->state != QueueStatus::State::Going || queue_met_) return;
        queue_met_ = true;
        next_queue_ready_ = {};
    }
    Kick();
}

void CompetitiveHost::QueueFailed(const std::string& why)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // (The server's word that it fell through came first.)
        if (!queue_ || queue_->state != QueueStatus::State::Going) return;
        queue_failed_ = why;
        queue_go_ = false;
        if (why == "unanswered")
        {
            queue_.reset();
            notice_ = texts::T("menus.messages.queue_unanswered");
        }
        else
        {
            queue_->state = QueueStatus::State::Waiting;
            queue_->deadline = {};
            queue_->accepted = queue_->opponent_accepted = false;
            queue_notice_ = queue_told_ = why == "declined" ? "turned_down" : why == "lost" ? "no_connection"
                                                                                           : "opponent_gone";
        }
        next_match_ = {};
    }
    Kick();
}

void CompetitiveHost::StayInQueue(const std::string& game)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!queue_) return;
        queue_stay_ = game;
    }
    Kick();
}

bool CompetitiveHost::QueueServer()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_server_;
}

std::optional<CompetitiveHost::QueueWaiting> CompetitiveHost::OthersWaiting()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (queue_ || !others_waiting_
        || RankedQueueWaiterRefused(others_waiting_->since, queue_refused_, Clock::now()))
        return std::nullopt;
    return others_waiting_;
}

std::optional<CompetitiveHost::QueueWaiting> CompetitiveHost::OthersSearching()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if ((queue_ && queue_->state != QueueStatus::State::Waiting) || !others_searching_
        || RankedQueueWaiterRefused(others_searching_->since, queue_refused_, Clock::now()))
        return std::nullopt;
    return others_searching_;
}

void CompetitiveHost::TakeQueue(const RankedQueueStatus& status, std::int64_t server_time)
{
    using State = QueueStatus::State;
    const auto now = Clock::now();
    if (status.known) queue_server_ = true;
    // Who else waits, and who searches in the game's own RANKED search (the
    // match check's, by the server's clock).
    if (server_time > 0)
    {
        const auto seen = [&](int count, std::int64_t since) -> std::optional<QueueWaiting> {
            if (count <= 0) return std::nullopt;
            return QueueWaiting{count,
                                now - std::chrono::seconds(std::max<std::int64_t>(0, since > 0 ? server_time - since : 0)),
                                since};
        };
        others_waiting_ = seen(status.others_waiting, status.others_since);
        others_searching_ = seen(status.others_searching, status.searching_since);
    }
    // The player's newer word, or their game's, goes first (sent next).
    if (queue_join_ || queue_stay_ || queue_leave_ || queue_answer_ || queue_failed_) return;
    if (status.entry)
    {
        const auto& entry = *status.entry;
        const bool adopted = !queue_;
        QueueStatus made = queue_ ? *queue_ : QueueStatus{};
        const State before = made.state;
        made.state = entry.state == "offered" ? State::Offered : entry.state == "going" ? State::Going : State::Waiting;
        if (server_time > 0 && entry.since > 0)
            made.since = now - std::chrono::seconds(std::max<std::int64_t>(0, server_time - entry.since));
        else if (adopted) made.since = now;
        made.deadline = entry.offer ? now + std::chrono::seconds(entry.expires_in) : Clock::time_point{};
        made.accepted = entry.offer && entry.accepted;
        made.opponent_accepted = entry.offer && entry.opponent_accepted;
        if (made.state == State::Going && (adopted || before != State::Going))
        {
            queue_go_ = true;
            queue_paired_ = queue_met_ = false;
            queue_opponent_ = 0;
            next_queue_ready_ = {};
        }
        else if (made.state != State::Going) queue_go_ = false;
        // (It stands on the server until the player says, and is told once.)
        if (!entry.notice.empty() && entry.notice != queue_told_) queue_notice_ = entry.notice;
        queue_told_ = entry.notice;
        queue_ = made;
        return;
    }
    if (!queue_) return;
    const State was = queue_->state;
    queue_.reset();
    queue_go_ = false;
    if (was == State::Joining) return;
    // Its end, when it is not this game's doing (played: RANKED says it).
    const std::string outcome = status.ended ? status.ended->outcome : std::string();
    const std::string left_for = status.ended ? status.ended->left_for : std::string();
    if (outcome == "unanswered") notice_ = texts::T("menus.messages.queue_unanswered");
    else if (outcome == "not_arrived") notice_ = texts::T("menus.messages.queue_not_arrived");
    else if (outcome == "gone") notice_ = texts::T("menus.messages.queue_gone");
    else if (outcome == "left" && left_for == "party") notice_ = texts::T("menus.messages.queue_left_party");
    else if (outcome != "played" && !(outcome == "left" && left_for == "set")) notice_ = texts::T("menus.messages.queue_left");
}

void CompetitiveHost::QueueCalls(ProfileService& api)
{
    std::optional<std::string> join, stay, leave, failed;
    std::optional<bool> answer;
    std::string via;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        failed = std::exchange(queue_failed_, std::nullopt);
        join = std::exchange(queue_join_, std::nullopt);
        stay = std::exchange(queue_stay_, std::nullopt);
        via = queue_via_;
        leave = std::exchange(queue_leave_, std::nullopt);
        answer = std::exchange(queue_answer_, std::nullopt);
    }
    // Neither gets lost without an answer: both go again at the next try.
    const auto unanswered = [](const ProfileError& e) { return e.Status() == 0 || e.Status() >= 500; };
    if (failed)
    {
        std::optional<RankedQueueStatus> status;
        bool again = false;
        try
        {
            status = api.RankedQueueFailed(*failed);
            Said("told the server that the RANKED queue's match fell through (" + *failed + ")");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            again = unanswered(e);
            Said(std::string("the server did not take that the RANKED queue's match fell through: ") + e.what());
        }
        std::lock_guard<std::mutex> lock(mutex_);
        // The player is asked already, in this game's words for it.
        if (status && status->entry) queue_told_ = status->entry->notice;
        if (again && !queue_failed_) queue_failed_ = failed;
        // (What the player said meanwhile goes first, below.)
        if (status && !join && !stay && !leave) TakeQueue(*status, 0);
        next_match_ = {};
    }
    if (leave)
    {
        bool left = false;
        try
        {
            api.LeaveRankedQueue(*leave);
            left = true;
            Said("left the RANKED queue" + (leave->empty() ? std::string() : " for " + *leave));
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Said(std::string("the RANKED queue was not left: ") + e.what());
        }
        std::lock_guard<std::mutex> lock(mutex_);
        // Without an answer it is left at the next try, unless the player
        // joined again meanwhile.
        if (!left && !queue_ && !queue_leave_) queue_leave_ = leave;
        next_match_ = {};
    }
    if (join)
    {
        std::optional<RankedQueueStatus> status;
        std::optional<std::string> notice;
        try
        {
            status = api.JoinRankedQueue(*join, via.empty() ? std::string("game") : via);
            Said("joined the RANKED queue from " + (via.empty() ? std::string("game") : via) + " ("
                 + std::to_string(status->others_waiting) + " others waiting)");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Said(std::string("the RANKED queue was not joined: ") + e.what());
            notice = e.Status() == 0                       ? texts::T("menus.messages.server_no_answer")
                   : e.Code() == "ranked_needs_discord"   ? texts::T("menus.ranked.blocked_discord")
                   : e.Code() == "mariostrikers_profile" ? texts::T("menus.ranked.blocked_mariostrikers")
                                                          : texts::T("menus.messages.queue_not_joined",
                                                                     {{"error", e.what()}});
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (status) TakeQueue(*status, 0);
        else if (queue_ && queue_->state == QueueStatus::State::Joining && !queue_join_) queue_.reset();
        if (notice) notice_ = notice;
        next_match_ = {};
    }
    if (stay)
    {
        std::optional<RankedQueueStatus> status;
        bool again = false;
        try
        {
            status = api.JoinRankedQueue(*stay, "game");
            Said("stays in the RANKED queue");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            again = unanswered(e);
            Said(std::string("the server did not hear that the player stays in the RANKED queue: ") + e.what());
        }
        std::lock_guard<std::mutex> lock(mutex_);
        // (Not when the player left it meanwhile.)
        if (again && queue_ && !queue_stay_) queue_stay_ = stay;
        if (status) TakeQueue(*status, 0);
        next_match_ = {};
    }
    if (answer)
    {
        std::optional<RankedQueueStatus> status;
        std::optional<std::string> notice;
        try
        {
            status = api.AnswerRankedQueue(*answer);
            Said(*answer ? "accepted the RANKED queue's offer" : "declined the RANKED queue's offer (NOT NOW)");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            // 409: the offer ended meanwhile (the next check says how).
            Said(std::string("the answer to the RANKED queue's offer was not taken: ") + e.what());
            if (e.Status() == 0) notice = texts::T("menus.messages.server_no_answer");
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (status) TakeQueue(*status, 0);
        if (notice) notice_ = notice;
        next_match_ = {};
    }
}

std::optional<CompetitiveHost::PendingAsk> CompetitiveHost::PendingRequest()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ask_ || ask_->cancelled) return std::nullopt;
    return PendingAsk{ask_->kind, ask_->match, ask_->opponent, ask_->since, ask_->deadline};
}

void CompetitiveHost::CancelRequest()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!ask_ || ask_->cancelled) return;
        ask_->cancelled = true;
        next_match_ = {};
    }
    Kick();
}

void CompetitiveHost::CallOffRequest()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!ask_) return;
        ask_->match_started = true;
        next_match_ = {};
    }
    Kick();
}

bool CompetitiveHost::ReadyDue() const
{
    // Only a set's game says it is ready for its set (that counts as the
    // player's Ready to play!); before sets, any game for the accepted match.
    return match_ && rules_ && proven_profile_ && proven_profile_ == login_profile_
        && (match_->stage.empty()
            || (match_->id == set_ && !set_called_off_ && !set_unready_ && set_stage_ != CHARGED_SET_FAILED
                && set_stage_ != CHARGED_SET_OVER && set_stage_ != CHARGED_SET_LEFT));
}

void CompetitiveHost::Run()
{
    // However it ends: StopForExit waits for this, not for a join.
    struct Finished
    {
        CompetitiveHost& host;
        ~Finished()
        {
            {
                std::lock_guard<std::mutex> lock(host.mutex_);
                host.finished_ = true;
            }
            host.wake_.notify_all();
        }
    } finished{*this};
    std::unique_lock<std::mutex> lock(mutex_);
    while (!stop_)
    {
        auto cancel = std::make_shared<HttpCancel>();
        cancel_ = cancel;
        lock.unlock();
        auto next = Clock::now() + kRetry;
        try
        {
            ProfileService api(server_, token_);
            api.SetCancel(cancel);
            Work(api);
            // The next match check, or the next ready call while one can be
            // made; a new login or a series to report wakes the thread sooner.
            std::lock_guard<std::mutex> relock(mutex_);
            next = ReadyDue() ? std::min(next_match_, next_ready_) : next_match_;
            if (ranked_own_ && ranked_asks_ < kRankedAsks) next = std::min(next, next_ranked_);
            if (stadium_for_ && !stadium_unasked_ && stadium_asks_ < kStadiumAsks)
                next = std::min(next, next_stadium_);
            if (queue_ && queue_->state == QueueStatus::State::Going && proven_profile_
                && proven_profile_ == login_profile_)
                next = std::min(next, next_queue_ready_);
            next = std::min({next, RatedDue(), xp_.Due(Clock::now())});
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) return;
            if (e.SignedOut())
            {
                Said("signed out (the session ended); sign in again on the launcher's Online pages");
                std::lock_guard<std::mutex> relock(mutex_);
                if (rules_)
                {
                    rules_.reset();
                    ++rules_version_;
                }
                return;
            }
            Said(e.what());
        }
        catch (const std::exception& e)
        {
            Said(e.what());
        }
        lock.lock();
        cancel_.reset();
        if (stop_) break;
        // Woken early by a new login or a series to report.
        // Woken early by new work (kick_), or at the next due call.
        wake_.wait_until(lock, next, [this] { return stop_ || kick_; });
        kick_ = false;
    }
    // The game closes during its set's way to the opponent's: the set is
    // called off, so the opponent's game leaves it now and both are free.
    // During the match or after it: the series goes out now, with the game
    // the close broke off, so the server settles the set at once. A rematch
    // or challenge still waiting for the opponent's answer is called off
    // too, and a search stops.
    std::vector<Report> reports;
    reports.swap(reports_);
    const bool withdraw = withdraw_on_stop_;
    const std::int64_t ask = withdraw_ask_;
    const bool stop_search = stop_search_on_stop_;
    const bool leave_queue = leave_queue_on_stop_;
    if (!withdraw && !ask && !stop_search && !leave_queue && reports.empty()) return;
    const std::int64_t set = set_;
    auto cancel = std::make_shared<HttpCancel>();
    cancel_ = cancel;
    lock.unlock();
    try
    {
        ProfileService api(server_, token_);
        api.SetCancel(cancel);
        if (ask)
            try
            {
                api.Cancel(ask);
                Said("the game closes; what it asked for (match " + std::to_string(ask) + ") is called off");
            }
            catch (const ProfileError& e)
            {
                // Answered meanwhile, or no answer: the server ends it by itself.
                if (e.Cancelled()) throw;
            }
        if (stop_search)
            try
            {
                api.StopSearch();
                Said("the game closes; its search for an opponent stops");
            }
            catch (const ProfileError& e)
            {
                // No answer: the server drops the search of a player gone.
                if (e.Cancelled()) throw;
            }
        if (leave_queue)
            try
            {
                api.LeaveRankedQueue("closed");
                Said("the game closes; it leaves the RANKED queue");
            }
            catch (const ProfileError& e)
            {
                // No answer: the server drops the place of a player gone.
                if (e.Cancelled()) throw;
            }
        if (withdraw)
        {
            api.Cancel(set);
            Said("set " + std::to_string(set) + ": the game closes; the set is called off");
        }
        for (auto& report : reports)
        {
            ProfileMatch settled;
            try
            {
                settled = api.Report(report.match, report.games);
            }
            catch (const ProfileError& e)
            {
                if (!(e.Status() == 400 || e.Status() == 422) || !DropStats(report.games)) throw;
                settled = api.Report(report.match, report.games);
            }
            Said("set " + std::to_string(report.match) + ": the game closes; its series is reported ("
                 + settled.state + ")");
        }
    }
    catch (const std::exception&)
    {
        // Too late or refused: the server gives up on the game by itself.
    }
    lock.lock();
    withdrawn_ = true;
    wake_.notify_all();
}

// The RANKED match's players' standings, while the server doesn't know both
// yet (it asks the site in the background): kRankedAsks asks at most.
void CompetitiveHost::AskRankedStandings(ProfileService& api, Clock::time_point now)
{
    unsigned own = 0, opponent = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Not before the game's WFC login (ranked_own_).
        if (!ranked_own_ || ranked_asks_ >= kRankedAsks || now < next_ranked_) return;
        own = ranked_own_;
        opponent = ranked_opponent_;
        next_ranked_ = now + (ranked_asks_ < kRankedSoonAsks ? kRankedAgain : kRankedLater);
        ++ranked_asks_;
    }
    RankedStandings standings;
    standings.opponent = opponent;
    bool both = true;
    try
    {
        // Each player's, as the server knows them now.
        const auto ask = [&](unsigned profile) {
            WfcPlayer player = profile ? api.WfcStanding(profile) : WfcPlayer{};
            both = both && (!profile || player.standing);
            return player;
        };
        WfcPlayer mine = ask(own), theirs = ask(opponent);
        standings.own = mine.standing.value_or(MarioStrikersStanding{});
        standings.own_country = std::move(mine.country);
        standings.own_avatar = std::move(mine.avatar_url);
        standings.own_name = std::move(mine.name);
        standings.theirs = theirs.standing.value_or(MarioStrikersStanding{});
        standings.their_country = std::move(theirs.country);
        standings.their_avatar = std::move(theirs.avatar_url);
        standings.their_name = std::move(theirs.name);
    }
    catch (const ProfileError& e)
    {
        if (e.Cancelled() || e.SignedOut()) throw;
        // A server before 1.3.9 has none: not asked again.
        std::lock_guard<std::mutex> lock(mutex_);
        if (e.Status() == 404) ranked_asks_ = kRankedAsks;
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ranked_on_ || opponent != ranked_opponent_ || own != ranked_own_) return;
    ranked_ = standings;
    if (both) ranked_asks_ = kRankedAsks;
}

// The stadium of the RANKED match whose draft this game hosts. Without an
// answer the game picks one at random, as it always did.
void CompetitiveHost::AskRankedStadium(ProfileService& api, Clock::time_point now)
{
    unsigned opponent = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!stadium_for_ || stadium_unasked_ || stadium_asks_ >= kStadiumAsks || now < next_stadium_) return;
        opponent = stadium_for_;
        next_stadium_ = now + kStadiumAgain;
        ++stadium_asks_;
    }
    std::string name;
    try
    {
        name = api.RankedStadium(opponent);
    }
    catch (const ProfileError& e)
    {
        if (e.Cancelled() || e.SignedOut()) throw;
        // A server before 1.3.47 has no preferences: not asked again.
        std::lock_guard<std::mutex> lock(mutex_);
        if (e.Status() == 404 || e.Status() == 405) stadium_unasked_ = true;
        return;
    }
    const int stadium = StadiumIndex(name);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (opponent != stadium_for_) return;
        stadium_asks_ = kStadiumAsks;
        // One this build doesn't know: the game's own pick.
        if (stadium < 0) return;
        stadium_ = stadium;
    }
    Said("the RANKED match's stadium, by both players' preferences: " + name);
}

// The server's official RANKED rules, once a minute. A failure keeps the
// ones there were, until the next ask.
void CompetitiveHost::AskRankedRules(ProfileService& api, Clock::time_point now)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (now < next_official_) return;
        next_official_ = now + kOfficialEvery;
    }
    std::optional<RankedRules> official;
    std::string unknown;
    try
    {
        for (const RuleSet& set : api.RuleSets())
            if (set.official)
            {
                std::string error;
                const auto rules = ModuleRules(set.rules, ProfilePlayer{}, &error);
                const int key = RankedRulesKey(set.hash);
                if (rules && key) official = RankedRules{set.name, *rules, key, DescribeRules(set.rules)};
                else unknown = rules ? "the server gave no hash" : error;
                break;
            }
    }
    catch (const ProfileError& e)
    {
        if (e.Cancelled() || e.SignedOut()) throw;
        return;
    }
    catch (const std::exception&)
    {
        return;
    }
    // The server hears from now on how the game would search RANKED: by
    // these rules (no matter whether they changed), in this protocol.
    ProfileService::SetRankedSearch(kOnlineVersionWord, official ? official->key : 0);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (SameRanked(official, official_)) return;
        official_ = official;
        ++official_version_;
    }
    if (official)
        Said("RANKED plays by the official rules " + official->name + " (RR " + std::to_string(official->key) + ")");
    else if (!unknown.empty()) Said("RANKED keeps the game's own rules: " + unknown);
    else Said("RANKED plays by the game's own rules (no official rules)");
}

// The player's ELO on mariostrikers.gg, once a minute after the game's WFC
// login, and as the game goes into RANKED and every 30 seconds there with
// their RANKED ticket (sooner while the server has none). A failure keeps the
// ones there were, until the next ask.
void CompetitiveHost::AskOwnElo(ProfileService& api, Clock::time_point now)
{
    unsigned profile = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (own_elo_unasked_ || !login_profile_ || (now < next_own_elo_ && login_profile_ == own_elo_profile_))
            return;
        profile = login_profile_;
        next_own_elo_ = now + (ranked_on_ ? kOwnTicketEvery : kOwnEloEvery);
    }
    std::optional<std::int64_t> elo;
    std::optional<SignedRankedTicket> ticket;
    bool needs_site_profile = false;
    std::string avatar;
    try
    {
        auto own = api.WfcOwnStanding(profile);
        if (own.standing) elo = own.standing->elo;
        ticket = std::move(own.ticket);
        needs_site_profile = own.needs_site_profile;
        avatar = std::move(own.avatar_url);
    }
    catch (const ProfileError& e)
    {
        if (e.Cancelled() || e.SignedOut()) throw;
        // A server before 1.3.9 has none: not asked again.
        std::lock_guard<std::mutex> lock(mutex_);
        if (e.Status() == 404) own_elo_unasked_ = true;
        return;
    }
    catch (const std::exception&)
    {
        return;
    }
    std::string ticket_said;
    bool elo_news = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Each ticket is newer than the last (its time): the game takes it.
        // None now keeps the last one, which another profile's would not,
        // nor a refusal for want of a mariostrikers.gg profile.
        if (ticket || profile != own_elo_profile_ || (needs_site_profile && own_ticket_))
        {
            if (ticket && !own_ticket_) ticket_said = "RANKED drafts send the server's ticket of this ELO";
            if (ticket) own_ticket_missing_said_ = false;
            own_ticket_ = std::move(ticket);
            ++own_ticket_version_;
        }
        if (needs_site_profile && !own_needs_site_profile_)
            ticket_said = "RANKED has no ticket: mariostrikers.gg has no profile for this player's Discord account";
        own_needs_site_profile_ = needs_site_profile;
        // A RANKED draft needs one: asked again soon (not while the site has
        // no profile, which a Discord login in the launcher makes).
        if (!own_ticket_ && ranked_on_ && !needs_site_profile)
        {
            next_own_elo_ = std::min(next_own_elo_, now + kRankedAgain);
            if (!own_ticket_missing_said_) ticket_said = "RANKED has no ticket of this ELO from the server yet";
            own_ticket_missing_said_ = true;
        }
        elo_news = profile != own_elo_profile_ || elo != own_elo_;
        own_elo_profile_ = profile;
        own_avatar_ = std::move(avatar);
        if (elo_news)
        {
            own_elo_ = elo;
            ++own_elo_version_;
        }
    }
    if (!ticket_said.empty()) Said(ticket_said);
    if (!elo_news) return;
    Said(elo ? "RANKED drafts by the ELO " + std::to_string(*elo) + " on mariostrikers.gg"
             : std::string("RANKED drafts by an ELO of 0 (none on mariostrikers.gg)"));
}

// The player's XP, when XpAsks says so.
void CompetitiveHost::AskXp(ProfileService& api, Clock::time_point now)
{
    std::optional<std::int64_t> match;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        match = xp_.Take(now);
    }
    if (!match) return;
    std::string gave;
    try
    {
        const auto answer = api.Xp(*match);
        // (How much is the player's own affair: logs get shared.)
        if (answer.match && !answer.match->Pending())
            gave = answer.match->status == "awarded" ? "gave XP" : "gave no XP (" + answer.match->reason + ")";
        std::lock_guard<std::mutex> lock(mutex_);
        xp_.Answered(*match, answer, Clock::now());
    }
    catch (const ProfileError& e)
    {
        if (e.Cancelled() || e.SignedOut()) throw;
        std::lock_guard<std::mutex> lock(mutex_);
        xp_.Failed(e.Status(), Clock::now());
    }
    catch (const std::exception&)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        xp_.Failed(0, Clock::now());
    }
    if (!gave.empty()) Said("RANKED match " + std::to_string(*match) + " " + gave);
}

void CompetitiveHost::Work(ProfileService& api)
{
    const auto now = Clock::now();
    // The card's answer. An accept goes on with the set in this game (the
    // match check below sees it go).
    std::int64_t answer = 0, again = 0;
    bool accept = false, rematch = false, answer_ready_check = false, again_ready_check = false, let_watch = false;
    std::string answer_stadium, again_stadium;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        api.SetActivity(activity_, match_kind_, screen_, set_game_);
        answer = answer_match_;
        accept = answer_accept_;
        answer_ready_check = answer_ready_check_;
        answer_stadium = answer_stadium_;
        answer_match_ = 0;
        again = again_match_;
        rematch = again_rematch_;
        again_ready_check = again_ready_check_;
        again_stadium = again_stadium_;
        again_match_ = 0;
        let_watch = let_watch_;
    }
    TakeRatedAsk(now);
    AskRankedStadium(api, now);
    AskRankedStandings(api, now);
    AskRankedRules(api, now);
    AskOwnElo(api, now);
    AskXp(api, now);
    // A forfeit goes first: the game waits for it to leave its match.
    std::int64_t forfeit = 0;
    std::vector<MatchGame> forfeit_games;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (forfeit_ && !forfeit_answered_)
        {
            forfeit = forfeit_;
            forfeit_games = forfeit_games_;
        }
    }
    if (forfeit)
    {
        bool booked = false;
        for (bool again = true; again;)
        {
            again = false;
            try
            {
                api.Forfeit(forfeit, forfeit_games);
                booked = true;
                Said("forfeited set " + std::to_string(forfeit) + " after " + std::to_string(forfeit_games.size())
                     + " games");
            }
            catch (const ProfileError& e)
            {
                if (e.Cancelled()) throw;
                again = (e.Status() == 400 || e.Status() == 422) && DropStats(forfeit_games);
                if (!again) Said("the forfeit of set " + std::to_string(forfeit) + " was not taken: " + e.what());
            }
        }
        std::lock_guard<std::mutex> lock(mutex_);
        forfeit_answered_ = true;
        if (booked)
        {
            forfeited_ = forfeit;
            // Nothing to take back: the set is over.
            if (set_ == forfeit) set_unready_ = true;
        }
        else if (!forfeit_games.empty())
        {
            // A server without forfeits: the games played so far, as when the
            // player left before.
            reports_.push_back({forfeit, forfeit_games});
            ++unsent_;
        }
        next_match_ = {};
    }
    std::int64_t call_off = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        call_off = call_off_match_;
        call_off_match_ = 0;
    }
    if (call_off)
    {
        try
        {
            api.Cancel(call_off);
            Said("called off match " + std::to_string(call_off) + " (Not now)");
        }
        catch (const ProfileError& e)
        {
            // Ended already, or played: nothing to call off.
            if (e.Cancelled()) throw;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        next_match_ = {};
    }
    if (answer)
    {
        std::optional<std::string> notice;
        try
        {
            const auto answered = answer_ready_check ? api.AnswerReadyCheck(answer, accept, answer_stadium, let_watch)
                                : accept             ? api.Accept(answer, answer_stadium, let_watch)
                                                     : api.Decline(answer);
            Said(std::string(answer_ready_check ? (accept ? "READY to" : "NOT NOW to")
                             : accept           ? "accepted"
                                                : "declined")
                 + (answer_ready_check ? " the ready check of match " : " the challenge of match ")
                 + std::to_string(answer) + " in the game (" + answered.stage
                 + (answer_stadium.empty() ? std::string() : ", stadium " + answered.rules.stadium)
                 + (answered.viewable ? ", anyone can watch" : "") + ")");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Said(std::string("the answer to match ") + std::to_string(answer) + " was not taken: " + e.what());
            notice = e.Status() == 0  ? texts::T("menus.messages.server_no_answer")
                   : answer_ready_check ? texts::T("menus.messages.ready_check_gone")
                                        : texts::T("menus.messages.challenge_gone");
        }
        std::lock_guard<std::mutex> lock(mutex_);
        invitation_.reset();
        if (notice) notice_ = notice;
        next_match_ = {};
    }
    // The set again, after it ended in this game: a rematch, or Ready to
    // play! again.
    if (again)
    {
        std::optional<std::string> notice;
        std::optional<ProfileMatch> asked;
        try
        {
            // Two against one: a party's set, whoever asks for it again.
            asked = rematch ? api.Rematch(again, again_stadium, again_ready_check || again == uneven_set_, let_watch)
                            : api.ReadyToPlay(again, true);
            Said((rematch ? "asked for a rematch of match " : "ready again for match ") + std::to_string(again)
                 + " in the game (match " + std::to_string(asked->id) + ", " + asked->stage
                 + (again_stadium.empty() ? std::string() : ", stadium " + asked->rules.stadium)
                 + (asked->viewable ? ", anyone can watch" : "") + ")");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Said(std::string(rematch ? "the rematch of match " : "ready again for match ") + std::to_string(again)
                 + " was not taken: " + e.what());
            notice = e.Status() == 0 ? texts::T("menus.messages.server_no_answer")
                : rematch            ? texts::T("menus.messages.rematch_gone")
                                     : texts::T("menus.messages.set_gone");
        }
        std::lock_guard<std::mutex> lock(mutex_);
        // The rematch waits for the opponent's answer as the challenge it
        // made; one that accepted the opponent's own rematch goes at once,
        // and one the server did not take is over.
        if (rematch && ask_ && !ask_->match)
        {
            if (asked && asked->state == "challenged")
            {
                ask_->match = asked->id;
                if (!asked->opponent.name.empty()) ask_->opponent = asked->opponent.name;
            }
            else ask_.reset();
        }
        if (notice) notice_ = notice;
        next_match_ = {};
    }
    QueueCalls(api);
    // A challenge or a search the player sent from the Game Menu.
    std::optional<ChallengeRequest> challenge;
    std::optional<SearchRequest> search;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        challenge = std::move(challenge_send_);
        challenge_send_.reset();
        let_watch = let_watch_;
        search = std::move(search_send_);
        search_send_.reset();
    }
    if (challenge)
    {
        std::optional<ProfileMatch> sent;
        std::optional<std::string> notice;
        try
        {
            if (challenge->coop)
            {
                sent = api.Coop(challenge->rule_set, challenge->rules, challenge->name, challenge->ready_check);
                Said("co-op with " + challenge->opponent + " against the CPU in the game (match "
                     + std::to_string(sent->id) + ")");
            }
            else
            {
                sent = challenge->rule_set > 0
                    ? api.ChallengePlayer(challenge->player, challenge->rule_set, challenge->discord_friend,
                                          challenge->ready_check, let_watch)
                    : api.ChallengePlayer(challenge->player, challenge->rules, challenge->name,
                                          challenge->discord_friend, challenge->ready_check, let_watch);
                Said("challenged " + challenge->opponent + " in the game (match " + std::to_string(sent->id)
                     + (sent->viewable ? ", anyone can watch" : "") + ")");
            }
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Said(std::string(challenge->coop ? "the co-op set with " : "the challenge to ") + challenge->opponent
                 + " was not taken: " + e.what());
            notice = e.Status() == 0 ? texts::T("menus.messages.server_no_answer")
                   : challenge->coop ? texts::T("menus.messages.coop_not_started", {{"error", e.what()}})
                                     : texts::T("menus.messages.your_challenge_not_sent",
                                                {{"name", challenge->opponent}, {"error", e.what()}});
        }
        std::lock_guard<std::mutex> lock(mutex_);
        // It waits for the opponent's answer; one that met the opponent's own
        // challenge goes at once, and one the server did not take is over.
        if (ask_ && ask_->kind == RequestKind::Challenge && !ask_->match)
        {
            if (sent && sent->state == "challenged")
            {
                ask_->match = sent->id;
                if (!sent->opponent.name.empty()) ask_->opponent = sent->opponent.name;
            }
            else ask_.reset();
        }
        if (notice) notice_ = notice;
        next_match_ = {};
    }
    if (search)
    {
        bool started = false;
        std::optional<std::string> notice;
        try
        {
            // Give and take: who looks for an opponent can be found.
            if (search->make_available) api.SetAvailable(true);
            api.StartSearch(search->rule_set, search->rules, search->name, search->game);
            started = true;
            Said("searching for an opponent in the game (" + search->name + ")");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Said(std::string("the search for an opponent did not start: ") + e.what());
            notice = e.Status() == 0 ? texts::T("menus.messages.server_no_answer")
                                     : texts::T("menus.messages.search_not_started", {{"error", e.what()}});
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (!started && ask_ && ask_->kind == RequestKind::Search) ask_.reset();
        if (notice) notice_ = notice;
        next_match_ = {};
    }

    bool fetch, report;
    unsigned profile;
    std::string ticket;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        fetch = now >= next_match_;
        report = !reports_.empty();
        profile = login_profile_;
        ticket = login_ticket_;
    }
    // The match the player accepted: its rules for the module.
    if (fetch || report)
    {
        // A search asked in this game: the server's word on it too.
        bool searching = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            searching = ask_ && ask_->kind == RequestKind::Search;
        }
        std::optional<ProfileSearch> search_now;
        RankedQueueStatus queue_now;
        std::int64_t server_time = 0;
        auto current = api.CurrentMatch(nullptr, searching ? &search_now : nullptr, &server_time, &queue_now);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            TakeQueue(queue_now, server_time);
        }
        // The rematch or challenge asked in this game: an answer ends it (an
        // accept goes on below, as any set that goes); unanswered in time,
        // cancelled by the player, or overtaken by a match this game started,
        // the game calls it off now. Its search: a find ends it (the set goes
        // on below), the server's stop too; cancelled or overtaken, the game
        // stops it.
        std::int64_t withdraw = 0;
        bool stop_search = false;
        bool challenge_kind = false;
        AskEnd why = AskEnd::NoAnswer;
        std::string asked_opponent, ask_line;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const AskEnd asked_why = !ask_                 ? AskEnd::NoAnswer
                                   : ask_->cancelled       ? AskEnd::Cancelled
                                   : ask_->match_started   ? AskEnd::MatchStarted
                                                           : AskEnd::NoAnswer;
            // (A search still to send is not on the server yet.)
            if (ask_ && ask_->kind == RequestKind::Search && !search_send_)
            {
                if (search_now)
                {
                    if (ask_->cancelled || ask_->match_started)
                    {
                        stop_search = true;
                        why = asked_why;
                    }
                }
                else
                {
                    const bool found = current && current->state == "accepted";
                    if (!found)
                        notice_ = ask_->cancelled       ? texts::T("menus.messages.search_cancelled")
                                : ask_->match_started   ? texts::T("menus.messages.search_match_started")
                                                        : texts::T("menus.messages.search_ended");
                    ask_line = found ? "the search found an opponent" : "the search for an opponent stopped";
                    ask_.reset();
                }
            }
            else if (ask_ && ask_->kind != RequestKind::Search && ask_->match)
            {
                const std::string state = current && current->id == ask_->match ? current->state : std::string();
                asked_opponent = ask_->opponent;
                challenge_kind = ask_->kind == RequestKind::Challenge;
                if (state == "challenged")
                {
                    // A ready check runs out on the server (its card says so,
                    // not as a call-off of the player's).
                    const bool checked = current->ready_check.shown;
                    if (ask_->cancelled || ask_->match_started || (!checked && Clock::now() >= ask_->deadline))
                    {
                        withdraw = ask_->match;
                        why = asked_why;
                    }
                }
                else
                {
                    const std::string name = current && !current->opponent.name.empty() ? current->opponent.name
                                                                                       : ask_->opponent;
                    // A ready check's end: its card says how it ended.
                    const bool checked = current && current->id == ask_->match && current->ready_check.shown;
                    if (state != "accepted" && !checked)
                        notice_ = AskNotice(challenge_kind,
                                            state == "declined"    ? AskEnd::Declined
                                            : state == "expired"   ? AskEnd::NoAnswer
                                            : state == "dissolved" ? AskEnd::OpponentGone
                                                                   : AskEnd::CalledOff,
                                            name);
                    ask_line = std::string(challenge_kind ? "the challenge" : "the rematch") + " (match "
                             + std::to_string(ask_->match) + ") "
                             + (state == "accepted" ? "was accepted" : "ended: " + (state.empty() ? "gone" : state));
                    ask_.reset();
                }
            }
        }
        if (!ask_line.empty()) Said(ask_line);
        if (stop_search)
        {
            bool stopped = false;
            try
            {
                api.StopSearch();
                stopped = true;
                Said(std::string("stopped the search for an opponent: ") + AskEndWhy(why));
            }
            catch (const ProfileError& e)
            {
                // Without an answer it stops at the next check.
                if (e.Cancelled() || e.Status() == 0) throw;
                Said(std::string("the search for an opponent did not stop: ") + e.what());
            }
            std::lock_guard<std::mutex> lock(mutex_);
            if (ask_ && ask_->kind == RequestKind::Search)
            {
                if (stopped)
                    notice_ = why == AskEnd::Cancelled ? texts::T("menus.messages.search_cancelled")
                                                       : texts::T("menus.messages.search_match_started");
                ask_.reset();
            }
        }
        if (withdraw)
        {
            const char* what = challenge_kind ? "the challenge" : "the rematch";
            std::optional<ProfileMatch> withdrawn;
            try
            {
                withdrawn = api.Cancel(withdraw);
                Said(std::string("called off ") + what + " (match " + std::to_string(withdraw) + "): " + AskEndWhy(why));
            }
            catch (const ProfileError& e)
            {
                // Without an answer it is called off at the next check; one
                // the server refused was answered meanwhile (the next check
                // shows how).
                if (e.Cancelled() || e.Status() == 0) throw;
                Said(std::string(what) + " (match " + std::to_string(withdraw) + ") was not called off: " + e.what());
            }
            std::lock_guard<std::mutex> lock(mutex_);
            if (ask_ && ask_->match == withdraw)
            {
                // (A ready check's card says it.)
                if (withdrawn && !withdrawn->ready_check.shown) notice_ = AskNotice(challenge_kind, why, asked_opponent);
                ask_.reset();
            }
            if (withdrawn && current && current->id == withdraw) current = withdrawn;
        }
        // A challenge to this player: the card's, while the game is not a set's.
        std::optional<Invitation> invitation;
        if (current && current->state == "challenged" && current->side == "challenged" && !current->Partner()
            && !current->ready_check.shown)
            invitation = Invitation{current->id,
                                    current->opponent.name,
                                    current->opponent.avatar_url,
                                    current->opponent.mii_data,
                                    texts::T("menus.sets.rules", {{"rule_set", current->rule_set},
                                                                  {"rules", DescribeRules(current->rules)}}),
                                    current->rematch_of != 0,
                                    current->random,
                                    FirstPickOf(*current),
                                    current->rules.stadium,
                                    current->viewable};
        // This game's set as the server ended it (the opponent called it off,
        // or closed Recharged), before the match it no longer is goes.
        std::string set_ended;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (current && set_ && current->id == set_ && current->state != "accepted") set_ended = current->state;
        }
        // A challenge that ended without an answer (its challenger called it
        // off, or it ran out), for the card that showed it.
        const std::int64_t ended = current
                                    && (current->state == "cancelled" || current->state == "expired"
                                        || current->state == "dissolved")
                                     ? current->id
                                     : 0;
        const bool ended_gone = current && current->state == "dissolved";
        // The player's set's ready check, as the card shows it.
        std::optional<ReadyCheck> check;
        if (current && current->ready_check.shown) check = MakeReadyCheck(*current, player_, Clock::now());
        if (current && current->uneven) uneven_set_ = current->id;
        if (current && current->state != "accepted") current.reset();
        std::optional<ChargedCompetitiveRules> rules;
        if (current)
        {
            std::string error;
            rules = ModuleRules(current->rules, current->opponent, &error);
            if (rules)
            {
                rules->first_pick = FirstPickOf(*current);
                rules->uneven = current->uneven ? 1 : 0;
                if (AddTeam(*rules, *current))
                {
                    bool said;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        said = team_said_ == current->id;
                        team_said_ = current->id;
                    }
                    if (!said)
                        Said("set " + std::to_string(current->id) + " of two parties on "
                             + std::to_string(current->team.games) + " computers, this player its "
                             + current->team.you);
                }
                else if (AddCoop(*rules, *current))
                {
                    bool said;
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        said = team_said_ == current->id;
                        team_said_ = current->id;
                    }
                    if (!said)
                        Said("set " + std::to_string(current->id) + " co-op with " + current->opponent.name
                             + " against the CPU (" + current->rules.skill + "), this player "
                             + (rules->leader ? "leading" : "the partner"));
                }
            }
            else Said(error);
        }
        std::unique_lock<std::mutex> lock(mutex_);
        // The card asked the player, who had not answered yet: it goes, and
        // a notice says why.
        if (invitation_ && ended && invitation_->match == ended && ended != answered_match_ && !set_
            && activity_ == "game")
        {
            const std::string& from = invitation_->from;
            notice_ = !invitation_->rematch ? texts::T("menus.messages.challenge_withdrawn", {{"name", from}})
                    : ended_gone            ? texts::T("menus.messages.rematch_opponent_gone", {{"name", from}})
                                            : texts::T("menus.messages.rematch_withdrawn", {{"name", from}});
        }
        invitation_ = set_ ? std::nullopt : invitation;
        // A ready check that waits shows as it is; the one this game showed
        // shows how it ended for a few seconds (one that went: the set's
        // start says so).
        std::string check_line;
        if (check && check->ended.empty())
        {
            if (!ready_check_ || ready_check_->match != check->match)
                check_line = "ready check of match " + std::to_string(check->match) + " (started by "
                           + check->starter + ")";
            ready_check_ = check;
        }
        else if (ready_check_ && ready_check_->ended.empty())
        {
            const std::int64_t shown = ready_check_->match;
            if (check && check->match == shown) ready_check_ = check;
            else
            {
                // Gone from the server's answer: its parties changed.
                ready_check_->ended = "cancelled";
                ready_check_->ended_by.clear();
                ready_check_->ended_by_you = false;
            }
            ready_check_until_ = Clock::now() + kReadyCheckEndShown;
            check_line = "ready check of match " + std::to_string(shown) + ": " + ready_check_->ended
                       + (ready_check_->ended_by.empty() ? std::string() : " by " + ready_check_->ended_by);
        }
        else if (ready_check_ && Clock::now() >= ready_check_until_) ready_check_.reset();
        const bool news = (current ? current->id : 0) != (match_ ? match_->id : 0);
        match_ = current;
        if (current && current->Partner()) partner_set_ = current->id;
        // The opponent gave up the set this game plays.
        const bool opponent_forfeit = set_ && current && current->id == set_ && current->forfeited_by == "opponent"
                                   && opponent_forfeited_ != set_;
        if (opponent_forfeit) opponent_forfeited_ = set_;
        if (!SameRules(rules, rules_))
        {
            rules_ = rules;
            ++rules_version_;
        }
        // A set on its way, or a rematch waiting for its answer (it goes at
        // once when accepted), is checked often.
        // In the RANKED queue (in a match too): its offer has to be seen in
        // time, and while it waits for an answer or the games, at once.
        next_match_ = Clock::now()
                    + ((set_ && set_stage_ <= CHARGED_SET_SEARCH) || ask_
                               || (ready_check_ && ready_check_->ended.empty())
                               || (queue_ && queue_->state != QueueStatus::State::Waiting)
                           ? kSetWaitEvery
                       : (activity_ == "game" && !set_) || queue_ ? kMenuMatchEvery
                                                                  : kMatchEvery);
        if (news)
        {
            next_ready_ = {};
            paired_ = false;
        }
        lock.unlock();
        if (!check_line.empty()) Said(check_line);
        if (opponent_forfeit) Said("set " + std::to_string(current->id) + ": the opponent forfeited it");
        if (news && current)
        {
            const texts::EnglishScope english; // (the log's)
            Said("match " + std::to_string(current->id) + " against " + current->opponent.name + " ("
                 + current->rule_set + "): " + DescribeRules(current->rules));
        }
        else if (news)
            Said("no accepted match: RANKED stays retail");
        // A set's game whose set no longer waits for it (the opponent took
        // Ready to play! back, the games never met, the set ended) before
        // the games met.
        std::lock_guard<std::mutex> relock(mutex_);
        if (set_ && set_stage_ < CHARGED_SET_PLAYING && !set_called_off_
            && (!current || current->id != set_ || current->stage == "open" || current->stage == "invited"))
        {
            set_called_off_ = true;
            // The opponent's doing, as far as the server shows it: Recharged
            // closed, or their Ready to play! taken back (their Back, their
            // launcher) while this player's still counts.
            called_off_how_ = set_ended == "cancelled" ? SetEnd::How::OpponentLeft
                            : set_ended == "dissolved" ? SetEnd::How::OpponentGone
                            : !current || current->id != set_ ? SetEnd::How::CalledOff
                            : !current->opponent_online       ? SetEnd::How::OpponentGone
                            : current->you_ready && !current->opponent_ready ? SetEnd::How::OpponentLeft
                                                                             : SetEnd::How::CalledOff;
        }
        // A set that went: this game plays it, unless it plays one already
        // (then that go counts as started) or is in a match.
        if (current && current->stage == "go")
        {
            const auto key = GoKey(*current);
            if (set_ == current->id) started_go_ = key;
            else if (!set_ && activity_ == "game" && key != started_go_)
            {
                started_go_ = key;
                set_start_ = SetStart{current->id, current->opponent.name, current->random, current->coop,
                                      current->viewable};
            }
        }
    }

    // A set's game that stopped or was called off before a result: the
    // player's Ready to play! is taken back, so the set waits for both again;
    // a player who left its search calls it off, which frees both players.
    std::int64_t unready = 0;
    bool left = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (set_ && !set_unready_
            && (set_stage_ == CHARGED_SET_FAILED || set_stage_ == CHARGED_SET_LEFT || set_called_off_) && unsent_ == 0)
            unready = set_;
        // Only a leader calls the set off.
        left = set_stage_ == CHARGED_SET_LEFT && set_ != partner_set_;
    }
    if (unready)
    {
        try
        {
            if (left) api.Cancel(unready);
            else api.ReadyToPlay(unready, false);
        }
        catch (const ProfileError& e)
        {
            // A set that ended or is playing: nothing to take back.
            if (e.Status() == 0) throw;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (set_ == unready) set_unready_ = true;
    }

    // The game's WFC login: the proof makes its friend code the player's.
    bool prove;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        prove = profile && !ticket.empty() && !(profile == proven_profile_ && ticket == proven_ticket_)
            && ticket != refused_ticket_;
    }
    if (prove)
    {
        try
        {
            const auto proven = api.ProveWfcLogin(profile, ticket);
            Said("WFC login proven: friend code " + proven.friend_code + " (" + proven.game + ")");
            std::lock_guard<std::mutex> lock(mutex_);
            proven_profile_ = profile;
            proven_ticket_ = ticket;
        }
        catch (const ProfileError& e)
        {
            if (e.Status() != 403) throw;
            // Not this login's ticket (a login meanwhile): wait for the next.
            Said(std::string("the server did not take the WFC login: ") + e.what());
            std::lock_guard<std::mutex> lock(mutex_);
            refused_ticket_ = ticket;
        }
    }

    // The RANKED queue's offer both accepted: the game says it is online for
    // it with its proven WFC login, so the server lists the two games only to
    // each other in RANKED.
    bool queue_ready, queue_met;
    unsigned queue_profile;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_ready = queue_ && queue_->state == QueueStatus::State::Going && proven_profile_
                   && proven_profile_ == login_profile_ && Clock::now() >= next_queue_ready_;
        queue_profile = proven_profile_;
        queue_met = queue_met_;
    }
    if (queue_ready)
    {
        RankedQueuePairing pairing;
        try
        {
            pairing = api.RankedQueueReady(queue_profile, queue_met);
        }
        catch (const ProfileError& e)
        {
            // 409: the offer ended (the next check says how).
            if (e.Cancelled()) throw;
            Said(std::string("the server did not take the game's ready for the RANKED queue's offer: ") + e.what());
        }
        bool paired_now;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            paired_now = pairing.paired && !queue_paired_;
            queue_paired_ = pairing.paired;
            if (pairing.opponent_profile) queue_opponent_ = pairing.opponent_profile;
            // (Met meanwhile: said at once.)
            next_queue_ready_ = queue_met_ == queue_met ? Clock::now() + kQueueReadyEvery : Clock::time_point{};
        }
        if (paired_now) Said("both games are on their way to RANKED for the queue's offer");
    }

    // Ready for the accepted match, as long as the game is online as a proven profile.
    std::optional<ProfileMatch> match;
    bool ready;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        match = match_;
        ready = ReadyDue() && Clock::now() >= next_ready_;
        profile = proven_profile_;
    }
    if (ready)
    {
        ReadyAnswer answer;
        try
        {
            answer = api.Ready(match->id, profile, match->rules_hash);
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Said(std::string("the server did not take the game's ready: ") + e.what());
            std::lock_guard<std::mutex> lock(mutex_);
            next_ready_ = Clock::now() + kReadyEvery;
            answer = {};
        }
        bool paired_now;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            paired_now = answer.paired && !paired_;
            paired_ = answer.paired;
            next_ready_ = Clock::now() + kReadyEvery;
            // Paired: the opponent's friend codes now include its game's.
            if (paired_now) next_match_ = {};
        }
        // Another game of this player's took the set (a second Recharged):
        // this one leaves it, and nobody meets it in RANKED meanwhile.
        if (answer.replaced)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (match->id == set_ && !set_called_off_)
            {
                set_called_off_ = true;
                called_off_how_ = SetEnd::How::Replaced;
                if (set_done_ == Clock::time_point{}) set_done_ = Clock::now();
            }
        }
        if (answer.replaced) Said("another game of this player took the set");
        else if (answer.other_release) Said("the opponent plays another release of the game: no match possible");
        else if (paired_now) Said("both games are ready: choose RANKED");
    }

    // The series played.
    std::vector<Report> reports;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        reports.swap(reports_);
    }
    for (std::size_t n = 0; n < reports.size(); ++n)
    {
        std::int64_t partner_set;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            partner_set = partner_set_;
        }
        if (reports[n].match == partner_set)
        {
            Said("series of match " + std::to_string(reports[n].match) + " played: the party's leader reports it");
            std::lock_guard<std::mutex> lock(mutex_);
            if (unsent_ > 0) --unsent_;
            continue;
        }
        try
        {
            const auto settled = api.Report(reports[n].match, reports[n].games);
            std::string result = settled.state;
            if (settled.state == "finished")
                result = settled.winner == "you" ? "you won" : settled.winner == "opponent" ? "you lost" : "a draw";
            else if (settled.state == "accepted")
                result = "waiting for the opponent's report";
            Said("series of match " + std::to_string(reports[n].match) + " reported: " + result);
        }
        catch (const ProfileError& e)
        {
            // Kept for the next try unless the server refused it for good.
            if (e.Status() == 0)
            {
                std::lock_guard<std::mutex> lock(mutex_);
                reports_.insert(reports_.begin(), reports.begin() + std::ptrdiff_t(n), reports.end());
                throw;
            }
            auto& games = reports[n].games;
            if ((e.Status() == 400 || e.Status() == 422) && DropStats(games))
            {
                --n;
                continue;
            }
            // A server before 1.2.8 doesn't know a game that broke off (it
            // answers 422 for the unknown fields): the series without it.
            if ((e.Status() == 400 || e.Status() == 422) && !games.empty() && games.back().interrupted)
            {
                games.pop_back();
                if (!games.empty())
                {
                    --n;
                    continue;
                }
            }
            Said(std::string("the result was not taken: ") + e.what());
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (unsent_ > 0) --unsent_;
        next_match_ = {};
    }
}
std::optional<CompetitiveHost::Invitation> CompetitiveHost::PendingInvitation()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!invitation_ || set_ || activity_ != "game" || invitation_->match == answered_match_)
        return std::nullopt;
    return invitation_;
}

void CompetitiveHost::Answer(std::int64_t match, bool accept, const std::string& stadium)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        answer_match_ = answered_match_ = match;
        answer_accept_ = accept;
        answer_ready_check_ = false;
        answer_stadium_ = accept ? stadium : std::string();
    }
    Kick();
}

std::optional<CompetitiveHost::ReadyCheck> CompetitiveHost::CurrentReadyCheck()
{
    std::lock_guard<std::mutex> lock(mutex_);
    // In the menus only; a set that went goes on as any set.
    if (!ready_check_ || set_ || activity_ != "game" || ready_check_->ended == "go") return std::nullopt;
    ReadyCheck check = *ready_check_;
    // Answered here, before the server's next word: as answered.
    if (check.ended.empty() && ready_check_answered_ == check.match)
        for (auto* side : {&check.top, &check.bottom})
            for (auto& computer : *side)
                if (computer.you && computer.answer == "waiting")
                {
                    computer.answer = ready_check_ready_ ? "ready" : "not_now";
                    check.you_answer = false;
                }
    return check;
}

void CompetitiveHost::AnswerReadyCheck(std::int64_t match, bool ready, const std::string& stadium)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        answer_match_ = answered_match_ = ready_check_answered_ = match;
        answer_accept_ = ready_check_ready_ = ready;
        answer_ready_check_ = true;
        answer_stadium_ = ready ? stadium : std::string();
    }
    Kick();
}

bool CompetitiveHost::InMatch()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return activity_ == "match";
}

std::optional<std::string> CompetitiveHost::TakeNotice()
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto notice = std::move(notice_);
    notice_.reset();
    return notice;
}
} // namespace mscharged::platform
