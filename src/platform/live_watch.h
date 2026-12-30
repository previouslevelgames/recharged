#pragma once

#include "platform/match_replay_file.h"
#include "platform/match_replay_status.h"
#include "platform/tcp_client.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Watching an online match as it is played: the WFC server's dashboard hands
// an admin a ticket (a replay file of version 2, its header naming the match),
// Recharged opens it like a replay and plays the match from the server's live
// stream (docs/reports.md of the server, "Live streams"), a moment behind the
// players. A thread of its own reads the stream; the game module plays it as
// it arrives (charged_configure_live_replay, charged_feed_live_replay).
namespace mscharged::platform
{
using WatchTicket = mscharged::replay::WatchTicket;
using mscharged::replay::ReadWatchTicket;

// A game's replay the server keeps (a ticket naming the game, from the
// dashboard's Replay button): the file as the game sent it from `server`
// (online.server), and the match's next game whose replay the server keeps
// (0 none). Waits at most `timeout`; false with `error` set.
bool FetchKeptReplay(const std::string& server, const WatchTicket& ticket, std::vector<std::uint8_t>& file,
                     int& next_game, std::string& error,
                     std::chrono::milliseconds timeout = std::chrono::seconds(30));

// Who plays a watched match and how far its set is, as the server says
// (GET /api/v1/wfc/streams/<match>/info, its docs/reports.md, "Watching"; a
// tournament set's from .../streams/sets/<set>/info, its docs/tournaments.md,
// "Watching a set"): what a spectator shows over the match.
struct WatchedMatch
{
    struct Side
    {
        std::string name;    // the Recharged player, else the Mii
        std::string country; // the player's flag (CountryCode), or empty
        // A set between parties: the side's online partner, as name and
        // country (servers from 1.3.34); empty for none.
        std::string partner;
        std::string partner_country;
    };
    Side home, away;
    int best_of = 1;
    // The games that count so far: their numbers and goals (home, away),
    // and who won (a game given up is won without the goals saying so).
    struct Game
    {
        int number = 0;
        int home = 0, away = 0;
        int winner = 0; // 1 home, 2 away, 0 the one with more goals
    };
    std::vector<Game> games;
    // A tournament set's: its tournament and round (side "winners", "losers",
    // "grand_final", "grand_final_reset" or "ash", the round and the side's
    // last), and whether no game comes any more.
    struct Tournament
    {
        std::string name;
        std::string format; // single, double or single_ash
        std::string side;
        int round = 0, last_round = 0;
    };
    std::optional<Tournament> tournament;
    bool over = false;

    // The games each side won before game `game` (home, away): a game's
    // replay shows the set as it stood when the game began.
    std::pair<int, int> WinsBefore(int game) const;
    // The same with home and away the other way round: a tournament set's
    // places as a game played them, when the set's away player had its home
    // side.
    WatchedMatch Turned() const;
};
// The server's answer read; false with `error` set for one that is not one.
bool ReadWatchedMatch(const std::string& json, WatchedMatch& match, std::string& error);
// Asks `server` (online.server) with `ticket`; waits at most `timeout`. False
// with `error` set; `absent` too when the server has no such answer (one
// before 1.3.7: it says 404 to every match), which asking again won't change.
bool FetchWatchedMatch(const std::string& server, const WatchTicket& ticket, WatchedMatch& match, bool& absent,
                       std::string& error, std::chrono::milliseconds timeout = std::chrono::seconds(10));

class LiveWatch
{
public:
    using Log = std::function<void(const std::string& line)>;

    // Reads `ticket`'s match, or its tournament set's games one after
    // another, from `server` (online.server).
    LiveWatch(std::string server, WatchTicket ticket, Log log);
    // A replay file's match (its stream, DecodeFile) as the one game of a match
    // that is over: `recorded`, whole, nothing is asked of a server.
    LiveWatch(std::vector<std::uint8_t> stream, Log log);
    ~LiveWatch();
    LiveWatch(const LiveWatch&) = delete;
    LiveWatch& operator=(const LiveWatch&) = delete;

