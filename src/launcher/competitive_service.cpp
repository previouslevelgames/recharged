#include "launcher/competitive_service.h"

#include "bootstrap/texts.h"
#include "overlay/ranks.h"
#include "platform/competitive_rules.h"
#include "platform/game_release.h"
#include "platform/http_client.h"
#include "platform/session_log.h"

#include <algorithm>
#include <utility>

namespace mscharged::launcher
{
using platform::ProfileError;
using platform::ProfileService;
using platform::SignInResult;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace
{
// How often the launcher asks for news: the current set (a challenge, the
// other player's answer and readiness, the result; as often as the server
// says, this by default), which Discord friends play Recharged, the player
// (friend codes the game proved), and the server while it does not answer.
// Every call is also the player's heartbeat: a set lasts while both have
// Recharged open, and only a player with Recharged open can be challenged.
constexpr auto kMatchPoll = 4s;
constexpr auto kDiscordPoll = 30s;
constexpr auto kPlayerPoll = 60s;
constexpr auto kRetry = 15s;

// A Mii sign-in's failure, as the page tells it.
std::string MiiSignInError(const ProfileError& error)
{
    switch (error.Status())
    {
    case 0: return texts::T("match_setup.service.no_answer");
    case 404: return texts::T("match_setup.service.no_mii_sign_in");
    default:
        // The server's own words (a name it refuses, how long to wait), else
        // what its status says.
        if (std::string(error.what()).rfind("The server answered", 0) != 0) return error.what();
        if (error.Status() == 429) return texts::T("match_setup.service.too_many_players");
        return error.what();
    }
}
} // namespace

CompetitiveService::CompetitiveService(std::filesystem::path session_file, std::filesystem::path discord_link_file)
    : session_file_(std::move(session_file)), discord_link_file_(std::move(discord_link_file))
{
    worker_ = std::thread([this] { Run(); });
}

CompetitiveService::~CompetitiveService()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        if (cancel_) cancel_->Cancel();
    }
    wake_.notify_all();
    worker_.join();
}

void CompetitiveService::SetServer(const std::string& server)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (server == status_.server && (server.empty() || status_.state != State::NoServer)) return;
        ++generation_;
        tasks_.clear();
        if (cancel_) cancel_->Cancel();
        const auto serial = status_.serial;
        status_ = Status{};
        status_.serial = serial + 1;
        status_.server = server;
        status_.state = server.empty() ? State::NoServer : State::Connecting;
        token_.clear();
        sign_in_id_.clear();
        known_asking_.clear();
        choosing_.reset();
        if (!server.empty())
            tasks_.push_back({generation_, [this](ProfileService& api) { Connect(api); }, false});
    }
    wake_.notify_all();
}

void CompetitiveService::Post(Task task, bool action)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (status_.state == State::NoServer) return;
        tasks_.push_back({generation_, std::move(task), action});
        if (action)
        {
            status_.busy = true;
            ++status_.serial;
        }
    }
    wake_.notify_all();
}

void CompetitiveService::Change(const std::function<void(Status&)>& change)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_ != generation_) return; // for a server no longer in use
    change(status_);
    ++status_.serial;
}

CompetitiveService::Status CompetitiveService::Snapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void CompetitiveService::Run()
{
    std::unique_lock<std::mutex> lock(mutex_);
    while (!stop_)
    {
        const State state = status_.state;
        const bool polling = state == State::SignedIn || state == State::SigningIn || state == State::Unavailable;
        if (tasks_.empty() && !(polling && Clock::now() >= next_poll_))
        {
            if (polling) wake_.wait_until(lock, next_poll_);
            else wake_.wait(lock);
            continue;
        }
        Task task;
        bool action = false;
        if (!tasks_.empty())
        {
            auto queued = std::move(tasks_.front());
            tasks_.pop_front();
            if (queued.generation != generation_) continue;
            task = std::move(queued.task);
            action = queued.action;
        }
        else
            task = [this](ProfileService& api) { Poll(api); };
        const std::uint64_t generation = generation_;
        running_ = generation;
        auto cancel = std::make_shared<platform::HttpCancel>();
        cancel_ = cancel;
        const std::string server = status_.server, token = token_;
        lock.unlock();
        // A call answered after SetServer chose another server is dropped:
        // the generation tells Change and the session file apart.
        try
        {
            ProfileService api(server, token);
            api.SetCancel(cancel);
            task(api);
        }
        catch (const ProfileError& e)
        {
            if (!e.Cancelled()) Fail(e);
        }
        catch (const std::exception& e)
        {
            Fail(e);
        }
        lock.lock();
        if (cancel_ == cancel) cancel_.reset();
        if (action && generation == generation_)
        {
            bool more = false;
            for (const auto& queued : tasks_) more = more || (queued.action && queued.generation == generation_);
            status_.busy = more;
            ++status_.serial;
        }
    }
}

