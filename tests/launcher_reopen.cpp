// [launcher] reopen_after_game on Linux and macOS: the game's process ends its
// session log and becomes the launcher (execv). The new image must get the
// arguments, none of the game's descriptors, no blocked signals and a working
// stdout, and its own log must keep the game's as recharged.previous.log.
// A game that could not show a replay reopens it without arguments, with a notice;
// a watched match's next game with its ticket. Both keep the image of --disc.
// A game that gives its place to a match it opened starts it with the arguments
// asked for, and leaves behind what it takes to come back (game_return.h).
#include "platform/game_return.h"
#include "platform/launcher_reopen.h"
#include "platform/session_log.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <pthread.h>
#include <signal.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string Read(const std::filesystem::path& path)
{
    std::ifstream input(path);
    std::stringstream text;
    text << input.rdbuf();
    return text.str();
}

constexpr const char* kNotice = "Dieses Replay braucht die Spieldatei USA (R4QE01). F\xc3\xbcge sie hinzu.";

constexpr const char* kImage = "/games/Mario Strikers Charged.rvz";
constexpr const char* kTicket = "/tmp/next game.msc";

constexpr const char* kMatch = "/tmp/a match.msc"; // what a game gives its place to

mscharged::platform::GameReturn Back()
{
    mscharged::platform::GameReturn back;
    back.arguments = {"--disc", kImage, "--fast-menus", "a \"quoted\" one"};
    back.launcher = {"recharged", "--launcher"};
    back.reopen = true;
    back.update_verified = 1798384800;
    back.competitive_mii = {0x80, 1, 2, 3, 0xff, 5, 6, 7};
    back.discord_friends = {"123456789012345678", "2"};
    back.notice = "The replay \"a\" can't be played: \xC3\xBC";
    return back;
}

bool SameReturn(const std::optional<mscharged::platform::GameReturn>& read)
{
    const auto back = Back();
    return read && read->arguments == back.arguments && read->launcher == back.launcher && read->reopen == back.reopen
        && read->update_verified == back.update_verified && read->competitive_mii == back.competitive_mii
        && read->discord_friends == back.discord_friends && read->notice == back.notice;
}

constexpr const char* kExpected = "RECHARGED_TEST_EXPECTED"; // the arguments the launcher must get, a line each

std::string Lines(const std::vector<std::string>& arguments)
{
    std::string lines;
    for (const auto& argument : arguments) lines += argument + "\n";
    return lines;
}

// Starts this program again from a child process that got `arguments`, as
// `reopen` asks; whether it then got `expected`.
template <typename Reopen>
bool Reopens(std::string path, std::vector<std::string> arguments, Reopen reopen,
             const std::vector<std::string>& expected)
{
    const pid_t child = fork();
    Require(child >= 0, "fork failed");
    if (child == 0)
    {
        setenv(kExpected, Lines(expected).c_str(), 1);
        std::vector<char*> start{path.data()};
        for (auto& argument : arguments) start.push_back(argument.data());
        const int count = int(start.size());
        start.push_back(nullptr);
        mscharged::platform::ArmLauncherReopen(path, count, start.data(), false);
        reopen();
        mscharged::platform::ReopenLauncher("reopening the launcher");
        std::_Exit(3); // execv failed
    }
    int status = 0;
    Require(waitpid(child, &status, 0) == child, "waitpid failed");
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// The launcher's side, in the replaced process image.
int Reopened(int argc, char** argv)
{
    // Checked first: the new log's own descriptors may take the freed number.
    const int fd = std::atoi(argv[2]);
    const bool closed = fcntl(fd, F_GETFD) == -1 && errno == EBADF;
    sigset_t mask;
    pthread_sigmask(SIG_SETMASK, nullptr, &mask);
    const bool unblocked = !sigismember(&mask, SIGTERM) && !sigismember(&mask, SIGUSR1);
    mscharged::platform::StartSessionLog("test", argc, argv);
    std::printf("reopened output\n"); // a dead pipe from the game would end it with SIGPIPE
    if (!closed) std::fprintf(stderr, "the game's descriptor %d is still open\n", fd);
    if (!unblocked) std::fprintf(stderr, "a signal is still blocked\n");
    mscharged::platform::FlushSessionLog();
    return closed && unblocked ? 0 : 1;
}

// The game's side: a session log, a descriptor without close-on-exec and
// blocked signals, as a game's threads leave them.
[[noreturn]] void Game(const std::filesystem::path& directory, char* program)
{
    setenv("RECHARGED_LOG_DIR", directory.c_str(), 1);
    char* start[] = {program, const_cast<char*>("game"), nullptr};
    mscharged::platform::StartSessionLog("test", 2, start);
    std::printf("game output\n");
    const int fd = open("/dev/null", O_RDONLY);
    sigset_t block;
    sigemptyset(&block);
    sigaddset(&block, SIGTERM);
    sigaddset(&block, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &block, nullptr);
    std::string fd_text = std::to_string(fd);
    char* arguments[] = {program, const_cast<char*>("--reopened"), fd_text.data(), nullptr};
    mscharged::platform::ArmLauncherReopen(program, 3, arguments);
    mscharged::platform::ReopenLauncher("closed, reopening the launcher");
    std::_Exit(3); // execv failed
}
} // namespace

