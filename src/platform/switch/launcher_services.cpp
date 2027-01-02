// The Switch program has no launcher, no log window and no second window (on PC
// these are launcher_reopen.cpp, log_window.cpp and watch_window.cpp, which
// start desktop processes).
#include "platform/launcher_reopen.h"
#include "platform/log_window.h"
#include "platform/watch_window.h"

#include <cstdlib>

namespace mscharged::platform
{
// Nothing is ever armed: the game ends its session log itself.
void ArmLauncherReopen(const std::filesystem::path&, int, char**, bool) {}
void ArmLauncherReopen(const std::vector<std::string>&, bool) {}
bool LauncherReopenKnown() { return false; }
void SetLauncherReopen(bool) {}
bool LauncherReopenOn() { return false; }
void ReopenWithReplay(const std::filesystem::path&) {}
void ReopenAs(const std::vector<std::string>&) {}
std::vector<std::string> LauncherReopenArguments() { return {}; }
bool Reopened() { return false; }
void ReopenWithNotice(const std::string&) {}
std::string TakeLauncherNotice() { return {}; }
bool ReopenLauncher(const char*)
{
    return false;
}

// The log stays in logs/recharged.log on the SD card.
void SetLogWindow(bool) {}

// This program's own environment.
void SetEnvironment(const char* name, const std::string& value)
{
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
}
std::string TakeEnvironment(const char* name)
{
    const char* value = std::getenv(name);
    const std::string text = value ? value : "";
    if (value) unsetenv(name);
    return text;
}

// A match is never watched in a second window: one program runs at a time.
std::filesystem::path ThisProgram() { return {}; }
std::string WatchControlLines(unsigned) { return {}; }
unsigned ParseWatchControl(std::string_view) { return 0; }
WatchWindow::~WatchWindow() = default;
bool WatchWindow::Open(const std::filesystem::path&, const std::vector<std::string>&, std::filesystem::path,
                       std::string& error, Environment)
{
    error = "the Switch runs one program at a time";
    return false;
}
void WatchWindow::Send(unsigned) {}
std::optional<int> WatchWindow::Ended() { return std::nullopt; }
void WatchWindow::Kill() {}
bool OpenedAsWatchWindow() { return false; }
void StartWatchControls() {}
unsigned TakeWatchControls() { return 0; }
bool WatchOpenerRuns() { return false; }
} // namespace mscharged::platform
