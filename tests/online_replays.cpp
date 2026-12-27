// The replays' sender (online_replays.h) against a small HTTP server on this
// computer: a live stream goes as its chunks arrive and resumes after a broken
// connection, nothing goes while the match's connection is in trouble or for
// a series the server takes no stream of, and a replay the server asked for
// goes after its game, not while one is played.
#include "platform/live_ring.h"
#include "platform/live_watch.h"
#include "platform/match_replay_stream.h"
#include "platform/online_replays.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace mscharged::platform;
using namespace mscharged::replay;
using namespace std::chrono_literals;

namespace
{
int sChecks = 0;
void Require(bool condition, const std::string& message)
{
    ++sChecks;
    if (!condition) throw std::runtime_error(message);
}

bool WaitUntil(const std::function<bool()>& done, std::chrono::milliseconds limit = 10s)
{
    const auto until = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < until)
    {
        if (done()) return true;
        std::this_thread::sleep_for(2ms);
    }
    return done();
}

// The game module's side: a ring, and how far the match runs ahead.
LiveRing<1u << 16> sRing;
std::atomic<int> sUnconfirmed{0};
std::atomic<unsigned> sStopped{0};

unsigned Take(void* out, unsigned capacity, unsigned* stopped, int* unconfirmed)
{
    if (stopped) *stopped = sStopped.load();
    if (unconfirmed) *unconfirmed = sUnconfirmed.load();
    return out ? unsigned(sRing.Take(static_cast<std::uint8_t*>(out), capacity)) : 0;
}

// A request as the server read it.
struct Received
{
    std::string head;
    std::string target;
    std::string body;
    bool whole = false; // its body ended as it should
};

// One connection at a time; `answer` decides what to say to a request once
// its head came (nothing: read its body, then ask again with the body).
class FakeServer
{
public:
    using Answer = std::function<std::string(const Received& request, bool body_read)>;

    explicit FakeServer(Answer answer) : answer_(std::move(answer))
    {
        listener_ = socket(AF_INET, SOCK_STREAM, 0);
        const int one = 1;
        setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Require(bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0, "the server binds");
        Require(listen(listener_, 8) == 0, "the server listens");
        socklen_t size = sizeof address;
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { Serve(); });
    }
    ~FakeServer()
    {
        stop_ = true;
        shutdown(listener_, SHUT_RDWR);
        close(listener_);
        thread_.join();
    }
    std::string Address() const { return "127.0.0.1:" + std::to_string(port_); }
    std::vector<Received> Requests()
    {
        std::lock_guard lock(mutex_);
        return requests_;
    }
    // The server stops reading a request after this many body bytes and
    // drops the connection (once).
    std::atomic<std::size_t> break_after{0};

private:
    void Serve()
    {
        while (!stop_)
        {
            const int connection = accept(listener_, nullptr, nullptr);
            if (connection < 0) return;
            Handle(connection);
            close(connection);
        }
    }

    // Reads more of the connection into `in`; false once it closed.
    static bool More(int connection, std::string& in)
    {
        char buffer[4096];
        const ssize_t got = recv(connection, buffer, sizeof buffer, 0);
        if (got <= 0) return false;
        in.append(buffer, std::size_t(got));
        return true;
    }

    void Handle(int connection)
    {
        std::string in;
        while (in.find("\r\n\r\n") == std::string::npos)
            if (!More(connection, in)) return;
        const std::size_t head_end = in.find("\r\n\r\n");
        const std::string head = in.substr(0, head_end);
        in.erase(0, head_end + 4);
        Received request;
        request.head = head;
        request.target = head.substr(head.find(' ') + 1, head.find(' ', head.find(' ') + 1) - head.find(' ') - 1);
        const bool chunked = head.find("Transfer-Encoding: chunked") != std::string::npos;
        std::string early = answer_(request, false);
        if (!early.empty())
        {
            Keep(request);
            send(connection, early.data(), early.size(), MSG_NOSIGNAL);
            return;
        }
        if (chunked)
            for (;;)
            {
                std::size_t line;
                while ((line = in.find("\r\n")) == std::string::npos)
                    if (!More(connection, in)) return Keep(request);
                const std::size_t size = std::stoul(in.substr(0, line), nullptr, 16);
                while (in.size() < line + 2 + size + 2)
                    if (!More(connection, in)) return Keep(request);
                if (!size)
                {
                    request.whole = true;
                    break;
                }
                request.body += in.substr(line + 2, size);
                in.erase(0, line + 2 + size + 2);
                const std::size_t limit = break_after.load();
                if (limit && request.body.size() >= limit)
                {
                    break_after = 0;
                    return Keep(request);
                }
            }
        else
        {
            const auto field = head.find("Content-Length: ");
            const std::size_t length = field == std::string::npos ? 0 : std::stoul(head.substr(field + 16));
            while (in.size() < length)
                if (!More(connection, in)) return Keep(request);
            request.body = in.substr(0, length);
            request.whole = true;
        }
        Keep(request);
        const std::string answer = answer_(request, true);
        send(connection, answer.data(), answer.size(), MSG_NOSIGNAL);
    }

    void Keep(const Received& request)
    {
        std::lock_guard lock(mutex_);
        requests_.push_back(request);
    }

    Answer answer_;
    int listener_ = -1;
    std::uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::mutex mutex_;
    std::vector<Received> requests_;
    std::thread thread_;
};

std::string Http(int status, const std::string& body)
{
    return "HTTP/1.1 " + std::to_string(status) + " X\r\nContent-Type: application/json\r\nContent-Length: "
        + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
}

// The reports' start of series 1792000000 (the module's 1) and the server's answer.
std::shared_ptr<OnlineReplayAnswers> Answers(bool streamed)
{
    auto answers = std::make_shared<OnlineReplayAnswers>();
    answers->NameSeries(1, 1792000000);
    answers->Note("{\"event\":\"start\",\"series\":1792000000,\"profile_id\":1000000001}",
                  streamed ? "{\"match_id\":5,\"stream\":true}" : "{\"match_id\":5}");
    return answers;
}

OnlineReplays::Limits Fast()
{
    OnlineReplays::Limits limits;
    limits.tick = 5ms;
    limits.idle_tick = 5ms;
    limits.retry = std::chrono::seconds(0);
    return limits;
}

void Begin(std::uint32_t stream, std::uint32_t game)
{
    LiveBegin begin;
    begin.module_series = 1;
    begin.game = game;
    begin.profile_id = 1000000001;
    Require(sRing.Put(kLiveBegin, stream, &begin, sizeof begin), "a game's begin fits");
}

