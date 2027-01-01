// The BC7 encoder for the texture packs' images, checked with a decoder of its own (written from the format's
// description) for the modes it uses.
#include "platform/bc7_encoder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
int gFailures = 0;
void Check(bool ok, const char* what)
{
    if (ok) return;
    ++gFailures;
    std::fprintf(stderr, "FAILED: %s\n", what);
}

using Block = std::array<std::uint8_t, 64>;

struct Bits
{
    const std::uint8_t* block;
    int at = 0;
    int Take(int count)
    {
        int value = 0;
        for (int i = 0; i < count; ++i, ++at) value |= (block[at >> 3] >> (at & 7) & 1) << i;
        return value;
    }
};

// Each way to split a block: '1' for the second part's pixels, row by row.
constexpr std::uint16_t kSplits[64] = {
    0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8, 0xFF00,
    0xFFF0, 0xF000, 0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE, 0x088C, 0x3110, 0x6666, 0x366C,
    0x17E8, 0x0FF0, 0x718E, 0x399C, 0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696, 0xA55A, 0x73CE, 0x13C8,
    0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660, 0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6, 0x639C,
    0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};
constexpr std::uint8_t kAnchors[64] = {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8,
    8, 15, 2, 8, 2, 2, 8, 8, 2, 2, 15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6, 6, 2, 6, 8, 15, 15, 2, 2, 15,
    15, 15, 15, 15, 2, 2, 15};
constexpr int kWeights2[] = {0, 21, 43, 64};
constexpr int kWeights3[] = {0, 9, 18, 27, 37, 46, 55, 64};
constexpr int kWeights4[] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

int Mix(int from, int to, int weight) { return ((64 - weight) * from + weight * to + 32) >> 6; }

// The block's pixels and its mode, or -1.
int Decode(const std::uint8_t* block, Block& out)
{
    Bits bits{block};
    int mode = 0;
    while (mode < 8 && !bits.Take(1)) ++mode;
    int ends[4][4]{}, low[4]{};
    if (mode == 5)
    {
        if (bits.Take(2)) return -1; // swapped channels: not used
        for (int c = 0; c < 4; ++c)
            for (int end = 0; end < 2; ++end)
            {
                const int value = bits.Take(c == 3 ? 8 : 7);
                ends[end][c] = c == 3 ? value : value << 1 | value >> 6;
            }
        for (int i = 0; i < 16; ++i)
        {
            const int weight = kWeights2[bits.Take(i ? 2 : 1)];
            for (int c = 0; c < 3; ++c) out[i * 4 + c] = std::uint8_t(Mix(ends[0][c], ends[1][c], weight));
        }
        for (int i = 0; i < 16; ++i)
            out[i * 4 + 3] = std::uint8_t(Mix(ends[0][3], ends[1][3], kWeights2[bits.Take(i ? 2 : 1)]));
        return bits.at == 128 ? mode : -1;
    }
    if (mode != 1 && mode != 6 && mode != 7) return -1;
    const int parts = mode == 6 ? 1 : 2, channels = mode == 1 ? 3 : 4, depth = mode == 1 ? 6 : mode == 6 ? 7 : 5;
    const int step_bits = mode == 1 ? 3 : mode == 6 ? 4 : 2;
    const int* weights = mode == 1 ? kWeights3 : mode == 6 ? kWeights4 : kWeights2;
    const int split = parts == 2 ? bits.Take(6) : 0;
    for (int c = 0; c < channels; ++c)
        for (int end = 0; end < parts * 2; ++end) ends[end][c] = bits.Take(depth);
    for (int end = 0; end < parts * 2; ++end)
    {
        if (mode == 1 && end % 2)
            low[end] = low[end - 1];
        else
            low[end] = bits.Take(1);
        for (int c = 0; c < channels; ++c)
        {
            const int value = ends[end][c] << 1 | low[end];
            ends[end][c] = value << (7 - depth) | value >> (2 * depth - 6);
        }
    }
    for (int i = 0; i < 16; ++i)
    {
        const int part = parts == 2 ? kSplits[split] >> i & 1 : 0;
        const bool anchor = i == 0 || (parts == 2 && i == kAnchors[split]);
        const int weight = weights[bits.Take(anchor ? step_bits - 1 : step_bits)];
        for (int c = 0; c < 4; ++c)
            out[i * 4 + c] =
                c < channels ? std::uint8_t(Mix(ends[part * 2][c], ends[part * 2 + 1][c], weight)) : std::uint8_t(255);
    }
    return bits.at == 128 ? mode : -1;
}

