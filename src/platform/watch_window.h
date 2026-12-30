#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct SDL_Process;

// A live match watched from the running game (WATCH LIVE): this program once
// more, as a spectator in a window of its own (--replay with the match's watch
// ticket). One game program plays one match, so the two run side by side; the
// second takes the keyboard and the mouse, and this one passes it what the
// players' controllers press.
namespace mscharged::platform
{
// This program's file; empty when the system does not tell.
std::filesystem::path ThisProgram();

// What the first game tells the second, one word a line.
enum WatchControl : unsigned
{
    kWatchControlLeft = 1,
    kWatchControlRight = 2,
    kWatchControlChoose = 4, // A
    kWatchControlBack = 8,   // B pressed
    kWatchControlHeld = 16,  // B held for a second
    kWatchControlQuit = 32,  // the player's own match begins
};
std::string WatchControlLines(unsigned controls);
unsigned ParseWatchControl(std::string_view line);

// The first game's side. Use it on one thread.
class WatchWindow
{
public:
    WatchWindow() = default;
    // The second game plays on when this one ends.
    ~WatchWindow();
    WatchWindow(const WatchWindow&) = delete;
    WatchWindow& operator=(const WatchWindow&) = delete;

    // Starts `program` with `arguments`; false with `error` when it does not
    // start, or one still runs. `ticket` (the watch ticket, a temporary file)
    // is removed once it has ended. `environment`: variables it gets beside
    // this program's own.
    using Environment = std::vector<std::pair<std::string, std::string>>;
    bool Open(const std::filesystem::path& program, const std::vector<std::string>& arguments,
              std::filesystem::path ticket, std::string& error, Environment environment = {});
    bool Running() const { return process_ != nullptr; }
    void Send(unsigned controls);
    // Whether it has ended since the last call: its exit code, once. One that
    // ended with kWatchAgainExit starts again instead, for the match's next game.
    std::optional<int> Ended();
    // Ended by force (it did not close when told to).
    void Kill();

private:
    bool Start(std::string& error);
    void Forget();
    SDL_Process* process_ = nullptr;
    std::vector<std::string> arguments_; // the program first
    Environment environment_;
    std::filesystem::path ticket_;
};

// The second game's exit code when it wants to be started again: the match it
// showed goes on with its next game.
inline constexpr int kWatchAgainExit = 75;
// Or with another match, which needs another image or comes from the server
// whole: its file waits for the first game (TakeFromWindow, open_here.h).
inline constexpr int kWatchOtherExit = 76;

// The variable the launcher sets for a match it opens in a window of its own
// ([replays] new_window): that window leaves the game folder to the game Play
// starts, and watches from a folder of its own (platform/game_folder_lock.h).
inline constexpr const char* kWatchBesideVariable = "RECHARGED_WATCH_BESIDE";

// The second game's side: whether it was opened by WatchWindow, and what the
// first one told since the last call. A thread reads the standard input until
// the first game ends.
bool OpenedAsWatchWindow();
void StartWatchControls();
unsigned TakeWatchControls();
// Whether the first game still runs (it starts this one again).
bool WatchOpenerRuns();
} // namespace mscharged::platform
