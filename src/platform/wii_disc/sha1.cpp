#include "sha1.h"

#include <cstring>

namespace mscharged::platform::wii_disc
{
namespace
{
std::uint32_t Read32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | p[3];
}
} // namespace

std::array<std::uint8_t, 20> Sha1(const std::uint8_t* data, std::size_t size)
{
    std::uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    const auto rotate = [](std::uint32_t value, int bits) { return value << bits | value >> (32 - bits); };
    const auto block = [&](const std::uint8_t* p) {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) w[i] = Read32(p + 4 * i);
        for (int i = 16; i < 80; ++i) w[i] = rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i)
        {
            const std::uint32_t f = i < 20 ? (b & c) | (~b & d)
                : i < 40                   ? b ^ c ^ d
                : i < 60                   ? (b & c) | (b & d) | (c & d)
                                           : b ^ c ^ d;
            const std::uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
            const std::uint32_t t = rotate(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotate(b, 30);
            b = a;
            a = t;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    };
    std::size_t done = 0;
    for (; size - done >= 64; done += 64) block(data + done);
    std::uint8_t tail[128] = {};
    std::memcpy(tail, data + done, size - done);
    tail[size - done] = 0x80;
    const std::size_t padded = size - done < 56 ? 64 : 128;
    const std::uint64_t bits = std::uint64_t(size) * 8;
    for (int i = 0; i < 8; ++i) tail[padded - 1 - i] = std::uint8_t(bits >> (8 * i));
    block(tail);
    if (padded == 128) block(tail + 64);
    std::array<std::uint8_t, 20> digest;
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 4; ++j) digest[4 * i + j] = std::uint8_t(h[i] >> (24 - 8 * j));
    return digest;
}
} // namespace mscharged::platform::wii_disc
