#include "launcher/live_games.h"
#include "platform/name_glyphs.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace mscharged::launcher;
using namespace std::chrono_literals;
using mscharged::platform::HttpError;
using mscharged::platform::HttpRequest;
using mscharged::platform::HttpResponse;

namespace
{
void Require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

// Waits up to two seconds for `done`.
template <typename Done> bool WaitFor(Done done)
{
    for (int i = 0; i < 400; ++i)
    {
        if (done()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return done();
}

// A server that answers from a script, one answer per ask (the last one
// again once the script ends), and counts the asks.
struct FakeServer
{
    std::vector<std::function<HttpResponse(const HttpRequest&)>> answers;
    std::atomic<int> asks{0};
    std::mutex mutex;
    std::string url; // of the last ask
    bool allow_http = false;

    LiveGames::Request Request()
    {
        return [this](const HttpRequest& request) {
            const int ask = asks++;
            {
                std::lock_guard lock(mutex);
                url = request.url;
                allow_http = request.allow_http;
            }
            return answers[std::min<std::size_t>(std::size_t(ask), answers.size() - 1)](request);
        };
    }
};

auto Answer(long status, std::string body)
{
    return [status, body](const HttpRequest&) { return HttpResponse{status, body}; };
}

// As server 1.3.22 answers: a ranked match in its second game and a
// tournament set between two games.
const char* kList = R"({"games": [
  {"kind": "ranked", "match": 12, "set": null, "tournament": null, "release": "R4QE", "best_of": 3,
   "home": {"name": "Anosch", "country": "CH", "captain": "mario", "sidekicks": ["toad", "koopa", "boo"]},
   "away": {"name": "Sam", "country": null, "captain": "donkey_kong", "sidekicks": ["birdo", "hammer_bro", "dry_bones"]},
   "series": {"home": 1, "away": 0}, "game": {"number": 2, "score": {"home": 0, "away": 1}},
   "started_at": "2026-12-05T20:14:03Z", "watch": "recharged://watch/12?ticket=0c&release=R4QE",
   "watching": 3, "seats": 50, "full": false},
  {"kind": "tournament", "match": null, "set": 7,
   "tournament": {"id": 2, "name": "Hot Friday", "format": "double", "side": "losers", "round": 3, "last_round": 4},
   "release": "R4QP", "best_of": 5,
   "home": {"name": "Mario", "country": "DE", "captain": null, "sidekicks": []},
   "away": {"name": "Luigi", "country": "FR", "captain": null, "sidekicks": []},
   "series": {"home": 2, "away": 2}, "game": null, "started_at": "2026-12-05T20:01:00.5Z",
   "watch": "recharged://watch-set/7?ticket=0d&release=R4QP", "watching": 0, "seats": null, "full": true},
  {"kind": "friends", "match": 13, "watch": "recharged://watch/13?ticket=0e", "home": {"name": "A"}, "away": {"name": "B"}},
  {"kind": "ranked", "match": 14, "watch": "https://example.com/", "home": {"name": "A"}, "away": {"name": "B"}}
 ],
 "seats": {"taken": 3, "total": 200}})";

