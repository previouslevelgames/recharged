#include "platform/online_panel_feed.h"

#include "platform/http_client.h"

#include <algorithm>
#include <chrono>

namespace mscharged::platform
{
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace
{
// How often the open panel asks again, the closed one for the lists alone
// (not during a match), and after a failed answer.
constexpr auto kEvery = 3s;
constexpr auto kClosed = 10s;
constexpr auto kRetry = 10s;
// How often the party is asked alone between those, outside a match: an
// invite to the player shows within this.
constexpr auto kPartyEvery = 2s;

// What of a party the menus show, to tell a new answer from the last one.
std::string Signature(const std::optional<ProfileParty>& party)
{
    if (!party) return "-";
    std::string text = std::to_string(party->id) + ":" + std::to_string(party->leader) + (party->guest ? "g" : "");
    const auto player = [&text](const ProfilePlayer& p) {
        text += "|" + std::to_string(p.id) + p.name + (p.online ? "o" : "") + p.avatar_url + p.country + p.screen;
    };
    for (const auto& member : party->members) player(member);
    text += "/";
    for (const auto& invite : party->invites) player(invite.player);
    text += "/";
    for (const auto& invite : party->invites_sent) player(invite.player);
    if (party->ended) text += "/" + party->ended->why + std::to_string(party->ended->at);
    return text;
}

// A player the player befriends (a request sent, or one of theirs
// accepted) as the server's lists will have them: a friend, or among the
// requests the player sent. Nothing for one the answers don't name.
std::optional<ProfilePlayer> Befriended(const OnlinePanelFeed::Snapshot& snapshot, std::int64_t id)
{
    const auto same = [id](const ProfilePlayer& player) { return player.id == id; };
    const auto& lists = snapshot.lists;
    if (const auto theirs = std::find_if(lists.requests.begin(), lists.requests.end(), same);
        theirs != lists.requests.end())
    {
        ProfilePlayer player = *theirs;
        player.is_friend = true;
        player.request.clear();
        player.do_not_disturb = false;
        return player;
    }
    for (const auto* list : {&snapshot.found, &lists.recent})
        if (const auto known = std::find_if(list->begin(), list->end(), same); known != list->end())
        {
            ProfilePlayer player = *known;
            player.is_friend = false;
            player.request = "sent";
            return player;
        }
    return std::nullopt;
}

// Lists them so: a friend once their request is gone, a request sent first
// among those (the latest first); FIND A PLAYER's answer says so too.
void List(OnlinePanelFeed::Snapshot& snapshot, const ProfilePlayer& player)
{
    const auto same = [&player](const ProfilePlayer& other) { return other.id == player.id; };
    auto& lists = snapshot.lists;
    const auto listed = [&](const std::vector<ProfilePlayer>& list) {
        return std::any_of(list.begin(), list.end(), same);
    };
    if (player.is_friend)
    {
        lists.requests.erase(std::remove_if(lists.requests.begin(), lists.requests.end(), same), lists.requests.end());
        if (!listed(lists.friends)) lists.friends.push_back(player);
    }
    else if (!listed(lists.friends) && !listed(lists.requests_sent))
        lists.requests_sent.insert(lists.requests_sent.begin(), player);
    for (auto& found : snapshot.found)
        if (found.id == player.id)
        {
            found.is_friend = player.is_friend;
            found.request = player.request;
        }
}
} // namespace

std::unique_ptr<OnlinePanelFeed> OnlinePanelFeed::Start(const std::string& server_setting,
                                                        const std::filesystem::path& session_file,
                                                        std::string challenge_rules,
                                                        std::vector<std::string> discord_friends, Log log,
                                                        std::string* off)
{
    auto fail = [off](const std::string& reason) -> std::unique_ptr<OnlinePanelFeed> {
        if (off) *off = reason;
        return nullptr;
    };
    if (server_setting.empty()) return fail("no profile server (online.profile_server)");
    std::string error;
    const auto server = ProfileServerAddress(server_setting, &error);
    if (!server) return fail("online.profile_server: " + error);
    const auto session = LoadProfileSession(session_file);
    if (!session || session->server != *server) return fail("not signed in (the launcher's Online pages)");
    return std::unique_ptr<OnlinePanelFeed>(new OnlinePanelFeed(*server, session->token, std::move(challenge_rules),
                                                                std::move(discord_friends), std::move(log)));
}

OnlinePanelFeed::OnlinePanelFeed(std::string server, std::string token, std::string challenge_rules,
                                 std::vector<std::string> discord_friends, Log log)
    : server_(std::move(server)), token_(std::move(token)), discord_ids_(std::move(discord_friends)),
      log_(std::move(log)), challenge_rules_(std::move(challenge_rules))
{
    worker_ = std::thread([this] { Run(); });
}

OnlinePanelFeed::~OnlinePanelFeed()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        if (cancel_) cancel_->Cancel();
    }
    wake_.notify_all();
    worker_.join();
}

