#include "platform/live_watch.h"

#include "platform/country_code.h"
#include "platform/json.h"
#include "platform/match_replay_stream.h"
#include "platform/name_glyphs.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace mscharged::platform
{
namespace
{
// The server's frames (src/streams.rs there).
constexpr std::uint8_t kFrameKeepalive = 0, kFrameGame = 1, kFrameData = 2, kFrameEnd = 3, kFrameSkip = 4,
                       kFrameReplay = 5;
// A frame larger than this is no frame of the server's.
constexpr std::size_t kMostFrame = 16u << 20;
constexpr int kConnectTimeout = 5000;


// A GET of `path` with a watch ticket (out of the URL: request logs keep
// URLs): the answer's status, its head (names in lower case) and its body,
// at most `most` bytes. False with `error` set when there is no answer.
struct TicketAnswer
{
    int status = 0;
    std::string head;
    std::string body;

    // A field's value as it came (after "name:"), or null.
    const char* Field(const char* name) const
    {
        const auto at = head.find(std::string("\r\n") + name + ":");
        return at == std::string::npos ? nullptr : head.c_str() + at + 3 + std::strlen(name);
    }
};

bool TicketGet(const std::string& server, const std::string& path, const WatchTicket& ticket, const char* accept,
               std::size_t most, std::chrono::milliseconds timeout, TicketAnswer& answer, std::string& error)
{
    TcpClient connection;
    if (!connection.Connect(server, kConnectTimeout, error))
    {
        error = "The server cannot be reached: " + error;
        return false;
    }
    const std::string request = "GET " + path + " HTTP/1.1\r\nHost: " + server
        + "\r\nUser-Agent: Recharged\r\nAccept: " + accept + "\r\nAuthorization: Bearer " + ticket.ticket
        + "\r\nConnection: close\r\n\r\n";
    const auto until = std::chrono::steady_clock::now() + timeout;
    auto late = [&] { return std::chrono::steady_clock::now() > until; };
    for (std::size_t at = 0; at < request.size();)
    {
        const long sent = connection.SendSome(request.data() + at, request.size() - at);
        if (sent < 0 || late())
        {
            error = "The connection to the server broke.";
            return false;
        }
        at += std::size_t(sent);
        if (!sent) connection.WaitReadable(5);
    }
    // The whole answer: the server closes the connection after it.
    std::string whole;
    char buffer[16384];
    for (;;)
    {
        const long got = connection.ReceiveSome(buffer, sizeof buffer);
        if (got < 0) break;
        if (got > 0)
        {
            whole.append(buffer, std::size_t(got));
            if (whole.size() > most + (64u << 10))
            {
                error = "The server's answer is larger than expected.";
                return false;
            }
            continue;
        }
        if (late())
        {
            error = "The server did not answer in time.";
            return false;
        }
        connection.WaitReadable(100);
    }
    const auto end = whole.find("\r\n\r\n");
    answer.status = 0;
    if (whole.compare(0, 5, "HTTP/") == 0 && end != std::string::npos)
        if (const auto space = whole.find(' '); space < end) answer.status = std::atoi(whole.c_str() + space + 1);
    if (!answer.status)
    {
        error = "The server's answer cannot be read.";
        return false;
    }
    answer.head = whole.substr(0, end);
    std::transform(answer.head.begin(), answer.head.end(), answer.head.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    std::size_t length = whole.size() - end - 4;
    if (const char* value = answer.Field("content-length"))
    {
        const std::size_t said = std::size_t(std::strtoull(value, nullptr, 10));
        if (said > length)
        {
            error = "The server's answer came cut short.";
            return false;
        }
        length = said;
    }
    answer.body.assign(whole, end + 4, length);
    return true;
}

// Where `ticket`'s stream is: a match's, or a tournament set's.
std::string StreamPath(const WatchTicket& ticket)
{
    return ticket.set ? "/api/v1/wfc/streams/sets/" + std::to_string(ticket.set)
                      : "/api/v1/wfc/streams/" + std::to_string(ticket.match);
}

// "match 12" or "set 6", for the log.
std::string Watched(const WatchTicket& ticket)
{
    return ticket.set ? "set " + std::to_string(ticket.set) : "match " + std::to_string(ticket.match);
}

// The text of `value` (a JSON string), at most `most` bytes, cut at a
// character's start.
std::string Text(const JsonValue& value, std::size_t most)
{
    std::string text = value.Text();
    if (!value.IsString()) text.clear();
    if (text.size() > most)
    {
        std::size_t cut = most;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
        text.resize(cut);
    }
    return text;
}
} // namespace

bool FetchKeptReplay(const std::string& server, const WatchTicket& ticket, std::vector<std::uint8_t>& file,
                     int& next_game, std::string& error, std::chrono::milliseconds timeout)
{
    file.clear();
    next_game = 0;
    // The largest file the server keeps (1 MiB).
    TicketAnswer answer;
    if (!TicketGet(server, "/api/v1/wfc/replays/" + std::to_string(ticket.match) + "/" + std::to_string(ticket.game),
                   ticket, "application/octet-stream", 1u << 20, timeout, answer, error))
        return false;
    if (answer.status != 200)
    {
        error = answer.status == 404
            ? "The server keeps no replay of game " + std::to_string(ticket.game) + " of this match."
            : answer.status == 401 || answer.status == 403
            ? "The server does not take this ticket (a ticket lasts four hours, on the server that made it)."
            : "The server answered HTTP " + std::to_string(answer.status) + ".";
        return false;
    }
    if (const char* value = answer.Field("x-next-game"))
    {
        const long next = std::strtol(value, nullptr, 10);
        if (next > ticket.game && next <= 9) next_game = int(next);
    }
    file.assign(answer.body.begin(), answer.body.end());
    return true;
}

std::pair<int, int> WatchedMatch::WinsBefore(int game) const
{
    std::pair<int, int> wins{0, 0};
    for (const auto& played : games)
    {
        if (played.number >= game) continue;
        const int winner = played.winner ? played.winner : played.home > played.away ? 1 : played.away > played.home ? 2 : 0;
        if (winner == 1) ++wins.first;
        else if (winner == 2) ++wins.second;
    }
    return wins;
}

WatchedMatch WatchedMatch::Turned() const
{
    WatchedMatch turned = *this;
    std::swap(turned.home, turned.away);
    for (auto& game : turned.games)
    {
        std::swap(game.home, game.away);
        if (game.winner) game.winner = 3 - game.winner;
    }
    return turned;
}

bool ReadWatchedMatch(const std::string& json, WatchedMatch& match, std::string& error)
{
    try
    {
        const JsonValue root = ParseJson(json, PlainJsonText);
        if (!root.IsObject() || !root["home"].IsObject() || !root["away"].IsObject())
        {
            error = "The match's details are not an object with both sides.";
            return false;
        }
        WatchedMatch read;
        // Names as long as the menus take them.
        constexpr std::size_t kMostName = 64;
        const auto side = [&](const JsonValue& value, WatchedMatch::Side& out) {
            out.name = Text(value["name"], kMostName);
            if (out.name.empty()) out.name = Text(value["mii"], kMostName);
            out.country = CountryCode(value["country"], value["region"]);
            if (value["partner"].IsObject())
            {
                out.partner = Text(value["partner"]["name"], kMostName);
                if (!out.partner.empty())
                    out.partner_country = CountryCode(value["partner"]["country"], value["partner"]["region"]);
            }
        };
        side(root["home"], read.home);
        side(root["away"], read.away);
        const auto best_of = root["best_of"].Integer();
        read.best_of = best_of && *best_of >= 1 && *best_of <= 9 ? int(*best_of) : 1;
        for (const auto& game : root["games"].Items())
        {
            const auto number = game["number"].Integer();
            const auto home = game["score"]["home"].Integer();
            const auto away = game["score"]["away"].Integer();
            if (!number || !home || !away || *number < 1 || *number > 9) continue;
            const std::string winner = Text(game["winner"], 8);
            read.games.push_back({int(*number), int(std::clamp<std::int64_t>(*home, 0, 99)),
                                  int(std::clamp<std::int64_t>(*away, 0, 99)),
                                  winner == "home" ? 1 : winner == "away" ? 2 : 0});
            if (read.games.size() >= 9) break;
        }
        // A tournament set's.
        if (root["tournament"].IsObject())
        {
            WatchedMatch::Tournament tournament;
            tournament.name = Text(root["tournament"]["name"], kMostName);
            tournament.format = Text(root["tournament"]["format"], 16);
            tournament.side = Text(root["side"], 24);
            const auto round = root["round"].Integer(), last = root["last_round"].Integer();
            tournament.round = round && *round >= 1 && *round <= 99 ? int(*round) : 1;
            tournament.last_round = last && *last >= tournament.round && *last <= 99 ? int(*last) : tournament.round;
            read.tournament = std::move(tournament);
        }
        read.over = root["over"].Bool(false);
        match = std::move(read);
        return true;
    }
    catch (const std::exception& failure)
    {
        error = std::string("The match's details cannot be read: ") + failure.what();
        return false;
    }
}

bool FetchWatchedMatch(const std::string& server, const WatchTicket& ticket, WatchedMatch& match, bool& absent,
                       std::string& error, std::chrono::milliseconds timeout)
{
    absent = false;
    TicketAnswer answer;
    if (!TicketGet(server, StreamPath(ticket) + "/info", ticket, "application/json", 64u << 10, timeout, answer,
                   error))
        return false;
    if (answer.status != 200)
    {
        absent = answer.status == 404;
        error = absent ? "The server tells no details of this match (servers before 1.3.7 tell none)."
            : answer.status == 401 || answer.status == 403
            ? "The server does not take this ticket (a ticket lasts four hours, on the server that made it)."
            : "The server answered HTTP " + std::to_string(answer.status) + ".";
        return false;
    }
    return ReadWatchedMatch(answer.body, match, error);
}

LiveWatch::LiveWatch(std::string server, WatchTicket ticket, Log log)
    : server_(std::move(server)), ticket_(std::move(ticket)), log_(std::move(log))
{
    thread_ = std::thread([this] { Run(); });
}

LiveWatch::LiveWatch(std::vector<std::uint8_t> stream, Log log) : log_(std::move(log))
{
    following_ = recorded_ = complete_ = true;
    number_ = 1;
    bytes_ = std::move(stream);
    Later game;
    game.number = number_;
    game.recorded = game.complete = true;
    game.bytes = bytes_;
    had_.push_back(std::move(game));
    over_ = true;
}

LiveWatch::~LiveWatch()
{
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

bool LiveWatch::WaitForGame(std::chrono::milliseconds timeout, int& game, std::vector<std::uint8_t>& start,
                            std::string& error, bool* turned, bool* recorded)
{
    std::unique_lock lock(mutex_);
    mscharged::replay::Setup setup;
    std::string unread;
    const bool ready = changed_.wait_for(lock, timeout, [&] {
        return failed_ || over_
            || (following_ && !bytes_.empty()
                && mscharged::replay::ReadSetup(bytes_.data(), bytes_.size(), setup, unread));
    });
    if (following_ && mscharged::replay::ReadSetup(bytes_.data(), bytes_.size(), setup, unread))
    {
        game = number_;
        if (turned) *turned = turned_;
        if (recorded) *recorded = recorded_;
        start = bytes_;
        given_ = bytes_.size();
        return true;
    }
    error = !error_.empty() ? error_
        : over_            ? (ticket_.set ? "The set is over." : "The match is over.")
        : ready            ? "The match's stream cannot be read."
        : ticket_.set      ? "No game of this set is being played now."
                           : "No game of this match is being played now.";
    return false;
}

void LiveWatch::Feed(ChargedFeedLiveReplayFunction feed, ChargedFeedLiveSkipFunction skip)
{
    std::lock_guard lock(mutex_);
    feed_ = feed;
    skip_ = skip;
    if (skip_)
        for (const auto& [part, after] : skips_) skip_(part, after);
    skips_.clear();
    if (!feed_) return;
    if (bytes_.size() > given_ || complete_)
        feed_(bytes_.data() + given_, unsigned(bytes_.size() - given_), complete_ ? 1 : 0);
    bytes_.clear();
    bytes_.shrink_to_fit();
    given_ = 0;
}

bool LiveWatch::TakeNextGame(int& game, std::vector<std::uint8_t>& start, bool* turned, bool* recorded)
{
    std::lock_guard lock(mutex_);
    if (later_.empty()) return false;
    Later& next = later_.front();
    mscharged::replay::Setup setup;
    std::string unread;
    if (next.bytes.empty() || !mscharged::replay::ReadSetup(next.bytes.data(), next.bytes.size(), setup, unread))
        return false;
    following_ = true;
    key_ = next.key;
    number_ = next.number;
    turned_ = next.turned;
    recorded_ = next.recorded;
    bytes_ = std::move(next.bytes);
    given_ = bytes_.size();
    complete_ = next.complete;
    skips_ = std::move(next.skips);
    feed_ = nullptr;
    skip_ = nullptr;
    later_.pop_front();
    next_game_ = !later_.empty();
    game = number_;
    if (turned) *turned = turned_;
    if (recorded) *recorded = recorded_;
    start = bytes_;
    if (log_) log_("Watching: game " + std::to_string(number_) + " of " + Watched(ticket_));
    return true;
}

bool LiveWatch::CanAgain()
{
    std::lock_guard lock(mutex_);
    return std::any_of(had_.begin(), had_.end(), Playable);
}

int LiveWatch::Again()
{
    std::lock_guard lock(mutex_);
    const auto first = std::find_if(had_.begin(), had_.end(), Playable);
    if (first == had_.end()) return 0;
    // The reader leaves at its next look, and takes nothing more (Frame).
    stop_ = true;
    reconnecting_ = false;
    if (!failed_) over_ = true;
    receiving_.complete = true;
    if (!complete_)
    {
        complete_ = true;
        if (feed_) feed_(nullptr, 0, 1);
    }
    later_.clear();
    for (const Later& game : had_)
    {
        if (!Playable(game)) continue;
        later_.push_back(game);
        later_.back().recorded = later_.back().complete = true;
    }
    next_game_ = true;
    if (log_) log_("Watching: " + std::to_string(later_.size()) + (later_.size() == 1 ? " game" : " games")
                   + " again, from game " + std::to_string(first->number));
    return first->number;
}

// Whether a game that came has its start (its stream's setup).
bool LiveWatch::Playable(const Later& game)
{
    mscharged::replay::Setup setup;
    std::string unread;
    return !game.bytes.empty() && mscharged::replay::ReadSetup(game.bytes.data(), game.bytes.size(), setup, unread);
}

void LiveWatch::Frame(std::uint8_t kind, const std::uint8_t* data, std::size_t size)
{
    if (kind == kFrameKeepalive) return; // the server is still there
    std::lock_guard lock(mutex_);
    if (stop_) return; // it plays again what it has (Again)
    const auto word = [&](std::size_t at) {
        return int(data[at] | data[at + 1] << 8 | data[at + 2] << 16 | std::uint32_t(data[at + 3]) << 24);
    };
    if (kind == kFrameGame && size >= 4)
    {
        const int seq = word(0);
        GameKey key{ticket_.match, seq};
        int number = seq;
        bool turned = false, recorded = false;
        if (ticket_.set)
        {
            // A tournament set's game: its number in the set, whether the
            // set's away player has its home side and whether it is one of
            // the set's recording, then its match and game.
            number = size >= 9 ? std::clamp(word(4), 1, 99) : seq;
            turned = size >= 9 && (data[8] & 1) != 0;
            recorded = size >= 9 && (data[8] & 2) != 0;
            if (size >= 21)
            {
                std::uint64_t match = 0;
                for (int at = 7; at >= 0; --at) match = match << 8 | data[9 + at];
                key = GameKey{std::int64_t(match), word(17)};
            }
            else
                key = GameKey{-connections_, seq};
        }
        StartGame(key, number, turned, recorded);
    }
    else if (ignoring_)
        ; // a game had whole already, again: passed over
    else if (kind == kFrameData)
        TakeData(data, size);
    else if (kind == kFrameReplay)
    {
        // A recorded game whole: its kept replay file.
        mscharged::replay::FileInfo info;
        std::vector<std::uint8_t> stream;
        std::string error;
        if (mscharged::replay::DecodeFile(data, size, info, stream, error))
        {
            TakeData(stream.data(), stream.size());
            EndGame();
        }
        else
        {
            // Nothing to play: the game goes, the next one comes in its place.
            if (log_) log_("Watching: game " + std::to_string(receiving_.key.game) + "'s replay cannot be read: " + error);
            done_.insert(receiving_.key);
            receiving_.complete = true;
            ignoring_ = true;
            if (!had_.empty()) had_.pop_back();
            if (!later_.empty())
            {
                later_.pop_back();
                next_game_ = !later_.empty();
            }
            else if (following_ && bytes_.empty() && !feed_)
                following_ = false;
        }
    }
    else if (kind == kFrameSkip && size >= 4)
        TakeSkip(unsigned(data[0] | data[1] << 8), unsigned(data[2] | data[3] << 8));
    else if (kind == kFrameEnd)
        EndGame();
    changed_.notify_all();
}

void LiveWatch::StartGame(const GameKey& key, int number, bool turned, bool recorded)
{
    if (receiving_.any && receiving_.key == key && recorded && !receiving_.recorded && !receiving_.complete)
    {
        // The set was recorded while the connection was away: the game comes
        // again from its kept replay, whose setup is not the live stream's
        // (it was written at the game's end). It plays to where it broke off.
        ignoring_ = true;
        dup_left_ = 0;
        EndGame();
        if (log_) log_("Watching: game " + std::to_string(number) + " plays to where its stream broke off");
        return;
    }
    if (receiving_.any && receiving_.key == key)
    {
        // The same game again, after a lost connection: what was taken is
        // not taken again.
        ignoring_ = receiving_.complete;
        dup_left_ = receiving_.complete ? 0 : receiving_.bytes;
        if (log_ && !receiving_.complete)
            log_("Watching: game " + std::to_string(number) + " goes on from byte " + std::to_string(dup_left_));
        return;
    }
    if (done_.count(key) || (following_ && later_.size() >= 9))
    {
        ignoring_ = true;
        return;
    }
    ignoring_ = false;
    dup_left_ = 0;
    if (!following_)
    {
        following_ = true;
        key_ = key;
        number_ = number;
        turned_ = turned;
        recorded_ = recorded;
        if (log_) log_("Watching: game " + std::to_string(number) + " of " + Watched(ticket_));
    }
    else
    {
        // The set's next game: its bytes wait until TakeNextGame. The game
        // before it has all it will get (a stream that broke off has no end
        // of its own): it plays to there.
        if (!receiving_.complete) done_.insert(receiving_.key);
        if (later_.empty() && !complete_)
        {
            complete_ = true;
            if (feed_) feed_(nullptr, 0, 1);
        }
        else if (!later_.empty())
            later_.back().complete = true;
        later_.push_back(Later{key, number, turned, recorded, {}, {}, false});
        next_game_ = true;
        if (log_) log_("Watching: game " + std::to_string(number) + " began");
    }
    receiving_ = Receiving{true, key, 0, false, recorded, {}};
    had_.push_back(Later{key, number, turned, recorded, {}, {}, false});
}

void LiveWatch::TakeData(const std::uint8_t* data, std::size_t size)
{
    if (!following_ || receiving_.complete) return;
    if (dup_left_)
    {
        const std::size_t again = std::min(dup_left_, size);
        dup_left_ -= again;
        data += again;
        size -= again;
        if (!size) return;
    }
    receiving_.bytes += size;
    if (!had_.empty() && had_.back().bytes.size() + size <= kMostFrame)
        had_.back().bytes.insert(had_.back().bytes.end(), data, data + size);
    if (!later_.empty())
    {
        // A later game's: kept for when it is followed.
        Later& next = later_.back();
        if (next.bytes.size() + size <= kMostFrame)
            next.bytes.insert(next.bytes.end(), data, data + size);
        else if (!failed_)
        {
            failed_ = true;
            error_ = "the next game's stream is larger than a replay can take";
            if (log_) log_("Watching: " + error_);
        }
    }
    else if (feed_)
    {
        if (!feed_(data, unsigned(size), 0) && !failed_)
        {
            failed_ = true;
            if (log_) log_("Watching: the game's stream is larger than the replay can take");
        }
    }
    else
        bytes_.insert(bytes_.end(), data, data + size);
}

void LiveWatch::TakeSkip(unsigned part, unsigned after)
{
    // A player skipped a part of a cutscene: its number, and when (a part
    // told again after a lost connection counts once, in the game too).
    if (!following_ || receiving_.complete || receiving_.parts.size() >= 512
        || !receiving_.parts.insert(part).second)
        return;
    if (!had_.empty()) had_.back().skips.emplace_back(part, after);
    if (!later_.empty())
        later_.back().skips.emplace_back(part, after);
    else if (skip_)
        skip_(part, after);
    else
        skips_.emplace_back(part, after);
}

void LiveWatch::EndGame()
{
    if (!following_ || receiving_.complete) return;
    receiving_.complete = true;
    done_.insert(receiving_.key);
    if (!later_.empty())
        later_.back().complete = true;
    else
    {
        complete_ = true;
        if (feed_) feed_(nullptr, 0, 1);
    }
}

std::string LiveWatch::RequestPath()
{
    std::string path = StreamPath(ticket_);
    std::lock_guard lock(mutex_);
    // Back after a lost connection: from the game it had last (it comes
    // again, then those after it).
    if (receiving_.any && receiving_.key.match > 0)
        path += ticket_.set ? "?from=" + std::to_string(receiving_.key.match) + "." + std::to_string(receiving_.key.game)
                            : "?from=" + std::to_string(receiving_.key.game);
    return path;
}

void LiveWatch::Run()
{
    using Clock = std::chrono::steady_clock;
    auto fail = [&](const std::string& why) {
        std::lock_guard lock(mutex_);
        if (stop_) return; // Again
        error_ = why;
        failed_ = true;
        reconnecting_ = false;
        changed_.notify_all();
        if (log_) log_("Watching: " + why);
    };
    // Since when it has tried to connect again, and how long it waits next.
    std::optional<Clock::time_point> lost;
    int wait = 1;
    for (;;)
    {
        std::string why;
        const Read read = ReadStream(why);
        connection_.Close();
        if (stop_) return;
        if (read == Read::Ended)
        {
            std::lock_guard lock(mutex_);
            if (!failed_)
            {
                over_ = true;
                reconnecting_ = false;
                if (log_) log_(ticket_.set ? "Watching: the set's stream ended" : "Watching: the match's stream ended");
            }
            changed_.notify_all();
            return;
        }
        if (read == Read::Refused) return fail(why);
        // Broken. The first connection: the server is not there (or not one
        // that streams); later ones: again, for a while.
        if (connections_ == 0) return fail(why);
        if (!reconnecting_)
        {
            std::lock_guard lock(mutex_);
            if (stop_) return; // Again
            lost = Clock::now();
            wait = 1;
            reconnecting_ = true;
            changed_.notify_all();
            if (log_) log_("Watching: " + why + ": connecting again");
        }
        if (Clock::now() - *lost >= kReconnectFor)
            return fail("the server stayed away (" + why + ")");
        for (int tenth = 0; tenth < wait * 10 && !stop_; ++tenth)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        wait = std::min(wait * 2, 15);
    }
}

LiveWatch::Read LiveWatch::ReadStream(std::string& why)
{
    using Clock = std::chrono::steady_clock;
    std::string error;
    if (!connection_.Connect(server_, kConnectTimeout, error))
    {
        why = "cannot reach the server: " + error;
        return Read::Broken;
    }
    // The ticket as a header: request logs keep URLs.
    const std::string request = "GET " + RequestPath() + " HTTP/1.1\r\nHost: "
        + server_ + "\r\nUser-Agent: Recharged\r\nAccept: application/octet-stream\r\nAuthorization: Bearer "
        + ticket_.ticket + "\r\nConnection: close\r\n\r\n";
    for (std::size_t at = 0; at < request.size() && !stop_;)
    {
        const long sent = connection_.SendSome(request.data() + at, request.size() - at);
        if (sent < 0)
        {
            why = "the connection to the server broke";
            return Read::Broken;
        }
        at += std::size_t(sent);
        if (!sent) connection_.WaitReadable(5);
    }
    // The answer's head, then its body: chunked (the server streams it) or
    // as it comes until the end.
    std::string in;
    bool headed = false, chunked = false, closed = false, ended = false;
    std::vector<std::uint8_t> frames; // the body's bytes not yet a whole frame
    std::size_t chunk_left = 0;
    bool chunk_trailer = false; // the CRLF after a chunk's data
    auto take_body = [&](const char* data, std::size_t size) {
        frames.insert(frames.end(), reinterpret_cast<const std::uint8_t*>(data),
                      reinterpret_cast<const std::uint8_t*>(data) + size);
        std::size_t at = 0;
        while (frames.size() - at >= 5)
        {
            const std::uint8_t* frame = frames.data() + at;
            const std::size_t length =
                std::size_t(frame[1] | frame[2] << 8 | frame[3] << 16 | std::uint32_t(frame[4]) << 24);
            if (length > kMostFrame) return false;
            if (frames.size() - at - 5 < length) break;
            Frame(frame[0], frame + 5, length);
            at += 5 + length;
            // A frame came: the connection holds (again).
            if (reconnecting_)
            {
                reconnecting_ = false;
                if (log_) log_("Watching: connected again");
            }
        }
        frames.erase(frames.begin(), frames.begin() + std::ptrdiff_t(at));
        return true;
    };
    char buffer[16384];
    Clock::time_point heard = Clock::now();
    while (!stop_)
    {
        if (!connection_.WaitReadable(250))
        {
            // The server says something every 5 s: a connection silent much
            // longer broke without saying so (a network gone away).
            if (Clock::now() - heard >= kSilentFor)
            {
                why = "the server went silent";
                return Read::Broken;
            }
            continue;
        }
        const long got = connection_.ReceiveSome(buffer, sizeof buffer);
        if (got < 0)
        {
            closed = true;
            break;
        }
        if (!got) continue;
        heard = Clock::now();
        in.append(buffer, std::size_t(got));
        if (!headed)
        {
            const auto end = in.find("\r\n\r\n");
            if (end == std::string::npos)
            {
                if (in.size() > 16384)
                {
                    why = "the server's answer is not one";
                    return Read::Refused;
                }
                continue;
            }
            std::string head = in.substr(0, end);
            in.erase(0, end + 4);
            const int status = head.compare(0, 5, "HTTP/") == 0 ? std::atoi(head.c_str() + head.find(' ') + 1) : 0;
            std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            chunked = head.find("\r\ntransfer-encoding: chunked") != std::string::npos;
            if (status != 200)
            {
                // Its reason, from the JSON the server answers with.
                std::string reason;
                for (int wait = 0; wait < 20 && in.find('}') == std::string::npos; ++wait)
                {
                    connection_.WaitReadable(100);
                    const long more = connection_.ReceiveSome(buffer, sizeof buffer);
                    if (more < 0) break;
                    in.append(buffer, std::size_t(std::max(0L, more)));
                }
                const auto open = in.find('{');
                try
                {
                    if (open != std::string::npos) reason = ParseJson(in.substr(open, in.rfind('}') - open + 1))["error"].Text();
                }
                catch (const std::exception&)
                {
                }
                why = status == 403 ? "the ticket does not let you watch this " + std::string(ticket_.set ? "set" : "match")
                        + " (it lasts four hours, on the server that made it)"
                    : status == 404 ? std::string(ticket_.set ? "the server streams no tournament sets (servers before 1.3.11 stream none)"
                                                               : "the server streams no matches")
                    // No seat free (a Live page's spectators, server 1.3.22): its reason alone.
                    : status == 429 && !reason.empty() ? reason
                                    : "the server refused (HTTP " + std::to_string(status) + ")"
                            + (reason.empty() ? "" : ": " + reason);
                // A server starting again (or a proxy before it) answers 5xx
                // for a moment: asked again; a ticket it refuses, not.
                return status >= 500 ? Read::Broken : Read::Refused;
            }
            headed = true;
            std::lock_guard lock(mutex_);
            ++connections_;
        }
        // The body so far.
        if (!chunked)
        {
            if (!take_body(in.data(), in.size()))
            {
                why = "the match's stream cannot be read";
                return Read::Refused;
            }
            in.clear();
            continue;
        }
        for (;;)
        {
            if (chunk_trailer)
            {
                if (in.size() < 2) break;
                in.erase(0, 2);
                chunk_trailer = false;
            }
            if (chunk_left)
            {
                const std::size_t part = std::min(chunk_left, in.size());
                if (!part) break;
                if (!take_body(in.data(), part))
                {
                    why = "the match's stream cannot be read";
                    return Read::Refused;
                }
                in.erase(0, part);
                chunk_left -= part;
                if (!chunk_left) chunk_trailer = true;
                continue;
            }
            const auto line = in.find("\r\n");
            if (line == std::string::npos) break;
            chunk_left = std::size_t(std::strtoull(in.c_str(), nullptr, 16));
            in.erase(0, line + 2);
            if (!chunk_left)
            {
                ended = true; // the last chunk: the stream ended
                break;
            }
        }
        if (ended) break;
    }
    if (stop_) return Read::Ended;
    // A stream that ends without its last chunk broke off; one not chunked
    // ends with the connection.
    if (ended || (closed && headed && !chunked)) return Read::Ended;
    why = headed ? "the connection to the server broke" : "the server closed the connection";
    return Read::Broken;
}
} // namespace mscharged::platform
