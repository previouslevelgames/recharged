#pragma once

#include <imgui.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace mscharged::runtime
{
// The captains' and sidekicks' heads from the player's own disc, for the pages
// that list matches (WATCH LIVE, REPLAYS). On the host loop's thread; the disc
// is read on one of its own.
class TeamPictures
{
public:
    using Log = std::function<void(const std::string& line)>;

    TeamPictures(std::filesystem::path disc, Log log);
    ~TeamPictures();
    TeamPictures(const TeamPictures&) = delete;
    TeamPictures& operator=(const TeamPictures&) = delete;

    // Reads them, the first time.
    void Read();
    bool Ready() const { return bundles_->ready; }
    // 0 until they are read, and for one the disc does not have.
    ImTextureID Captain(int team) { return Picture(team, -1); }
    ImTextureID Sidekick(int team, int sidekick) { return Picture(team, sidekick); }

private:
    struct Bundles
    {
        std::atomic<bool> ready{false};
        std::array<std::vector<std::uint8_t>, 12> heads; // the captains', by team
        std::vector<std::uint8_t> sidekicks;             // their bundle
    };
    ImTextureID Picture(int team, int sidekick); // sidekick -1: the captain

    const std::filesystem::path disc_;
    const Log log_;
    const std::shared_ptr<Bundles> bundles_ = std::make_shared<Bundles>();
    std::thread reader_;
    std::map<std::pair<int, int>, ImTextureID> textures_; // made when first drawn
};
} // namespace mscharged::runtime