void CompetitiveService::Fail(const std::exception& error)
{
    const auto* profile = dynamic_cast<const ProfileError*>(&error);
    if (profile && profile->SignedOut())
    {
        SignedOutHere(texts::T("match_setup.service.session_ended"));
        return;
    }
    Change([&](Status& status) {
        // The same failure again (a server that stays away) is told once.
        if (status.error != error.what()) ++status.error_serial;
        status.error = error.what();
        // Connecting failed: tried again later.
        if (status.state == State::Connecting) status.state = State::Unavailable;
    });
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_ == generation_ && status_.state == State::Unavailable) next_poll_ = Clock::now() + kRetry;
}

void CompetitiveService::SignedOutHere(const char* reason)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_ != generation_) return;
    platform::ForgetProfileSession(session_file_);
    token_.clear();
    sign_in_id_.clear();
    status_.state = State::SignedOut;
    status_.player = {};
    status_.match.reset();
    status_.xp.reset();
    status_.stadiums.reset();
    choosing_.reset();
    status_.connecting_discord = false;
    status_.connect_error.clear();
    status_.code.clear();
    status_.url.clear();
    // The game save's Miis may play for this player now: asked again.
    status_.known_miis.clear();
    status_.known_asked.clear();
    known_asking_.clear();
    if (reason)
    {
        status_.error = reason;
        ++status_.error_serial;
    }
    ++status_.serial;
}

void CompetitiveService::Connect(ProfileService& api)
{
    const auto info = api.Info();
    Change([&](Status& status) {
        status.info = info;
        status.error.clear();
    });
    const auto saved = platform::LoadProfileSession(session_file_);
    if (!saved || saved->server != api.Server())
    {
        Change([](Status& status) { status.state = State::SignedOut; });
        return;
    }
    api.SetToken(saved->token);
    try
    {
        Signed(api, saved->token, api.Me());
    }
    catch (const ProfileError& e)
    {
        if (!e.SignedOut()) throw;
        SignedOutHere(nullptr);
    }
}