void OnlinePanelFeed::SetOpen(bool open)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (open == open_) return;
        open_ = open;
        due_ = open; // ask at once when it opens
    }
    wake_.notify_all();
}

void OnlinePanelFeed::WantLeaderboard(bool want)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (want == want_leaderboard_) return;
        want_leaderboard_ = want;
        if (want) due_ = true;
    }
    if (want) wake_.notify_all();
}

void OnlinePanelFeed::WantRush(bool want)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (want == want_rush_) return;
        want_rush_ = want;
        if (want) due_ = true;
    }
    if (want) wake_.notify_all();
}

void OnlinePanelFeed::WantRushStandings(std::int64_t id)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (id == want_rush_standings_) return;
        want_rush_standings_ = id;
        if (id) due_ = true;
    }
    if (id) wake_.notify_all();
}

void OnlinePanelFeed::WantStats(bool want)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (want == want_stats_) return;
        want_stats_ = want;
        if (want) due_ = true;
    }
    if (want) wake_.notify_all();
}

void OnlinePanelFeed::WantTitles(bool want)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (want == want_titles_) return;
        want_titles_ = want;
        if (want) due_ = titles_due_ = true;
    }
    if (want) wake_.notify_all();
}

void OnlinePanelFeed::WantStadiums(bool want)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (want == want_stadiums_) return;
        want_stadiums_ = want;
        if (!want || snapshot_.stadiums_missing) return;
        due_ = stadiums_due_ = true;
    }
    wake_.notify_all();
}

void OnlinePanelFeed::ChooseStadiums(StadiumPreferences preferences)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.stadiums = preferences;
        ++snapshot_.version;
        const bool waiting = choosing_.has_value();
        choosing_ = std::move(preferences);
        if (waiting) return; // the one on its way out takes this one
    }
    Send(
        [this](ProfileService& api) {
            std::unique_lock<std::mutex> lock(mutex_);
            const auto chosen = std::exchange(choosing_, std::nullopt);
            lock.unlock();
            if (!chosen) return;
            try
            {
                auto kept = api.ChooseStadiums(*chosen);
                lock.lock();
                // (Unless the player has chosen again meanwhile.)
                if (!choosing_) snapshot_.stadiums = std::move(kept);
                ++snapshot_.version;
            }
            catch (const std::exception&)
            {
                // Back to the server's.
                if (!lock.owns_lock()) lock.lock();
                stadiums_due_ = true;
                throw;
            }
        },
        "Your stadium preferences");
}

void OnlinePanelFeed::PickTitle(std::string code, std::filesystem::path discord_link)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.title_picking = true;
        snapshot_.titles_error.clear();
        ++snapshot_.version;
    }
    Send(
        [this, code = std::move(code), discord_link = std::move(discord_link)](ProfileService& api) {
            std::optional<MarioStrikersStanding> standing;
            std::string error;
            try
            {
                standing = PickTitleLinked(api, discord_link, code);
            }
            catch (const ProfileError& e)
            {
                if (e.Cancelled()) throw;
                error = TitleErrorCode(e);
            }
            catch (const std::exception& e)
            {
                error = TitleErrorCode(e);
            }
            if (log_) log_(error.empty() ? "Online: the player picked a title on mariostrikers.gg"
                                         : "Online: the title pick failed (" + error + ")");
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot_.title_picking = false;
            snapshot_.titles_error = error;
            if (error.empty())
            {
                auto& shown = snapshot_.me.mariostrikers;
                shown.title = standing ? standing->title : std::string();
                shown.title_style = standing ? standing->title_style : std::string();
                if (snapshot_.titles) snapshot_.titles->selected = code;
            }
            ++snapshot_.version;
        },
        "Changing the title");
}

