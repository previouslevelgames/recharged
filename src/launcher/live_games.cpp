#include "launcher/live_games.h"

#include "launcher/server_message.h"
#include "platform/country_code.h"
#include "platform/json.h"
#include "platform/name_glyphs.h"

#include <exception>
#include <utility>

namespace mscharged::launcher
{
namespace
{
// Also the RANKED matches still being drafted: Recharged waits for them.
constexpr const char* kPath = "/api/v1/wfc/live?coming=1";
// Games read at most (the server sends 100 at most).
constexpr std::size_t kMostGames = 200;

using platform::JsonValue;

int Small(const JsonValue& value, int fallback = 0)
{
    const auto number = value.Integer();
    return number && *number >= 0 && *number < 1000 ? int(*number) : fallback;
}

std::optional<LiveSide> ParseSide(const JsonValue& json)
{
    if (!json.IsObject() || !json["name"].IsString()) return std::nullopt;
    LiveSide side;
    side.name = json["name"].Text();
    side.country = platform::CountryCode(json["country"], json["region"]);
    if (json["captain"].IsString()) side.captain = json["captain"].Text();
    if (json["sidekicks"].IsArray())
        for (const auto& sidekick : json["sidekicks"].Items())
            if (sidekick.IsString() && side.sidekicks.size() < 3) side.sidekicks.push_back(sidekick.Text());
    return side;
}

std::optional<LiveGame> ParseGame(const JsonValue& json)
{
    if (!json.IsObject()) return std::nullopt;
    LiveGame game;
    const auto& kind = json["kind"].Text();
    if (kind == "tournament")
        game.tournament = true;
    else if (kind == "friendly")
        game.friendly = true;
    else if (kind != "ranked")
        return std::nullopt;
    const auto id = json[game.tournament ? "set" : "match"].Integer();
    if (!id || *id <= 0) return std::nullopt;
    game.id = *id;
    const auto& watch = json["watch"].Text();
    if (watch.rfind(game.tournament ? "recharged://watch-set/" : "recharged://watch/", 0) != 0) return std::nullopt;
    game.watch = watch;
    auto home = ParseSide(json["home"]), away = ParseSide(json["away"]);
    if (!home || !away) return std::nullopt;
    game.home = std::move(*home);
    game.away = std::move(*away);
    if (game.tournament)
    {
        const auto& tournament = json["tournament"];
        game.tournament_name = tournament["name"].Text();
        game.format = tournament["format"].Text();
        game.side = tournament["side"].Text();
        game.round = Small(tournament["round"]);
        game.last_round = Small(tournament["last_round"]);
    }
    game.release = json["release"].Text();
    game.best_of = Small(json["best_of"], 1);
    if (game.best_of < 1) game.best_of = 1;
    game.won_home = Small(json["series"]["home"]);
    game.won_away = Small(json["series"]["away"]);
    const auto& now = json["game"];
    if (now.IsObject())
    {
        game.game = Small(now["number"]);
        game.goals_home = Small(now["score"]["home"]);
        game.goals_away = Small(now["score"]["away"]);
        game.playing = game.game > 0;
    }
    if (!game.playing && json["coming"].IsString()) game.coming = true;
    game.started_at = ParseRfc3339(json["started_at"].Text());
    const auto watching = json["watching"].Integer();
    game.watching = watching && *watching > 0 ? *watching : 0;
    if (const auto seats = json["seats"].Integer(); seats && *seats >= 0) game.seats = *seats;
    game.full = json["full"].Bool();
    return game;
}
} // namespace

std::string LiveGamesUrl(const std::string& server) { return "http://" + server + kPath; }

std::optional<LiveList> ParseLiveList(std::string_view body)
{
    try
    {
        // (Players' names: without emoji, and the fonts add what they lack.)
        platform::NoteNameGlyphs(body);
        const auto json = platform::ParseJson(body, platform::PlainJsonText);
        if (!json.IsObject() || !json["games"].IsArray()) return std::nullopt;
        LiveList list;
        for (const auto& item : json["games"].Items())
        {
            if (list.games.size() >= kMostGames) break;
            if (auto game = ParseGame(item)) list.games.push_back(std::move(*game));
        }
        const auto& seats = json["seats"];
        if (const auto taken = seats["taken"].Integer(); taken && *taken > 0) list.taken = *taken;
        if (const auto total = seats["total"].Integer(); total && *total >= 0) list.total = *total;
        return list;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

LiveGames::LiveGames(std::string server, Log log, std::chrono::milliseconds every, Request request,
                     std::chrono::milliseconds between)
    : server_(std::move(server)), log_(std::move(log)), every_(every), between_(between),
      request_(request ? std::move(request) : Request([](const platform::HttpRequest& http) {
          return platform::HttpGet(http);
      }))
{
    thread_ = std::thread([this] { Run(); });
}

LiveGames::~LiveGames()
{
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cancel_->Cancel();
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void LiveGames::SetPace(Pace pace)
{
    {
        std::lock_guard lock(mutex_);
        if (pace == pace_) return;
        pace_ = pace;
        now_ = pace == Pace::Fast;
    }
    wake_.notify_all();
}

void LiveGames::Refresh()
{
    {
        std::lock_guard lock(mutex_);
        now_ = true;
    }
    wake_.notify_all();
}

LiveGames::State LiveGames::Snapshot() const
{
    std::lock_guard lock(mutex_);
    return state_;
}

void LiveGames::Run()
{
    std::optional<std::chrono::steady_clock::time_point> asked; // when the last ask was over
    std::unique_lock lock(mutex_);
    while (!stop_ && !state_.unsupported)
    {
        if (pace_ == Pace::Paused)
        {
            wake_.wait(lock);
            continue;
        }
        // The pace may change while it waits: the time is worked out again.
        const auto due = asked ? *asked + (pace_ == Pace::Fast ? every_ : between_) : std::chrono::steady_clock::now();
        if (!now_ && std::chrono::steady_clock::now() < due)
        {
            wake_.wait_until(lock, due);
            continue;
        }
        now_ = false;
        lock.unlock();
        Ask();
        lock.lock();
        asked = std::chrono::steady_clock::now();
    }
}

void LiveGames::Ask()
{
    platform::HttpRequest http;
    http.url = LiveGamesUrl(server_);
    // Plain http like the game's own WFC requests to the same server.
    http.allow_http = true;
    http.connect_timeout = 10;
    http.stall_timeout = 15;
    http.max_size = 512u << 10;
    http.cancel = cancel_;
    std::optional<LiveList> list;
    std::string problem;
    bool unsupported = false;
    try
    {
        const auto response = request_(http);
        if (response.status == 404 || response.status == 405)
        {
            unsupported = true;
            problem = "the server streams no games (HTTP " + std::to_string(response.status) + ")";
        }
        else if (response.status != 200)
            problem = "HTTP " + std::to_string(response.status);
        else if (!(list = ParseLiveList(response.body)))
            problem = "an answer it cannot read";
    }
    catch (const platform::HttpError& error)
    {
        if (error.Cancelled()) return;
        problem = error.what();
    }
    catch (const std::exception& error)
    {
        problem = error.what();
    }
    std::string line;
    {
        std::lock_guard lock(mutex_);
        if (stop_) return;
        state_.asked = true;
        state_.unsupported = unsupported;
        if (list)
        {
            if (!answered_ || state_.failing) line = "Live games: from " + server_;
            answered_ = true;
            state_.failing = false;
            state_.list = std::move(list);
        }
        else
        {
            if (!state_.failing)
                line = unsupported ? "Live games: off, " + problem : "Live games: not available (" + problem + ")";
            state_.failing = !unsupported;
            // A failed ask keeps the last list: the page shows it as it was.
            if (unsupported) state_.list.reset();
        }
    }
    if (!line.empty() && log_) log_(line);
}
} // namespace mscharged::launcher