void CompetitiveService::Signed(ProfileService& api, const std::string& token, const platform::ProfilePlayer& player,
                                bool created, bool welcome_back)
{
    // Everything the page shows signed in, before it shows it.
    api.SetToken(token);
    const auto sets = api.RuleSets();
    // The server hears from now on how the game would search RANKED (by the
    // official rules), which shows who searches there.
    ProfileService::SetRankedSearch(kOnlineVersionWord, platform::OfficialRankedKey(sets));
    int interval = 0;
    std::int64_t server_time = 0;
    platform::RankedQueueStatus queue;
    const auto match = api.CurrentMatch(&interval, nullptr, &server_time, &queue);
    // What brings the profile back on this computer, if it isn't here.
    std::optional<platform::ProfileRestore> restore;
    if (Snapshot().info.Profiles())
    {
        try
        {
            restore = api.Restore();
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            platform::SessionLogLine(std::string("Online: the profile's Miis are not restored: ") + e.what());
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_ != generation_) return;
    platform::SaveProfileSession(session_file_, {api.Server(), token, player.name});
    token_ = token;
    sign_in_id_.clear();
    status_.state = State::SignedIn;
    status_.player = player;
    status_.rule_sets = sets;
    status_.match = match;
    TakeQueue(status_, queue, server_time);
    status_.code.clear();
    status_.url.clear();
    status_.error.clear();
    status_.connecting_discord = false;
    status_.connect_error.clear();
    status_.mii_error.clear();
    status_.discord_choice.reset();
    status_.created = created;
    status_.welcome_back = welcome_back;
    ++status_.sign_ins;
    if (restore)
    {
        status_.restore = std::move(*restore);
        ++status_.restore_serial;
    }
    ++status_.serial;
    next_me_ = Clock::now() + kPlayerPoll;
    next_discord_ = Clock::now();
    next_poll_ = Clock::now() + (interval ? std::chrono::seconds(interval) : kMatchPoll);
}

bool CompetitiveService::SignInStillAsked(const std::string& id) const
{
    // StopSignIn (or a new sign-in) while the server's answer was on its way:
    // the answer is not used.
    std::lock_guard<std::mutex> lock(mutex_);
    return !id.empty() && sign_in_id_ == id;
}

void CompetitiveService::Poll(ProfileService& api)
{
    State state;
    std::string id;
    bool me, discord_due, connecting;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state = status_.state;
        id = sign_in_id_;
        connecting = status_.connecting_discord && !id.empty();
        me = Clock::now() >= next_me_;
        discord_due = Clock::now() >= next_discord_;
        next_poll_ = Clock::now()
            + (state == State::SigningIn || connecting ? std::chrono::seconds(poll_interval_) : kMatchPoll);
    }
    if (state == State::Unavailable)
    {
        Change([](Status& status) { status.state = State::Connecting; });
        Connect(api);
        return;
    }
    if (state == State::SigningIn)
    {
        const auto result = api.PollSignIn(id);
        if (!SignInStillAsked(id)) return;
        switch (result.status)
        {
        case SignInResult::Status::Waiting: return;
        case SignInResult::Status::SignedIn:
            // The Discord friends link with the sign-in's tokens: kept before
            // it counts as signed in, so they connect from it at once.
            if (result.discord)
            {
                try
                {
                    platform::SaveDiscordLink(discord_link_file_, {api.Server(), result.discord->refresh_token});
                }
                catch (const std::exception& e)
                {
                    platform::SessionLogLine(std::string("Discord friends: the link is not kept: ") + e.what());
                }
            }
            Signed(api, result.token, result.player, result.created, result.welcome_back);
            return;
        case SignInResult::Status::Refused:
        case SignInResult::Status::Expired:
        case SignInResult::Status::DiscordHasProfile:
            Change([&](Status& status) {
                status.state = State::SignedOut;
                status.code.clear();
                status.url.clear();
                status.error = result.status == SignInResult::Status::Expired
                    ? texts::T("match_setup.service.sign_in_expired")
                    : (result.message.empty() ? texts::T("match_setup.service.sign_in_refused") : result.message);
                ++status.error_serial;
            });
            std::lock_guard<std::mutex> lock(mutex_);
            if (running_ == generation_) sign_in_id_.clear();
            return;
        }
        return;
    }
    if (state != State::SignedIn) return;
    // Discord being connected to a Mii player's profile: its sign-in, then
    // the usual asks while it waits.
    if (connecting)
    {
        const auto result = api.PollSignIn(id);
        if (!SignInStillAsked(id)) return;
        if (result.status == SignInResult::Status::SignedIn)
        {
            if (result.discord)
            {
                try
                {
                    platform::SaveDiscordLink(discord_link_file_, {api.Server(), result.discord->refresh_token});
                }
                catch (const std::exception& e)
                {
                    platform::SessionLogLine(std::string("Discord friends: the link is not kept: ") + e.what());
                }
            }
            Signed(api, result.token, result.player, result.created, result.welcome_back);
            return;
        }
        if (result.status == SignInResult::Status::DiscordHasProfile)
        {
            Change([&](Status& status) {
                status.connecting_discord = false;
                status.code.clear();
                status.url.clear();
                status.discord_choice = Status::DiscordChoice{result.player, result.takeover};
            });
            std::lock_guard<std::mutex> lock(mutex_);
            if (running_ == generation_) sign_in_id_.clear();
            connecting = false;
        }
        else if (result.status != SignInResult::Status::Waiting)
        {
            Change([&](Status& status) {
                status.connecting_discord = false;
                status.code.clear();
                status.url.clear();
                status.connect_error = result.status == SignInResult::Status::Expired
                    ? texts::T("match_setup.service.connect_expired")
                    : (result.message.empty() ? texts::T("match_setup.service.connect_failed") : result.message);
            });
            std::lock_guard<std::mutex> lock(mutex_);
            if (running_ == generation_) sign_in_id_.clear();
            connecting = false;
        }
    }
    // The rule sets again with the player (the official ones may change),
    // before the queue's state, which depends on them.
    std::optional<std::vector<platform::RuleSet>> sets;
    if (me)
        try
        {
            sets = api.RuleSets();
            ProfileService::SetRankedSearch(kOnlineVersionWord, platform::OfficialRankedKey(*sets));
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled() || e.SignedOut()) throw;
        }
    int interval = 0;
    std::int64_t server_time = 0;
    platform::RankedQueueStatus queue;
    const auto match = api.CurrentMatch(&interval, nullptr, &server_time, &queue);
    std::optional<platform::ProfilePlayer> player;
    if (me) player = api.Me();
    // Whether mariostrikers.gg has the player's profile, where RANKED needs
    // one: asked with the player's details (unknown keeps what was known).
    std::optional<bool> site_blocked;
    if (player && !player->wfc.empty())
        try
        {
            site_blocked = api.WfcOwnStanding(unsigned(player->wfc.front().profile_id)).needs_site_profile;
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled() || e.SignedOut()) throw;
        }
    // Which of the Discord friends play Recharged.
    std::optional<std::vector<platform::ProfilePlayer>> discord;
    if (discord_due)
    {
        std::vector<std::string> ids;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ids = discord_ids_;
        }
        discord = platform::FindDiscordPlayers(api, ids);
    }
    Change([&](Status& status) {
        status.match = match;
        TakeQueue(status, queue, server_time);
        if (sets) status.rule_sets = std::move(*sets);
        if (player) status.player = *player;
        if (site_blocked) status.needs_site_profile = *site_blocked;
        if (discord) status.discord_players = std::move(*discord);
        status.error.clear();
    });
    std::lock_guard<std::mutex> lock(mutex_);
    if (me) next_me_ = Clock::now() + kPlayerPoll;
    if (discord_due) next_discord_ = Clock::now() + kDiscordPoll;
    if (interval && !connecting) next_poll_ = Clock::now() + std::chrono::seconds(interval);
}

