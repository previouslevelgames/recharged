#pragma once

#include "launcher/live_games.h"
#include "ui/rui_pages.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace mscharged::runtime
{
// The games being played online now, for the main menu's WATCH LIVE button and
// its page (issue #210): the server's list as the launcher's Live page asks it,
// and the captains' and sidekicks' heads from the player's own disc. On the
// host loop's thread.
class LivePage
{
public:
    using Log = std::function<void(const std::string& line)>;
    using Image = std::function<ImTextureID(const std::string& key)>;

    // `server`: online.server. RECHARGED_CAPTURE_LIVE=<file> shows the list in
    // the file (an answer of the server) instead of asking (development).
    LivePage(const std::string& server, std::filesystem::path disc, Log log);
    ~LivePage();
    LivePage(const LivePage&) = delete;
    LivePage& operator=(const LivePage&) = delete;

    // How often the server is asked: often while the page or its question
    // shows, now and then on the main menu, else not at all.
    void Show(bool page, bool main_menu);
    // Games to watch now, as far as is known.
    int Playing() const;
    // The page's rows, or why there are none.
    void Fill(ui::LiveModel& model, const Image& image);
    // The game of a row's key, in the last answer.
    std::optional<launcher::LiveGame> Find(const std::string& key) const;

private:
    struct Pictures
    {
        std::atomic<bool> ready{false};
        std::array<std::vector<std::uint8_t>, 12> heads; // the captains', by team
        std::vector<std::uint8_t> sidekicks;             // their bundle
    };
    void ReadPictures();
    ImTextureID Picture(int team, int sidekick); // sidekick -1: the captain
    ui::List::LiveSide Side(const launcher::LiveSide& side, const Image& image);

    const std::filesystem::path disc_;
    const Log log_;
    std::unique_ptr<launcher::LiveGames> games_;
    launcher::LiveGames::State state_;
    const std::shared_ptr<Pictures> pictures_ = std::make_shared<Pictures>();
    std::thread reader_;
    std::map<std::pair<int, int>, ImTextureID> textures_; // made when first drawn
};

// The players' controllers while another window (the match they watch) has the
// keyboard: what they press for it, as platform::WatchControl bits.
class WatchPads
{
public:
    unsigned Take(std::chrono::steady_clock::time_point now);

private:
    unsigned down_ = 0;
    std::chrono::steady_clock::time_point back_{};
    bool held_ = false;
};
} // namespace mscharged::runtime