void Data(std::uint32_t stream, const std::string& bytes)
{
    for (std::size_t at = 0; at < bytes.size(); at += 1000)
        Require(sRing.Put(kLiveData, stream, bytes.data() + at, std::uint32_t(std::min<std::size_t>(1000, bytes.size() - at))),
                "the data fits");
}

std::string Bytes(std::size_t size, unsigned seed)
{
    std::string bytes(size, '\0');
    for (std::size_t n = 0; n < size; ++n) bytes[n] = char((n * 31 + seed * 7 + n / 977) & 0xFF);
    return bytes;
}

// The server keeps one copy and takes bytes by offset, as the real one does.
struct StreamServer
{
    std::mutex mutex;
    std::string have;
    std::string Answer(const Received& request, bool body_read)
    {
        const auto at = request.target.find("offset=");
        const std::size_t offset = at == std::string::npos ? 0 : std::stoul(request.target.substr(at + 7));
        std::lock_guard lock(mutex);
        if (!body_read)
            return offset > have.size() ? Http(409, "{\"have\":" + std::to_string(have.size()) + "}") : std::string();
        return std::string();
    }
    void Took(const Received& request)
    {
        const auto at = request.target.find("offset=");
        const std::size_t offset = std::stoul(request.target.substr(at + 7));
        std::lock_guard lock(mutex);
        if (offset + request.body.size() > have.size() && offset <= have.size())
            have += request.body.substr(have.size() - offset);
    }
};

void LiveStream()
{
    // Sent as it arrives, whole, with the game's numbers.
    {
        StreamServer stream;
        FakeServer server([&](const Received& request, bool body_read) {
            if (body_read)
            {
                stream.Took(request);
                return Http(200, "{\"match_id\":5,\"bytes\":" + std::to_string(stream.have.size()) + "}");
            }
            return stream.Answer(request, false);
        });
        std::vector<std::string> log;
        std::mutex log_mutex;
        OnlineReplays replays(server.Address(), Answers(true), Take,
                              [&](const std::string& line) {
                                  std::lock_guard lock(log_mutex);
                                  log.push_back(line);
                              },
                              Fast());
        const std::string game = Bytes(30000, 1);
        Begin(1, 1);
        Data(1, game.substr(0, 12000));
        std::this_thread::sleep_for(50ms);
        Data(1, game.substr(12000));
        Require(sRing.Put(kLiveEnd, 1, nullptr, 0), "the end fits");
        Require(WaitUntil([&] { return server.Requests().size() == 1 && server.Requests()[0].whole; }),
                "the game's stream arrives whole");
        const auto request = server.Requests()[0];
        Require(request.target == "/api/v1/wfc/streams?profile_id=1000000001&series=1792000000&game=1&offset=0",
                "for its game: " + request.target);
        Require(request.body == game, "every byte, in order");
        Require(WaitUntil([&] {
                    std::lock_guard lock(log_mutex);
                    return !log.empty() && log.back().find("complete (30000 bytes)") != std::string::npos;
                }),
                "the end logged");
    }

    // A broken connection: sent again from a little before, and the server
    // keeps one copy.
    {
        StreamServer stream;
        FakeServer server([&](const Received& request, bool body_read) {
            if (body_read)
            {
                stream.Took(request);
                return Http(200, "{}");
            }
            return stream.Answer(request, false);
        });
        server.break_after = 9000;
        OnlineReplays replays(server.Address(), Answers(true), Take, nullptr, Fast());
        const std::string game = Bytes(40000, 2);
        Begin(2, 2);
        Data(2, game);
        Require(WaitUntil([&] { return server.Requests().size() >= 1; }), "the first request");
        Require(sRing.Put(kLiveEnd, 2, nullptr, 0), "the end fits");
        Require(WaitUntil([&] {
                    const auto requests = server.Requests();
                    return requests.size() >= 2 && requests.back().whole;
                }),
                "the stream goes again after the break");
        {
            const auto first = server.Requests()[0];
            stream.Took(first); // what came before the break stays
        }
        Require(stream.have == game, "the server has the whole game once");
    }

    // A game with nothing new for longer than a stall (a pause, a cutscene)
    // goes on.
    {
        StreamServer stream;
        FakeServer server([&](const Received& request, bool body_read) {
            if (body_read)
            {
                stream.Took(request);
                return Http(200, "{}");
            }
            return stream.Answer(request, false);
        });
        auto limits = Fast();
        limits.stall = std::chrono::seconds(1);
        OnlineReplays replays(server.Address(), Answers(true), Take, nullptr, limits);
        const std::string game = Bytes(6000, 7);
        Begin(7, 1);
        Data(7, game.substr(0, 3000));
        std::this_thread::sleep_for(1500ms);
        Data(7, game.substr(3000));
        Require(sRing.Put(kLiveEnd, 7, nullptr, 0), "the end fits");
        Require(WaitUntil([&] { return server.Requests().size() == 1 && server.Requests()[0].whole; }),
                "a quiet moment is no stall");
        Require(server.Requests()[0].body == game, "the whole game");
    }

    // The match's connection in trouble: nothing goes until it recovers.
    {
        StreamServer stream;
        FakeServer server([&](const Received& request, bool body_read) {
            if (body_read)
            {
                stream.Took(request);
                return Http(200, "{}");
            }
            return stream.Answer(request, false);
        });
        sUnconfirmed = 30;
        OnlineReplays replays(server.Address(), Answers(true), Take, nullptr, Fast());
        Begin(3, 1);
        Data(3, Bytes(5000, 3));
        std::this_thread::sleep_for(150ms);
        Require(server.Requests().empty(), "nothing while the match runs ahead of its inputs");
        sUnconfirmed = 2;
        Require(sRing.Put(kLiveEnd, 3, nullptr, 0), "the end fits");
        Require(WaitUntil([&] { return server.Requests().size() == 1 && server.Requests()[0].whole; }),
                "sent once the inputs caught up");
    }

    // A series the server streams nothing of: nothing goes.
    {
        FakeServer server([](const Received&, bool) { return Http(200, "{}"); });
        OnlineReplays replays(server.Address(), Answers(false), Take, nullptr, Fast());
        Begin(4, 1);
        Data(4, Bytes(5000, 4));
        Require(sRing.Put(kLiveEnd, 4, nullptr, 0), "the end fits");
        std::this_thread::sleep_for(150ms);
        Require(server.Requests().empty(), "no stream the server did not ask for");
    }

    // The module stopped the stream (its ring was full): given up, quietly
    // for the match.
    {
        FakeServer server([](const Received&, bool) { return std::string(); });
        std::vector<std::string> log;
        std::mutex log_mutex;
        OnlineReplays replays(server.Address(), Answers(true), Take,
                              [&](const std::string& line) {
                                  std::lock_guard lock(log_mutex);
                                  log.push_back(line);
                              },
                              Fast());
        Begin(5, 1);
        Data(5, Bytes(2000, 5));
        std::this_thread::sleep_for(100ms); // under way
        sStopped = 5;
        Require(WaitUntil([&] {
                    std::lock_guard lock(log_mutex);
                    return !log.empty() && log.back().find("could not keep up") != std::string::npos;
                }),
                "a stream the module stopped is given up");
        sStopped = 0;
    }
}