void CompetitiveService::SetDiscordFriends(std::vector<std::string> discord_ids)
{
    if (discord_ids.size() > platform::kDiscordFriendsLookedUp) discord_ids.resize(platform::kDiscordFriendsLookedUp);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (discord_ids == discord_ids_) return;
        // A first list, or another one: looked up at once.
        discord_ids_ = std::move(discord_ids);
        if (discord_ids_.empty()) status_.discord_players.clear();
        else next_poll_ = next_discord_ = Clock::now();
        ++status_.serial;
    }
    wake_.notify_all();
}

void CompetitiveService::LookUpMiis(std::vector<std::uint32_t> profile_ids)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (profile_ids == known_asking_) return;
        known_asking_ = profile_ids;
    }
    Post(
        [this, profile_ids](ProfileService& api) {
            std::vector<std::pair<std::uint32_t, std::string>> known;
            try
            {
                if (!profile_ids.empty()) known = api.KnownWfc(profile_ids);
            }
            catch (const ProfileError& e)
            {
                // A server before 1.2.4 can't tell, nor one out of reach:
                // no answer, and the launcher goes by what it remembers.
                if (e.Cancelled()) throw;
                return;
            }
            Change([&](Status& status) {
                status.known_miis = std::move(known);
                status.known_asked = profile_ids;
            });
        },
        false);
}

