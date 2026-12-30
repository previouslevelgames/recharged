#include "platform/watch_window.h"
#include "platform/path.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <climits>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace mscharged::platform
{
namespace
{
constexpr const char* kOpenedVariable = "RECHARGED_WATCH_WINDOW";
constexpr std::pair<unsigned, std::string_view> kControls[] = {
    {kWatchControlLeft, "left"}, {kWatchControlRight, "right"}, {kWatchControlChoose, "choose"},
    {kWatchControlBack, "back"}, {kWatchControlHeld, "held"},   {kWatchControlQuit, "quit"},
};
std::atomic<unsigned> g_controls{0};
std::atomic<bool> g_opener{false};

// Some of the standard input; 0 at its end.
std::size_t ReadInput(char* to, std::size_t size)
{
#ifdef _WIN32
    DWORD read = 0;
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (!input || input == INVALID_HANDLE_VALUE || !ReadFile(input, to, DWORD(size), &read, nullptr)) return 0;
    return read;
#else
    const ssize_t read = ::read(STDIN_FILENO, to, size);
    return read > 0 ? std::size_t(read) : 0;
#endif
}
} // namespace

std::filesystem::path ThisProgram()
{
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (size == 0 || size >= path.size()) return {};
    path.resize(size);
    return path;
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string path(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
    return PathFromUtf8(path.c_str());
#else
    std::error_code error;
    auto path = std::filesystem::read_symlink("/proc/self/exe", error);
    return error ? std::filesystem::path() : path;
#endif
}

std::string WatchControlLines(unsigned controls)
{
    std::string lines;
    for (const auto& [bit, word] : kControls)
        if (controls & bit) lines += std::string(word) + "\n";
    return lines;
}

unsigned ParseWatchControl(std::string_view line)
{
    for (const auto& [bit, word] : kControls)
        if (line == word) return bit;
    return 0;
}

WatchWindow::~WatchWindow()
{
    if (process_) SDL_DestroyProcess(process_);
}

bool WatchWindow::Open(const std::filesystem::path& program, const std::vector<std::string>& arguments,
                       std::filesystem::path ticket, std::string& error, Environment environment)
{
    if (process_)
    {
        error = "a match is being watched already";
        return false;
    }
    arguments_ = {PathUtf8(program)};
    arguments_.insert(arguments_.end(), arguments.begin(), arguments.end());
    environment_ = std::move(environment);
    if (!Start(error)) return false;
    ticket_ = std::move(ticket);
    return true;
}

bool WatchWindow::Start(std::string& error)
{
    std::vector<const char*> argv;
    for (const auto& argument : arguments_) argv.push_back(argument.c_str());
    argv.push_back(nullptr);
    // Its output goes nowhere (it keeps a log of its own): this program's own
    // output ends in a pipe of the session log, which ends with it.
    SDL_Environment* environment = SDL_CreateEnvironment(true);
    const SDL_PropertiesID properties = SDL_CreateProperties();
    if (environment && properties)
    {
        SDL_SetEnvironmentVariable(environment, kOpenedVariable, "1", true);
        for (const auto& [name, value] : environment_)
            SDL_SetEnvironmentVariable(environment, name.c_str(), value.c_str(), true);
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
        process_ = SDL_CreateProcessWithProperties(properties);
    }
    if (!process_) error = SDL_GetError();
    if (properties) SDL_DestroyProperties(properties);
    if (environment) SDL_DestroyEnvironment(environment);
    if (!process_) return false;
#ifdef _WIN32
    // Its window may come to the front, as this program has it.
    AllowSetForegroundWindow(
        DWORD(SDL_GetNumberProperty(SDL_GetProcessProperties(process_), SDL_PROP_PROCESS_PID_NUMBER, 0)));
#endif
    return true;
}

void WatchWindow::Send(unsigned controls)
{
    if (!process_ || !controls) return;
    const std::string lines = WatchControlLines(controls);
    if (SDL_IOStream* input = SDL_GetProcessInput(process_))
    {
        SDL_WriteIO(input, lines.data(), lines.size());
        SDL_FlushIO(input);
    }
}

std::optional<int> WatchWindow::Ended()
{
    int code = 0;
    if (!process_ || !SDL_WaitProcess(process_, false, &code)) return std::nullopt;
    if (code == kWatchAgainExit)
    {
        SDL_DestroyProcess(process_);
        process_ = nullptr;
        std::string error;
        if (Start(error)) return std::nullopt;
    }
    Forget();
    return code;
}

void WatchWindow::Kill()
{
    if (process_) SDL_KillProcess(process_, true);
}

void WatchWindow::Forget()
{
    if (process_) SDL_DestroyProcess(process_);
    process_ = nullptr;
    std::error_code ignored;
    if (!ticket_.empty()) std::filesystem::remove(ticket_, ignored);
    ticket_.clear();
}

bool OpenedAsWatchWindow()
{
    const char* opened = std::getenv(kOpenedVariable);
    return opened && *opened;
}

void StartWatchControls()
{
    g_opener = true;
    std::thread([] {
        std::string line;
        char some[64];
        while (const std::size_t size = ReadInput(some, sizeof some))
            for (std::size_t n = 0; n < size; ++n)
            {
                if (some[n] != '\n')
                {
                    if (line.size() < 32) line += some[n];
                    continue;
                }
                g_controls.fetch_or(ParseWatchControl(line));
                line.clear();
            }
        g_opener = false;
    }).detach();
}

unsigned TakeWatchControls() { return g_controls.exchange(0); }

bool WatchOpenerRuns() { return g_opener; }
} // namespace mscharged::platform
