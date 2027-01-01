#include "platform/bc7_encoder.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>
#include <thread>
#include <vector>

namespace mscharged::platform
{
namespace
{
// Four blocks (or four ways to split one) are worked on at once, one in each lane.
constexpr int kLanes = 4;
typedef float Floats __attribute__((vector_size(16)));
typedef std::int32_t Ints __attribute__((vector_size(16)));

Floats All(float value) { return Floats{value, value, value, value}; }
Ints All(std::int32_t value) { return Ints{value, value, value, value}; }
Floats ToFloats(Ints value) { return __builtin_convertvector(value, Floats); }
Ints Round(Floats value) { return __builtin_convertvector(value + All(0.5f), Ints); } // of positive numbers
Floats Keep(Ints which, Floats value) { return (Floats)(which & (Ints)value); } // else 0
Floats Select(Ints which, Floats yes, Floats no) { return (Floats)((which & (Ints)yes) | (~which & (Ints)no)); }
Ints Select(Ints which, Ints yes, Ints no) { return (which & yes) | (~which & no); }
Floats Min(Floats a, Floats b) { return Select(a < b, a, b); }
Floats Max(Floats a, Floats b) { return Select(a > b, a, b); }
Floats Abs(Floats a) { return (Floats)((Ints)a & All(0x7FFFFFFF)); }

// [pixel][channel], a block in each lane.
struct Pixels
{
    Floats at[16][4];
};

void Load(const std::uint8_t (&blocks)[kLanes][64], Pixels& pixels)
{
    const Ints byte = All(0xFF);
    for (int y = 0; y < 4; ++y)
    {
        Ints row[kLanes];
        for (int lane = 0; lane < kLanes; ++lane) std::memcpy(&row[lane], blocks[lane] + y * 16, 16);
        const Ints a = __builtin_shufflevector(row[0], row[1], 0, 4, 1, 5);
        const Ints b = __builtin_shufflevector(row[2], row[3], 0, 4, 1, 5);
        const Ints c = __builtin_shufflevector(row[0], row[1], 2, 6, 3, 7);
        const Ints d = __builtin_shufflevector(row[2], row[3], 2, 6, 3, 7);
        const Ints columns[4] = {__builtin_shufflevector(a, b, 0, 1, 4, 5), __builtin_shufflevector(a, b, 2, 3, 6, 7),
            __builtin_shufflevector(c, d, 0, 1, 4, 5), __builtin_shufflevector(c, d, 2, 3, 6, 7)};
        for (int x = 0; x < 4; ++x)
            for (int c4 = 0; c4 < 4; ++c4) pixels.at[y * 4 + x][c4] = ToFloats((columns[x] >> (c4 * 8)) & byte);
    }
}

struct BitWriter
{
    std::uint64_t words[2]{};
    int used = 0;

    void Put(std::uint32_t value, int bits)
    {
        words[used >> 6] |= std::uint64_t(value) << (used & 63);
        if ((used & 63) + bits > 64) words[1] |= std::uint64_t(value) >> (64 - (used & 63));
        used += bits;
    }
};

// The colours of a block, or of one part of it, lie on a line between two
// colours, in even steps. The modes of BC7 that are used:
struct Mode
{
    int number;
    int channels;    // without alpha: 255
    int parts;       // of a block, each with a line of its own
    int bits;        // of each colour's channels, without the lowest
    bool shared_low; // one lowest bit for both colours, else one each
    int step_bits;
    int step_weight; // 64 / steps, in 64ths

