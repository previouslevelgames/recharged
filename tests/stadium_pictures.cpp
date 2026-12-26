// The stadiums' pictures of STADIUM PREFERENCES (issue #278): files that are
// no preview movie are refused, and with a Charged image (the first argument)
// every stadium's is read from it.
#include "platform/stadium_preferences.h"
#include "resources/stadium_pictures.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mscharged;
using Bytes = std::vector<std::uint8_t>;

namespace
{
int failures = 0;
void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "stadium_pictures.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

void Put(Bytes& file, std::size_t at, std::uint32_t value)
{
    for (int n = 0; n < 4; ++n) file[at + std::size_t(n)] = std::uint8_t(value >> (24 - 8 * n));
}

// A movie of two frames without a picture that decodes.
Bytes Movie()
{
    Bytes file(0x200);
    Put(file, 0, 0x54485000);
    Put(file, 4, 0x11000);
    Put(file, 8, 0x80);  // the largest frame
    Put(file, 20, 2);    // frames
    Put(file, 24, 0x40); // the first one's size
    Put(file, 32, 0x40); // the components
    Put(file, 40, 0x100);
    Put(file, 0x40, 1);
    Put(file, 0x54, 640);
    Put(file, 0x58, 256);
    Put(file, 0x100, 0x40); // the first frame: the next one's size,
    Put(file, 0x108, 0x20); // its picture's
    return file;
}

bool Refused(const Bytes& file, std::uint32_t frame = 0)
{
    try
    {
        resources::DecodeStadiumPicture(
            [&](std::uint64_t offset, std::size_t size) {
                if (offset > file.size() || size > file.size() - offset) throw std::logic_error("read past the end");
                return Bytes(file.begin() + std::ptrdiff_t(offset), file.begin() + std::ptrdiff_t(offset + size));
            },
            file.size(), frame, false);
        return false;
    }
    catch (const std::logic_error& error) // a read the decoder should not have asked for
    {
        std::fprintf(stderr, "%s\n", error.what());
        return false;
    }
    catch (const std::runtime_error&)
    {
        return true;
    }
}
} // namespace

int main(int argc, char** argv)
{
    CHECK(Refused({}));
    CHECK(Refused(Bytes(48)));
    CHECK(Refused(Movie())); // no JPEG in it
    for (std::size_t size = 0; size < 0x140; size += 4)
    {
        Bytes cut = Movie();
        cut.resize(size);
        CHECK(Refused(cut));
        CHECK(Refused(cut, 1));
    }
    // Any word of its header gone wrong.
    for (std::size_t at = 0; at < 0x10C; at += 4)
        for (const std::uint32_t value : {0u, 1u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu})
        {
            Bytes odd = Movie();
            Put(odd, at, value);
            CHECK(Refused(odd));
            CHECK(Refused(odd, 1));
        }

    if (argc > 1)
    {
        const std::atomic<bool> stop{false};
        std::vector<resources::StadiumPicture> pictures;
        resources::ReadStadiumPictures(
            argv[1], [&](resources::StadiumPicture picture) { pictures.push_back(std::move(picture)); },
            [](const std::string& line) {
                std::fprintf(stderr, "%s\n", line.c_str());
                ++failures;
            },
            stop);
        const auto& stadiums = platform::PreferenceStadiums();
        CHECK(pictures.size() == stadiums.size());
        for (std::size_t n = 0; n < std::min(pictures.size(), stadiums.size()); ++n)
        {
            const auto& picture = pictures[n];
            CHECK(picture.stadium == stadiums[n].key && picture.width == 490 && picture.height == 256);
            CHECK(picture.rgba.size() == std::size_t(490) * 256 * 4);
            // Something to see, and in colour only in RANKED.
            int low = 255, high = 0, colour = 0;
            for (std::size_t at = 0; at + 3 < picture.rgba.size(); at += 4)
            {
                const int r = picture.rgba[at], g = picture.rgba[at + 1], b = picture.rgba[at + 2];
                low = std::min(low, g);
                high = std::max(high, g);
                colour = std::max(colour, std::max({r, g, b}) - std::min({r, g, b}));
            }
            CHECK(high - low > 150 && (colour > 40) == stadiums[n].in_ranked);
        }
    }
    if (failures)
    {
        std::fprintf(stderr, "%d stadium picture checks failed\n", failures);
        return 1;
    }
    std::printf("Stadium picture checks passed\n");
    return 0;
}
