#pragma once

#include <cstddef>
#include <cstdint>

namespace mscharged::platform
{
// BC7, which every graphics processor reads: 16 bytes for 4x4 pixels, a
// quarter of their uncompressed size.
constexpr std::size_t Bc7Size(std::uint32_t width, std::uint32_t height)
{
    return (std::size_t(width) + 3) / 4 * ((std::size_t(height) + 3) / 4) * 16;
}

// Compresses `width` x `height` pixels of 8-bit RGBA (as they are: not
// premultiplied, no colour space) into Bc7Size bytes. Fast enough to run while
// an image loads, for images that are not compressed in their file. Blocks of
// one colour stay exact. An image that ends inside a block (a small mip level)
// repeats its last pixels there. Up to `threads` threads work on a large image
// (the calling one among them); they make the same blocks.
void CompressBc7(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height, std::uint8_t* blocks,
    unsigned threads = 1);
}