void Replays()
{
    const auto folder = std::filesystem::temp_directory_path()
        / ("online_replays_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(folder);
    const auto file = folder / "replay_20261123-120000.msc";
    const std::string bytes = Bytes(70000, 9);
    {
        std::ofstream out(file, std::ios::binary);
        out.write(bytes.data(), std::streamsize(bytes.size()));
    }
    FakeServer server([](const Received&, bool body_read) { return body_read ? Http(200, "{\"match_id\":5}") : ""; });
    std::vector<std::string> log;
    std::mutex log_mutex;
    auto answers = Answers(false);
    OnlineReplays replays(server.Address(), answers, Take,
                          [&](const std::string& line) {
                              std::lock_guard lock(log_mutex);
                              log.push_back(line);
                          },
                          Fast());
    // Game 2 is being played: game 1's replay waits for its end.
    Begin(6, 2);
    answers->Note("{\"event\":\"game\",\"series\":1792000000,\"profile_id\":1000000001,\"game\":{\"number\":1}}",
                  "{\"match_id\":5,\"replay\":true}");
    replays.Kept(1792000000, 1, file);
    std::this_thread::sleep_for(150ms);
    Require(server.Requests().empty(), "no replay while a game is played");
    Require(sRing.Put(kLiveEnd, 6, nullptr, 0), "the end fits");
    Require(WaitUntil([&] { return server.Requests().size() == 1 && server.Requests()[0].whole; }),
            "the replay goes after the game");
    const auto request = server.Requests()[0];
    Require(request.target == "/api/v1/wfc/replays?profile_id=1000000001&series=1792000000&game=1",
            "for its game: " + request.target);
    Require(request.body == bytes, "the file, whole");
    Require(request.head.find("X-Login-Ticket") == std::string::npos, "no login: no ticket");
    Require(WaitUntil([&] {
                std::lock_guard lock(log_mutex);
                return !log.empty() && log.back() == "Replays: sent game 1 of series 1792000000";
            }),
            "logged");
    std::filesystem::remove_all(folder);
}
// A PC that keeps no replays (Keep replays off) hands an online game over in
// memory: the server gets it as from a file.
void ReplaysInMemory()
{
    const std::string bytes = Bytes(50000, 11);
    FakeServer server([](const Received&, bool body_read) { return body_read ? Http(200, "{\"match_id\":8}") : ""; });
    std::vector<std::string> log;
    std::mutex log_mutex;
    auto answers = Answers(false);
    auto login = std::make_shared<OnlineLogin>();
    login->Set("aB3dE5gH7jK9mN1pQ3sT5vW7");
    OnlineReplays replays(server.Address(), answers, Take,
                          [&](const std::string& line) {
                              std::lock_guard lock(log_mutex);
                              log.push_back(line);
                          },
                          Fast(), login);
    Begin(7, 2);
    answers->Note("{\"event\":\"game\",\"series\":1792000100,\"profile_id\":1000000001,\"game\":{\"number\":1}}",
                  "{\"match_id\":8,\"replay\":true}");
    replays.Kept(1792000100, 1, std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    std::this_thread::sleep_for(150ms);
    Require(server.Requests().empty(), "no replay from memory while a game is played");
    Require(sRing.Put(kLiveEnd, 7, nullptr, 0), "the end fits");
    Require(WaitUntil([&] { return server.Requests().size() == 1 && server.Requests()[0].whole; }),
            "the replay from memory goes after the game");
    const auto request = server.Requests()[0];
    Require(request.target == "/api/v1/wfc/replays?profile_id=1000000001&series=1792000100&game=1",
            "for its game: " + request.target);
    Require(request.body == bytes, "the bytes, whole");
    Require(request.head.find("\r\nX-Login-Ticket: aB3dE5gH7jK9mN1pQ3sT5vW7\r\n") != std::string::npos,
            "the login's ticket in its head");
    Require(WaitUntil([&] {
                std::lock_guard lock(log_mutex);
                return !log.empty() && log.back() == "Replays: sent game 1 of series 1792000100";
            }),
            "logged");
}

// What the game module took of a live replay.
std::mutex sFedMutex;
std::string sFed;
bool sFedComplete = false;
int Feed(const void* data, unsigned size, int complete)
{
    std::lock_guard lock(sFedMutex);
    sFed.append(static_cast<const char*>(data), size);
    if (complete) sFedComplete = true;
    return 1;
}

// The parts of cutscenes skipped, as the module got them.
std::vector<std::pair<unsigned, unsigned>> sSkipsFed;
void FeedSkip(unsigned part, unsigned after)
{
    std::lock_guard lock(sFedMutex);
    sSkipsFed.emplace_back(part, after);
}

std::string Skip(unsigned part, unsigned after)
{
    return {char(part & 0xFF), char(part >> 8), char(after & 0xFF), char(after >> 8)};
}

std::string Frame(std::uint8_t kind, const std::string& payload)
{
    std::string frame(1, char(kind));
    for (int n = 0; n < 4; ++n) frame += char(std::uint32_t(payload.size()) >> (8 * n));
    return frame + payload;
}

std::string GameNumber(std::uint32_t game)
{
    std::string bytes;
    for (int n = 0; n < 4; ++n) bytes += char(game >> (8 * n));
    return bytes;
}

// A chunked answer of `body`, cut into chunks of odd sizes.
std::string Chunked(const std::string& body)
{
    std::string out = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nTransfer-Encoding: chunked\r\n\r\n";
    for (std::size_t at = 0, size = 3; at < body.size(); at += size, size = size * 3 % 97 + 1)
    {
        const std::string part = body.substr(at, size);
        char head[16];
        std::snprintf(head, sizeof head, "%zx\r\n", part.size());
        out += head + part + "\r\n";
    }
    return out + "0\r\n\r\n";
}

// A stream that comes in parts, when the test says so (one connection).
class PacedServer
{
public:
    using Send = std::function<void(const std::string& bytes)>;
    explicit PacedServer(std::function<void(const Send& send)> stream)
    {
        listener_ = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Require(bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof address) == 0, "the server binds");
        Require(listen(listener_, 1) == 0, "the server listens");
        socklen_t size = sizeof address;
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this, stream = std::move(stream)] {
            const int connection = accept(listener_, nullptr, nullptr);
            if (connection < 0) return;
            char request[4096];
            (void)!recv(connection, request, sizeof request, 0);
            const Send send = [connection](const std::string& bytes) {
                (void)!::send(connection, bytes.data(), bytes.size(), MSG_NOSIGNAL);
            };
            send("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nConnection: close\r\n\r\n");
            stream(send);
            close(connection);
        });
    }
    ~PacedServer()
    {
        shutdown(listener_, SHUT_RDWR);
        thread_.join();
        close(listener_);
    }
    std::string Address() const { return "127.0.0.1:" + std::to_string(port_); }