void CompetitiveService::TradeDiscordToken(std::string code, std::string verifier, std::string redirect_uri,
                                           std::string refresh_token, DiscordTraded done)
{
    Post(
        [=](ProfileService& api) {
            try
            {
                done(refresh_token.empty() ? api.DiscordToken(code, verifier, redirect_uri)
                                           : api.RefreshDiscordToken(refresh_token),
                     std::string(), false);
            }
            catch (const ProfileError& e)
            {
                done({}, e.what(), e.Status() == 400);
                if (e.SignedOut()) throw;
            }
            catch (const std::exception& e)
            {
                done({}, e.what(), false);
            }
        },
        false);
}

void CompetitiveService::SignIn()
{
    Post([this](ProfileService& api) {
        // Signed in (with a Mii), the session goes with it: Discord joins
        // that profile, which stays signed in meanwhile.
        Change([](Status& status) { status.connect_error.clear(); });
        const bool linking = Snapshot().state == State::SignedIn;
        const auto start = api.StartSignIn();
        // A server that would not join Discord to this profile would sign
        // in another one instead.
        if (linking && !start.link)
        {
            Change([](Status& status) {
                status.connect_error = texts::T("match_setup.service.connect_unsupported");
            });
            return;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (running_ != generation_) return;
        sign_in_id_ = start.id;
        poll_interval_ = start.poll_interval;
        next_poll_ = Clock::now() + std::chrono::seconds(start.poll_interval);
        if (status_.state == State::SignedIn) status_.connecting_discord = true;
        else status_.state = State::SigningIn;
        status_.code = start.code;
        status_.url = start.url;
        ++status_.sign_in;
        ++status_.serial;
    }, true);
}

void CompetitiveService::TestSignIn(const std::string& name)
{
    Post([this, name](ProfileService& api) {
        const auto result = api.TestSignIn(name);
        if (result.status == SignInResult::Status::SignedIn) Signed(api, result.token, result.player);
        else
            throw ProfileError(
                result.message.empty() ? texts::T("match_setup.service.sign_in_refused") : result.message, 200);
    }, true);
}

void CompetitiveService::MiiSignIn(const std::string& name)
{
    Post([this, name](ProfileService& api) {
        Change([](Status& status) { status.mii_error.clear(); });
        SignInResult result;
        try
        {
            result = api.MiiSignIn(name);
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Change([&](Status& status) { status.mii_error = MiiSignInError(e); });
            return;
        }
        if (result.status == SignInResult::Status::SignedIn) Signed(api, result.token, result.player);
        else
            Change([&](Status& status) {
                status.mii_error = result.message.empty() ? texts::T("match_setup.service.sign_in_refused")
                                                          : result.message;
            });
    }, true);
}

void CompetitiveService::SaveSignIn(std::uint64_t user_id, std::string gsbrcd)
{
    Post([this, user_id, gsbrcd](ProfileService& api) {
        Change([](Status& status) { status.mii_error.clear(); });
        SignInResult result;
        try
        {
            result = api.SaveSignIn(user_id, gsbrcd);
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
            Change([&](Status& status) { status.mii_error = MiiSignInError(e); });
            return;
        }
        if (result.status == SignInResult::Status::SignedIn) Signed(api, result.token, result.player);
        else
            Change([&](Status& status) { status.mii_error = texts::T("match_setup.service.sign_in_refused"); });
    }, true);
}

void CompetitiveService::TakeOver()
{
    Post([this](ProfileService& api) {
        const auto choice = Snapshot().discord_choice;
        if (!choice) return;
        SignInResult result;
        try
        {
            result = api.TakeOver(choice->takeover);
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled() || e.SignedOut()) throw;
            Change([&](Status& status) {
                status.discord_choice.reset();
                status.connect_error = e.what();
            });
            return;
        }
        if (result.discord)
        {
            try
            {
                platform::SaveDiscordLink(discord_link_file_, {api.Server(), result.discord->refresh_token});
            }
            catch (const std::exception& e)
            {
                platform::SessionLogLine(std::string("Discord friends: the link is not kept: ") + e.what());
            }
        }
        Signed(api, result.token, result.player);
    }, true);
}

void CompetitiveService::DropDiscordChoice()
{
    Change([](Status& status) { status.discord_choice.reset(); });
}

