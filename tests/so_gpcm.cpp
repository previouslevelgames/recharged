// A WFC login that outlives its connection (src/net/so_gpcm.h), against a
// GPCM of the test's: the game's calls find a quiet connection while it is
// away, the login's ticket takes it back, and what the game sent or is to
// receive stays whole. Where the game cannot come back it sees the break.
#include <revolution/so.h>

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "so_test_peer.h"

extern "C" void so_gpcm_test_setup(u16 port, int retry_ms, int give_up_ms);

namespace
{
constexpr int kRetryMs = 20;
constexpr int kGiveUpMs = 400;
const std::string kGreeting = "\\lc\\1\\challenge\\ABCDEFGHIJ\\id\\1\\final\\";
const std::string kLogin = "\\login\\\\challenge\\abc\\id\\1\\final\\";
const std::string kLoggedIn =
    "\\lc\\2\\sesskey\\12345678\\proof\\0\\userid\\42\\profileid\\1000000001\\uniquenick\\abc\\lt\\TiCkEt\\id\\1\\final\\";
const std::string kResume = "\\resume\\\\profileid\\1000000001\\lt\\TiCkEt\\id\\1\\final\\";
const std::string kBack = "\\resume\\1\\id\\1\\final\\";
const std::string kRefused = "\\resume\\0\\id\\1\\final\\";
const std::string kOnline = "\\status\\1\\sesskey\\12345678\\statstring\\\\locstring\\U0MyAQ**\\final\\";
const std::string kPlaying = "\\status\\2\\sesskey\\12345678\\statstring\\\\locstring\\U0MyAQ**\\final\\";
const std::string kFriend = "\\bm\\100\\f\\1000000002\\msg\\|s|1\\final\\";

unsigned checks = 0;
void Check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition)
        throw std::runtime_error(message);
}

void Sleep(int ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

struct Server
{
    u16 port = 0;
    int listener = -1;

    Server() : listener(so_test_peer_listen(&port)) { Check(listener >= 0, "listen"); }
    ~Server() { Stop(); }
    void Stop()
    {
        if (listener >= 0)
            so_test_peer_close(listener);
        listener = -1;
    }
    void Start()
    {
        listener = so_test_peer_listen_again(port);
        Check(listener >= 0, "listen again");
    }
    int Accept() { return so_test_peer_accept(listener, nullptr, nullptr); }
};

void Send(int peer, const std::string& text)
{
    Check(so_test_peer_send(peer, text.data(), text.size()) == (long)text.size(), "the server sends");
}

void Expect(int peer, const std::string& text)
{
    std::string got(text.size(), '\0');
    const long length = so_test_peer_recv(peer, got.data(), got.size());
    Check(length == (long)text.size() && got == text, "the server expects " + text + ", got " + got);
}

/// The game's GPCM connection, as GP uses it.
struct Game
{
    int s = -1;

    explicit Game(u16 port)
    {
        s = SOSocket2(SO_PF_INET, SO_SOCK_STREAM, 0);
        Check(s >= 0, "the game's socket");
        SOFcntl(s, SO_F_SETFL, SO_O_NONBLOCK);
        SOSockAddrIn to = {
            .len = sizeof(SOSockAddrIn),
            .family = SO_PF_INET,
            .port = port,
            .addr = { .addr = SOHtoNl(0x7f000001) },
        };
        const int connected = SOConnect(s, &to);
        Check(connected == SO_SUCCESS || connected == SO_EINPROGRESS, "the game connects");
    }
    ~Game()
    {
        if (s >= 0)
            SOClose(s);
    }
    int Receive(std::string* text)
    {
        char data[512];
        const int length = SORecv(s, data, sizeof(data), 0);
        if (length > 0)
            text->append(data, (size_t)length);
        return length;
    }
    /// What comes until `text` is complete.
    void Expect(const std::string& text)
    {
        std::string got;
        for (int i = 0; i < 2000 && got.size() < text.size(); ++i)
        {
            const int length = Receive(&got);
            Check(length > 0 || length == SO_EAGAIN, "the game expects " + text + ", got " + std::to_string(length));
            if (length < 0)
                Sleep(1);
        }
        Check(got == text, "the game expects " + text + ", got " + got);
    }
    void Send(const std::string& text)
    {
        for (int i = 0; i < 2000; ++i)
        {
            const int length = SOSend(s, text.data(), (int)text.size(), 0);
            if (length == (int)text.size())
                return;
            Check(length == SO_EAGAIN || length == SO_ENOTCONN, "the game sends, got " + std::to_string(length));
            Sleep(1);
        }
        Check(false, "the game cannot send " + text);
    }
    /// GP's turn in a frame: nothing comes, and nothing is wrong.
    void Quiet(const char* message)
    {
        std::string none;
        Check(Receive(&none) == SO_EAGAIN, message);
        SOPollFD poll = { .fd = s, .events = SO_POLLRDNORM, .revents = 0 };
        Check(SOPoll(&poll, 1, 0) == 0 && poll.revents == 0, message);
    }
    /// Goes on as the game does while the connection is away.
    void QuietFor(int ms, const char* message)
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < until)
        {
            Quiet(message);
            Sleep(1);
        }
    }
    /// Until the game sees the connection's end.
    void SeesTheEnd(const char* message)
    {
        std::string none;
        for (int i = 0; i < 2000; ++i)
        {
            const int length = Receive(&none);
            if (length == 0 || length == SO_ECONNRESET)
            {
                Check(Receive(&none) <= 0, "and nothing after");
                return;
            }
            Check(length == SO_EAGAIN, message);
            Sleep(1);
        }
        Check(false, message);
    }
};

