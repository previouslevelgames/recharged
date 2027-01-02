#include "overlay/qr_code.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace mscharged::overlay
{
namespace
{
// Level M of versions 1 to 10: the code words in all, those of a block's
// error correction, and the blocks.
struct Version
{
    int words, correction, blocks;
};
constexpr std::array<Version, 10> kVersions{{{26, 10, 1}, {44, 16, 1}, {70, 26, 1}, {100, 18, 2}, {134, 24, 2},
                                             {172, 16, 4}, {196, 18, 4}, {242, 22, 4}, {292, 22, 5}, {346, 26, 5}}};
// The alignment patterns' centres along each side.
constexpr std::array<std::array<int, 3>, 10> kAlignment{{{0, 0, 0}, {6, 18, 0}, {6, 22, 0}, {6, 26, 0}, {6, 30, 0},
                                                         {6, 34, 0}, {6, 22, 38}, {6, 24, 42}, {6, 26, 46}, {6, 28, 50}}};

std::uint8_t Multiply(std::uint8_t a, std::uint8_t b)
{
    int product = 0;
    for (int bit = 7; bit >= 0; --bit)
    {
        product = (product << 1) ^ ((product >> 7) * 0x11D);
        product ^= ((b >> bit) & 1) * a;
    }
    return std::uint8_t(product);
}

// The Reed-Solomon code words of `data`.
std::vector<std::uint8_t> Correction(const std::vector<std::uint8_t>& data, int count)
{
    std::vector<std::uint8_t> divisor(std::size_t(count), 0);
    divisor.back() = 1;
    std::uint8_t root = 1;
    for (int n = 0; n < count; ++n)
    {
        for (std::size_t i = 0; i < divisor.size(); ++i)
        {
            divisor[i] = Multiply(divisor[i], root);
            if (i + 1 < divisor.size()) divisor[i] ^= divisor[i + 1];
        }
        root = Multiply(root, 2);
    }
    std::vector<std::uint8_t> rest(std::size_t(count), 0);
    for (const std::uint8_t byte : data)
    {
        const std::uint8_t factor = std::uint8_t(byte ^ rest.front());
        rest.erase(rest.begin());
        rest.push_back(0);
        for (std::size_t i = 0; i < rest.size(); ++i) rest[i] ^= Multiply(divisor[i], factor);
    }
    return rest;
}

struct Canvas
{
    int size;
    std::vector<bool> dark, fixed; // fixed: a pattern, not data
    explicit Canvas(int side)
        : size(side), dark(std::size_t(side * side)), fixed(std::size_t(side * side))
    {
    }
    std::size_t At(int x, int y) const { return std::size_t(y * size + x); }
    void Set(int x, int y, bool on)
    {
        dark[At(x, y)] = on;
        fixed[At(x, y)] = true;
    }
    void Finder(int cx, int cy)
    {
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx)
            {
                const int x = cx + dx, y = cy + dy, ring = std::max(std::abs(dx), std::abs(dy));
                if (x >= 0 && y >= 0 && x < size && y < size) Set(x, y, ring != 2 && ring != 4);
            }
    }
    // The level (M: 0) and the mask, twice.
    void Format(int mask)
    {
        int rest = mask;
        for (int n = 0; n < 10; ++n) rest = (rest << 1) ^ ((rest >> 9) * 0x537);
        const int bits = ((mask << 10) | rest) ^ 0x5412;
        const auto bit = [bits](int n) { return ((bits >> n) & 1) != 0; };
        for (int n = 0; n <= 5; ++n) Set(8, n, bit(n));
        Set(8, 7, bit(6));
        Set(8, 8, bit(7));
        Set(7, 8, bit(8));
        for (int n = 9; n < 15; ++n) Set(14 - n, 8, bit(n));
        for (int n = 0; n < 8; ++n) Set(size - 1 - n, 8, bit(n));
        for (int n = 8; n < 15; ++n) Set(8, size - 15 + n, bit(n));
        Set(8, size - 8, true);
    }
};

bool Masked(int mask, int x, int y)
{
    switch (mask)
    {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

// How hard a code is to read: long runs, blocks, what looks like a finder,
// too much of one colour.
int Penalty(const Canvas& canvas)
{
    const int size = canvas.size;
    int penalty = 0, dark = 0;
    for (int way = 0; way < 2; ++way)
        for (int line = 0; line < size; ++line)
        {
            int run = 0;
            unsigned last = 0; // the last 11 modules
            for (int n = 0; n < size; ++n)
            {
                const auto at = [&](int k) { return canvas.dark[way ? canvas.At(line, k) : canvas.At(k, line)]; };
                run = n && at(n) == at(n - 1) ? run + 1 : 1;
                if (run == 5) penalty += 3;
                else if (run > 5) ++penalty;
                last = ((last << 1) | (at(n) ? 1u : 0u)) & 0x7FFu;
                if (n >= 10 && (last == 0x5D0u || last == 0x05Du)) penalty += 40;
            }
        }
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const bool on = canvas.dark[canvas.At(x, y)];
            dark += on;
            if (x + 1 < size && y + 1 < size && on == canvas.dark[canvas.At(x + 1, y)]
                && on == canvas.dark[canvas.At(x, y + 1)] && on == canvas.dark[canvas.At(x + 1, y + 1)])
                penalty += 3;
        }
    return penalty + std::abs(dark * 20 - size * size * 10) / (size * size) * 10;
}
} // namespace

std::optional<QrCode> EncodeQr(std::string_view text)
{
    // The smallest version that holds the text: 4 bits for "bytes", its
    // length in 8 (from version 10 on 16), its bytes.
    int version = 0;
    for (int n = 1; n <= int(kVersions.size()) && !version; ++n)
    {
        const Version& v = kVersions[std::size_t(n - 1)];
        const int data = v.words - v.correction * v.blocks;
        if (4 + (n < 10 ? 8 : 16) + int(text.size()) * 8 <= data * 8) version = n;
    }
    if (!version) return std::nullopt;
    const Version& v = kVersions[std::size_t(version - 1)];
    const int capacity = v.words - v.correction * v.blocks;
    std::vector<bool> bits;
    const auto append = [&bits](unsigned value, int count) {
        for (int n = count - 1; n >= 0; --n) bits.push_back(((value >> n) & 1u) != 0);
    };
    append(4, 4);
    append(unsigned(text.size()), version < 10 ? 8 : 16);
    for (const char c : text) append(static_cast<unsigned char>(c), 8);
    bits.resize(bits.size() + std::size_t(std::min(4, capacity * 8 - int(bits.size()))));
    bits.resize((bits.size() + 7) / 8 * 8);
    std::vector<std::uint8_t> data;
    for (std::size_t n = 0; n < bits.size(); n += 8)
    {
        int byte = 0;
        for (std::size_t k = 0; k < 8; ++k) byte = byte << 1 | (bits[n + k] ? 1 : 0);
        data.push_back(std::uint8_t(byte));
    }
    for (std::uint8_t pad = 0xEC; int(data.size()) < capacity; pad ^= 0xEC ^ 0x11) data.push_back(pad);

    // Blocks, the last ones a word longer, read across.
    const int shorter = v.blocks - v.words % v.blocks, words = v.words / v.blocks - v.correction;
    std::vector<std::vector<std::uint8_t>> blocks, corrections;
    for (int n = 0, from = 0; n < v.blocks; ++n)
    {
        const int count = words + (n >= shorter ? 1 : 0);
        blocks.emplace_back(data.begin() + from, data.begin() + from + count);
        corrections.push_back(Correction(blocks.back(), v.correction));
        from += count;
    }
    std::vector<std::uint8_t> stream;
    for (int n = 0; n <= words; ++n)
        for (const auto& block : blocks)
            if (n < int(block.size())) stream.push_back(block[std::size_t(n)]);
    for (int n = 0; n < v.correction; ++n)
        for (const auto& block : corrections) stream.push_back(block[std::size_t(n)]);

    const int size = 17 + 4 * version;
    Canvas canvas(size);
    for (int n = 0; n < size; ++n)
    {
        canvas.Set(6, n, n % 2 == 0);
        canvas.Set(n, 6, n % 2 == 0);
    }
    canvas.Finder(3, 3);
    canvas.Finder(size - 4, 3);
    canvas.Finder(3, size - 4);
    const auto& centres = kAlignment[std::size_t(version - 1)];
    const int last = version == 1 ? 0 : centres[2] ? 2 : 1;
    for (int i = 0; version > 1 && i <= last; ++i)
        for (int j = 0; j <= last; ++j)
        {
            if ((i == 0 && j == 0) || (i == 0 && j == last) || (i == last && j == 0)) continue; // a finder is there
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    canvas.Set(centres[std::size_t(i)] + dx, centres[std::size_t(j)] + dy,
                               std::max(std::abs(dx), std::abs(dy)) != 1);
        }
    canvas.Format(0); // its place; the mask comes below
    if (version >= 7)
    {
        int rest = version;
        for (int n = 0; n < 12; ++n) rest = (rest << 1) ^ ((rest >> 11) * 0x1F25);
        const int number = version << 12 | rest;
        for (int n = 0; n < 18; ++n)
        {
            const bool on = ((number >> n) & 1) != 0;
            canvas.Set(size - 11 + n % 3, n / 3, on);
            canvas.Set(n / 3, size - 11 + n % 3, on);
        }
    }
    // The stream in columns of two, up and down from the right.
    std::size_t bit = 0;
    for (int right = size - 1; right >= 1; right -= 2)
    {
        if (right == 6) right = 5;
        for (int n = 0; n < size; ++n)
            for (int k = 0; k < 2; ++k)
            {
                const int x = right - k, y = ((right + 1) & 2) == 0 ? size - 1 - n : n;
                if (canvas.fixed[canvas.At(x, y)] || bit >= stream.size() * 8) continue;
                canvas.dark[canvas.At(x, y)] = ((stream[bit >> 3] >> (7 - (bit & 7))) & 1) != 0;
                ++bit;
            }
    }
    std::optional<Canvas> best;
    int least = 0;
    for (int mask = 0; mask < 8; ++mask)
    {
        Canvas masked = canvas;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (!canvas.fixed[canvas.At(x, y)] && Masked(mask, x, y))
                    masked.dark[canvas.At(x, y)] = !masked.dark[canvas.At(x, y)];
        masked.Format(mask);
        const int penalty = Penalty(masked);
        if (best && penalty >= least) continue;
        least = penalty;
        best = std::move(masked);
    }
    return QrCode{size, std::move(best->dark)};
}
} // namespace mscharged::overlay