void CompetitiveService::CheckName(std::string name)
{
    Post([this, name](ProfileService& api) {
        std::optional<bool> free;
        try
        {
            free = api.NameFree(name);
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled()) throw;
        }
        Change([&](Status& status) {
            status.checked_name = name;
            status.name_free = free;
        });
    }, false);
}

void CompetitiveService::ChangeProfile(std::function<platform::ProfilePlayer(ProfileService&)> change)
{
    Post([this, change](ProfileService& api) {
        try
        {
            auto player = change(api);
            Change([&](Status& status) {
                status.player = std::move(player);
                status.profile_error.clear();
                ++status.profile_serial;
            });
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled() || e.SignedOut()) throw;
            Change([&](Status& status) {
                status.profile_error = e.Status() ? e.what() : texts::T("match_setup.service.no_answer");
                ++status.profile_serial;
            });
        }
    }, true);
}

void CompetitiveService::Rename(std::string name)
{
    ChangeProfile([name](ProfileService& api) { return api.Rename(name); });
}

void CompetitiveService::ChooseMii(std::string record)
{
    ChangeProfile([record](ProfileService& api) { return api.ChooseMii(record); });
}

void CompetitiveService::DisconnectDiscord()
{
    ChangeProfile([](ProfileService& api) { return api.DisconnectDiscord(); });
}

void CompetitiveService::TakeOverSave(std::uint64_t user_id, std::string gsbrcd)
{
    ChangeProfile([user_id, gsbrcd](ProfileService& api) { return api.TakeOverSave(user_id, gsbrcd); });
}

void CompetitiveService::StopSignIn()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (status_.state == State::SignedIn && status_.connecting_discord)
    {
        sign_in_id_.clear();
        status_.connecting_discord = false;
        status_.code.clear();
        status_.url.clear();
        ++status_.serial;
        return;
    }
    if (status_.state != State::SigningIn) return;
    sign_in_id_.clear();
    status_.state = State::SignedOut;
    status_.code.clear();
    status_.url.clear();
    ++status_.serial;
}

void CompetitiveService::SignOut()
{
    Post([this](ProfileService& api) {
        try
        {
            api.SignOut();
        }
        catch (const ProfileError& e)
        {
            // Signed out here all the same; the server ends the session in 90 days.
            if (e.Cancelled()) throw;
        }
        SignedOutHere(nullptr);
    }, true);
}

void CompetitiveService::ReadyToPlay(std::int64_t match_id, bool ready)
{
    Post([this, match_id, ready](ProfileService& api) {
        const auto current = Snapshot().match;
        if (!current || current->id != match_id) return;
        const auto match = api.ReadyToPlay(current->id, ready);
        Change([&](Status& status) { status.match = match; });
    }, true);
}

void CompetitiveService::Accept(std::int64_t match_id, const std::string& stadium, bool viewable)
{
    Post([this, match_id, stadium, viewable](ProfileService& api) {
        const auto current = Snapshot().match;
        if (!current || current->id != match_id) return;
        const auto match = api.Accept(current->id, stadium, viewable);
        Change([&](Status& status) { status.match = match; });
    }, true);
}

void CompetitiveService::Decline(std::int64_t match_id)
{
    Post([this, match_id](ProfileService& api) {
        const auto current = Snapshot().match;
        if (!current || current->id != match_id) return;
        const auto match = api.Decline(current->id);
        Change([&](Status& status) { status.match = match; });
    }, true);
}

void CompetitiveService::TakeQueue(Status& status, const platform::RankedQueueStatus& queue,
                                   std::int64_t server_time)
{
    const auto now = Clock::now();
    const auto ago = [&](std::int64_t since) {
        return now - std::chrono::seconds(std::max<std::int64_t>(0, since > 0 ? server_time - since : 0));
    };
    if (queue.known) status.queue_server = true;
    if (server_time > 0)
    {
        status.others_since = ago(queue.others_since);
        status.others_since_at = queue.others_waiting > 0 ? queue.others_since : 0;
        status.others_waiting = queue.others_waiting;
        status.searching_since = ago(queue.searching_since);
        status.searching_since_at = queue.others_searching > 0 ? queue.searching_since : 0;
        status.others_searching = queue.others_searching;
    }
    if (queue.entry)
    {
        const auto& entry = *queue.entry;
        if (!status.queue) status.queue_since = now;
        if (server_time > 0 && entry.since > 0) status.queue_since = ago(entry.since);
        status.queue_deadline = entry.offer ? now + std::chrono::seconds(entry.expires_in) : Clock::time_point{};
        status.queue = entry;
        return;
    }
    if (!status.queue) return;
    status.queue.reset();
    // Its end, when it wasn't the player's doing here.
    const std::string outcome = queue.ended ? queue.ended->outcome : std::string();
    if (outcome == "unanswered" || outcome == "not_arrived" || outcome == "gone")
    {
        status.queue_ended = outcome;
        ++status.queue_ended_serial;
    }
}