/// Logs `game` in at `server` and returns the server's end.
int LogIn(Server& server, Game& game)
{
    const int peer = server.Accept();
    Send(peer, kGreeting);
    game.Expect(kGreeting);
    game.Send(kLogin);
    Expect(peer, kLogin);
    Send(peer, kLoggedIn);
    game.Expect(kLoggedIn);
    return peer;
}

/// The game's turns until the server has its next connection, and the
/// server's end of it once the game asked to come back.
int ComesBack(Server& server, Game& game, const std::string& answer)
{
    // The connection waits in the listener's queue.
    for (int i = 0; i < 5; ++i)
    {
        game.Quiet("away");
        Sleep(1);
    }
    const int peer = server.Accept();
    Send(peer, kGreeting);
    for (int i = 0; i < 50; ++i)
    {
        game.Quiet("away, asking");
        Sleep(1);
    }
    Expect(peer, kResume);
    Send(peer, answer);
    return peer;
}

void ComesBackToTheLogin()
{
    Server server;
    so_gpcm_test_setup(SONtoHs(server.port), kRetryMs, kGiveUpMs);
    for (const bool reset : { false, true })
    {
        Game game(server.port);
        int peer = LogIn(server, game);
        game.Send(kOnline);
        Expect(peer, kOnline);
        reset ? so_test_peer_reset(peer) : so_test_peer_close(peer);

        // A friend's status comes right with the answer, in the same bytes.
        peer = ComesBack(server, game, kBack + kFriend);
        game.Expect(kFriend);
        Expect(peer, kOnline);
        game.Send(kPlaying);
        Expect(peer, kPlaying);

        // Once more, from the new connection.
        so_test_peer_close(peer);
        peer = ComesBack(server, game, kBack);
        game.Send(kOnline);
        Expect(peer, kPlaying + kOnline);
        game.Quiet("nothing else came");
        so_test_peer_close(peer);
    }
}

// The server noticed nothing wrong; the game was in the middle of sending.
void TheRestOfAMessageFollows()
{
    Server server;
    so_gpcm_test_setup(SONtoHs(server.port), kRetryMs, kGiveUpMs);
    Game game(server.port);
    int peer = LogIn(server, game);
    game.Send(kOnline + kPlaying.substr(0, 20));
    Expect(peer, kOnline + kPlaying.substr(0, 20));
    so_test_peer_close(peer);
    peer = ComesBack(server, game, kBack);
    game.Send(kPlaying.substr(20));
    Expect(peer, kOnline + kPlaying);
    so_test_peer_close(peer);
}

void TheServerIsGoneForAWhile()
{
    Server server;
    so_gpcm_test_setup(SONtoHs(server.port), kRetryMs, kGiveUpMs);
    Game game(server.port);
    int peer = LogIn(server, game);
    game.Send(kPlaying);
    Expect(peer, kPlaying);
    server.Stop();
    so_test_peer_close(peer);
    // A match goes on however long it takes.
    game.QuietFor(2 * kGiveUpMs, "away during a match");
    server.Start();
    game.QuietFor(100, "away during a match");
    peer = ComesBack(server, game, kBack + kFriend);
    game.Expect(kFriend);
    Expect(peer, kPlaying);
    so_test_peer_close(peer);
}

void OutsideAMatchTheGameGivesUp()
{
    Server server;
    so_gpcm_test_setup(SONtoHs(server.port), kRetryMs, kGiveUpMs);
    Game game(server.port);
    const int peer = LogIn(server, game);
    game.Send(kOnline);
    Expect(peer, kOnline);
    server.Stop();
    so_test_peer_close(peer);
    game.QuietFor(kGiveUpMs / 2, "away");
    game.SeesTheEnd("gone for too long");
}