void Parsing()
{
    const auto list = ParseLiveList(kList);
    Require(list && list->games.size() == 2, "Two games are read, the friends' and a foreign link left out");
    const auto& ranked = list->games[0];
    Require(!ranked.tournament && ranked.id == 12 && ranked.best_of == 3 && ranked.release == "R4QE", "The match");
    Require(ranked.home.name == "Anosch" && ranked.home.country == "CH" && ranked.home.captain == "mario"
                && ranked.home.sidekicks == std::vector<std::string>{"toad", "koopa", "boo"},
            "The home side");
    Require(ranked.away.country.empty() && ranked.away.captain == "donkey_kong"
                && ranked.away.sidekicks[1] == "hammer_bro",
            "The away side");
    Require(ranked.won_home == 1 && ranked.won_away == 0, "The series");
    Require(ranked.playing && ranked.game == 2 && ranked.goals_home == 0 && ranked.goals_away == 1,
            "The game being played");
    Require(ranked.started_at && *ranked.started_at == 1796501643, "Started");
    Require(ranked.watch == "recharged://watch/12?ticket=0c&release=R4QE", "The link");
    Require(ranked.watching == 3 && ranked.seats && *ranked.seats == 50 && !ranked.full, "Its seats");
    const auto& set = list->games[1];
    Require(set.tournament && set.id == 7 && set.tournament_name == "Hot Friday" && set.format == "double"
                && set.side == "losers" && set.round == 3 && set.last_round == 4 && set.best_of == 5,
            "The set");
    Require(set.home.captain.empty() && set.home.sidekicks.empty(), "No captain before its first game");
    Require(!set.playing && set.won_home == 2 && set.won_away == 2, "Between two games");
    Require(!set.seats && set.full, "No limit of its own, but the server's seats are taken");
    Require(list->taken == 3 && list->total && *list->total == 200, "The server's seats");

    const auto empty = ParseLiveList(R"({"games": [], "seats": {"taken": 0, "total": null}})");
    Require(empty && empty->games.empty() && !empty->total, "No game is an answer");
    Require(!ParseLiveList(""), "An empty body is no answer");
    Require(!ParseLiveList("<html>Not Found</html>"), "HTML is no answer");
    Require(!ParseLiveList(R"({"error": "no streams here"})"), "An error is no answer");
    Require(LiveGamesUrl("2.31.48.136") == "http://2.31.48.136/api/v1/wfc/live?coming=1", "The address");

    // As server 1.3.48 answers of a match its players still draft, of a set
    // whose next game loads (its stream began) and of one of theirs in play.
    const auto coming = ParseLiveList(R"({"games": [
  {"kind": "ranked", "match": 15, "release": "R4QE", "best_of": 3, "watch": "recharged://watch/15?ticket=0f",
   "home": {"name": "Virt", "country": "GB", "region": "ENG"}, "away": {"name": "Sam", "country": "GB"},
   "series": {"home": 0, "away": 0}, "game": null, "coming": "captains"},
  {"kind": "ranked", "match": 16, "release": "R4QE", "best_of": 3, "watch": "recharged://watch/16?ticket=10",
   "home": {"name": "A", "country": "gb", "region": "ENG"}, "away": {"name": "B", "country": "GB", "region": 7},
   "series": {"home": 0, "away": 0}, "game": {"number": 1, "score": {"home": 0, "away": 0}}, "coming": "loading"}]})");
    Require(coming && coming->games.size() == 2, "Matches about to begin");
    Require(coming->games[0].coming && !coming->games[0].playing, "The players draft");
    Require(!coming->games[1].coming && coming->games[1].playing, "Its stream began: it is played");
    Require(!ranked.coming && !set.coming, "The others are not about to begin");
    Require(coming->games[0].home.country == "GB-ENG" && coming->games[0].away.country == "GB", "A home nation's flag");
    Require(coming->games[1].home.country.empty() && coming->games[1].away.country == "GB",
            "Only capital letters are a country");
}

// As server 1.3.49 answers of a friends' set whose players let anyone watch.
void Friendlies()
{
    const auto list = ParseLiveList(R"({"games": [
  {"kind": "friendly", "match": 21, "set": null, "tournament": null, "release": "R4QE", "best_of": 3,
   "watch": "recharged://watch/21?ticket=0f&release=R4QE", "home": {"name": "🧊Virt"}, "away": {"name": "Sam"},
   "series": {"home": 0, "away": 0}, "game": {"number": 1, "score": {"home": 2, "away": 0}}},
  {"kind": "friendly", "match": 22, "watch": "recharged://watch-set/22?ticket=0f", "home": {"name": "A"}, "away": {"name": "B"}}
 ]})");
    Require(list && list->games.size() == 1, "The friendly is read, a wrong link left out");
    const auto& game = list->games[0];
    Require(game.friendly && !game.tournament && game.id == 21 && game.playing, "A friendly");
    Require(!ParseLiveList(kList)->games[0].friendly, "A RANKED match is none");
    // Its emoji is noted for the page's fonts.
    Require(mscharged::platform::NameGlyphs().emoji == std::vector<std::uint32_t>{0x1F9CA}, "The name's emoji");
}

void AsksWhileShown()
{
    FakeServer server;
    server.answers = {Answer(200, R"({"games": [], "seats": {"taken": 0, "total": null}})"), Answer(200, kList)};
    std::vector<std::string> log;
    std::mutex log_mutex;
    LiveGames live("192.0.2.7", [&](const std::string& line) {
        std::lock_guard lock(log_mutex);
        log.push_back(line);
    }, 20ms, server.Request());
    std::this_thread::sleep_for(60ms);
    Require(server.asks == 0 && !live.Snapshot().asked, "Not asked before the page shows");

    live.SetPace(LiveGames::Pace::Fast);
    Require(WaitFor([&] { return live.Snapshot().list.has_value(); }), "Asked when the page shows");
    {
        std::lock_guard lock(server.mutex);
        Require(server.url == "http://192.0.2.7/api/v1/wfc/live?coming=1" && server.allow_http, "Plain http to online.server");
    }
    Require(WaitFor([&] {
                const auto state = live.Snapshot();
                return state.list && state.list->games.size() == 2;
            }),
            "Asked again while it shows");

    live.SetPace(LiveGames::Pace::Paused);
    std::this_thread::sleep_for(30ms);
    const int asks = server.asks;
    std::this_thread::sleep_for(80ms);
    Require(server.asks == asks, "Not asked while paused");
    live.SetPace(LiveGames::Pace::Fast);
    Require(WaitFor([&] { return server.asks > asks; }), "Asked again when it shows again");
    std::lock_guard lock(log_mutex);
    Require(log.size() == 1 && log[0] == "Live games: from 192.0.2.7", "One log line for the answers");
}