    constexpr int Steps() const { return 1 << step_bits; }
};
constexpr Mode kWhole{6, 4, 1, 7, false, 4, 273};      // right for nearly every block of a large image
constexpr Mode kSplit{1, 3, 2, 6, true, 3, 585};       // edges between colours
constexpr Mode kSplitAlpha{7, 4, 2, 5, false, 2, 1365}; // edges of a cut-out

struct Line
{
    Ints ends[2][4];
    Ints low[2];
    Ints steps[16];
    Floats error;
};

// The line from `from` to `to`, with the steps nearest to the pixels (`in`: those of its part).
template <const Mode& mode>
void Fit(const Pixels& pixels, const Ints* in, Ints opaque, const Floats (&from)[4], const Floats (&to)[4], Line& line)
{
    constexpr int kBits = mode.bits + 1, kChannels = mode.channels;
    constexpr float kMost = float((1 << kBits) - 1);
    const auto expand = [](Ints value) { return ToFloats((value << (8 - kBits)) | (value >> (2 * kBits - 8))); };
    Ints bits[2][2][4]; // end, lowest bit, channel
    Floats errors[2][2];
    for (int end = 0; end < 2; ++end)
    {
        const auto& wanted = end ? to : from;
        for (int low = 0; low < 2; ++low)
        {
            errors[end][low] = All(0.0f);
            for (int c = 0; c < kChannels; ++c)
            {
                const Floats value = (wanted[c] * All(kMost / 255.0f) - All(float(low))) * All(0.5f);
                bits[end][low][c] = Round(Min(Max(value, All(0.0f)), All(float((1 << mode.bits) - 1))));
                const Floats off = expand(bits[end][low][c] * 2 + low) - wanted[c];
                errors[end][low] += off * off;
            }
        }
    }
    Floats ends[2][4];
    for (int end = 0; end < 2; ++end)
    {
        // The lowest bit is the same for all channels: the one that comes nearest, but 1 for alpha 255.
        Ints one = errors[end][1] < errors[end][0];
        if (mode.shared_low) one = errors[0][1] + errors[1][1] < errors[0][0] + errors[1][0];
        if (kChannels == 4) one |= opaque;
        line.low[end] = one & 1;
        for (int c = 0; c < kChannels; ++c)
        {
            line.ends[end][c] = Select(one, bits[end][1][c], bits[end][0][c]);
            ends[end][c] = expand(line.ends[end][c] * 2 + line.low[end]);
        }
    }

    Floats along[4], length = All(0.0f);
    for (int c = 0; c < kChannels; ++c)
    {
        along[c] = ends[1][c] - ends[0][c];
        length += along[c] * along[c];
    }
    constexpr float kLast = float(mode.Steps() - 1);
    const Floats scale = Keep(length > 0.0f, All(kLast) / Max(length, All(1.0f)));
    line.error = All(0.0f);
    for (int i = 0; i < 16; ++i)
    {
        Floats at = All(0.0f);
        for (int c = 0; c < kChannels; ++c) at += (pixels.at[i][c] - ends[0][c]) * along[c];
        const Ints step = Round(Min(Max(at * scale, All(0.0f)), All(kLast)));
        line.steps[i] = step;
        const Floats weight = ToFloats((step * mode.step_weight + 32) >> 6) * All(1.0f / 64.0f);
        Floats error = All(0.0f);
        for (int c = 0; c < kChannels; ++c)
        {
            const Floats off = pixels.at[i][c] - (ends[0][c] + along[c] * weight);
            error += off * off;
        }
        line.error += mode.parts == 1 ? error : Keep(in[i], error);
    }
}

void Better(Line& best, const Line& line)
{
    const Ints better = line.error < best.error;
    for (int end = 0; end < 2; ++end)
    {
        for (int c = 0; c < 4; ++c) best.ends[end][c] = Select(better, line.ends[end][c], best.ends[end][c]);
        best.low[end] = Select(better, line.low[end], best.low[end]);
    }
    for (int i = 0; i < 16; ++i) best.steps[i] = Select(better, line.steps[i], best.steps[i]);
    best.error = Select(better, line.error, best.error);
}

// The best line for the pixels (`in`: those of its part, at least one).
template <const Mode& mode>
void FindLine(const Pixels& pixels, const Ints* in, Line& best)
{
    constexpr int kChannels = mode.channels;
    constexpr bool kAll = mode.parts == 1;
    Floats mean[4], count = All(0.0f), clear = All(255.0f);
    for (int c = 0; c < kChannels; ++c) mean[c] = All(0.0f);
    for (int i = 0; i < 16; ++i)
    {
        if (!kAll) count += Keep(in[i], All(1.0f));
        for (int c = 0; c < kChannels; ++c) mean[c] += kAll ? pixels.at[i][c] : Keep(in[i], pixels.at[i][c]);
        clear = Min(clear, kAll ? pixels.at[i][3] : Select(in[i], pixels.at[i][3], clear));
    }
    for (int c = 0; c < kChannels; ++c) mean[c] *= kAll ? All(1.0f / 16.0f) : All(1.0f) / count;
    const Ints opaque = clear == 255.0f;

    // The direction in which the colours spread most.
    Floats spreads[4][4];
    for (auto& row : spreads)
        for (auto& spread : row) spread = All(0.0f);
    for (int i = 0; i < 16; ++i)
    {
        Floats off[4];
        for (int c = 0; c < kChannels; ++c)
        {
            off[c] = pixels.at[i][c] - mean[c];
            if (!kAll) off[c] = Keep(in[i], off[c]);
        }
        for (int a = 0; a < kChannels; ++a)
            for (int b = a; b < kChannels; ++b) spreads[a][b] += off[a] * off[b];
    }
    for (int a = 0; a < kChannels; ++a)
        for (int b = 0; b < a; ++b) spreads[a][b] = spreads[b][a];
    Floats axis[4], most = spreads[0][0];
    for (int c = 0; c < kChannels; ++c) axis[c] = spreads[0][c];
    for (int a = 1; a < kChannels; ++a)
    {
        const Ints more = spreads[a][a] > most;
        most = Select(more, spreads[a][a], most);
        for (int c = 0; c < kChannels; ++c) axis[c] = Select(more, spreads[a][c], axis[c]);
    }
    for (int round = 0;; ++round)
    {
        Floats size = All(1e-6f);
        for (int c = 0; c < kChannels; ++c) size = Max(size, Abs(axis[c]));
        const Floats shrink = All(1.0f) / size;
        for (int c = 0; c < kChannels; ++c) axis[c] *= shrink;
        if (round == 3) break;
        Floats next[4];
        for (int a = 0; a < kChannels; ++a)
        {
            next[a] = All(0.0f);
            for (int b = 0; b < kChannels; ++b) next[a] += spreads[a][b] * axis[b];
        }
        for (int c = 0; c < kChannels; ++c) axis[c] = next[c];
    }

    Floats length = All(1e-6f), first = All(0.0f), last = All(0.0f); // about the mean
    for (int c = 0; c < kChannels; ++c) length += axis[c] * axis[c];
    for (int i = 0; i < 16; ++i)
    {
        Floats at = All(0.0f);
        for (int c = 0; c < kChannels; ++c) at += (pixels.at[i][c] - mean[c]) * axis[c];
        if (!kAll) at = Keep(in[i], at);
        first = Min(first, at);
        last = Max(last, at);
    }
    Floats from[4], to[4];
    for (int c = 0; c < kChannels; ++c)
    {
        from[c] = mean[c] + axis[c] * first / length;
        to[c] = mean[c] + axis[c] * last / length;
    }
    Fit<mode>(pixels, in, opaque, from, to, best);

    // The colours that suit these steps best, then the steps again.
    Floats aa = All(0.0f), ab = All(0.0f), bb = All(0.0f), ap[4], bp[4];
    for (int c = 0; c < kChannels; ++c) ap[c] = bp[c] = All(0.0f);
    for (int i = 0; i < 16; ++i)
    {
        Floats b = ToFloats((best.steps[i] * mode.step_weight + 32) >> 6) * All(1.0f / 64.0f);
        Floats a = All(1.0f) - b;
        if (!kAll)
        {
            a = Keep(in[i], a);
            b = Keep(in[i], b);
        }
        aa += a * a;
        ab += a * b;
        bb += b * b;
        for (int c = 0; c < kChannels; ++c)
        {
            ap[c] += a * pixels.at[i][c];
            bp[c] += b * pixels.at[i][c];
        }
    }
    const Floats det = aa * bb - ab * ab;
    const Ints solvable = det > 1e-3f;
    const Floats scale = All(1.0f) / Select(solvable, det, All(1.0f));
    for (int c = 0; c < kChannels; ++c)
    {
        from[c] = Select(solvable, (ap[c] * bb - bp[c] * ab) * scale, from[c]);
        to[c] = Select(solvable, (bp[c] * aa - ap[c] * ab) * scale, to[c]);
    }
    Line line;
    Fit<mode>(pixels, in, opaque, from, to, line);
    Better(best, line);
}

// BC7's ways to split a block in two: the pixels of the second part, and the
// first of them whose step is written without its highest bit.
constexpr std::uint16_t kSplits[64] = {
    0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80,
    0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8, 0xFF00, 0xFFF0, 0xF000,
    0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE,
    0x088C, 0x3110, 0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C,
    0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696, 0xA55A,
    0x73CE, 0x13C8, 0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660,
    0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6, 0x639C,
    0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};
constexpr std::uint8_t kSplitAnchors[64] = {
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
    15, 2, 8, 2, 2, 8, 8, 15, 2, 8, 2, 2, 8, 8, 2, 2,
    15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6,
    6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15, 15, 2, 2, 15};

template <const Mode& mode>
void Write(const Line (&lines)[mode.parts], int lane, int split, std::uint8_t* block)
{
    // A part's first step is written without its highest bit, which must be 0: else its colours change places.
    const int anchors[2] = {0, mode.parts == 2 ? kSplitAnchors[split] : 0};
    bool swap[2]{};
    for (int part = 0; part < mode.parts; ++part)
        swap[part] = lines[part].steps[anchors[part]][lane] >= mode.Steps() / 2;
    BitWriter bits;
    bits.Put(1u << mode.number, mode.number + 1);
    if (mode.parts == 2) bits.Put(std::uint32_t(split), 6);
    for (int c = 0; c < mode.channels; ++c)
        for (int part = 0; part < mode.parts; ++part)
            for (int end = 0; end < 2; ++end)
                bits.Put(std::uint32_t(lines[part].ends[end ^ int(swap[part])][c][lane]), mode.bits);
    for (int part = 0; part < mode.parts; ++part)
        for (int end = 0; end < (mode.shared_low ? 1 : 2); ++end)
            bits.Put(std::uint32_t(lines[part].low[end ^ int(swap[part])][lane]), 1);
    for (int i = 0; i < 16; ++i)
    {
        const int part = mode.parts == 2 ? kSplits[split] >> i & 1 : 0;
        const int step = lines[part].steps[i][lane];
        bits.Put(std::uint32_t(swap[part] ? mode.Steps() - 1 - step : step),
            i == anchors[part] ? mode.step_bits - 1 : mode.step_bits);
    }
    std::memcpy(block, bits.words, 16);
}

// Splits the block in the ways that come nearest to its two groups of
// colours, and writes the best one when it beats `error`.
template <const Mode& mode>
void WriteSplit(const Pixels& blocks, int lane, float error, std::uint8_t* block)
{
    float pixels[16][4], centres[2][4];
    int nearest = 0, farthest = 0;
    for (int i = 0; i < 16; ++i)
        for (int c = 0; c < 4; ++c) pixels[i][c] = blocks.at[i][c][lane];
    const auto apart = [&](const float* a, const float* b) {
        float sum = 0.0f;
        for (int c = 0; c < 4; ++c) sum += (a[c] - b[c]) * (a[c] - b[c]);
        return sum;
    };
    for (int i = 1; i < 16; ++i)
        if (apart(pixels[i], pixels[0]) > apart(pixels[nearest], pixels[0])) nearest = i;
    for (int i = 0; i < 16; ++i)
        if (apart(pixels[i], pixels[nearest]) > apart(pixels[farthest], pixels[nearest])) farthest = i;
    std::copy(pixels[nearest], pixels[nearest] + 4, centres[0]);
    std::copy(pixels[farthest], pixels[farthest] + 4, centres[1]);
    std::uint32_t group = 0;
    for (int round = 0; round < 3; ++round)
    {
        float sums[2][4]{}, counts[2]{};
        group = 0;
        for (int i = 0; i < 16; ++i)
        {
            const int side = apart(pixels[i], centres[1]) < apart(pixels[i], centres[0]);
            group |= std::uint32_t(side) << i;
            ++counts[side];
            for (int c = 0; c < 4; ++c) sums[side][c] += pixels[i][c];
        }
        if (!counts[0] || !counts[1]) break;
        for (int side = 0; side < 2; ++side)
            for (int c = 0; c < 4; ++c) centres[side][c] = sums[side][c] / counts[side];
    }
    std::uint16_t order[64];
    for (int split = 0; split < 64; ++split)
    {
        const int off = __builtin_popcount(group ^ kSplits[split]);
        order[split] = std::uint16_t(std::min(off, 16 - off) << 8 | split);
    }
    std::partial_sort(order, order + kLanes, order + 64);

    Pixels same;
    for (int i = 0; i < 16; ++i)
        for (int c = 0; c < 4; ++c) same.at[i][c] = All(pixels[i][c]);
    Line lines[2];
    Ints in[2][16];
    for (int i = 0; i < 16; ++i)
        for (int lane4 = 0; lane4 < kLanes; ++lane4)
        {
            in[1][i][lane4] = -(kSplits[order[lane4] & 63] >> i & 1);
            in[0][i][lane4] = ~in[1][i][lane4];
        }
    for (int part = 0; part < 2; ++part) FindLine<mode>(same, in[part], lines[part]);
    int best = 0;
    for (int lane4 = 1; lane4 < kLanes; ++lane4)
        if (lines[0].error[lane4] + lines[1].error[lane4] < lines[0].error[best] + lines[1].error[best]) best = lane4;
    if (lines[0].error[best] + lines[1].error[best] < error) Write<mode>(lines, best, order[best] & 63, block);
}

// Mode 5 gives a block of one colour exactly: each channel a third of the way
// between two 7-bit values, and alpha in 8 bits.
struct Between
{
    std::uint8_t from, to;
};
constexpr std::array<Between, 256> MakeBetweens()
{
    std::array<Between, 256> table{};
    for (int value = 0; value < 256; ++value)
        for (int spread = 0, found = 0; spread < 8 && !found; ++spread)
            for (int from = 0; from + spread < 128 && !found; ++from)
            {
                const int to = from + spread;
                const int a = from << 1 | from >> 6, b = to << 1 | to >> 6;
                if (((64 - 21) * a + 21 * b + 32) >> 6 != value) continue;
                table[value] = {std::uint8_t(from), std::uint8_t(to)};
                found = 1;
            }
    return table;
}
constexpr auto kBetweens = MakeBetweens();

void WriteColour(const std::uint8_t* rgba, std::uint8_t* block)
{
    BitWriter bits;
    bits.Put(1u << 5, 6);
    bits.Put(0, 2); // channels in their own places
    for (int c = 0; c < 3; ++c)
    {
        bits.Put(kBetweens[rgba[c]].from, 7);
        bits.Put(kBetweens[rgba[c]].to, 7);
    }
    bits.Put(rgba[3], 8);
    bits.Put(rgba[3], 8);
    bits.Put(1, 1); // every pixel at the first third
    for (int i = 1; i < 16; ++i) bits.Put(1, 2);
    std::memcpy(block, bits.words, 16);
}

bool OneColour(const std::uint8_t (&block)[64])
{
    return std::memcmp(block, block + 4, 60) == 0;
}

// Blocks wait until there is one for each lane.
struct Batch
{
    std::uint8_t pixels[kLanes][64]{};
    std::uint8_t* blocks[kLanes]{};
    int count = 0;