// A server without the login, or one that does not know the question.
void RefusedTheGameSeesTheBreak()
{
    for (const std::string& answer : { kRefused, std::string("\\error\\\\err\\2\\errmsg\\not logged in\\fatal\\\\id\\1\\final\\") })
    {
        Server server;
        so_gpcm_test_setup(SONtoHs(server.port), kRetryMs, kGiveUpMs);
        {
            Game game(server.port);
            int peer = LogIn(server, game);
            so_test_peer_close(peer);
            peer = ComesBack(server, game, answer);
            game.SeesTheEnd("refused");
            so_test_peer_close(peer);
        }
        Game game(server.port);
        int peer = LogIn(server, game);
        game.Send(kPlaying);
        Expect(peer, kPlaying);
        so_test_peer_close(peer);
        peer = ComesBack(server, game, answer);
        game.QuietFor(2 * kGiveUpMs, "refused during a match");
        so_test_peer_close(peer);
        // The match is over, as the game says to whom it reaches.
        (void)SOSend(game.s, kOnline.data(), (int)kOnline.size(), 0);
        game.SeesTheEnd("refused, after the match");
    }
}

void TheGameSeesOtherEnds()
{
    Server server;
    so_gpcm_test_setup(SONtoHs(server.port), kRetryMs, kGiveUpMs);
    {
        // Not logged in yet.
        Game game(server.port);
        const int peer = server.Accept();
        Send(peer, kGreeting);
        game.Expect(kGreeting);
        so_test_peer_close(peer);
        game.SeesTheEnd("before the login");
    }
    {
        // The server ended the login.
        Game game(server.port);
        const int peer = LogIn(server, game);
        const std::string error = "\\error\\\\err\\6\\errmsg\\another login\\fatal\\\\final\\";
        Send(peer, error);
        game.Expect(error);
        so_test_peer_close(peer);
        game.SeesTheEnd("after an error");
    }
    {
        // The game left.
        Game game(server.port);
        const int peer = LogIn(server, game);
        game.Send("\\logout\\\\sesskey\\12345678\\final\\");
        so_test_peer_close(peer);
        game.SeesTheEnd("after the logout");
    }
    {
        // A message broke off: what comes next would be taken for its rest.
        Game game(server.port);
        const int peer = LogIn(server, game);
        Send(peer, kFriend.substr(0, 10));
        game.Expect(kFriend.substr(0, 10));
        so_test_peer_close(peer);
        game.SeesTheEnd("within a message");
    }
    {
        // Another server.
        so_gpcm_test_setup((u16)(SONtoHs(server.port) + 1), kRetryMs, kGiveUpMs);
        Game game(server.port);
        const int peer = LogIn(server, game);
        so_test_peer_close(peer);
        game.SeesTheEnd("no login's connection");
    }
}

// The game closes its socket while it is away; the next one in its place is
// another connection.
void ClosedWhileAway()
{
    Server server;
    so_gpcm_test_setup(SONtoHs(server.port), kRetryMs, kGiveUpMs);
    const int before = so_test_peer_open_fds();
    for (int i = 0; i < 3; ++i)
    {
        Game game(server.port);
        int peer = LogIn(server, game);
        so_test_peer_close(peer);
        for (int turn = 0; turn < 5; ++turn)
            game.Quiet("away");
        const int s = game.s;
        SOClose(s);
        game.s = -1;
        peer = server.Accept(); // the try under way
        so_test_peer_close(peer);
        if (i == 0)
        {
            Game next(server.port);
            Check(next.s == s, "the same socket number");
            peer = LogIn(server, next);
            Send(peer, kFriend);
            next.Expect(kFriend);
            so_test_peer_close(peer);
        }
    }
#ifndef _WIN32
    Check(so_test_peer_open_fds() == before, "no socket is left open");
#else
    (void)before;
#endif
}
} // namespace

int main()
{
    try
    {
        SOLibraryConfig config = { .alloc = (SOAlloc)1, .free = (SOFree)1 };
        Check(SOInit(&config) == SO_SUCCESS, "SOInit");
        Check(SOStartup() == SO_SUCCESS, "SOStartup");
        ComesBackToTheLogin();
        TheRestOfAMessageFollows();
        TheServerIsGoneForAWhile();
        OutsideAMatchTheGameGivesUp();
        RefusedTheGameSeesTheBreak();
        TheGameSeesOtherEnds();
        ClosedWhileAway();
        SOCleanup();
        std::cout << "WFC login: " << checks << " checks\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "WFC login failure after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
