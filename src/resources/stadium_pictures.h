#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace mscharged::resources
{
// A view of each stadium from the player's own disc, for STADIUM PREFERENCES
// (#278): a frame of the preview the game plays on its stadium screen
// (art/movies/stad_<name>.thp). Recharged ships no pictures of them.
struct StadiumPicture
{
    std::string stadium; // PreferenceStadium::key
    int width = 0, height = 0; // 490 x 256, a tile's shape
    std::vector<std::uint8_t> rgba;
};
// The movie `name`'s frame `frame` (the one before its last at most) of an
// open THP file read through `read` (offset, size), its middle cut to a tile
// and its brightness stretched (some previews are pale); `grey` without its
// colours. Throws for a file that is no such movie.
StadiumPicture DecodeStadiumPicture(const std::function<std::vector<std::uint8_t>(std::uint64_t, std::size_t)>& read,
                                    std::uint64_t file_size, std::uint32_t frame, bool grey);
// Every stadium's from the image `disc`, in PreferenceStadiums' order, each
// given to `take` as it is read, until `stop`. A picture that cannot be read
// is left out and `log` says why. On a thread of the caller's: about a
// second.
void ReadStadiumPictures(const std::filesystem::path& disc, const std::function<void(StadiumPicture)>& take,
                         const std::function<void(const std::string&)>& log, const std::atomic<bool>& stop);
} // namespace mscharged::resources
