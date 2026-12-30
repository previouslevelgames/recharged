#include "resources/stadium_pictures.h"

#include "platform/disc.h"
#include "platform/stadium_preferences.h"

#include <dolphin/thp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace mscharged::resources
{
namespace
{
using Bytes = std::vector<std::uint8_t>;

void Check(bool ok, const char* text)
{
    if (!ok) throw std::runtime_error(text);
}

std::uint32_t U32(const Bytes& bytes, std::size_t at)
{
    Check(at <= bytes.size() && 4 <= bytes.size() - at, "a truncated preview");
    return std::uint32_t(bytes[at]) << 24 | std::uint32_t(bytes[at + 1]) << 16 | std::uint32_t(bytes[at + 2]) << 8
        | bytes[at + 3];
}

// A plane of GX I8 texels (tiles of 8 x 4) at (x, y).
int Texel(const Bytes& plane, unsigned width, unsigned x, unsigned y)
{
    return plane[std::size_t(y / 4) * 4 * width + std::size_t(x / 8) * 32 + std::size_t(y % 4) * 8 + x % 8];
}

// How the frame's brightness is stretched: black at `low`, `gain` over it.
struct Levels
{
    float low = 0.0f, gain = 1.0f;
};
Levels LevelsOf(const Bytes& luma)
{
    std::array<std::size_t, 256> count{};
    for (const std::uint8_t value : luma) ++count[value];
    const std::size_t edge = luma.size() / 200; // half a percent at each end
    int low = 0, high = 255;
    for (std::size_t seen = 0; low < 255 && (seen += count[std::size_t(low)]) <= edge;) ++low;
    for (std::size_t seen = 0; high > 0 && (seen += count[std::size_t(high)]) <= edge;) --high;
    low = std::min(low, 80);
    return {float(low), std::clamp(245.0f / float(std::max(1, high - low)), 1.0f, 2.2f)};
}

// The frame of each preview that shows its stadium best.
std::uint32_t FrameOf(std::string_view movie)
{
    static constexpr std::pair<std::string_view, std::uint32_t> kFrames[]{
        {"vice", 200},          {"thunderisland", 288}, {"sandtomb", 264},     {"classroom", 244},
        {"lavapit", 120},       {"wastelands", 264},    {"crystalcanyon", 72}, {"dump", 48},
        {"stormship", 264},     {"galactic", 168},      {"battledome", 264},   {"bowserstadium", 72},
        {"craterfield", 240},   {"kongacoliseum", 240}, {"thepalace", 130},    {"pipelinecentral", 240},
        {"underground", 264},
    };
    for (const auto& [name, frame] : kFrames)
        if (name == movie) return frame;
    return 0;
}
} // namespace

StadiumPicture DecodeStadiumPicture(const std::function<Bytes(std::uint64_t, std::size_t)>& read,
                                    std::uint64_t file_size, std::uint32_t frame, bool grey)
{
    // The header, its table of components (the video first) and the video's
    // size.
    constexpr std::size_t kHeader = 48;
    Check(file_size > kHeader, "no THP movie");
    const Bytes header = read(0, kHeader);
    Check(U32(header, 0) == 0x54485000 && U32(header, 4) == 0x11000, "no THP movie");
    const std::uint32_t frames = U32(header, 20), table_at = U32(header, 32), largest = U32(header, 8);
    std::uint64_t at = U32(header, 40);
    std::uint32_t size = U32(header, 24);
    Check(frames >= 2 && largest <= 4u << 20 && table_at <= file_size && 28 <= file_size - table_at,
          "an unusual THP movie");
    const Bytes table = read(table_at, 28);
    const std::uint32_t components = U32(table, 0), width = U32(table, 20), height = U32(table, 24);
    Check(components >= 1 && components <= 2 && table[4] == 0 && width >= 64 && width <= 1920 && height >= 64
              && height <= 1088 && width % 16 == 0 && height % 16 == 0,
          "an unusual THP movie");
    // Each frame names the size of the next.
    for (std::uint32_t n = std::min(frame, frames - 2); n > 0; --n)
    {
        Check(at <= file_size && 4 <= file_size - at, "a truncated preview");
        const std::uint32_t next = U32(read(at, 4), 0);
        at += size;
        size = next;
    }
    const std::size_t head = 8 + std::size_t(components) * 4;
    Check(size > head && size <= largest && at <= file_size && size <= file_size - at, "a truncated preview");
    const Bytes data = read(at, size);
    const std::uint32_t video = U32(data, 8);
    Check(video && video <= data.size() - head, "a truncated preview");
    Bytes y(std::size_t(width) * height), u(y.size() / 4), v(y.size() / 4);
    Check(AuroraTHPVideoDecodeBounded(data.data() + head, video, y.data(), y.size(), u.data(), u.size(), v.data(),
                                      v.size(), width, height)
              == 0,
          "a preview that does not decode");

    // Its middle, in a tile's shape (262 x 137 on the page).
    StadiumPicture picture;
    picture.height = int(height);
    picture.width = std::min(int(width), int(std::lround(double(height) * 262.0 / 137.0)));
    picture.rgba.resize(std::size_t(picture.width) * std::size_t(picture.height) * 4);
    const Levels levels = LevelsOf(y);
    const unsigned left = (width - unsigned(picture.width)) / 2;
    std::uint8_t* out = picture.rgba.data();
    for (unsigned row = 0; row < height; ++row)
        for (unsigned column = left; column < left + unsigned(picture.width); ++column)
        {
            const float luma = (float(Texel(y, width, column, row)) - levels.low) * levels.gain;
            const float cb = grey ? 0.0f : float(Texel(u, width / 2, column / 2, row / 2) - 128) * levels.gain;
            const float cr = grey ? 0.0f : float(Texel(v, width / 2, column / 2, row / 2) - 128) * levels.gain;
            for (const float channel : {luma + 1.402f * cr, luma - 0.344136f * cb - 0.714136f * cr, luma + 1.772f * cb})
                *out++ = std::uint8_t(std::lround(std::clamp(channel, 0.0f, 255.0f)));
            *out++ = 255;
        }
    return picture;
}

void ReadStadiumPictures(const std::filesystem::path& disc, const std::function<void(StadiumPicture)>& take,
                         const std::function<void(const std::string&)>& log, const std::atomic<bool>& stop)
{
    try
    {
        DiscFiles files(disc);
        for (const auto& stadium : platform::PreferenceStadiums())
        {
            if (stop) return;
            const std::string name = "Art/movies/stad_" + std::string(stadium.movie) + ".thp";
            try
            {
                auto file = files.Open(name);
                auto picture = DecodeStadiumPicture(
                    [&](std::uint64_t offset, std::size_t size) { return file.Read(offset, size); }, file.Size(),
                    FrameOf(stadium.movie), !stadium.in_ranked);
                picture.stadium = stadium.key;
                take(std::move(picture));
            }
            catch (const std::exception& error)
            {
                log("Stadium pictures: " + name + ": " + error.what());
            }
        }
    }
    catch (const std::exception& error)
    {
        log(std::string("Stadium pictures: ") + error.what());
    }
}
} // namespace mscharged::resources