void OnlinePanelFeed::FindPlayers(std::string name)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (name == find_name_) return;
        find_name_ = std::move(name);
        if (find_name_.empty()) return;
        due_ = true;
    }
    wake_.notify_all();
}

void OnlinePanelFeed::SetOwnMiis(std::vector<UploadedMii> miis)
{
    std::lock_guard<std::mutex> lock(mutex_);
    own_miis_ = std::move(miis);
}

void OnlinePanelFeed::SetActivity(std::string activity, std::string match_kind)
{
    std::lock_guard<std::mutex> lock(mutex_);
    activity_ = std::move(activity);
    match_kind_ = std::move(match_kind);
}

OnlinePanelFeed::Snapshot OnlinePanelFeed::Latest()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

std::pair<std::optional<RankedRush>, std::chrono::steady_clock::time_point> OnlinePanelFeed::LatestRush()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return {snapshot_.rush, snapshot_.rush_fetched};
}

std::uint64_t OnlinePanelFeed::Version()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.version;
}

std::optional<std::string> OnlinePanelFeed::TakeNotice()
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto notice = std::move(notice_);
    notice_.reset();
    return notice;
}

void OnlinePanelFeed::Send(std::function<void(ProfileService&)> action, std::string what)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        actions_.push_back({std::move(action), std::move(what)});
    }
    wake_.notify_all();
}

void OnlinePanelFeed::SetChallengeRules(std::string challenge_rules)
{
    std::lock_guard<std::mutex> lock(mutex_);
    challenge_rules_ = std::move(challenge_rules);
}

std::string OnlinePanelFeed::ChallengeRules()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return challenge_rules_;
}

void OnlinePanelFeed::Challenge(std::int64_t player, std::int64_t rule_set, MatchRules rules, std::string name,
                                bool discord_friend, bool viewable)
{
    Send(
        [player, rule_set, rules = std::move(rules), name = std::move(name), discord_friend,
         viewable](ProfileService& api) {
            if (rule_set > 0) api.ChallengePlayer(player, rule_set, discord_friend, false, viewable);
            else api.ChallengePlayer(player, rules, name, discord_friend, false, viewable);
        },
        "The challenge");
}

void OnlinePanelFeed::AddFriend(std::int64_t player)
{
    {
        // The lists show it at once, as the server will: until an answer
        // asked for after the request replaces them (with the request, in
        // one go, so that no answer under way leaves it out).
        std::lock_guard<std::mutex> lock(mutex_);
        if (const auto befriended = Befriended(snapshot_, player))
        {
            List(snapshot_, *befriended);
            befriending_.push_back(*befriended);
            ++snapshot_.version;
        }
        actions_.push_back({[player](ProfileService& api) { api.AddFriend(player); }, "The friend request"});
    }
    wake_.notify_all();
}

void OnlinePanelFeed::RemoveFriend(std::int64_t player)
{
    Send([player](ProfileService& api) { api.RemoveFriend(player); }, "Removing the friend");
}

void OnlinePanelFeed::Block(std::int64_t player, bool block)
{
    Send([player, block](ProfileService& api) { block ? api.BlockPlayer(player) : api.UnblockPlayer(player); },
         block ? "Blocking the player" : "Unblocking the player");
}

void OnlinePanelFeed::AddMiiFriend(std::int32_t profile)
{
    Send([profile](ProfileService& api) { api.AddMiiFriend(profile); }, "Adding the Mii friend");
}

void OnlinePanelFeed::RemoveMiiFriend(std::int32_t profile)
{
    Send([profile](ProfileService& api) { api.RemoveMiiFriend(profile); }, "Taking off the Mii friend");
}

void OnlinePanelFeed::SetAvailable(bool available)
{
    Send([available](ProfileService& api) { api.SetAvailable(available); }, "Open to challenges");
}

void OnlinePanelFeed::ReadyToPlay(std::int64_t match, bool ready)
{
    Send([match, ready](ProfileService& api) { api.ReadyToPlay(match, ready); }, "Ready to play!");
}

void OnlinePanelFeed::Cancel(std::int64_t match)
{
    Send([match](ProfileService& api) { api.Cancel(match); }, "Cancelling the set");
}

void OnlinePanelFeed::StartSearch(std::int64_t rule_set, MatchRules rules, std::string name, std::string game)
{
    Send(
        [rule_set, rules = std::move(rules), name = std::move(name), game = std::move(game)](ProfileService& api) {
            api.StartSearch(rule_set, rules, name, game);
        },
        "The search for an opponent");
}

