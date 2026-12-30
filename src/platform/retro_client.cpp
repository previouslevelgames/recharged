#include "platform/retro_client.h"

#include "rc_client.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace mscharged::platform
{
namespace
{
// The console's pictures, 59.94 a second: what the conditions' authors
// counted in, whatever this computer draws.
constexpr auto kPicture = std::chrono::nanoseconds(16683350);
constexpr auto kIdle = std::chrono::milliseconds(250);
// Between two tries to reach the site: half a minute, then longer.
constexpr std::chrono::seconds kRetry[] = {std::chrono::seconds(30), std::chrono::seconds(60),
                                           std::chrono::seconds(120), std::chrono::seconds(300)};

std::string Text(const char* text) { return text ? text : ""; }

RetroAchievement Describe(const rc_client_achievement_t& from)
{
    RetroAchievement achievement;
    achievement.id = from.id;
    achievement.title = Text(from.title);
    achievement.description = Text(from.description);
    achievement.points = from.points;
    achievement.unlocked = from.unlocked != RC_CLIENT_ACHIEVEMENT_UNLOCKED_NONE;
    achievement.badge = Text(from.badge_url);
    achievement.badge_locked = Text(from.badge_locked_url);
    return achievement;
}
}

struct RetroClient::Library
{
    static RetroClient& Self(const rc_client_t* client)
    {
        return *static_cast<RetroClient*>(rc_client_get_userdata(client));
    }

    static std::uint32_t RC_CCONV Read(std::uint32_t address, std::uint8_t* data, std::uint32_t size,
                                       rc_client_t* client)
    {
        return Self(client).memory_.Read(address, data, size);
    }

    static void RC_CCONV Send(const rc_api_request_t* request, rc_client_server_callback_t done, void* data,
                              rc_client_t* client)
    {
        RetroClient& self = Self(client);
        Job job;
        job.request = RetroRequest(*request, self.options_.user_agent);
        job.request.cancel = self.cancel_;
        job.done = done;
        job.data = data;
        {
            const std::lock_guard lock(self.mutex_);
            if (self.stop_) return; // quitting
            self.jobs_.push_back(std::move(job));
        }
        self.wake_.notify_all();
    }

    static void RC_CCONV Log(const char* message, const rc_client_t* client)
    {
        Self(client).options_.log(std::string("RetroAchievements: ") + message);
    }

    static void RC_CCONV Event(const rc_client_event_t* event, rc_client_t* client)
    {
        RetroClient& self = Self(client);
        switch (event->type) {
        case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
            if (event->achievement->id == kRetroWarningId) break;
            News news{News::Kind::Unlocked, Describe(*event->achievement)};
            self.options_.log("RetroAchievements: unlocked " + std::to_string(news.achievement.id) + " \""
                              + news.achievement.title + "\"");
            self.Say(std::move(news));
            break;
        }
        case RC_CLIENT_EVENT_GAME_COMPLETED: {
            News news{News::Kind::Completed};
            if (const auto* game = rc_client_get_game_info(client)) news.title = Text(game->title);
            self.Say(std::move(news));
            break;
        }
        case RC_CLIENT_EVENT_DISCONNECTED: self.Say({News::Kind::Offline}); break;
        case RC_CLIENT_EVENT_RECONNECTED: self.Say({News::Kind::Online}); break;
        case RC_CLIENT_EVENT_SERVER_ERROR:
            self.options_.log("RetroAchievements: the site refused " + Text(event->server_error->api) + ": "
                              + Text(event->server_error->error_message));
            break;
        default: break;
        }
    }

    static void RC_CCONV SignedIn(int result, const char* error, rc_client_t* client, void*)
    {
        RetroClient& self = Self(client);
        if (result == RC_OK) {
            self.tries_ = 0;
            self.step_ = Step::Load;
            self.next_ = self.now_;
            return;
        }
        if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED) {
            self.state_ = State::SignedOut;
            self.options_.log("RetroAchievements: the saved sign-in is not taken any more (" + Text(error) + ")");
            self.Say({News::Kind::SignedOut});
            return;
        }
        self.step_ = Step::SignIn;
        self.TryAgain(self.now_, "sign-in failed: " + Text(error));
    }

    static void RC_CCONV Loaded(int result, const char* error, rc_client_t* client, void*)
    {
        RetroClient& self = Self(client);
        if (result == RC_OK) {
            self.state_ = State::Ready;
            rc_client_user_game_summary_t summary{};
            rc_client_get_user_game_summary(client, &summary);
            News news{News::Kind::Ready};
            for (const auto& achievement : self.Achievements()) {
                ++news.total;
                news.unlocked += achievement.unlocked;
            }
            std::string line = "RetroAchievements: " + std::to_string(news.unlocked) + " of "
                + std::to_string(news.total) + " unlocked";
            if (summary.num_unsupported_achievements)
                line += ", " + std::to_string(summary.num_unsupported_achievements)
                    + " need values this build does not have";
            self.options_.log(line);
            self.Say(std::move(news));
            return;
        }
        if (result == RC_NO_GAME_LOADED || result == RC_NOT_FOUND) {
            self.state_ = State::NoSet;
            self.options_.log("RetroAchievements: none for this disc (" + self.hash_ + ")");
            self.Say({News::Kind::NoSet});
            return;
        }
        self.step_ = Step::Load;
        self.TryAgain(self.now_, "loading failed: " + Text(error));
    }
};

