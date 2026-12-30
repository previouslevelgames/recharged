#pragma once

#include "platform/achievement_values.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <unordered_map>

namespace mscharged::platform
{
// The stand-in for the Wii's memory that RetroAchievements' conditions read:
// only the places the game hands over (achievement_values.h) are there, in
// the console's byte order. A place that is missing reads as none, so that
// an achievement that needs it counts as unsupported instead of being judged
// by a made-up zero.
class AchievementMemory
{
public:
    // Puts `values` in; true when a byte changed.
    bool Take(const ChargedAchievementValues& values);
    // `size` bytes from `address`, the console's (0x80C6079C) or as
    // RetroAchievements writes it (0x00C6079C); the bytes read: all or 0.
    std::uint32_t Read(std::uint32_t address, std::uint8_t* data, std::uint32_t size) const;
    bool Empty() const { return pages_.empty(); }

private:
    struct Page
    {
        std::array<std::uint8_t, 256> bytes{};
        std::bitset<256> there;
    };
    std::unordered_map<std::uint32_t, Page> pages_;
};
}
