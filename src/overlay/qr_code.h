#pragma once

#include <optional>
#include <string_view>
#include <vector>

// A QR code (ISO/IEC 18004) of a short text, for a link the player opens on
// their phone: bytes, error correction level M, versions 1 to 10.
namespace mscharged::overlay
{
struct QrCode
{
    int size = 0;           // modules to each side, without the quiet zone (4 modules)
    std::vector<bool> dark; // row by row
    bool Dark(int x, int y) const { return dark[std::size_t(y) * std::size_t(size) + std::size_t(x)]; }
};

// The code of `text`; nullopt for one of more than 213 bytes.
std::optional<QrCode> EncodeQr(std::string_view text);
} // namespace mscharged::overlay
