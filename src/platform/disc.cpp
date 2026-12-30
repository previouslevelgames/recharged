#include "disc.h"
#include "path.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <stdexcept>

#include <nod.h>

namespace mscharged
{
namespace
{
using Handle = std::unique_ptr<NodHandle, decltype(&nod_free)>;

void Check(NodResult result, const char* context)
{
    if (result != NOD_RESULT_OK)
    {
        const char* error = nod_error_message();
        throw std::runtime_error(std::string(context) + ": " + (error ? error : "Disc reader failed"));
    }
}

uint32_t CountFile(uint32_t index, NodNodeKind kind, const char*, uint32_t, void* data)
{
    if (kind == NOD_NODE_KIND_FILE)
        ++*static_cast<uint32_t*>(data);
    return index + 1;
}
bool IsChargedHeader(const NodDiscHeader& header)
{
    constexpr uint8_t wii_magic[] = {0x5D, 0x1C, 0x9E, 0xA3};
    const std::string game_id(header.game_id, sizeof(header.game_id));
    return std::equal(std::begin(wii_magic), std::end(wii_magic), header.wii_magic)
        && game_id.substr(0, 3) == "R4Q" && game_id.substr(4) == "01";
}

// The image formats the game reads ("ISO", "RVZ", "WBFS"); null for the
// others nod knows (CISO, WIA, GCZ ...), which are not offered.
const char* FormatName(NodFormat format)
{
    switch (format)
    {
    case NOD_FORMAT_ISO: return "ISO";
    case NOD_FORMAT_RVZ: return "RVZ";
    case NOD_FORMAT_WBFS: return "WBFS";
    default: return nullptr;
    }
}

bool IsWbfsName(const std::filesystem::path& path)
{
    auto extension = PathUtf8(path.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return extension == ".wbfs";
}

constexpr const char* kFormatError = "This build accepts ISO, RVZ and WBFS disc images.";

std::string HeaderTitle(const NodDiscHeader& header)
{
    return std::string(header.game_title, std::find(std::begin(header.game_title), std::end(header.game_title), '\0'));
}

Handle OpenChargedDisc(const std::filesystem::path& path,
                       NodDiscHeader& header, NodDiscMeta& metadata)
{
    NodHandle* raw_disc = nullptr;
    Check(nod_disc_open(PathUtf8(path).c_str(), nullptr, &raw_disc), "Cannot open disc");
    Handle disc(raw_disc, nod_free);
    Check(nod_disc_header(disc.get(), &header), "Cannot read disc header");
    Check(nod_disc_meta(disc.get(), &metadata), "Cannot read disc metadata");

    if (!IsChargedHeader(header))
        throw std::runtime_error("Expected a Mario Strikers Charged Wii image (R4Q?01).");
    if (!FormatName(metadata.format)) throw std::runtime_error(kFormatError);

    return disc;
}

Handle OpenGamePartition(NodHandle* disc)
{
    NodHandle* raw_partition = nullptr;
    Check(nod_disc_open_partition_kind(disc, NOD_PARTITION_KIND_DATA, nullptr, &raw_partition),
          "Cannot open game data partition");
    return Handle(raw_partition, nod_free);
}
}

namespace
{
// Opens the game partition of an open Charged disc and counts its files.
DiscInfo ReadChargedInfo(NodHandle* disc, const NodDiscHeader& header, const NodDiscMeta& metadata)
{
    auto partition = OpenGamePartition(disc);
    uint32_t file_count = 0;
    nod_partition_iterate_fst(partition.get(), CountFile, &file_count);
    if (const char* error = nod_error_message())
        throw std::runtime_error(std::string("Cannot read game file table: ") + error);
    if (file_count == 0)
        throw std::runtime_error("The game data partition has no files.");

    return {FormatName(metadata.format),
            std::string(header.game_id, sizeof(header.game_id)), HeaderTitle(header), header.disc_version,
            file_count};
}
}

DiscInfo InspectDisc(const std::filesystem::path& path)
{
    NodDiscHeader header{};
    NodDiscMeta metadata{};
    auto disc = OpenChargedDisc(path, header, metadata);
    return ReadChargedInfo(disc.get(), header, metadata);
}

DiscProbe ProbeDisc(const std::filesystem::path& path)
{
    DiscProbe probe;
    const auto fail = [&](DiscProbe::Kind kind, const char* context) {
        const char* error = nod_error_message();
        probe.kind = kind;
        probe.error = std::string(context) + ": " + (error ? error : "Disc reader failed");
        return probe;
    };
    NodHandle* raw_disc = nullptr;
    const NodResult opened = nod_disc_open(PathUtf8(path).c_str(), nullptr, &raw_disc);
    Handle disc(raw_disc, nod_free);
    // A format error: the file is no disc image the reader knows (an ISO of
    // something else). Other errors come from an image it could not read, and
    // so does a format error of a .wbfs file: a split image missing a part
    // (.wbf1 ...) fails as a wrong WBFS size.
    if (opened != NOD_RESULT_OK)
        return fail(opened == NOD_RESULT_ERR_FORMAT && !IsWbfsName(path) ? DiscProbe::Kind::NotDisc
                                                                         : DiscProbe::Kind::Unreadable,
                    "Cannot open disc");
    NodDiscHeader header{};
    NodDiscMeta metadata{};
    if (nod_disc_header(disc.get(), &header) != NOD_RESULT_OK)
        return fail(DiscProbe::Kind::Unreadable, "Cannot read disc header");
    if (nod_disc_meta(disc.get(), &metadata) != NOD_RESULT_OK)
        return fail(DiscProbe::Kind::Unreadable, "Cannot read disc metadata");
    if (!IsChargedHeader(header))
    {
        probe.kind = DiscProbe::Kind::OtherGame;
        probe.info.game_id = std::string(header.game_id, sizeof(header.game_id));
        probe.info.title = HeaderTitle(header);
        probe.info.revision = header.disc_version;
        probe.info.file_count = 0;
        return probe;
    }
    if (!FormatName(metadata.format))
    {
        probe.error = kFormatError;
        return probe;
    }
    try
    {
        probe.info = ReadChargedInfo(disc.get(), header, metadata);
        probe.kind = DiscProbe::Kind::Charged;
    }
    catch (const std::exception& error) { probe.error = error.what(); }
    return probe;
}

namespace
{
std::vector<std::uint8_t> ReadPartitionFile(NodHandle* partition, const std::string& file, std::size_t max_size)
{
    NodNodeKind kind{};
    uint32_t length = 0;
    const uint32_t index = nod_partition_find_file(partition, file.c_str(), &kind, &length);
    if (index == NOD_FST_STOP || kind != NOD_NODE_KIND_FILE)
        throw std::runtime_error("The disc has no " + file + ".");
    if (length > max_size)
        throw std::runtime_error("The disc's " + file + " is unexpectedly large.");
    NodHandle* raw_file = nullptr;
    Check(nod_partition_open_file(partition, index, &raw_file), ("Cannot open " + file).c_str());
    Handle handle(raw_file, nod_free);
    std::vector<std::uint8_t> data(length);
    std::size_t done = 0;
    while (done < data.size())
    {
        const int64_t read = nod_read(handle.get(), data.data() + done, data.size() - done);
        if (read < 0) Check(NOD_RESULT_ERR_IO, ("Cannot read " + file).c_str());
        if (read <= 0) throw std::runtime_error("The disc's " + file + " ends early.");
        done += std::size_t(read);
    }
    return data;
}
}

std::vector<std::uint8_t> ReadDiscFile(const std::filesystem::path& path, const std::string& file,
                                       std::size_t max_size)
{
    NodDiscHeader header{};
    NodDiscMeta metadata{};
    auto disc = OpenChargedDisc(path, header, metadata);
    auto partition = OpenGamePartition(disc.get());
    return ReadPartitionFile(partition.get(), file, max_size);
}

DiscFiles::DiscFiles(const std::filesystem::path& path)
{
    struct Opened
    {
        Handle disc{nullptr, nod_free}, partition{nullptr, nod_free};
    };
    auto opened = std::make_shared<Opened>();
    NodDiscHeader header{};
    NodDiscMeta metadata{};
    opened->disc = OpenChargedDisc(path, header, metadata);
    opened->partition = OpenGamePartition(opened->disc.get());
    partition_ = std::shared_ptr<void>(opened, opened->partition.get());
}

DiscFiles::File DiscFiles::Open(const std::string& name)
{
    auto* partition = static_cast<NodHandle*>(partition_.get());
    NodNodeKind kind{};
    std::uint32_t length = 0;
    const std::uint32_t index = nod_partition_find_file(partition, name.c_str(), &kind, &length);
    if (index == NOD_FST_STOP || kind != NOD_NODE_KIND_FILE)
        throw std::runtime_error("The disc has no " + name + ".");
    NodHandle* handle = nullptr;
    Check(nod_partition_open_file(partition, index, &handle), ("Cannot open " + name).c_str());
    File file;
    file.partition_ = partition_;
    file.handle_ = std::shared_ptr<void>(handle, [](void* raw) { nod_free(static_cast<NodHandle*>(raw)); });
    file.size_ = length;
    return file;
}

std::vector<std::uint8_t> DiscFiles::File::Read(std::uint64_t offset, std::size_t size)
{
    if (offset > size_ || size > size_ - offset) throw std::runtime_error("A read past the end of a disc file.");
    auto* handle = static_cast<NodHandle*>(handle_.get());
    if (nod_seek(handle, std::int64_t(offset), 0) != std::int64_t(offset))
        throw std::runtime_error("Cannot seek in a disc file.");
    std::vector<std::uint8_t> data(size);
    std::size_t done = 0;
    while (done < data.size())
    {
        const std::int64_t read = nod_read(handle, data.data() + done, data.size() - done);
        if (read <= 0) throw std::runtime_error("Cannot read a disc file.");
        done += std::size_t(read);
    }
    return data;
}

DiscImage::DiscImage(const std::filesystem::path& disc)
{
    NodHandle* handle = nullptr;
    Check(nod_disc_open(PathUtf8(disc).c_str(), nullptr, &handle), "Cannot open disc");
    handle_ = std::shared_ptr<void>(handle, [](void* raw) { nod_free(static_cast<NodHandle*>(raw)); });
}

void DiscImage::Seek(std::int64_t offset, int origin)
{
    nod_seek(static_cast<NodHandle*>(handle_.get()), offset, origin);
}

std::int64_t DiscImage::Tell()
{
    return nod_seek(static_cast<NodHandle*>(handle_.get()), 0, 1);
}

std::size_t DiscImage::Read(void* data, std::size_t size)
{
    auto* bytes = static_cast<std::uint8_t*>(data);
    std::size_t done = 0;
    while (done < size) {
        const std::int64_t read = nod_read(static_cast<NodHandle*>(handle_.get()), bytes + done, size - done);
        if (read <= 0) break;
        done += std::size_t(read);
    }
    return done;
}

bool IsStrikersGameId(const std::string& game_id)
{
    return game_id.size() == 6 && game_id.compare(0, 3, "G4Q") == 0 && game_id.compare(4, 2, "01") == 0
        && (game_id[3] == 'E' || game_id[3] == 'P' || game_id[3] == 'J');
}

std::vector<std::vector<std::uint8_t>> ReadStrikersFiles(const std::filesystem::path& path,
                                                         const std::vector<std::string>& files, std::size_t max_size)
{
    NodHandle* raw_disc = nullptr;
    Check(nod_disc_open(PathUtf8(path).c_str(), nullptr, &raw_disc), "Cannot open the GameCube disc");
    Handle disc(raw_disc, nod_free);
    NodDiscHeader header{};
    Check(nod_disc_header(disc.get(), &header), "Cannot read the GameCube disc header");
    if (!IsStrikersGameId(std::string(header.game_id, sizeof(header.game_id))))
        throw std::runtime_error("Expected a Super Mario Strikers GameCube image (G4QE01, G4QP01 or G4QJ01).");
    auto partition = OpenGamePartition(disc.get());
    std::vector<std::vector<std::uint8_t>> out;
    for (const auto& file : files) out.push_back(ReadPartitionFile(partition.get(), file, max_size));
    return out;
}

const char* DiscRegionName(const std::string& game_id)
{
    if (game_id.size() != 6) return "Unknown region";
    switch (game_id[3])
    {
    case 'E': return "USA";
    case 'P': return "Europe";
    case 'J': return "Japan";
    case 'K': return "Korea";
    default: return "Unknown region";
    }
}

std::vector<std::uint8_t> ReadDiscMainDol(const std::filesystem::path& path)
{
    NodDiscHeader header{};
    NodDiscMeta metadata{};
    auto disc = OpenChargedDisc(path, header, metadata);
    auto partition = OpenGamePartition(disc.get());
    NodPartitionMeta partition_metadata{};
    Check(nod_partition_meta(partition.get(), &partition_metadata), "Cannot read the game program");
    const auto& dol = partition_metadata.raw_dol;
    if (!dol.data || dol.size < 0x100)
        throw std::runtime_error("The game data partition has no main.dol.");
    // Copy while the partition handle still owns the borrowed bytes.
    return std::vector<std::uint8_t>(dol.data, dol.data + dol.size);
}

std::uint64_t ReadDiscTitleId(const std::filesystem::path& path)
{
    NodDiscHeader header{};
    NodDiscMeta metadata{};
    auto disc = OpenChargedDisc(path, header, metadata);
    auto partition = OpenGamePartition(disc.get());
    NodPartitionMeta partition_metadata{};
    Check(nod_partition_meta(partition.get(), &partition_metadata),
          "Cannot read game title metadata");
    const auto& tmd = partition_metadata.raw_tmd;
    // Pinned nod's SignedHeader/TmdHeader are fixed RSA-2048 records, with
    // a 0x140-byte signature header and an eight-byte BE identity at 0x18c.
    // Retain the partition handle while using its borrowed metadata bytes.
    constexpr unsigned char rsa2048[] = {0x00, 0x01, 0x00, 0x01};
    if (!tmd.data || tmd.size < 0x1e4)
        throw std::runtime_error("The game data partition has no complete TMD header.");
    if (!std::equal(std::begin(rsa2048), std::end(rsa2048), tmd.data))
        throw std::runtime_error("Unsupported game TMD signature layout.");
    std::uint64_t title = 0;
    for (unsigned i = 0; i < 8; ++i)
        title = (title << 8) | tmd.data[0x18c + i];
    if (!title)
        throw std::runtime_error("The game TMD has no title identity.");
    return title;
}

std::uint16_t ReadDiscTitleGroupId(const std::filesystem::path& path)
{
    NodDiscHeader header{};
    NodDiscMeta metadata{};
    auto disc = OpenChargedDisc(path, header, metadata);
    auto partition = OpenGamePartition(disc.get());
    NodPartitionMeta partition_metadata{};
    Check(nod_partition_meta(partition.get(), &partition_metadata),
          "Cannot read game title metadata");
    const auto& tmd = partition_metadata.raw_tmd;
    constexpr unsigned char rsa2048[] = {0x00, 0x01, 0x00, 0x01};
    if (!tmd.data || tmd.size < 0x1e4)
        throw std::runtime_error("The game data partition has no complete TMD header.");
    if (!std::equal(std::begin(rsa2048), std::end(rsa2048), tmd.data))
        throw std::runtime_error("Unsupported game TMD signature layout.");
    // Pinned nod's fixed RSA-2048 TmdHeader places group_id at0x198.
    // Read the BE scalar while the owning partition handle is alive.
    return (std::uint16_t(tmd.data[0x198]) << 8) | tmd.data[0x199];
}
}
