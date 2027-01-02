// QR codes (src/overlay/qr_code): the sizes each length needs, the patterns
// every reader looks for, and two whole codes that a reader (zbar) has read.

#include "overlay/qr_code.h"

#include <cstdint>
#include <cstdio>
#include <string>

using mscharged::overlay::EncodeQr;
using mscharged::overlay::QrCode;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "qr_code.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

// A finder's 7 x 7: a ring around a 3 x 3 square.
bool Finder(const QrCode& code, int left, int top)
{
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 7; ++x)
        {
            const bool edge = x == 0 || x == 6 || y == 0 || y == 6, middle = x >= 2 && x <= 4 && y >= 2 && y <= 4;
            if (code.Dark(left + x, top + y) != (edge || middle)) return false;
        }
    return true;
}

// The 15 format bits beside the upper left finder.
int Format(const QrCode& code)
{
    int bits = 0, n = 0;
    const auto add = [&](int x, int y) { bits |= int(code.Dark(x, y)) << n++; };
    for (int y = 0; y < 6; ++y) add(8, y);
    add(8, 7), add(8, 8), add(7, 8);
    for (int x = 5; x >= 0; --x) add(x, 8);
    return bits;
}

// Level M (00) with one of the 8 masks, and its error correction bits.
bool LevelM(int format)
{
    for (int mask = 0; mask < 8; ++mask)
    {
        int rest = mask << 10;
        for (int bit = 14; bit >= 10; --bit)
            if (rest >> bit & 1) rest ^= 0x537 << (bit - 10);
        if ((((mask << 10) | rest) ^ 0x5412) == format) return true;
    }
    return false;
}

std::uint32_t Hash(const QrCode& code)
{
    std::uint32_t hash = 2166136261u;
    for (const bool dark : code.dark) hash = (hash ^ std::uint32_t(dark)) * 16777619u;
    return hash;
}
} // namespace

int main()
{
    // The most bytes of versions 1 to 10 at level M.
    const int most[] = {14, 26, 42, 62, 84, 106, 122, 152, 180, 213};
    for (int version = 1; version <= 10; ++version)
        for (const int length : {version == 1 ? 1 : most[version - 2] + 1, most[version - 1]})
        {
            const auto code = EncodeQr(std::string(std::size_t(length), 'a'));
            CHECK(code && code->size == 17 + 4 * version);
            if (!code) continue;
            const int size = code->size;
            CHECK(code->dark.size() == std::size_t(size) * std::size_t(size));
            CHECK(Finder(*code, 0, 0) && Finder(*code, size - 7, 0) && Finder(*code, 0, size - 7));
            bool timing = true;
            for (int n = 8; n < size - 8; ++n)
                timing = timing && code->Dark(n, 6) == (n % 2 == 0) && code->Dark(6, n) == (n % 2 == 0);
            CHECK(timing && code->Dark(8, size - 8));
            CHECK(LevelM(Format(*code)));
        }
    CHECK(!EncodeQr(std::string(214, 'a')));

    const auto link = EncodeQr("https://rechargedwfc.net/link?code=ABCD-1234");
    const auto longer = EncodeQr("https://example.net/oauth2/authorize?client_id=1234567890123456789&response_type=code"
                                 "&scope=identify&state=0123456789abcdef0123456789abcdef");
    CHECK(link && longer);
    if (link && longer)
    {
        CHECK(Hash(*link) == 0xd2541252u);
        CHECK(Hash(*longer) == 0xfb3374f3u);
    }
    if (failures) return 1;
    std::puts("qr_code: ok");
    return 0;
}