RetroClient::RetroClient(Options options) : options_(std::move(options)), cancel_(std::make_shared<HttpCancel>())
{
    if (!options_.log) options_.log = [](const std::string&) {};
    client_ = rc_client_create(Library::Read, Library::Send);
    if (!client_) throw std::runtime_error("RetroAchievements' library did not start");
    // The site's rule for ports: its casual mode only.
    rc_client_set_hardcore_enabled(client_, 0);
    rc_client_set_userdata(client_, this);
    rc_client_set_host(client_, RetroHost().c_str());
    rc_client_set_event_handler(client_, Library::Event);
    rc_client_enable_logging(client_, RC_CLIENT_LOG_LEVEL_WARN, Library::Log);
    worker_ = std::thread([this] { Run(); });
}

void RetroClient::Finish()
{
    const auto until = Clock::now() + kFinish;
    while (state_ == State::Ready) {
        Deliver();
        std::unique_lock lock(mutex_);
        const bool waiting = sending_unlock_ || std::any_of(jobs_.begin(), jobs_.end(), IsUnlock);
        if ((!waiting && finished_.empty()) || Clock::now() >= until) break;
        wake_.wait_until(lock, until, [this] { return !finished_.empty(); });
    }
}

RetroClient::~RetroClient()
{
    Finish();
    cancel_->Cancel();
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
    // What was still asked gets no answer; the library frees what it kept for it.
    options_.log = [](const std::string&) {};
    rc_api_server_response_t none{};
    none.body = "";
    none.http_status_code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    finished_.insert(finished_.end(), std::make_move_iterator(jobs_.begin()), std::make_move_iterator(jobs_.end()));
    jobs_.clear();
    while (!finished_.empty()) {
        const Job job = std::move(finished_.front());
        finished_.pop_front();
        job.done(&none, job.data);
    }
    rc_client_destroy(client_);
}

bool RetroClient::IsUnlock(const Job& job)
{
    return job.request.body.find("r=awardachievement") != std::string::npos;
}

void RetroClient::Run()
{
    try {
        std::string hash = options_.disc_hash();
        const std::lock_guard lock(mutex_);
        found_hash_ = std::move(hash);
    } catch (const std::exception& error) {
        const std::lock_guard lock(mutex_);
        hash_error_ = error.what();
    }
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
        if (stop_) return;
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        sending_unlock_ = IsUnlock(job);
        lock.unlock();
        try {
            job.response = options_.send ? options_.send(job.request) : HttpGet(job.request);
        } catch (const std::exception& error) {
            job.error = error.what();
            if (job.error.empty()) job.error = "no answer";
        }
        lock.lock();
        sending_unlock_ = false;
        finished_.push_back(std::move(job));
        wake_.notify_all();
    }
}

