#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace mscharged::platform::wii_disc
{
// SHA-1 (FIPS 180-4): the hashes WIA and RVZ keep of their own headers, and
// those a Wii partition keeps of its data.
std::array<std::uint8_t, 20> Sha1(const std::uint8_t* data, std::size_t size);
} // namespace mscharged::platform::wii_disc