void OnlinePanelFeed::StopSearch()
{
    Send([](ProfileService& api) { api.StopSearch(); }, "Stopping the search");
}

void OnlinePanelFeed::Run()
{
    std::unique_lock<std::mutex> lock(mutex_);
    // The first answer at once, open or not: the friend requests waiting.
    auto next = Clock::now();
    auto nextParty = Clock::now() + kPartyEvery;
    // The party alone, between the other answers: outside a match, from a
    // server with parties.
    const auto partyDue = [this, &nextParty](Clock::time_point now) {
        return snapshot_.loaded && !snapshot_.party_missing && activity_ != "match" && now >= nextParty;
    };
    while (!stop_)
    {
        // Wait for an action, the panel to open, or the next ask.
        const auto ready = [this, &next, &partyDue] {
            const auto now = Clock::now();
            return stop_ || !actions_.empty() || due_ || now >= next || partyDue(now);
        };
        wake_.wait_until(lock, std::min(next, nextParty), ready);
        if (stop_) break;
        const auto now = Clock::now();
        auto actions = std::move(actions_);
        actions_.clear();
        // The answers asked for now come after these requests: they show them.
        befriending_.clear();
        // Closed, only the lists (friend requests, friends), and not during a
        // match; everything once open or after an action, and for the first
        // answer. Between them, the party alone.
        const bool timeForAll = now >= next;
        const bool fetch = (open_ && timeForAll) || due_ || !actions.empty() || !snapshot_.loaded;
        const bool lists = !fetch && timeForAll && activity_ != "match";
        const bool party = !fetch && !lists && partyDue(now);
        due_ = false;
        if (!fetch && !lists && !party)
        {
            if (timeForAll) next = now + kClosed;
            if (now >= nextParty) nextParty = now + kPartyEvery;
            continue;
        }
        auto cancel = std::make_shared<HttpCancel>();
        cancel_ = cancel;
        const std::string activity = activity_, match_kind = match_kind_;
        lock.unlock();

        ProfileService api(server_, token_);
        api.SetCancel(cancel);
        api.SetActivity(activity, match_kind);
        std::optional<std::string> notice;
        for (auto& pending : actions)
        {
            try
            {
                pending.action(api);
            }
            catch (const ProfileError& e)
            {
                if (e.Cancelled()) break;
                notice = e.Status() == 0 ? pending.what + " didn't reach the server." : pending.what + ": " + e.what();
            }
            catch (const std::exception& e)
            {
                notice = pending.what + ": " + e.what();
            }
        }
        bool failed = false;
        try
        {
            if (fetch) Fetch(api);
            else if (lists) FetchLists(api);
            else FetchParty(api);
        }
        catch (const std::exception& e)
        {
            failed = true;
            std::lock_guard<std::mutex> relock(mutex_);
            snapshot_.error = e.what();
        }

        lock.lock();
        cancel_.reset();
        if (notice) notice_ = notice;
        const auto after = Clock::now();
        if (fetch || lists) next = after + (failed ? kRetry : open_ ? kEvery : kClosed);
        nextParty = after + (failed ? kRetry : kPartyEvery);
    }
}

void OnlinePanelFeed::FetchLists(ProfileService& api)
{
    PlayerLists lists = api.Players();
    Snapshot party;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        party.party_missing = snapshot_.party_missing;
    }
    AskParty(api, party);
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_.party = std::move(party.party);
    snapshot_.party_missing = party.party_missing;
    snapshot_.lists = std::move(lists);
    snapshot_.error.clear();
    for (const auto& player : befriending_) List(snapshot_, player);
    ++snapshot_.version;
}

