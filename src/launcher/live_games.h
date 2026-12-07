#pragma once

#include "platform/http_client.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace mscharged::launcher
{
// The games anyone may watch live, for the launcher's Live page: the RANKED
// matches being played and the tournament sets under way, from the WFC
// server's GET /api/v1/wfc/live (Recharged WFC 1.3.22 and later). Each comes
// with a Watch link (recharged://watch/... or watch-set/...) that the game
// plays as a spectator.
struct LiveSide
{
    std::string name;
    std::string country;                // two capital letters; empty: no flag
    std::string captain;                // the server's name ("donkey_kong"); empty: not known yet
    std::vector<std::string> sidekicks; // the server's names ("hammer_bro")
};

struct LiveGame
{
    bool tournament = false;   // a tournament set, else a RANKED match
    std::int64_t id = 0;       // the match, or the set
    std::string tournament_name;
    std::string format;        // single, double or single_ash
    std::string side;          // winners, losers or grand
    int round = 0;
    int last_round = 0;        // the side's last round
    std::string release;       // R4QE, R4QP, ...
    int best_of = 1;
    LiveSide home, away;
    int won_home = 0, won_away = 0; // games of the series won so far
    bool playing = false;           // a game is under way (else: between two games)
    int game = 0;                   // its number in the series
    int goals_home = 0, goals_away = 0;
    std::optional<std::int64_t> started_at; // unix seconds
    std::string watch;                      // the link to watch it
    std::int64_t watching = 0;              // spectators now
    std::optional<std::int64_t> seats;      // its seats; none: no limit
    bool full = false;                      // no seat is free for it
};

struct LiveList
{
    std::vector<LiveGame> games;
    std::int64_t taken = 0;            // seats taken over all games
    std::optional<std::int64_t> total; // seats in all; none: no limit
};

// The server's answer; nothing for anything else. Games it cannot read are
// left out.
std::optional<LiveList> ParseLiveList(std::string_view body);
// The address LiveGames asks: plain http like the game's own WFC requests.
std::string LiveGamesUrl(const std::string& server);

// Asks for the list on a thread of its own while the page is shown: at once
// when it opens, then every `every`. A server without the list (404, 405: an
// older one, or one that keeps no replays and streams nothing) is not asked
// again while the launcher runs.
class LiveGames
{
public:
    using Log = std::function<void(const std::string& line)>;
    // One HTTP request (HttpGet; a test answers for the server).
    using Request = std::function<platform::HttpResponse(const platform::HttpRequest& request)>;

    struct State
    {
        bool asked = false;       // an ask is over (answered or not)
        bool unsupported = false; // the server has no list
        bool failing = false;     // the last ask failed
        std::optional<LiveList> list; // of the last answer
    };

    // `server`: online.server (a host name or address).
    LiveGames(std::string server, Log log, std::chrono::milliseconds every = std::chrono::seconds(10),
              Request request = {});
    // Stops the ask under way.
    ~LiveGames();
    LiveGames(const LiveGames&) = delete;
    LiveGames& operator=(const LiveGames&) = delete;

    // Whether the page is shown: asks while it is.
    void SetShown(bool shown);
    // Asks again now (the page's refresh), if the page is shown.
    void Refresh();
    State Snapshot() const;

private:
    void Run();
    void Ask();

    const std::string server_;
    const Log log_;
    const std::chrono::milliseconds every_;
    const Request request_;
    const std::shared_ptr<platform::HttpCancel> cancel_ = std::make_shared<platform::HttpCancel>();
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    bool shown_ = false;
    bool now_ = false;      // ask at once
    bool answered_ = false; // an answer came (logged once)
    State state_;
    std::thread thread_;
};
} // namespace mscharged::launcher