// The answers that came, to the library.
void RetroClient::Deliver()
{
    for (;;) {
        Job job;
        {
            const std::lock_guard lock(mutex_);
            if (finished_.empty()) return;
            job = std::move(finished_.front());
            finished_.pop_front();
        }
        rc_api_server_response_t answer{};
        const std::string& body = job.error.empty() ? job.response.body : job.error;
        answer.body = body.data();
        answer.body_length = body.size();
        answer.http_status_code = job.error.empty() ? int(job.response.status)
                                                    : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        job.done(&answer, job.data);
    }
}

void RetroClient::TryAgain(Clock::time_point now, const std::string& what)
{
    const auto wait = kRetry[std::min<std::size_t>(tries_++, std::size(kRetry) - 1)];
    next_ = now + wait;
    options_.log("RetroAchievements: " + what + "; again in " + std::to_string(wait.count()) + " s");
}

void RetroClient::SignIn()
{
    step_ = Step::Asked;
    rc_client_begin_login_with_token(client_, options_.account.user.c_str(), options_.account.token.c_str(),
                                     Library::SignedIn, nullptr);
}

void RetroClient::Load()
{
    {
        const std::lock_guard lock(mutex_);
        if (hash_error_) {
            state_ = State::NoSet;
            options_.log("RetroAchievements: off (" + *hash_error_ + ")");
            return;
        }
        if (!found_hash_) return;
        hash_ = *found_hash_;
    }
    step_ = Step::Asked;
    rc_client_begin_load_game(client_, hash_.c_str(), Library::Loaded, nullptr);
}

void RetroClient::Frame(const ChargedAchievementValues* values, bool counts, Clock::time_point now)
{
    now_ = now;
    const bool changed = values && memory_.Take(*values);
    Deliver();
    if (state_ == State::Starting && now >= next_) {
        if (step_ == Step::SignIn) SignIn();
        // Not before the game's values are there: the library asks for each
        // place the conditions name as it loads them.
        else if (step_ == Step::Load && !memory_.Empty()) Load();
    }
    if (state_ != State::Ready) return;
    if (!counts || !values) {
        counting_ = false;
        if (now - idle_ >= kIdle) {
            idle_ = now;
            rc_client_idle(client_);
        }
        return;
    }
    if (!counting_) {
        // What happened meanwhile did not count: every condition starts over.
        rc_client_reset(client_);
        counting_ = true;
        due_ = now;
    }
    // A game that draws slower than the console judges its values again, as
    // the console's pictures would show them; after a longer stop not for all
    // of the time.
    int judged = 0;
    for (; due_ <= now && judged < 4; due_ += kPicture, ++judged) rc_client_do_frame(client_);
    if (due_ <= now) due_ = now + kPicture;
    // One that draws faster misses nothing: a change is judged at once.
    if (changed && !judged) rc_client_do_frame(client_);
}

std::optional<RetroClient::News> RetroClient::TakeNews()
{
    if (news_.empty()) return std::nullopt;
    News news = std::move(news_.front());
    news_.pop_front();
    return news;
}

std::vector<RetroAchievement> RetroClient::Achievements() const
{
    std::vector<RetroAchievement> achievements;
    if (state_ != State::Ready) return achievements;
    rc_client_achievement_list_t* list = rc_client_create_achievement_list(
        client_, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
    if (!list) return achievements;
    for (std::uint32_t bucket = 0; bucket < list->num_buckets; ++bucket)
        for (std::uint32_t n = 0; n < list->buckets[bucket].num_achievements; ++n)
            if (const auto& achievement = *list->buckets[bucket].achievements[n]; achievement.id != kRetroWarningId)
                achievements.push_back(Describe(achievement));
    rc_client_destroy_achievement_list(list);
    return achievements;
}
}
