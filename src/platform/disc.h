#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace mscharged
{
struct DiscInfo
{
    std::string format;
    std::string game_id;
    std::string title;
    uint8_t revision;
    uint32_t file_count;
};

// A release in platform/game_release.h whose game module is in this build.
bool SupportedRelease(const DiscInfo& info);

// "USA", "Europe", "Japan", "Korea" from the disc ID's region letter.
const char* DiscRegionName(const std::string& game_id);

// Opens the image read-only and checks the Charged header and data partition.
// This is a metadata/readability check, not a full-disc integrity check.
DiscInfo InspectDisc(const std::filesystem::path& path);

// What InspectDisc finds in a file, without throwing: the launcher's image
// library lists Charged images, leaves other games out and shows the rest as
// unreadable.
struct DiscProbe
{
    enum class Kind
    {
        Charged,    // Mario Strikers Charged with a readable game partition: `info`
        OtherGame,  // a GameCube or Wii image of another game: `info` has its ID and title
        NotDisc,    // no disc image format the reader knows (`error` says so)
        Unreadable, // a disc image that cannot be read, or not as ISO, RVZ or WBFS: `error`
    };
    Kind kind = Kind::Unreadable;
    DiscInfo info{};
    std::string error;
};
DiscProbe ProbeDisc(const std::filesystem::path& path);

// A file of a Charged image's data partition, by its path there (any case,
// e.g. "Art/fe/us_banner.tpl"). Throws std::runtime_error when the image or
// the file cannot be read or the file is larger than `max_size` bytes.
std::vector<std::uint8_t> ReadDiscFile(const std::filesystem::path& disc, const std::string& file,
                                       std::size_t max_size);

// A Charged image's data partition for files read in parts (its movies). On
// one thread; both throw std::runtime_error as ReadDiscFile does.
class DiscFiles
{
public:
    explicit DiscFiles(const std::filesystem::path& disc);
    class File
    {
    public:
        std::uint64_t Size() const { return size_; }
        // `size` bytes from `offset` on.
        std::vector<std::uint8_t> Read(std::uint64_t offset, std::size_t size);

    private:
        friend class DiscFiles;
        std::shared_ptr<void> partition_, handle_;
        std::uint64_t size_ = 0;
    };
    File Open(const std::string& file);

private:
    std::shared_ptr<void> partition_; // with its disc
};

// A disc image as the console's drive reads it (an RVZ or WBFS file's disc,
// not its own bytes). On one thread; the constructor throws
// std::runtime_error when the image cannot be opened.
class DiscImage
{
public:
    explicit DiscImage(const std::filesystem::path& disc);
    void Seek(std::int64_t offset, int origin); // SEEK_SET, SEEK_CUR or SEEK_END
    std::int64_t Tell();
    // The bytes read, fewer at the end or where the file cannot be read.
    std::size_t Read(void* data, std::size_t size);

private:
    std::shared_ptr<void> handle_;
};

// Super Mario Strikers (GameCube): G4QE01, G4QP01 or G4QJ01.
bool IsStrikersGameId(const std::string& game_id);
// Files of a Super Mario Strikers image, in the order asked for, by their paths
// there (any case). Throws std::runtime_error when the image is not Super Mario
// Strikers or a file cannot be read or is larger than `max_size` bytes.
std::vector<std::vector<std::uint8_t>> ReadStrikersFiles(const std::filesystem::path& disc,
                                                         const std::vector<std::string>& files, std::size_t max_size);
// The game's main.dol from the data partition, as its boot header locates it.
std::vector<std::uint8_t> ReadDiscMainDol(const std::filesystem::path& path);

// Actual data-partition TMD title identity for native ES/storage services.
// Does not derive a title from the disc ID or authenticate the TMD signature.
std::uint64_t ReadDiscTitleId(const std::filesystem::path& path);

// Actual BE group identity in the same data-partition TMD header. No UID can
// be derived from this metadata; a native IOS process owns that separately.
std::uint16_t ReadDiscTitleGroupId(const std::filesystem::path& path);
}