private:
    int listener_ = -1;
    int port_ = 0;
    std::thread thread_;
};

// A part of a cutscene the player skipped goes beside the stream at once, to
// its own address; a server that predates skips (404) is asked no more.
void Skips()
{
    auto skipped = [](const Received& request) {
        return request.target.rfind("/api/v1/wfc/streams/skips?", 0) == 0;
    };
    for (const int status : {204, 404})
    {
        StreamServer stream;
        FakeServer server([&](const Received& request, bool body_read) {
            if (skipped(request)) return Http(status, "");
            if (body_read)
            {
                stream.Took(request);
                return Http(200, "{}");
            }
            return stream.Answer(request, false);
        });
        std::vector<std::string> log;
        std::mutex log_mutex;
        OnlineReplays replays(server.Address(), Answers(true), Take,
                              [&](const std::string& line) {
                                  std::lock_guard lock(log_mutex);
                                  log.push_back(line);
                              },
                              Fast());
        const std::uint32_t stream_number = status == 204 ? 7 : 8;
        Begin(stream_number, 2);
        Data(stream_number, Bytes(4000, 5));
        Require(sRing.Put(kLiveSkip, stream_number, Skip(3, 150).data(), 4), "a skip fits");
        Require(sRing.Put(kLiveSkip, stream_number, Skip(260, 0).data(), 4), "another skip fits");
        Require(sRing.Put(kLiveEnd, stream_number, nullptr, 0), "the end fits");
        auto said = [&] {
            std::vector<std::string> targets;
            for (const auto& request : server.Requests())
                if (skipped(request)) targets.push_back(request.target);
            return targets;
        };
        if (status == 204)
        {
            Require(WaitUntil([&] { return said().size() == 2; }), "both skips are said");
            Require(said()[0] == "/api/v1/wfc/streams/skips?profile_id=1000000001&series=1792000000&game=2&section=3&after=150"
                        && said()[1]
                            == "/api/v1/wfc/streams/skips?profile_id=1000000001&series=1792000000&game=2&section=260&after=0",
                    "each with its game, part and when: " + said()[0]);
        }
        else
        {
            Require(WaitUntil([&] {
                        std::lock_guard lock(log_mutex);
                        return !log.empty() && log.back().find("no cutscene skips") != std::string::npos;
                    }),
                    "a server without skips is logged");
            std::this_thread::sleep_for(100ms);
            Require(said().size() == 1, "and asked no more");
        }
    }
}