int main(int argc, char** argv)
{
    // Reopened by Reopens: the arguments it expects, and a notice once.
    if (const char* expected = std::getenv(kExpected))
    {
        // (Read once: a program this one starts was not reopened.)
        if (!mscharged::platform::Reopened() || std::getenv("RECHARGED_REOPENED")) return 1;
        if (argc > 1 && std::strcmp(argv[argc - 1], kMatch) == 0)
            return Lines({argv + 1, argv + argc}) == expected && SameReturn(mscharged::platform::TakeGameReturn())
                && !mscharged::platform::TakeGameReturn() ? 0 : 1;
        const auto notice = mscharged::platform::TakeLauncherNotice();
        return Lines({argv + 1, argv + argc}) == expected && (notice.empty() || notice == kNotice)
            && notice.empty() == (argc > 1 && std::strcmp(argv[argc - 1], kTicket) == 0)
            && mscharged::platform::TakeLauncherNotice().empty() ? 0 : 1;
    }
    if (argc == 3 && std::strcmp(argv[1], "--reopened") == 0) return Reopened(argc, argv);
    try
    {
        const auto program = std::filesystem::absolute(argv[0]);
        // Nothing armed, or the program is gone: the caller ends its log itself.
        Require(!mscharged::platform::ReopenLauncher("test"), "Reopened without being armed");
        char* missing[] = {argv[0], nullptr};
        mscharged::platform::ArmLauncherReopen("/nonexistent/recharged", 1, missing);
        Require(!mscharged::platform::ReopenLauncher("test"), "Reopened a missing program");

        std::string path = program.string();
        using Arguments = std::vector<std::string>;
        const std::string link = "recharged://watch/1", image = kImage;
        const auto notice = [] { mscharged::platform::ReopenWithNotice(kNotice); };
        const auto next = [] { mscharged::platform::ReopenWithReplay(kTicket); };
        // Also where the game would not open the launcher again.
        Require(Reopens(path, {link}, notice, {}), "The launcher did not get the game's notice alone");
        Require(Reopens(path, {link}, next, {kTicket}), "The next game's ticket did not come alone");
        // RecompLauncher gives the image with --disc only: it is not in the settings.
        for (const auto& given : {Arguments{"--launcher", "--disc", image, link}, Arguments{link, "--disk=" + image}})
        {
            Require(Reopens(path, given, notice, {"--launcher", "--disc", image}),
                    "The launcher lost the image it was started with");
            Require(Reopens(path, given, next, {"--launcher", "--disc", image, kTicket}),
                    "The next game lost the image the launcher was started with");
        }
        // Asked twice (the next game, then one that cannot be shown): the image stays, the ticket goes.
        Require(Reopens(path, {"--launcher", "--disc", image}, [&] { next(); notice(); },
                        {"--launcher", "--disc", image}), "A second reopening lost the image or kept the ticket");
        // The game's place for a match, and the game again afterwards.
        Require(Reopens(path, {"--launcher"}, [] {
                    mscharged::platform::LeaveGameReturn(Back());
                    mscharged::platform::ReopenAs({"--disc", kImage, "--replay", kMatch});
                }, {"--disc", image, "--replay", kMatch}), "The match opened in the game's place, or the way back, is wrong");
        Require(!mscharged::platform::Reopened() && !mscharged::platform::TakeGameReturn(),
                "A program started by the player takes itself for a reopened one");
        Require(SameReturn(mscharged::platform::ReadGameReturn(mscharged::platform::WriteGameReturn(Back()))),
                "A game's way back changed in writing");
        for (const char* broken : {"", "{", "[]", "{\"arguments\":5}", "null"})
            Require(!mscharged::platform::ReadGameReturn(broken), "Read a broken way back");
        const auto kept = mscharged::platform::ReadKeptGame(
            mscharged::platform::WriteKeptGame({12345, 3, "00ffaa", "recharged://watch/1?ticket=\"x\""}));
        Require(kept && kept->match == 12345 && kept->game == 3 && kept->ticket == "00ffaa"
                    && kept->next_link == "recharged://watch/1?ticket=\"x\"", "A kept game changed in writing");
        int status = 0;

        const auto directory = std::filesystem::temp_directory_path()
            / ("recharged-reopen-test-" + std::to_string(getpid()));
        std::filesystem::remove_all(directory);
        std::filesystem::create_directories(directory);
        const pid_t pid = fork();
        Require(pid >= 0, "fork failed");
        if (pid == 0) Game(directory, path.data());
        Require(waitpid(pid, &status, 0) == pid, "waitpid failed");
        Require(WIFEXITED(status) && WEXITSTATUS(status) == 0, "The reopened program did not pass its checks");
        const auto game = Read(directory / "recharged.previous.log");
        const auto launcher = Read(directory / "recharged.log");
        Require(game.find("game output") != std::string::npos
            && game.find("=== Session ended: closed, reopening the launcher ===") != std::string::npos,
            "The game's log lacks its output or closing line");
        Require(launcher.find("reopened output") != std::string::npos && launcher.find("--reopened") != std::string::npos
            && launcher.find("game output") == std::string::npos,
            "The reopened program's log lacks its output or arguments");
        std::filesystem::remove_all(directory);
        std::puts("Launcher reopen passed");
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