void CompetitiveService::JoinQueue(std::string game, std::string via)
{
    Post([this, game, via](ProfileService& api) {
        try
        {
            const auto queue = api.JoinRankedQueue(game, via);
            platform::SessionLogLine("Online: joined the RANKED queue from " + via + " ("
                                     + std::to_string(queue.others_waiting) + " others waiting)");
            Change([&](Status& status) {
                // They want an opponent again: whoever waited already is news too.
                status.queue_refused = {};
                TakeQueue(status, queue, 0);
            });
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled() || e.SignedOut()) throw;
            platform::SessionLogLine(std::string("Online: the RANKED queue was not joined: ") + e.what());
            const std::string why = e.Status() == 0 ? std::string(texts::T("match_setup.service.no_answer"))
                : e.Code() == "ranked_needs_discord" ? std::string(texts::T("launcher.queue.needs_discord"))
                : e.Code() == "mariostrikers_profile" ? std::string(texts::T("launcher.queue.needs_site_profile"))
                                                      : std::string(e.what());
            Change([&](Status& status) {
                status.queue_error = why;
                ++status.queue_error_serial;
            });
        }
    }, true);
}

void CompetitiveService::AnswerQueue(bool accept)
{
    Post([this, accept](ProfileService& api) {
        const auto queue = api.AnswerRankedQueue(accept);
        platform::SessionLogLine(accept ? "Online: accepted the RANKED queue's offer"
                                        : "Online: NOT NOW to the RANKED queue's offer");
        Change([&](Status& status) {
            // NOT NOW leaves the queue: no notice of it.
            if (!accept)
            {
                status.queue.reset();
                status.queue_refused = Clock::now();
            }
            TakeQueue(status, queue, 0);
        });
    }, true);
}

void CompetitiveService::LeaveQueue(std::string left_for)
{
    Post([this, left_for](ProfileService& api) {
        api.LeaveRankedQueue(left_for);
        platform::SessionLogLine("Online: left the RANKED queue" + (left_for.empty() ? "" : " for " + left_for));
        Change([&](Status& status) {
            status.queue.reset();
            // (For RANKED's own search it is their yes to who searches there.)
            if (left_for != "ranked") status.queue_refused = Clock::now();
        });
    }, true);
}

void CompetitiveService::LeaveQueueForExit(std::chrono::milliseconds wait)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (status_.state != State::SignedIn || !status_.queue) return;
    }
    auto left = std::make_shared<bool>(false);
    Post([this, left](ProfileService& api) {
        try
        {
            api.LeaveRankedQueue("closed");
            platform::SessionLogLine("Online: the launcher closes; it leaves the RANKED queue");
        }
        catch (const ProfileError& e)
        {
            // No answer: the server drops the place of a player gone.
            if (e.Cancelled()) throw;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            *left = true;
        }
        wake_.notify_all();
    }, false);
    std::unique_lock<std::mutex> lock(mutex_);
    wake_.wait_for(lock, wait, [&] { return *left; });
}

void CompetitiveService::ChooseCountry(std::string choice)
{
    Post([this, choice](ProfileService& api) {
        const auto answer = api.ChooseCountry(choice);
        Change([&](Status& status) {
            status.player.country = answer.country;
            status.player.country_detected = answer.country_detected;
            status.player.country_choice = answer.country_choice;
        });
    }, true);
}

