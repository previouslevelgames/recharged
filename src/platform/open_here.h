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
    std::int64_t looked_ = 0;    // milliseconds
    std::int64_t seen_ = 0;      // since when one waits there
};

// The other side: whether an open program took `file`. At once false when none
// is open that would; waits at most `wait_ms` for one that says it would.
bool HandOver(const std::filesystem::path& data_folder, const std::filesystem::path& file, int wait_ms = 3000);
} // namespace mscharged::platform