    void Compress()
    {
        // A mean error of 2 in each channel: below it, splitting a block gains nothing that shows.
        constexpr float kSplitError = 16 * 4 * 2.0f * 2.0f;
        Pixels loaded;
        Load(pixels, loaded);
        Line line[1];
        FindLine<kWhole>(loaded, nullptr, line[0]);
        for (int lane = 0; lane < count; ++lane)
        {
            Write<kWhole>(line, lane, 0, blocks[lane]);
            if (line[0].error[lane] < kSplitError) continue;
            bool opaque = true;
            for (int i = 0; i < 16; ++i) opaque = opaque && pixels[lane][i * 4 + 3] == 255;
            if (opaque)
                WriteSplit<kSplit>(loaded, lane, line[0].error[lane], blocks[lane]);
            else
                WriteSplit<kSplitAlpha>(loaded, lane, line[0].error[lane], blocks[lane]);
        }
        count = 0;
    }
};

// The blocks of the pixel rows from `begin` (at a block) to `end`.
void CompressRows(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height, std::uint32_t begin,
    std::uint32_t end, std::uint8_t* blocks)
{
    const std::size_t pitch = std::size_t(width) * 4;
    Batch batch;
    for (std::uint32_t y = begin; y < end; y += 4)
        for (std::uint32_t x = 0; x < width; x += 4, blocks += 16)
        {
            auto& block = batch.pixels[batch.count];
            if (x + 4 <= width && y + 4 <= height)
                for (std::uint32_t row = 0; row < 4; ++row)
                    std::memcpy(block + row * 16, rgba + (y + row) * pitch + std::size_t(x) * 4, 16);
            else
                for (std::uint32_t i = 0; i < 16; ++i)
                {
                    const auto px = std::min(x + i % 4, width - 1), py = std::min(y + i / 4, height - 1);
                    std::memcpy(block + i * 4, rgba + py * pitch + std::size_t(px) * 4, 4);
                }
            if (OneColour(block))
            {
                WriteColour(block, blocks);
                continue;
            }
            batch.blocks[batch.count++] = blocks;
            if (batch.count == kLanes) batch.Compress();
        }
    if (batch.count) batch.Compress();
}
}

void CompressBc7(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height, std::uint8_t* blocks,
    unsigned threads)
{
    constexpr std::size_t kGrain = 256 * 256; // pixels for which another thread is worth it
    const std::uint32_t down = (height + 3) / 4;
    const auto parts = std::uint32_t(std::clamp<std::size_t>(std::size_t(width) * height / kGrain, 1,
        std::clamp(threads, 1u, std::max(down, 1u))));
    const std::uint32_t rows = (down + parts - 1) / parts * 4;
    const auto compress = [=](std::uint32_t part) {
        const auto begin = std::min(part * rows, height), end = std::min(begin + rows, height);
        CompressRows(rgba, width, height, begin, end, blocks + Bc7Size(width, begin));
    };
    std::vector<std::thread> helpers;
    std::uint32_t part = 1;
    try
    {
        for (; part < parts; ++part) helpers.emplace_back(compress, part);
    }
    catch (const std::exception&)
    {
        // No thread (or no memory for one): the rest is done here.
    }
    compress(0);
    for (; part < parts; ++part) compress(part);
    for (auto& helper : helpers) helper.join();
}
}