void Watching()
{
    // A ticket names its match; other files are none.
    std::string header = "{\"match\": 12, \"ticket\": \"00ff\", \"release\": \"R4QE\"}";
    std::vector<std::uint8_t> file = {'M', 'S', 'C', 'R', 'P', 'L', 'Y', 0x1A, 2, 0,
                                      std::uint8_t(header.size()), 0};
    file.insert(file.end(), header.begin(), header.end());
    WatchTicket ticket;
    std::string error;
    Require(ReadWatchTicket(file, ticket, error) && ticket.match == 12 && ticket.ticket == "00ff"
                && ticket.release == "R4QE",
            "a ticket reads");
    file[8] = 1;
    Require(!ReadWatchTicket(file, ticket, error) && error.empty(), "a replay file is no ticket");
    file[8] = 2;
    file.resize(20);
    Require(!ReadWatchTicket(file, ticket, error) && !error.empty(), "a ticket cut short is refused");

    // The stream's start, as the game module writes it.
    mscharged::replay::Setup setup;
    setup.machine_count = 2;
    setup.player_counts[0] = setup.player_counts[1] = 1;
    mscharged::replay::StreamWriter writer;
    Require(writer.Begin(setup), "a setup");
    mscharged::replay::Bytes start;
    writer.StartBytes(start);
    const std::string begin(start.begin(), start.end());
    const std::string steps = Bytes(5000, 11);

    // Joined in game 2: its start, the rest as it comes, its end, then game 3
    // begins and the match ends.
    {
        const std::string body = Frame(0, "") + Frame(1, GameNumber(2)) + Frame(2, begin.substr(0, 10))
            + Frame(4, Skip(3, 150)) + Frame(2, begin.substr(10)) + Frame(2, steps.substr(0, 2000)) + Frame(0, "")
            + Frame(4, Skip(260, 0)) + Frame(2, steps.substr(2000)) + Frame(3, "") + Frame(1, GameNumber(3))
            + Frame(4, Skip(9, 9)) + Frame(2, "next game's");
        std::string target, head;
        FakeServer server([&](const Received& request, bool) {
            target = request.target;
            head = request.head;
            return Chunked(body);
        });
        WatchTicket watch;
        watch.match = 12;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        int game = 0;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error), "the game's start: " + error);
        Require(game == 2 && got.size() >= begin.size()
                    && std::string(got.begin(), got.begin() + std::ptrdiff_t(begin.size())) == begin,
                "game 2 from its first byte");
        Require(target == "/api/v1/wfc/streams/12" && head.find("\r\nAuthorization: Bearer 00ff") != std::string::npos,
                "the ticket's match, the ticket out of the URL: " + target);
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] { return live.Over(); }), "the match's end");
        std::lock_guard lock(sFedMutex);
        Require(std::string(got.begin(), got.end()) + sFed == begin + steps, "every byte of the game, once");
        Require(sFedComplete && live.NextGame() && !live.Failed(), "its end, and the next game begun");
        // Those before the feed too; none of the next game's.
        Require(sSkipsFed == std::vector<std::pair<unsigned, unsigned>>{{3, 150}, {260, 0}},
                "the game's skipped parts, in order, once");
    }

    // A replay file watched in a window that is open: its whole stream at once,
    // as a match that is over, without a server; again from its start.
    {
        const std::string whole = begin + steps;
        LiveWatch file(std::vector<std::uint8_t>(whole.begin(), whole.end()), nullptr);
        int game = 0;
        std::vector<std::uint8_t> got;
        Require(file.WaitForGame(0ms, game, got, error) && game == 1 && std::string(got.begin(), got.end()) == whole,
                "a file's match, whole: " + error);
        {
            std::lock_guard lock(sFedMutex);
            sFed.clear();
            sFedComplete = false;
        }
        file.Feed(Feed, FeedSkip);
        Require(file.Over() && !file.NextGame() && !file.Failed(), "a file's match is over, with no next game");
        std::lock_guard lock(sFedMutex);
        Require(sFed.empty() && sFedComplete, "a file's stream is complete, with nothing more to come");
    }

    // A set watched in one window: game 1 to its end, then game 2 on the same
    // connection, its start, skips and bytes kept until it is taken, and game
    // 3, which begins without game 2's end (a stream that broke off): game 2
    // ends there.
    {
        const std::string steps1 = steps.substr(0, 100), steps2 = Bytes(3000, 12);
        const std::string body = Frame(1, GameNumber(1)) + Frame(2, begin) + Frame(2, steps1) + Frame(3, "")
            + Frame(1, GameNumber(2)) + Frame(4, Skip(5, 40)) + Frame(2, begin.substr(0, 7))
            + Frame(2, begin.substr(7)) + Frame(0, "") + Frame(2, steps2) + Frame(1, GameNumber(3))
            + Frame(2, begin) + Frame(2, "abc") + Frame(3, "");
        FakeServer server([&](const Received&, bool) { return Chunked(body); });
        WatchTicket watch;
        watch.match = 12;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        const auto fresh = [] {
            std::lock_guard lock(sFedMutex);
            sFed.clear();
            sFedComplete = false;
            sSkipsFed.clear();
        };
        const auto fed = [] {
            std::lock_guard lock(sFedMutex);
            return sFed;
        };
        fresh();
        int game = 0;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error) && game == 1, "game 1: " + error);
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] { return live.Over(); }), "the match's end");
        Require(std::string(got.begin(), got.end()) + fed() == begin + steps1 && sFedComplete,
                "game 1 whole, and its end");
        Require(live.NextGame() && !live.Failed(), "a next game waits");
        fresh();
        Require(live.TakeNextGame(game, got) && game == 2, "game 2 is taken");
        Require(fed().empty() && sSkipsFed.empty(), "nothing of it is fed before its feed");
        live.Feed(Feed, FeedSkip);
        Require(std::string(got.begin(), got.end()) + fed() == begin + steps2, "game 2 whole, from its first byte");
        Require(sFedComplete && sSkipsFed == std::vector<std::pair<unsigned, unsigned>>{{5, 40}},
                "its skip, and its end where game 3 began");
        Require(live.NextGame(), "game 3 waits");
        fresh();
        Require(live.TakeNextGame(game, got) && game == 3, "game 3 is taken");
        live.Feed(Feed, FeedSkip);
        Require(std::string(got.begin(), got.end()) + fed() == begin + "abc" && sFedComplete && sSkipsFed.empty(),
                "game 3 whole, its end, no skips of game 2");
        Require(!live.NextGame() && !live.TakeNextGame(game, got), "no game after it");

        // Watched again: the three games once more from the first, each
        // whole, with its skips, at its own pace; and as often as one likes.
        for (int time = 0; time < 2; ++time)
        {
            Require(live.CanAgain() && live.Again() == 1 && live.NextGame() && live.Over() && !live.Failed(),
                    "the match again, from game 1");
            const struct
            {
                int game;
                std::string stream;
                std::vector<std::pair<unsigned, unsigned>> skips;
            } games[] = {{1, begin + steps1, {}}, {2, begin + steps2, {{5, 40}}}, {3, begin + "abc", {}}};
            for (const auto& expected : games)
            {
                bool turned = true, recorded = false;
                fresh();
                Require(live.TakeNextGame(game, got, &turned, &recorded) && game == expected.game,
                        "game " + std::to_string(expected.game) + " again");
                Require(recorded && !turned, "it plays at its own pace");
                Require(std::string(got.begin(), got.end()) == expected.stream, "it is there whole");
                live.Feed(Feed, FeedSkip);
                Require(fed().empty() && sFedComplete && sSkipsFed == expected.skips, "its end and its skips");
            }
            Require(!live.NextGame() && !live.TakeNextGame(game, got), "nothing after the last");
        }
    }

    // Watched again while the stream still comes (the players sit at their
    // results): the game gets its end there and then, nothing that comes later
    // counts, and it plays again as far as it came. Nothing to watch again
    // before a game came.
    {
        std::atomic<bool> go{false}, more{false}, sent{false};
        PacedServer server([&](const std::function<void(const std::string&)>& send) {
            while (!go) std::this_thread::sleep_for(5ms);
            send(Frame(1, GameNumber(1)) + Frame(2, begin) + Frame(2, "abc"));
            while (!more) std::this_thread::sleep_for(5ms);
            send(Frame(2, "later") + Frame(3, "") + Frame(1, GameNumber(2)) + Frame(2, begin) + Frame(3, ""));
            sent = true;
        });
        WatchTicket watch;
        watch.match = 12;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        Require(!live.CanAgain() && live.Again() == 0 && !live.Over(), "no game yet: nothing again");
        {
            std::lock_guard lock(sFedMutex);
            sFed.clear();
            sFedComplete = false;
            sSkipsFed.clear();
        }
        go = true;
        int game = 0;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error) && game == 1, "game 1: " + error);
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] {
            std::lock_guard lock(sFedMutex);
            return std::string(got.begin(), got.end()) + sFed == begin + "abc";
        }), "the game so far");
        Require(!sFedComplete && live.Again() == 1 && sFedComplete, "again: the game ends where it is");
        more = true;
        Require(WaitUntil([&] { return sent.load(); }), "the rest is sent");
        std::this_thread::sleep_for(300ms);
        bool recorded = false;
        Require(live.TakeNextGame(game, got, nullptr, &recorded) && game == 1 && recorded
                    && std::string(got.begin(), got.end()) == begin + "abc",
                "the game again, as far as it came");
        Require(!live.NextGame() && live.Over() && !live.Failed(), "and nothing after it");
    }

    // A ticket naming a game: the server's kept replay of it, and the match's
    // next kept game; a game it does not keep says so.
    {
        std::string header = "{\"match\": 12, \"game\": 2, \"ticket\": \"00ff\", \"release\": \"R4QP\"}";
        std::vector<std::uint8_t> file = {'M', 'S', 'C', 'R', 'P', 'L', 'Y', 0x1A, 2, 0,
                                          std::uint8_t(header.size()), 0};
        file.insert(file.end(), header.begin(), header.end());
        WatchTicket kept;
        Require(ReadWatchTicket(file, kept, error) && kept.match == 12 && kept.game == 2, "a ticket names its game");
        const std::string replay = Bytes(70000, 4);
        std::string target, head;
        FakeServer server([&](const Received& request, bool) {
            target = request.target;
            head = request.head;
            if (request.target.find("/2") != std::string::npos)
                return "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: "
                    + std::to_string(replay.size()) + "\r\nX-Next-Game: 3\r\nConnection: close\r\n\r\n" + replay;
            return Http(404, "{\"error\":\"the server keeps no replay of this game\"}");
        });
        std::vector<std::uint8_t> got;
        int next = 0;
        Require(FetchKeptReplay(server.Address(), kept, got, next, error), "the kept replay comes: " + error);
        Require(target == "/api/v1/wfc/replays/12/2" && head.find("\r\nAuthorization: Bearer 00ff") != std::string::npos,
                "for its match and game, the ticket out of the URL: " + target);
        Require(std::string(got.begin(), got.end()) == replay && next == 3, "the whole file, and the next game");
        kept.game = 4;
        Require(!FetchKeptReplay(server.Address(), kept, got, next, error) && error.find("no replay of game 4") != std::string::npos,
                "a game not kept says so: " + error);
        header = "{\"match\": 12, \"game\": 10, \"ticket\": \"00ff\", \"release\": \"R4QP\"}";
        file.resize(12);
        file[10] = std::uint8_t(header.size());
        file.insert(file.end(), header.begin(), header.end());
        Require(!ReadWatchTicket(file, kept, error) && !error.empty(), "a ticket of no game of a match is refused");
    }

    // Who plays the match and the set so far, for the spectator's overlay.
    {
        const std::string info =
            "{\"match\": 12, \"mode\": \"ranked\", \"best_of\": 3, \"state\": \"in_progress\","
            " \"home\": {\"name\": \"Birnen\", \"mii\": \"Anosch\", \"country\": \"CH\"},"
            " \"away\": {\"name\": \"\", \"mii\": \"Sam\", \"country\": \"de\"},"
            " \"games\": [{\"number\": 1, \"score\": {\"home\": 2, \"away\": 1}},"
            "             {\"number\": 2, \"score\": {\"home\": 0, \"away\": 3}}, {\"number\": 3}]}";
        std::string target, head;
        bool known = true;
        FakeServer server([&](const Received& request, bool) {
            target = request.target;
            head = request.head;
            return known ? Http(200, info) : Http(404, "{\"error\":\"not found\"}");
        });
        WatchTicket watch;
        watch.match = 12;
        watch.ticket = "00ff";
        WatchedMatch match;
        bool absent = true;
        Require(FetchWatchedMatch(server.Address(), watch, match, absent, error) && !absent,
                "the match's details come: " + error);
        Require(target == "/api/v1/wfc/streams/12/info"
                    && head.find("\r\nAuthorization: Bearer 00ff") != std::string::npos,
                "for its match, the ticket out of the URL: " + target);
        Require(match.home.name == "Birnen" && match.home.country == "CH" && match.away.name == "Sam"
                    && match.away.country.empty() && match.best_of == 3,
                "the player's name, else the Mii's; a flag only as two capital letters");
        Require(match.games.size() == 2 && match.WinsBefore(1) == std::pair(0, 0) && match.WinsBefore(2) == std::pair(1, 0)
                    && match.WinsBefore(3) == std::pair(1, 1),
                "the games won before a game, without a game that tells no score");
        known = false;
        Require(!FetchWatchedMatch(server.Address(), watch, match, absent, error) && absent,
                "a server that tells none says so");
        Require(!ReadWatchedMatch("{\"home\": 1}", match, error) && !error.empty()
                    && !ReadWatchedMatch("not json", match, error),
                "an answer that is not one is refused");
        Require(match.home.partner.empty() && match.away.partner.empty(), "a side of one has no partner");

        // A set between parties: a side's online partner, with a flag as the side's.
        const std::string party =
            "{\"match\": 13, \"best_of\": 1,"
            " \"home\": {\"name\": \"Birnen\", \"country\": \"GB\", \"region\": \"ENG\","
            " \"partner\": {\"name\": \"Kiki\", \"country\": \"GB\", \"region\": \"SCT\"}},"
            " \"away\": {\"name\": \"Sam\", \"partner\": {\"name\": \"Toad\", \"country\": \"it\"}},"
            " \"games\": []}";
        Require(ReadWatchedMatch(party, match, error) && match.home.partner == "Kiki"
                    && match.home.country == "GB-ENG" && match.home.partner_country == "GB-SCT" && match.away.partner == "Toad"
                    && match.away.partner_country.empty(),
                "each side's partner comes: " + error);
        const WatchedMatch turned = match.Turned();
        Require(turned.home.partner == "Toad" && turned.away.partner == "Kiki", "a partner turns with their side");
    }

    // A tournament set: its ticket names the set; its stream gives each game
    // a number of its own (a game played again keeps its number in the set)
    // and says whether the set's away player has the home side.
    {
        const std::string set_header = "{\"set\": 6, \"ticket\": \"00ff\", \"release\": \"R4QP\"}";
        std::vector<std::uint8_t> set_file = {'M', 'S', 'C', 'R', 'P', 'L', 'Y', 0x1A, 2, 0,
                                              std::uint8_t(set_header.size()), 0};
        set_file.insert(set_file.end(), set_header.begin(), set_header.end());
        WatchTicket watch;
        Require(ReadWatchTicket(set_file, watch, error) && watch.set == 6 && watch.match == 0
                    && watch.release == "R4QP",
                "a set's ticket reads");
        const std::string both = "{\"set\": 6, \"match\": 12, \"ticket\": \"00ff\", \"release\": \"R4QP\"}";
        std::vector<std::uint8_t> both_file = {'M', 'S', 'C', 'R', 'P', 'L', 'Y', 0x1A, 2, 0,
                                               std::uint8_t(both.size()), 0};
        both_file.insert(both_file.end(), both.begin(), both.end());
        WatchTicket refused;
        Require(!ReadWatchTicket(both_file, refused, error) && !error.empty(), "a ticket names a match or a set");

        const auto set_game = [](std::uint32_t followed, std::uint32_t number, bool turned) {
            return Frame(1, GameNumber(followed) + GameNumber(number) + std::string(1, char(turned ? 1 : 0)));
        };
        const std::string body = Frame(0, "") + set_game(1, 2, true) + Frame(2, begin) + Frame(2, "one")
            + Frame(3, "") + Frame(0, "") + set_game(2, 2, false) + Frame(2, begin) + Frame(2, "two") + Frame(3, "");
        std::string target;
        FakeServer server([&](const Received& request, bool) {
            target = request.target;
            return Chunked(body);
        });
        LiveWatch live(server.Address(), watch, nullptr);
        int game = 0;
        bool turned = false;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error, &turned) && game == 2 && turned, "game 2 of the set, turned: "
                + error);
        Require(target == "/api/v1/wfc/streams/sets/6", "the set's stream: " + target);
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] { return live.Over(); }), "the set's end");
        Require(live.NextGame() && live.TakeNextGame(game, got, &turned) && game == 2 && !turned,
                "game 2 played again is a game of its own, the other way round");
    }

    // A set's game frame as servers from 1.3.11 on send it: its number in
    // the stream and in the set, its flags (1 turned, 2 recorded), then its
    // match and game there.
    const auto keyed_game = [](std::uint32_t followed, std::uint32_t number, int flags, std::uint64_t match,
                               std::uint32_t game_there) {
        std::string payload = GameNumber(followed) + GameNumber(number) + std::string(1, char(flags));
        for (int n = 0; n < 8; ++n) payload += char(match >> (8 * n));
        return Frame(1, payload + GameNumber(game_there));
    };
    const auto cut = [](const std::string& body) {
        // The connection breaks: no last chunk.
        std::string out = Chunked(body);
        return out.substr(0, out.size() - 5);
    };
    const auto fresh = [] {
        std::lock_guard lock(sFedMutex);
        sFed.clear();
        sFedComplete = false;
        sSkipsFed.clear();
    };
    const auto fed = [] {
        std::lock_guard lock(sFedMutex);
        return sFed;
    };

    // A set whose connection breaks in game 1: the reader connects again
    // from that game, takes the bytes it had not (a skip told again counts
    // once), then game 2, which it missed meanwhile.
    {
        const std::string steps1 = Bytes(4000, 21);
        const std::string first = keyed_game(1, 1, 1, 5111, 1) + Frame(2, begin) + Frame(4, Skip(7, 30))
            + Frame(2, steps1.substr(0, 1500));
        const std::string again = Frame(0, "") + keyed_game(1, 1, 1, 5111, 1) + Frame(2, begin.substr(0, 5))
            + Frame(4, Skip(7, 30)) + Frame(2, begin.substr(5) + steps1.substr(0, 900)) + Frame(4, Skip(8, 0))
            + Frame(2, steps1.substr(900)) + Frame(3, "") + keyed_game(2, 2, 0, 5112, 1) + Frame(2, begin)
            + Frame(2, "two") + Frame(3, "");
        std::vector<std::string> targets;
        std::mutex targets_mutex;
        FakeServer server([&](const Received& request, bool) {
            std::lock_guard lock(targets_mutex);
            targets.push_back(request.target);
            return targets.size() == 1 ? cut(first) : Chunked(again);
        });
        WatchTicket watch;
        watch.set = 6;
        watch.ticket = "00ff";
        std::vector<std::string> lines;
        std::mutex lines_mutex;
        LiveWatch live(server.Address(), watch, [&](const std::string& line) {
            std::lock_guard lock(lines_mutex);
            lines.push_back(line);
        });
        fresh();
        int game = 0;
        bool turned = false, recorded = true;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error, &turned, &recorded) && game == 1 && turned && !recorded,
                "game 1 of the set, turned, live: " + error);
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] { return live.Over(); }), "the set's end, after connecting again");
        {
            std::lock_guard lock(targets_mutex);
            Require(targets.size() == 2 && targets[0] == "/api/v1/wfc/streams/sets/6"
                        && targets[1] == "/api/v1/wfc/streams/sets/6?from=5111.1",
                    "connected again from game 1 of match 5111: " + (targets.size() > 1 ? targets[1] : ""));
        }
        Require(std::string(got.begin(), got.end()) + fed() == begin + steps1 && sFedComplete,
                "game 1 whole, every byte once");
        Require(sSkipsFed == std::vector<std::pair<unsigned, unsigned>>{{7, 30}, {8, 0}}, "each skip once");
        Require(!live.Failed() && !live.Reconnecting() && live.NextGame(), "game 2 waits, nothing failed");
        fresh();
        Require(live.TakeNextGame(game, got, &turned, &recorded) && game == 2 && !turned && !recorded,
                "game 2, which came while the connection was away");
        live.Feed(Feed, FeedSkip);
        Require(std::string(got.begin(), got.end()) + fed() == begin + "two" && sFedComplete, "game 2 whole");
        std::lock_guard lock(lines_mutex);
        Require(std::count_if(lines.begin(), lines.end(),
                              [](const std::string& line) { return line.find("connecting again") != std::string::npos; })
                        == 1
                    && std::count_if(lines.begin(), lines.end(),
                                     [](const std::string& line) { return line.find("connected again") != std::string::npos; })
                        == 1,
                "the log tells of it");
    }

    // A match's stream connects again from its game too.
    {
        const std::string steps1 = Bytes(2500, 22);
        std::vector<std::string> targets;
        std::mutex targets_mutex;
        FakeServer server([&](const Received& request, bool) {
            std::lock_guard lock(targets_mutex);
            targets.push_back(request.target);
            if (targets.size() == 1) return cut(Frame(1, GameNumber(2)) + Frame(2, begin + steps1.substr(0, 700)));
            if (targets.size() == 2) return Http(502, "{\"error\":\"the server is starting\"}");
            return Chunked(Frame(1, GameNumber(2)) + Frame(2, begin + steps1) + Frame(3, ""));
        });
        WatchTicket watch;
        watch.match = 12;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        fresh();
        int game = 0;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error) && game == 2, "game 2: " + error);
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] { return live.Over(); }), "the match's end, after a server starting again");
        {
            std::lock_guard lock(targets_mutex);
            Require(targets.size() == 3 && targets[1] == "/api/v1/wfc/streams/12?from=2" && targets[2] == targets[1],
                    "connected again from game 2, also after a 502");
        }
        Require(std::string(got.begin(), got.end()) + fed() == begin + steps1 && sFedComplete,
                "game 2 whole, every byte once");
    }

    // A set over: its recording, each game whole from its kept replay; a
    // replay that cannot be read is passed over.
    {
        const std::string steps1 = Bytes(3000, 23), steps2 = Bytes(1200, 24);
        mscharged::replay::FileInfo info;
        info.build = "1.2.0";
        info.game_id = "R4QP01";
        const auto file = [&](const std::string& stream) {
            const auto bytes = mscharged::replay::EncodeFile(
                info, reinterpret_cast<const std::uint8_t*>(stream.data()), stream.size());
            return std::string(bytes.begin(), bytes.end());
        };
        const std::string body = keyed_game(1, 1, 3, 5111, 1) + Frame(5, file(begin + steps1)) + Frame(3, "")
            + keyed_game(2, 2, 2, 5112, 1) + Frame(5, "not a replay") + Frame(3, "")
            + keyed_game(3, 3, 3, 5114, 1) + Frame(5, file(begin + steps2)) + Frame(3, "");
        FakeServer server([&](const Received&, bool) { return Chunked(body); });
        WatchTicket watch;
        watch.set = 6;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        fresh();
        int game = 0;
        bool turned = false, recorded = false;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error, &turned, &recorded) && game == 1 && turned && recorded,
                "game 1 of the recording: " + error);
        Require(std::string(got.begin(), got.end()) == begin + steps1, "it came whole, at once");
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] { return live.Over(); }), "the recording's end");
        Require(fed().empty() && sFedComplete, "its end, nothing more");
        fresh();
        Require(live.TakeNextGame(game, got, &turned, &recorded) && game == 3 && turned && recorded,
                "game 3 next: game 2's replay could not be read");
        Require(std::string(got.begin(), got.end()) == begin + steps2 && !live.NextGame(), "game 3 whole, the last");
    }

    // The set was recorded while the connection was away: the game it broke
    // off in comes again from its kept replay (another setup): it plays to
    // where it broke off, the next game from the recording.
    {
        const std::string steps1 = Bytes(2000, 25);
        mscharged::replay::FileInfo info;
        info.build = "1.2.0";
        info.game_id = "R4QP01";
        const auto file = [&](const std::string& stream) {
            const auto bytes = mscharged::replay::EncodeFile(
                info, reinterpret_cast<const std::uint8_t*>(stream.data()), stream.size());
            return std::string(bytes.begin(), bytes.end());
        };
        std::atomic<int> requests{0};
        FakeServer server([&](const Received&, bool) {
            if (++requests == 1) return cut(keyed_game(1, 1, 0, 5111, 1) + Frame(2, begin + steps1.substr(0, 600)));
            return Chunked(keyed_game(1, 1, 2, 5111, 1) + Frame(5, file("other setup" + begin + steps1)) + Frame(3, "")
                           + keyed_game(2, 2, 3, 5112, 1) + Frame(5, file(begin + "two")) + Frame(3, ""));
        });
        WatchTicket watch;
        watch.set = 6;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        fresh();
        int game = 0;
        bool turned = false, recorded = true;
        std::vector<std::uint8_t> got;
        Require(live.WaitForGame(5s, game, got, error, &turned, &recorded) && game == 1 && !recorded, "game 1, live");
        live.Feed(Feed, FeedSkip);
        Require(WaitUntil([&] { return live.Over(); }), "the recording's end");
        Require(std::string(got.begin(), got.end()) + fed() == begin + steps1.substr(0, 600) && sFedComplete,
                "game 1 to where it broke off, nothing of its replay");
        Require(live.TakeNextGame(game, got, &turned, &recorded) && game == 2 && turned && recorded
                    && std::string(got.begin(), got.end()) == begin + "two",
                "game 2 from the recording");
    }

    // A set's details: its tournament and round, who won each game (one
    // given up too), and its places the other way round.
    {
        const std::string info =
            "{\"set\": 6, \"tournament\": {\"id\": 4, \"name\": \"Cup\", \"format\": \"double\"},"
            " \"side\": \"grand_final\", \"round\": 1, \"last_round\": 1, \"best_of\": 3, \"state\": \"ready\","
            " \"over\": false, \"home\": {\"name\": \"BKXO\", \"country\": \"CH\"},"
            " \"away\": {\"name\": \"nana_6161\", \"country\": null},"
            " \"games\": [{\"number\": 1, \"score\": {\"home\": 10, \"away\": 8}, \"winner\": \"home\"},"
            "             {\"number\": 2, \"score\": {\"home\": 0, \"away\": 0}, \"winner\": \"away\"}]}";
        std::string target;
        FakeServer server([&](const Received& request, bool) {
            target = request.target;
            return Http(200, info);
        });
        WatchTicket watch;
        watch.set = 6;
        watch.ticket = "00ff";
        WatchedMatch match;
        bool absent = false;
        Require(FetchWatchedMatch(server.Address(), watch, match, absent, error), "the set's details come: " + error);
        Require(target == "/api/v1/wfc/streams/sets/6/info", "for the set: " + target);
        Require(match.tournament && match.tournament->name == "Cup" && match.tournament->side == "grand_final"
                    && match.tournament->format == "double" && match.tournament->last_round == 1 && !match.over
                    && match.best_of == 3,
                "the tournament and the round");
        Require(match.WinsBefore(3) == std::pair(1, 1), "a game given up counts for its winner");
        const auto turned = match.Turned();
        Require(turned.home.name == "nana_6161" && turned.away.country == "CH" && turned.games[0].home == 8
                    && turned.WinsBefore(2) == std::pair(0, 1) && turned.WinsBefore(3) == std::pair(1, 1),
                "the set's places the other way round");
    }

    // A ticket the server does not take.
    {
        FakeServer server([](const Received&, bool) {
            return Http(403, "{\"error\":\"the ticket does not let you watch this match\"}");
        });
        WatchTicket watch;
        watch.match = 12;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        int game = 0;
        std::vector<std::uint8_t> got;
        Require(!live.WaitForGame(5s, game, got, error) && live.Failed()
                    && error.find("four hours") != std::string::npos,
                "a refused ticket says why: " + error);
    }

    // No seat free (a Live page's ticket): its reason alone, and no second try.
    {
        std::atomic<int> asks{0};
        FakeServer server([&](const Received&, bool) {
            ++asks;
            return Http(429, "{\"error\":\"all 50 seats of this game are taken\"}");
        });
        WatchTicket watch;
        watch.match = 12;
        watch.ticket = "00ff";
        LiveWatch live(server.Address(), watch, nullptr);
        int game = 0;
        std::vector<std::uint8_t> got;
        Require(!live.WaitForGame(5s, game, got, error) && live.Failed()
                    && error.find("all 50 seats of this game are taken") != std::string::npos
                    && error.find("HTTP") == std::string::npos,
                "the seats taken say so: " + error);
        Require(asks == 1, "asked once");
    }
}
} // namespace

int main()
{
    try
    {
        LiveStream();
        Replays();
        ReplaysInMemory();
        Skips();
        Watching();
    }
    catch (const std::exception& error)
    {
        std::cerr << "online_replays: FAIL after " << sChecks << " checks: " << error.what() << '\n';
        return 1;
    }
    std::cout << "online_replays: " << sChecks << " checks passed\n";
    return 0;
}
