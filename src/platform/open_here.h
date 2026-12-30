#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

// A Watch link, a watch ticket or a replay file opened while Recharged runs:
// the program the system starts for it hands it to the one that is open
// (unless replays.new_window says otherwise) and ends. They meet in a folder
// of the data folder: whoever would take one holds a lock there, whoever has
// one leaves its path there until it is taken. No sockets, so no firewall asks.
namespace mscharged::platform
{
// The open program's side.
class OpenHere
{
public:
    // Who takes one first when several are open: a window that shows a match
    // already, then the launcher, then a game at its menus.
    enum class Order
    {
        Watching,
        Launcher,
        Game,
    };
    OpenHere(const std::filesystem::path& data_folder, Order order);
    ~OpenHere();
    OpenHere(const OpenHere&) = delete;
    OpenHere& operator=(const OpenHere&) = delete;

    // Whether it would take one now (a game in a match does not). Off at first.
    void Accept(bool on);
    // The replay or ticket handed over, once. Cheap: call it every frame.
    std::optional<std::filesystem::path> Take();

    struct Lock; // (HandOver's too)

private:
    const std::filesystem::path folder_;
    const Order order_;
    std::unique_ptr<Lock> lock_; // while it accepts
    std::int64_t tried_ = 0;     // to accept: milliseconds
    std::int64_t looked_ = 0;
    std::int64_t seen_ = 0;      // since when one waits there
};

// The other side, without waiting: `file` offered to the open programs.
class Offer
{
public:
    // False when none is open that would take it.
    bool Make(const std::filesystem::path& data_folder, const std::filesystem::path& file);
    // Whether one took it; nothing while it may still. After `wait_ms` it is
    // withdrawn: no.
    std::optional<bool> Answer(int wait_ms);

private:
    std::filesystem::path request_;
    std::int64_t made_ = 0; // milliseconds
};
// The same, waiting for the answer.
bool HandOver(const std::filesystem::path& data_folder, const std::filesystem::path& file, int wait_ms = 3000);

// A watch window (watch_window.h) that ends to be opened again with another
// match (kWatchOtherExit): its file, for the program that opened the window.
bool LeaveForOpener(const std::filesystem::path& data_folder, const std::filesystem::path& file);
std::optional<std::filesystem::path> TakeFromWindow(const std::filesystem::path& data_folder);
} // namespace mscharged::platform