// The mean error of a channel, in steps of 255.
double Error(const std::uint8_t* a, const std::uint8_t* b, std::size_t count)
{
    double sum = 0;
    for (std::size_t i = 0; i < count; ++i) sum += double(a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(sum / double(count));
}

int modes[8]{};
double Error(const Block& block)
{
    std::uint8_t made[16];
    Block out;
    mscharged::platform::CompressBc7(block.data(), 4, 4, made);
    const int mode = Decode(made, out);
    if (mode < 0) return 1e9;
    ++modes[mode];
    return Error(block.data(), out.data(), 64);
}

std::uint32_t gSeed = 1;
int Random(int most)
{
    gSeed = gSeed * 1664525u + 1013904223u;
    return int((gSeed >> 8) % std::uint32_t(most + 1));
}

template<class Pixel> Block Make(const Pixel& pixel)
{
    Block block;
    for (int i = 0; i < 16; ++i)
    {
        const std::array<int, 4> rgba = pixel(i % 4, i / 4);
        for (int c = 0; c < 4; ++c) block[i * 4 + c] = std::uint8_t(std::clamp(rgba[c], 0, 255));
    }
    return block;
}

void Blocks()
{
    // One colour is exact, each value of each channel.
    double worst = 0;
    for (int value = 0; value < 256; ++value)
        worst = std::max(worst, Error(Make([&](int, int) { return std::array{value, 255 - value, value * 7 % 256, value * 3 % 256}; })));
    Check(worst == 0, "a block of one colour is exact");

    // A gradient, as in most blocks of a large image: under one step.
    worst = 0;
    for (int n = 0; n < 2000; ++n)
    {
        const std::array from{Random(200), Random(200), Random(200)};
        const int across = Random(16) - 8, down = Random(16) - 8, alpha = n % 2 ? 255 : 64 + Random(100);
        worst = std::max(worst, Error(Make([&](int x, int y) {
            const int off = 30 + (x * across + y * down) / 2;
            return std::array{from[0] + off, from[1] + off, from[2] + off, alpha};
        })));
    }
    Check(worst < 1.2, "a gradient stays within about one step");

    // Edges between two colours in every way a block is split, and of a cut-out; both parts are gradients.
    double edges = 0, cut_outs = 0;
    worst = 0;
    for (int n = 0; n < 64 * 20; ++n)
    {
        const int split = n % 64;
        const std::array a{20 + Random(60), 20 + Random(200), 20 + Random(60)}, b{160 + Random(60), 20 + Random(200), 20 + Random(200)};
        const auto block = [&](bool cut_out) {
            return Make([&](int x, int y) {
                const bool second = kSplits[split] >> (y * 4 + x) & 1;
                const auto& colour = second ? b : a;
                const int off = (x + y) * 2;
                return std::array{colour[0] + off, colour[1] + off, colour[2] + off, cut_out && !second ? 0 : 255};
            });
        };
        const double edge = Error(block(false)), cut_out = Error(block(true));
        edges += edge / (64 * 20);
        cut_outs += cut_out / (64 * 20);
        worst = std::max({worst, edge, cut_out});
    }
    std::printf("edges %.2f, cut-outs %.2f, worst %.2f\n", edges, cut_outs, worst);
    Check(edges < 1.5 && cut_outs < 2.5 && worst < 6.0, "edges and cut-outs keep their colours");

    // Alpha 0 and 255 stay (nearly) so beside each other, and opaque blocks exactly opaque.
    bool clear = true, opaque = true;
    for (int n = 0; n < 2000; ++n)
    {
        Block noise = Make([&](int, int) { return std::array{Random(255), Random(255), Random(255), 255}; }), out;
        std::uint8_t made[16];
        mscharged::platform::CompressBc7(noise.data(), 4, 4, made);
        const int mode = Decode(made, out);
        if (mode >= 0) ++modes[mode];
        for (int i = 0; i < 16; ++i) opaque = opaque && mode >= 0 && out[i * 4 + 3] == 255;
        for (int i = 0; i < 16; ++i)
        {
            noise[i * 4] = noise[i * 4 + 1] = noise[i * 4 + 2] = 90;
            noise[i * 4 + 3] = Random(1) ? 255 : 0;
        }
        mscharged::platform::CompressBc7(noise.data(), 4, 4, made);
        clear = clear && Decode(made, out) >= 0;
        for (int i = 0; i < 16; ++i) clear = clear && std::abs(out[i * 4 + 3] - noise[i * 4 + 3]) <= 1;
    }
    Check(opaque, "opaque blocks stay opaque");
    Check(clear, "clear and opaque pixels stay so beside each other");

    // Any block at all: never a broken one.
    bool valid = true;
    for (int n = 0; n < 20000; ++n)
    {
        const int range = 1 << Random(8);
        const Block noise = Make([&](int, int) {
            return std::array{Random(range - 1), Random(range - 1), 255 - Random(range - 1), n % 3 ? Random(range - 1) : 255};
        });
        valid = valid && Error(noise) < 128;
    }
    Check(valid, "every block decodes, near its colours");
    Check(modes[1] && modes[5] && modes[6] && modes[7], "every mode was used");
}

std::vector<std::uint8_t> Picture(std::uint32_t width, std::uint32_t height)
{
    std::vector<std::uint8_t> rgba(std::size_t(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y)
        for (std::uint32_t x = 0; x < width; ++x)
        {
            auto* pixel = &rgba[(std::size_t(y) * width + x) * 4];
            const bool disc = (x % 64 - 32.0) * (x % 64 - 32.0) + (y % 64 - 32.0) * (y % 64 - 32.0) < 500;
            pixel[0] = std::uint8_t(disc ? 220 : x / 4);
            pixel[1] = std::uint8_t(disc ? 40 + y % 64 : y / 4);
            pixel[2] = std::uint8_t(disc ? 30 : 90);
            pixel[3] = std::uint8_t(x < width / 2 || disc ? 255 : 0);
        }
    return rgba;
}

void Images()
{
    using mscharged::platform::Bc7Size;
    using mscharged::platform::CompressBc7;
    Check(Bc7Size(8, 4) == 32 && Bc7Size(1, 1) == 16 && Bc7Size(5, 9) == 2 * 3 * 16, "the blocks' size");

    // Blocks are in rows, at the image's edges too (a mip level smaller than its blocks).
    for (const auto& [width, height] : {std::pair{64u, 36u}, {20u, 12u}, {2u, 2u}, {1u, 7u}, {13u, 5u}})
    {
        const auto rgba = Picture(width, height);
        std::vector<std::uint8_t> blocks(Bc7Size(width, height) + 16, 0xAB), out(rgba.size());
        CompressBc7(rgba.data(), width, height, blocks.data());
        bool ok = std::all_of(blocks.end() - 16, blocks.end(), [](std::uint8_t byte) { return byte == 0xAB; });
        for (std::uint32_t i = 0; i < width * height; ++i)
        {
            const std::uint32_t x = i % width, y = i / width;
            Block block;
            ok = ok && Decode(&blocks[(y / 4 * ((width + 3) / 4) + x / 4) * 16], block) >= 0;
            std::copy_n(&block[(y % 4 * 4 + x % 4) * 4], 4, &out[i * 4]);
        }
        Check(ok && Error(rgba.data(), out.data(), out.size()) < 3.0, "an image's blocks are in their places");
    }

    const auto rgba = Picture(512, 300);
    std::vector<std::uint8_t> one(Bc7Size(512, 300)), more(one.size());
    CompressBc7(rgba.data(), 512, 300, one.data());
    for (const unsigned threads : {0u, 2u, 3u, 64u})
    {
        std::fill(more.begin(), more.end(), std::uint8_t(0));
        CompressBc7(rgba.data(), 512, 300, more.data(), threads);
        Check(more == one, "more threads make the same blocks");
    }
}
}

int main()
{
    Blocks();
    Images();
    std::printf("%s\n", gFailures ? "FAILED" : "BC7 encoder: all checks passed");
    return gFailures != 0;
}