// On the launcher's other pages, for the sidebar's icon.
void AsksNowAndThen()
{
    {
        FakeServer server;
        server.answers = {Answer(200, kList), Answer(200, R"({"games": [], "seats": {"taken": 0}})")};
        LiveGames live("192.0.2.7", {}, 1min, server.Request(), 100ms);
        Require(!live.Snapshot().Playing(), "Nothing to watch before an answer");
        live.SetPace(LiveGames::Pace::Slow);
        Require(WaitFor([&] { return live.Snapshot().Playing(); }), "Asked at the start, games to watch");
        Require(WaitFor([&] { return server.asks >= 2 && !live.Snapshot().Playing(); }), "Asked again, none left");
    }
    FakeServer server;
    server.answers = {Answer(200, kList)};
    LiveGames live("192.0.2.7", {}, 1min, server.Request(), 1min);
    live.SetPace(LiveGames::Pace::Slow);
    Require(WaitFor([&] { return live.Snapshot().Playing(); }), "Asked once");
    // Minimized and back: the last answer is new enough.
    live.SetPace(LiveGames::Pace::Paused);
    live.SetPace(LiveGames::Pace::Slow);
    std::this_thread::sleep_for(60ms);
    Require(server.asks == 1, "Not asked again before its time");
    live.SetPace(LiveGames::Pace::Fast);
    Require(WaitFor([&] { return server.asks == 2; }), "The page asks at once");
    live.SetPace(LiveGames::Pace::Slow);
    std::this_thread::sleep_for(60ms);
    Require(server.asks == 2, "Leaving the page does not ask");
}

void FailureKeepsTheList()
{
    FakeServer server;
    server.answers = {Answer(200, kList), [](const HttpRequest&) -> HttpResponse { throw HttpError("Could not connect"); },
                      Answer(200, R"({"games": [], "seats": {"taken": 0}})")};
    LiveGames live("192.0.2.7", {}, 20ms, server.Request());
    live.SetPace(LiveGames::Pace::Fast);
    Require(WaitFor([&] { return live.Snapshot().failing; }), "The failure shows");
    Require(live.Snapshot().list && live.Snapshot().list->games.size() == 2, "The last list stays");
    Require(!live.Snapshot().Playing(), "But nobody knows whether they still play");
    Require(WaitFor([&] {
                const auto state = live.Snapshot();
                return !state.failing && state.list && state.list->games.empty();
            }),
            "The next answer replaces it");
}

void ServerWithoutList()
{
    for (const long status : {404L, 405L})
    {
        FakeServer server;
        server.answers = {Answer(status, R"({"error": "no streams here"})")};
        LiveGames live("192.0.2.7", {}, 5ms, server.Request());
        live.SetPace(LiveGames::Pace::Fast);
        Require(WaitFor([&] { return live.Snapshot().unsupported; }), "A server without the list says so");
        live.Refresh();
        std::this_thread::sleep_for(60ms);
        Require(server.asks == 1, "And is not asked again");
    }
}

void StopsWhileAsking()
{
    std::atomic<bool> asked{false};
    {
        LiveGames live("192.0.2.7", {}, 1min, [&](const HttpRequest& request) -> HttpResponse {
            asked = true;
            while (!request.cancel->Cancelled()) std::this_thread::sleep_for(1ms);
            throw HttpError("cancelled", true);
        });
        live.SetPace(LiveGames::Pace::Fast);
        Require(WaitFor([&] { return asked.load(); }), "Asking");
    }
    const auto start = std::chrono::steady_clock::now();
    {
        FakeServer server;
        server.answers = {Answer(200, kList)};
        LiveGames live("192.0.2.7", {}, 1min, server.Request());
        live.SetPace(LiveGames::Pace::Fast);
        Require(WaitFor([&] { return live.Snapshot().list.has_value(); }), "Answered");
        live.Refresh();
        Require(WaitFor([&] { return server.asks >= 2; }), "Refresh asks at once");
    }
    Require(std::chrono::steady_clock::now() - start < 5s, "Closing does not wait for the next ask");
}
} // namespace

int main()
{
    try
    {
        Parsing();
        Friendlies();
        AsksWhileShown();
        AsksNowAndThen();
        FailureKeepsTheList();
        ServerWithoutList();
        StopsWhileAsking();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "launcher_live_games: %s\n", error.what());
        return 1;
    }
    std::puts("launcher_live_games: all checks passed");
    return 0;
}
