#include "platform/launcher_reopen.h"
#include "platform/path.h"
#include "platform/session_log.h"
#include "platform/watch_window.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#endif

namespace mscharged::platform
{
void SetEnvironment(const char* name, const std::string& value)
{
#ifdef _WIN32
    SetEnvironmentVariableW(PathFromUtf8(name).c_str(), value.empty() ? nullptr : PathFromUtf8(value).c_str());
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

std::string TakeEnvironment(const char* name)
{
    std::string value;
#ifdef _WIN32
    const std::wstring wide = PathFromUtf8(name).wstring();
    const DWORD size = GetEnvironmentVariableW(wide.c_str(), nullptr, 0);
    if (!size) return value;
    std::wstring text(size, L'\0');
    text.resize(GetEnvironmentVariableW(wide.c_str(), text.data(), size));
    value = PathUtf8(text);
#else
    if (const char* text = std::getenv(name)) value = text;
#endif
    SetEnvironment(name, {});
    return value;
}

namespace
{
std::filesystem::path g_program;
std::vector<std::string> g_arguments;
bool g_reopen = false; // the launcher opens again when the game closes
// ReopenWithNotice's text, for the launcher it opens (an environment variable,
// as the set a game was started for), and that a closed one started this one.
constexpr const char* kNoticeVariable = "RECHARGED_LAUNCHER_NOTICE";
constexpr const char* kReopenedVariable = "RECHARGED_REOPENED";
#ifdef _WIN32
// The arguments changed (ReopenWithReplay, ReopenWithNotice): the command line
// is built from them instead of this run's.
bool g_command_line = false;
#endif

#ifndef _WIN32
// The game's devices, sockets and files must not stay open in the launcher:
// every descriptor above stderr closes on exec. /dev/fd lists them on Linux
// (through /proc/self/fd) and on macOS.
void CloseDescriptorsOnExec()
{
    DIR* directory = opendir("/dev/fd");
    if (!directory) return;
    const int own = dirfd(directory);
    while (const dirent* entry = readdir(directory))
    {
        char* end = nullptr;
        const long fd = std::strtol(entry->d_name, &end, 10);
        if (end == entry->d_name || *end != '\0' || fd <= 2 || fd == own) continue;
        const int flags = fcntl(int(fd), F_GETFD);
        if (flags >= 0) fcntl(int(fd), F_SETFD, flags | FD_CLOEXEC);
    }
    closedir(directory);
}
#endif
} // namespace

void ArmLauncherReopen(const std::filesystem::path& program, int argc, char** argv, bool on)
{
    g_program = program;
    g_arguments.assign(argv, argv + argc);
    g_reopen = on;
}

void ArmLauncherReopen(const std::vector<std::string>& arguments, bool on)
{
    g_program = ThisProgram();
    g_arguments = arguments;
#ifdef _WIN32
    g_command_line = true;
#endif
    g_reopen = on && !g_program.empty();
}

bool LauncherReopenKnown() { return !g_program.empty(); }

void SetLauncherReopen(bool on) { g_reopen = on && !g_program.empty(); }

bool LauncherReopenOn() { return g_reopen; }

namespace
{
// The program without this run's arguments, but for the game image it was
// given: RecompLauncher's players have theirs only in --disc, not in the
// settings. With --launcher, as --disc alone starts the game.
void ReopenPlain()
{
    std::string image;
    for (std::size_t n = 1; n < g_arguments.size(); ++n)
    {
        const std::string& argument = g_arguments[n];
        if (argument == "--disc" || argument == "--disk")
        {
            if (n + 1 < g_arguments.size()) image = g_arguments[++n];
        }
        else if (argument.rfind("--disc=", 0) == 0 || argument.rfind("--disk=", 0) == 0) image = argument.substr(7);
    }
    g_arguments = {g_arguments.empty() ? PathUtf8(g_program) : g_arguments.front()};
    if (!image.empty()) g_arguments.insert(g_arguments.end(), {"--launcher", "--disc", image});
#ifdef _WIN32
    g_command_line = true;
#endif
    g_reopen = true;
}
} // namespace

void ReopenWithReplay(const std::filesystem::path& replay)
{
    if (g_program.empty()) return;
    ReopenPlain();
    g_arguments.push_back(PathUtf8(replay));
}

std::vector<std::string> LauncherReopenArguments() { return g_program.empty() ? std::vector<std::string>{} : g_arguments; }

void ReopenAs(const std::vector<std::string>& arguments)
{
    if (g_program.empty()) g_program = ThisProgram();
    if (g_program.empty()) return;
    g_arguments = {PathUtf8(g_program)};
    g_arguments.insert(g_arguments.end(), arguments.begin(), arguments.end());
#ifdef _WIN32
    g_command_line = true;
#endif
    g_reopen = true;
}

bool Reopened()
{
    static const bool reopened = !TakeEnvironment(kReopenedVariable).empty();
    return reopened;
}

void ReopenWithNotice(const std::string& notice)
{
    if (g_program.empty()) return;
    ReopenPlain();
    SetEnvironment(kNoticeVariable, notice);
}

std::string TakeLauncherNotice() { return TakeEnvironment(kNoticeVariable); }

bool ReopenLauncher(const char* reason)
{
    if (g_program.empty() || !g_reopen) return false;
    std::error_code error;
    if (!std::filesystem::is_regular_file(g_program, error))
    {
        SessionLogLine("Cannot reopen the launcher: " + PathUtf8(g_program) + " is missing");
        return false;
    }
    EndSessionLog(reason);
    SetEnvironment(kReopenedVariable, "1");
#ifdef _WIN32
    std::wstring command = GetCommandLineW();
    if (g_command_line)
    {
        // Each argument quoted (the paths may hold spaces; none ends in a backslash).
        command.clear();
        for (const auto& argument : g_arguments)
        {
            if (!command.empty()) command += L' ';
            command += L'"' + PathFromUtf8(argument).wstring() + L'"';
        }
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(g_program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                        &process))
    {
        std::fprintf(stderr, "Cannot reopen the launcher: %s\n",
                     std::system_category().message(int(GetLastError())).c_str());
        return true;
    }
    // This process has the user's last input (the game window closing):
    // Windows lets only it hand the foreground on, so the launcher can come
    // to the front instead of opening behind other windows.
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
#else
    std::vector<char*> arguments;
    for (auto& argument : g_arguments) arguments.push_back(argument.data());
    arguments.push_back(nullptr);
    std::fflush(nullptr);
    CloseDescriptorsOnExec();
    // The game's threads may block signals; the launcher must still get Steam's SIGTERM.
    sigset_t none;
    sigemptyset(&none);
    pthread_sigmask(SIG_SETMASK, &none, nullptr);
    execv(g_program.c_str(), arguments.data());
    std::fprintf(stderr, "Cannot reopen the launcher: %s\n", std::strerror(errno));
#endif
    return true;
}
} // namespace mscharged::platform
