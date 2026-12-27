#pragma once

#include <filesystem>
#include <string>

namespace mscharged::platform
{
// [launcher] reopen_after_game: when a game started from the launcher closes
// normally, the launcher opens again, with this run's arguments.
// `on` false keeps the launcher's path for SetLauncherReopen without
// opening it (the game's Settings switch it while it runs).
void ArmLauncherReopen(const std::filesystem::path& program, int argc, char** argv, bool on = true);
// Whether the game knows the launcher to open again (started from it), and
// switching it on or off for when the game closes.
bool LauncherReopenKnown();
void SetLauncherReopen(bool on);
bool LauncherReopenOn();

// A live match being watched goes on with its next game: when the game
// closes, this program starts again with `replay` (the watch ticket) alone, as
// opening the file would, whatever its own arguments were (a link the system
// handed the launcher, macOS). Only the game image of --disc stays.
void ReopenWithReplay(const std::filesystem::path& replay);

// The game cannot show the replay or live match it was started for: the
// launcher opens again and says `notice` (TakeLauncherNotice), whatever
// reopen_after_game says. It starts without this run's arguments, which may
// ask for the same replay again; the game image of --disc stays.
void ReopenWithNotice(const std::string& notice);
// What ReopenWithNotice left for this launcher, once; else empty.
std::string TakeLauncherNotice();

// Call where the game closes normally, in place of the session's last log
// line. Nothing armed (or the program is gone): returns false, and the caller
// ends its log as usual. Armed: ends the session log with `reason` and starts
// the launcher. Linux and macOS replace this process, which keeps its ID
// (Steam still sees its game), and return only when that fails; Windows starts
// a new process and returns, and the caller then ends this one.
bool ReopenLauncher(const char* reason);
}
