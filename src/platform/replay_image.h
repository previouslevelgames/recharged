#pragma once

#include "platform/disc.h"

#include <filesystem>
#include <string>
#include <vector>

// Which game image a replay plays on, for the game's REPLAYS (the launcher
// looks through its own library the same way).
namespace mscharged::platform
{
struct ReplayImage
{
    std::filesystem::path path;
    DiscInfo info;
};

// The best of `images` for this replay, the first of equals: its own release
// and revision, then one that runs the same game code, then any whose game
// runs the rules its network match played by (ReplayPlaysOn). None: empty.
std::filesystem::path BestReplayImage(const std::vector<ReplayImage>& images, const std::string& game_id,
                                      int revision, std::uint32_t network_rules);
} // namespace mscharged::platform