void OnlinePanelFeed::Fetch(ProfileService& api)
{
    Snapshot fresh;
    fresh.me = api.Me();
    bool leaderboard = false, stats = false, rush = false, titles = false, first = false,
         stadiums = false;
    std::int64_t standings = 0;
    std::vector<UploadedMii> miis;
    std::string find;
    {
        // The rule sets and the server's version change rarely: once. The
        // Discord friends stay as they were if the server can't say now.
        std::lock_guard<std::mutex> lock(mutex_);
        fresh.rule_sets = snapshot_.rule_sets;
        fresh.server_version = snapshot_.server_version;
        fresh.ranked_needs_discord = snapshot_.ranked_needs_discord;
        fresh.discord_friends = snapshot_.discord_friends;
        fresh.leaderboard = snapshot_.leaderboard;
        fresh.leaderboard_missing = snapshot_.leaderboard_missing;
        fresh.leaderboard_fetched = snapshot_.leaderboard_fetched;
        fresh.stats = snapshot_.stats;
        fresh.stats_missing = snapshot_.stats_missing;
        fresh.stats_fetched = snapshot_.stats_fetched;
        fresh.rush = snapshot_.rush;
        fresh.rush_missing = snapshot_.rush_missing;
        fresh.rush_fetched = snapshot_.rush_fetched;
        fresh.board_rushes = snapshot_.board_rushes;
        fresh.board_rushes_fetched = snapshot_.board_rushes_fetched;
        fresh.rush_standings = snapshot_.rush_standings;
        fresh.rush_standings_fetched = snapshot_.rush_standings_fetched;
        fresh.found_missing = snapshot_.found_missing;
        fresh.titles = snapshot_.titles;
        fresh.titles_error = snapshot_.titles_error;
        fresh.title_picking = snapshot_.title_picking;
        fresh.party = snapshot_.party;
        fresh.party_missing = snapshot_.party_missing;
        titles = want_titles_ && titles_due_;
        titles_due_ = false;
        fresh.stadiums_missing = snapshot_.stadiums_missing;
        stadiums = stadiums_due_ && !snapshot_.stadiums_missing;
        find = find_name_;
        // The last answer stays while the same name is asked again.
        if (snapshot_.found_name == find)
        {
            fresh.found_name = snapshot_.found_name;
            fresh.found = snapshot_.found;
        }
        leaderboard = want_leaderboard_;
        stats = want_stats_;
        rush = want_rush_;
        standings = want_rush_standings_;
        miis = std::move(own_miis_);
        own_miis_.clear();
        first = !snapshot_.loaded;
    }
    const auto fetch_leaderboard = [&api, &fresh] {
        try
        {
            fresh.leaderboard = api.RankedLeaderboard();
            fresh.leaderboard_fetched = std::chrono::steady_clock::now();
        }
        catch (const ProfileError& e)
        {
            // A server before 1.2.1 has none.
            if (e.Status() != 404) throw;
            fresh.leaderboard_missing = true;
        }
    };
    // The first leaderboards come with the first answer, before a page wants
    // them, and show ahead of the rest of it: PLAY ONLINE has the season and
    // its logo from them, which came seconds after the page (issue #253).
    if ((leaderboard || first) && !fresh.leaderboard && !fresh.leaderboard_missing)
    {
        try
        {
            fetch_leaderboard();
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot_.leaderboard = fresh.leaderboard;
            snapshot_.leaderboard_missing = fresh.leaderboard_missing;
            snapshot_.leaderboard_fetched = fresh.leaderboard_fetched;
        }
        catch (const ProfileError& e)
        {
            // No page waits for them: the rest still comes, and they are
            // asked for again once one does.
            if (e.Cancelled() || leaderboard) throw;
        }
        catch (const std::exception&)
        {
            if (leaderboard) throw;
        }
    }
    // The player's Miis, once: others' menus draw them. A failure other than
    // a server without Miis tries again with the next answers.
    if (!miis.empty())
    {
        try
        {
            const int stored = api.UploadMiis(miis);
            if (log_) log_("Online: " + std::to_string(stored) + " of your Miis sent for others' menus");
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled() || (e.Status() != 404 && e.Status() != 405))
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (own_miis_.empty()) own_miis_ = std::move(miis);
                if (e.Cancelled()) throw;
            }
        }
        catch (const std::exception&)
        {
            // An answer the feed cannot read: not sent again this run.
        }
    }
    fresh.lists = api.Players();
    // The players FIND A PLAYER looks for, with every answer (whether they
    // are online changes). A failure keeps the last answer and doesn't fail
    // the lists.
    if (!find.empty() && !fresh.found_missing)
    {
        try
        {
            fresh.found = api.FindPlayers(find);
            fresh.found_name = find;
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            if (e.Status() == 404 || e.Status() == 405) fresh.found_missing = true;
        }
        catch (const std::exception&)
        {
            // An answer the feed cannot read: asked again with the next.
        }
    }
    FetchDiscordFriends(api, fresh.discord_friends);
    fresh.match = api.CurrentMatch(nullptr, &fresh.search, &fresh.server_time);
    AskParty(api, fresh);
    fresh.fetched = std::chrono::steady_clock::now();
    if (fresh.rule_sets.empty()) fresh.rule_sets = api.RuleSets();
    if (fresh.server_version.empty())
    {
        const auto info = api.Info();
        fresh.server_version = info.version;
        fresh.ranked_needs_discord = info.ranked_needs_discord;
    }
    // The leaderboards change with the RANKED games played: once a minute.
    const auto now = std::chrono::steady_clock::now();
    if (leaderboard && fresh.leaderboard && now - fresh.leaderboard_fetched >= std::chrono::minutes(1))
        fetch_leaderboard();
    // The records change with the matches played: once a minute too.
    if (stats && !fresh.stats_missing
        && (!fresh.stats || now - fresh.stats_fetched >= std::chrono::minutes(1)))
    {
        try
        {
            fresh.stats = api.Stats();
            fresh.stats_fetched = now;
        }
        catch (const ProfileError& e)
        {
            // A server before 1.2.22 has none.
            if (e.Status() != 404) throw;
            fresh.stats_missing = true;
        }
    }
    // The Ranked Rush to show, every 30 seconds while a page shows it (its
    // standings change with the RANKED games, its stage with the clock); the
    // Rushes beside RANKED's own on the LEADERBOARD, with its boards (once a
    // minute), and the standings of the one it shows (at once for another,
    // every 30 seconds). A failure keeps the last ones. (`list`: a 404 is a
    // server without Rushes, before 1.3.37; for one Rush's standings, a Rush
    // gone.)
    const auto ask_rush = [&](bool list, const auto& call) {
        try
        {
            call();
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            if (e.Status() == 404)
            {
                if (list) fresh.rush_missing = true;
                else fresh.rush_standings.reset();
            }
        }
        catch (const std::exception&)
        {
            // An answer the feed cannot read: asked again with the next.
        }
    };
    const auto due = [&](std::chrono::steady_clock::time_point fetched, std::chrono::steady_clock::duration every) {
        return fetched == std::chrono::steady_clock::time_point{} || now - fetched >= every;
    };
    if (rush && !fresh.rush_missing && due(fresh.rush_fetched, std::chrono::seconds(30)))
        ask_rush(true, [&] {
            fresh.rush = api.CurrentRush();
            fresh.rush_fetched = std::chrono::steady_clock::now();
        });
    if (leaderboard && !fresh.rush_missing && due(fresh.board_rushes_fetched, std::chrono::minutes(1)))
        ask_rush(true, [&] {
            fresh.board_rushes = api.BoardRushes();
            fresh.board_rushes_fetched = std::chrono::steady_clock::now();
        });
    if (standings && !fresh.rush_missing
        && (!fresh.rush_standings || fresh.rush_standings->id != standings
            || due(fresh.rush_standings_fetched, std::chrono::seconds(30))))
        ask_rush(false, [&] {
            fresh.rush_standings = api.RushStandings(standings);
            fresh.rush_standings_fetched = std::chrono::steady_clock::now();
        });
    // The titles to pick, once each time their page opens.
    if (titles)
    {
        try
        {
            fresh.titles = api.Titles();
            fresh.titles_error.clear();
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            fresh.titles_error = TitleErrorCode(e);
        }
        catch (const std::exception& e)
        {
            fresh.titles_error = TitleErrorCode(e);
        }
    }
    // The stadium preferences, once each time a page with them opens. A
    // failure keeps the last ones, and they are asked for with the next
    // answer.
    std::optional<StadiumPreferences> preferences;
    if (stadiums)
    {
        try
        {
            preferences = api.Stadiums();
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            if (e.Status() == 404 || e.Status() == 405) fresh.stadiums_missing = true;
        }
        catch (const std::exception&)
        {
            // An answer the feed cannot read: asked again with the next.
        }
    }
    fresh.loaded = true;
    std::lock_guard<std::mutex> lock(mutex_);
    if (preferences) stadiums_due_ = false;
    // What the player chose while the answer came shows on.
    fresh.stadiums = preferences && !choosing_ ? std::move(preferences) : snapshot_.stadiums;
    fresh.version = snapshot_.version + 1;
    snapshot_ = std::move(fresh);
    for (const auto& player : befriending_) List(snapshot_, player);
}

