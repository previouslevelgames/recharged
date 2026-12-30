#include "platform/achievement_memory.h"

#include <algorithm>

namespace mscharged::platform
{
namespace
{
// RetroAchievements numbers the Wii's memory without the top bits: 0x00000000
// is 0x80000000 (MEM1), 0x10000000 is 0x90000000 (MEM2).
constexpr std::uint32_t kAddressBits = 0x1FFFFFFF;
}

bool AchievementMemory::Take(const ChargedAchievementValues& values)
{
    bool changed = false;
    const unsigned count = std::min<unsigned>(values.count, ChargedAchievementValues::kMost);
    for (unsigned n = 0; n < count; ++n) {
        const ChargedAchievementValue& value = values.values[n];
        if (value.size != 1 && value.size != 2 && value.size != 4) continue;
        for (unsigned byte = 0; byte < value.size; ++byte) {
            const std::uint32_t address = (value.address + byte) & kAddressBits;
            const auto bits = std::uint8_t(value.value >> (8 * (value.size - 1 - byte)));
            Page& page = pages_[address >> 8];
            const unsigned at = address & 0xFF;
            changed |= !page.there[at] || page.bytes[at] != bits;
            page.bytes[at] = bits;
            page.there.set(at);
        }
    }
    return changed;
}

std::uint32_t AchievementMemory::Read(std::uint32_t address, std::uint8_t* data, std::uint32_t size) const
{
    for (std::uint32_t byte = 0; byte < size; ++byte) {
        const std::uint32_t at = (address + byte) & kAddressBits;
        const auto page = pages_.find(at >> 8);
        if (page == pages_.end() || !page->second.there[at & 0xFF]) return 0;
        data[byte] = page->second.bytes[at & 0xFF];
    }
    return size;
}
}