    // Waits at most `timeout` for a game of the match whose start (its
    // stream's setup) has arrived: its number and the bytes so far. False
    // with `error` set otherwise. A set's game says its number in the set,
    // `turned` whether the set's away player has its home side, and
    // `recorded` whether it is a game of the set's recording (it came whole,
    // from its kept replay: it plays at its own pace, not the stream's).
    bool WaitForGame(std::chrono::milliseconds timeout, int& game, std::vector<std::uint8_t>& start,
                     std::string& error, bool* turned = nullptr, bool* recorded = nullptr);
    // From now on the game's further bytes go to `feed` (the module's), from
    // the reader's thread; the bytes WaitForGame (or TakeNextGame) gave are
    // not given again. The parts of cutscenes its players skipped go to
    // `skip`, those that came before too.
    void Feed(ChargedFeedLiveReplayFunction feed, ChargedFeedLiveSkipFunction skip = nullptr);
    // The match's next game, once its start (its stream's setup) has arrived:
    // from now on the game followed, its number and its bytes so far (the
    // server streams a set's games one after the other on the connection, so
    // the spectator goes on watching in the same window). Its further bytes
    // wait until Feed. False while none has.
    bool TakeNextGame(int& game, std::vector<std::uint8_t>& start, bool* turned = nullptr, bool* recorded = nullptr);
    // The viewer wants to see it again: the games that came so far are the
    // next games once more, from the first, each whole and `recorded` (at its
    // own pace), for TakeNextGame. Nothing more is read from the server: what
    // the followed game has is all it gets, and after them it is over. The
    // first one's number, or 0 when none came (then nothing changes).
    int Again();
    // Whether a game came that Again could give.
    bool CanAgain();
    // A later game of the match began; the match is over (the server ended
    // the stream); the server refused it, or it stayed away too long.
    bool NextGame() const { return next_game_; }
    bool Over() const { return over_; }
    bool Failed() const { return failed_; }
    // The connection broke: the reader is connecting again (with the same
    // ticket, from the game it had last), for up to kReconnectFor.
    bool Reconnecting() const { return reconnecting_; }

    // How long the reader tries to connect again after the connection broke,
    // and how long the server may stay silent (it sends something every 5 s)
    // before the connection counts as broken.
    static constexpr std::chrono::seconds kReconnectFor{600};
    static constexpr std::chrono::seconds kSilentFor{20};

private:
    // A game as the server names it: its online match and its game there (a
    // match's stream: the match and the game's number). The same game comes
    // again after a lost connection; the reader takes only what it had not.
    struct GameKey
    {
        std::int64_t match = 0;
        int game = 0;
        bool operator==(const GameKey& other) const { return match == other.match && game == other.game; }
        bool operator<(const GameKey& other) const
        {
            return match != other.match ? match < other.match : game < other.game;
        }
    };
    // How one connection ended.
    enum class Read
    {
        Ended,   // the server ended the stream: the match or set is over
        Refused, // the server refused the ticket: no use asking again
        Broken,  // the connection broke (or never came): ask again
    };
    void Run();
    Read ReadStream(std::string& why);
    // The stream's path, with where to go on from after a lost connection.
    std::string RequestPath();
    // A frame of the stream (docs/reports.md: kind, u32 LE length, payload).
    void Frame(std::uint8_t kind, const std::uint8_t* data, std::size_t size);
    // The frames of a game (under mutex_): it starts, its bytes, a skip, its
    // end.
    void StartGame(const GameKey& key, int number, bool turned, bool recorded);
    void TakeData(const std::uint8_t* data, std::size_t size);
    void TakeSkip(unsigned part, unsigned after);
    void EndGame();

    std::string server_;
    WatchTicket ticket_;
    Log log_;
    std::mutex mutex_;
    std::condition_variable changed_;
    // The game followed (none yet before the first): its key, its number (in
    // a tournament set, its number there), whether it is turned (the set's
    // away player at home) and recorded, its bytes until Feed, how many
    // WaitForGame gave, and whether its stream is complete.
    bool following_ = false;
    GameKey key_;
    int number_ = 0;
    bool turned_ = false;
    bool recorded_ = false;
    std::vector<std::uint8_t> bytes_;
    std::size_t given_ = 0;
    bool complete_ = false;
    ChargedFeedLiveReplayFunction feed_ = nullptr;
    ChargedFeedLiveSkipFunction skip_ = nullptr;
    // The game's skips (part, when) before Feed.
    std::vector<std::pair<unsigned, unsigned>> skips_;
    // Later games of the match that began while this one was followed, in
    // order: their numbers, bytes and skips so far, and whether complete.
    struct Later
    {
        GameKey key;
        int number = 0;
        bool turned = false;
        bool recorded = false;
        std::vector<std::uint8_t> bytes;
        std::vector<std::pair<unsigned, unsigned>> skips;
        bool complete = false;
    };
    static bool Playable(const Later& game);
    std::deque<Later> later_;
    // Every game that came, as it came, for Again: the last one is the one
    // whose frames come now.
    std::vector<Later> had_;
    // The game whose frames come now (the followed one, or the last later
    // one): its key, the bytes of it taken, and whether it is complete. A game
    // that comes again takes none of the first `dup_left_` bytes; one had
    // whole (`done_`) is passed over (`ignoring_`).
    struct Receiving
    {
        bool any = false;
        GameKey key;
        std::size_t bytes = 0;
        bool complete = false;
        bool recorded = false;
        std::set<unsigned> parts; // the cutscene parts skipped, told once
    } receiving_;
    std::size_t dup_left_ = 0;
    bool ignoring_ = false;
    std::set<GameKey> done_;
    // The connections made so far (a set stream from a server before 1.3.11's
    // last frames names no match: its games are told apart by connection).
    int connections_ = 0;
    std::string error_;
    std::atomic<bool> next_game_{false};
    std::atomic<bool> over_{false};
    std::atomic<bool> failed_{false};
    std::atomic<bool> reconnecting_{false};
    std::atomic<bool> stop_{false};
    TcpClient connection_;
    std::thread thread_;
};
} // namespace mscharged::platform