// The party, with every answer: a server without parties is not asked
// again; another failure keeps the last party and doesn't fail the rest.
void OnlinePanelFeed::AskParty(ProfileService& api, Snapshot& snapshot)
{
    if (snapshot.party_missing) return;
    try
    {
        snapshot.party = api.Party();
        if (!snapshot.party) snapshot.party_missing = true;
    }
    catch (const ProfileError& e)
    {
        if (e.Cancelled()) throw;
    }
    catch (const std::exception&)
    {
        // An answer the feed cannot read: asked again with the next.
    }
}

void OnlinePanelFeed::FetchParty(ProfileService& api)
{
    Snapshot party;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        party.party = snapshot_.party;
    }
    AskParty(api, party);
    std::lock_guard<std::mutex> lock(mutex_);
    if (party.party_missing) snapshot_.party_missing = true;
    if (Signature(party.party) != Signature(snapshot_.party))
    {
        snapshot_.party = std::move(party.party);
        ++snapshot_.version;
    }
}

void OnlinePanelFeed::SendParty(std::function<ProfileParty(ProfileService&)> action, std::string what)
{
    Send(
        [this, action = std::move(action)](ProfileService& api) {
            ProfileParty party = action(api);
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot_.party = std::move(party);
            ++snapshot_.version;
        },
        std::move(what));
}