void CompetitiveService::LoadTitles()
{
    Change([](Status& status) {
        status.titles_loading = true;
        status.title_error.clear();
    });
    Post([this](ProfileService& api) {
        std::optional<platform::MarioStrikersTitles> titles;
        std::string error;
        try
        {
            titles = api.Titles();
        }
        catch (const std::exception& e)
        {
            error = overlay::TitleErrorText(platform::TitleErrorCode(e));
        }
        Change([&](Status& status) {
            status.titles_loading = false;
            if (titles) status.titles = std::move(titles);
            status.title_error = error;
            ++status.titles_serial;
        });
    }, false);
}

void CompetitiveService::PickTitle(std::string code)
{
    Change([](Status& status) {
        status.title_picking = true;
        status.title_error.clear();
    });
    Post([this, code](ProfileService& api) {
        std::optional<platform::MarioStrikersStanding> standing;
        std::string error;
        try
        {
            // The pick acts for the Discord account of the token.
            standing = platform::PickTitleLinked(api, discord_link_file_, code);
        }
        catch (const std::exception& e)
        {
            error = overlay::TitleErrorText(platform::TitleErrorCode(e));
        }
        if (error.empty()) platform::SessionLogLine("Online: the player picked a title on mariostrikers.gg");
        else platform::SessionLogLine("Online: the title pick failed: " + error);
        Change([&](Status& status) {
            status.title_picking = false;
            status.title_error = error;
            if (error.empty())
            {
                // The new title shows at once; the rank stays as it was.
                auto& shown = status.player.mariostrikers;
                shown.title = standing ? standing->title : std::string();
                shown.title_style = standing ? standing->title_style : std::string();
                if (status.titles) status.titles->selected = code;
            }
            ++status.titles_serial;
        });
    }, true);
}

void CompetitiveService::LoadXp()
{
    Post([this](ProfileService& api) {
        std::optional<platform::MarioStrikersXp> xp;
        try
        {
            xp = api.Xp().xp;
        }
        catch (const ProfileError& e)
        {
            if (e.Cancelled() || e.SignedOut()) throw;
            // The site doesn't answer: what shows stays. (A server before
            // 1.3.50 has none.)
            if (e.Status() != 404 && e.Status() != 405) return;
        }
        Change([&](Status& status) {
            if (status.state == State::SignedIn) status.xp = std::move(xp);
        });
    }, false);
}

void CompetitiveService::LoadStadiums()
{
    Post([this](ProfileService& api) {
        std::optional<platform::StadiumPreferences> stadiums;
        try
        {
            stadiums = api.Stadiums();
        }
        catch (const ProfileError& e)
        {
            // A server before 1.3.47 has none.
            if (e.Status() != 404 && e.Status() != 405) throw;
        }
        Change([&](Status& status) {
            // (What the player chose meanwhile stays.)
            if (!choosing_ && status.state == State::SignedIn) status.stadiums = std::move(stadiums);
        });
    }, false);
}

void CompetitiveService::ChooseStadiums(platform::StadiumPreferences preferences)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.stadiums = preferences;
        ++status_.serial;
        const bool waiting = choosing_.has_value();
        choosing_ = std::move(preferences);
        if (waiting) return; // the one still waiting takes this one
    }
    Post([this](ProfileService& api) {
        std::optional<platform::StadiumPreferences> chosen;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (running_ == generation_) chosen = std::exchange(choosing_, std::nullopt);
        }
        if (!chosen) return;
        try
        {
            auto kept = api.ChooseStadiums(*chosen);
            Change([&](Status& status) {
                if (!choosing_) status.stadiums = std::move(kept);
            });
        }
        catch (const ProfileError& e)
        {
            if (!e.Cancelled() && !e.SignedOut()) LoadStadiums();
            throw;
        }
    }, false);
}

void CompetitiveService::CancelMatch(std::int64_t match_id)
{
    Post([this, match_id](ProfileService& api) {
        const auto current = Snapshot().match;
        if (!current || current->id != match_id) return;
        const auto match = api.Cancel(current->id);
        Change([&](Status& status) { status.match = match; });
    }, true);
}
} // namespace mscharged::launcher