void OnlinePanelFeed::InviteToParty(std::int64_t player, bool discord_friend)
{
    SendParty([player, discord_friend](ProfileService& api) { return api.InviteToParty(player, discord_friend); },
              "The party invite");
}

void OnlinePanelFeed::AnswerPartyInvite(std::int64_t player, bool accept)
{
    if (accept) SendParty([player](ProfileService& api) { return api.AcceptPartyInvite(player); }, "Joining the party");
    else SendParty([player](ProfileService& api) { return api.EndPartyInvite(player); }, "Declining the invite");
}

void OnlinePanelFeed::WithdrawPartyInvite(std::int64_t player)
{
    SendParty([player](ProfileService& api) { return api.EndPartyInvite(player); }, "Withdrawing the invite");
}

void OnlinePanelFeed::MakePartyLeader(std::int64_t player)
{
    SendParty([player](ProfileService& api) { return api.MakePartyLeader(player); }, "Handing the lead over");
}

void OnlinePanelFeed::KickFromParty(std::int64_t player)
{
    SendParty([player](ProfileService& api) { return api.KickFromParty(player); }, "Kicking the player");
}

void OnlinePanelFeed::LeaveParty()
{
    SendParty([](ProfileService& api) { return api.LeaveParty(); }, "Leaving the party");
}

void OnlinePanelFeed::SetPartyGuest(bool guest)
{
    Send(
        [this, guest](ProfileService& api) {
            try
            {
                ProfileParty party = api.SetPartyGuest(guest);
                std::lock_guard<std::mutex> lock(mutex_);
                guest_answer_ = party.guest;
                snapshot_.party = std::move(party);
                ++snapshot_.version;
            }
            catch (...)
            {
                // Refused (or not through): P2 is not in the server's party.
                std::lock_guard<std::mutex> lock(mutex_);
                if (guest) guest_answer_ = false;
                throw;
            }
        },
        guest ? "Player 2 joining the party" : "Player 2 leaving the party");
}

std::optional<bool> OnlinePanelFeed::TakeGuestAnswer()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return std::exchange(guest_answer_, std::nullopt);
}

// Which Discord friends play Recharged, with the lists: their online status
// changes as the friends' does. A failure keeps the last list and doesn't
// fail the panel's lists.
void OnlinePanelFeed::FetchDiscordFriends(ProfileService& api, std::vector<ProfilePlayer>& players)
{
    if (discord_ids_.empty()) return;
    std::string failure;
    try
    {
        players = FindDiscordPlayers(api, discord_ids_);
        discord_failed_ = false;
        return;
    }
    catch (const ProfileError& e)
    {
        if (e.Cancelled()) throw;
        failure = e.what();
    }
    catch (const std::exception& e)
    {
        failure = e.what();
    }
    if (discord_failed_) return;
    discord_failed_ = true;
    if (log_) log_("Overlay: which Discord friends play is not known (" + failure + ")");
}
} // namespace mscharged::platform
