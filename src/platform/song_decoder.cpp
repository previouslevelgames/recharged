#include "platform/song_decoder.h"

#define STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"
#include "miniaudio.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <string>

namespace mscharged::platform
{
namespace
{
constexpr std::array<std::string_view, 4> kExtensions{".mp3", ".ogg", ".flac", ".wav"};

std::string Lower(std::string_view text)
{
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : char(c); });
    return lower;
}

// The format of a file by its first bytes; an MP3 has no mark of its own.
ma_encoding_format FormatOf(std::istream& file)
{
    char head[4]{};
    file.read(head, sizeof(head));
    file.clear();
    file.seekg(0);
    if (std::memcmp(head, "RIFF", 4) == 0 || std::memcmp(head, "RIFX", 4) == 0 || std::memcmp(head, "RF64", 4) == 0
        || std::memcmp(head, "riff", 4) == 0 || std::memcmp(head, "FORM", 4) == 0)
        return ma_encoding_format_wav;
    if (std::memcmp(head, "fLaC", 4) == 0) return ma_encoding_format_flac;
    if (std::memcmp(head, "OggS", 4) == 0) return ma_encoding_format_vorbis;
    return ma_encoding_format_mp3;
}

// The decoders read an open std::ifstream (the file handle), whose name they
// never see: a path of any characters opens the same on every system.
std::ifstream& File(ma_vfs_file file)
{
    return *static_cast<std::ifstream*>(file);
}

struct SongFile
{
    ma_vfs_callbacks callbacks{}; // first: what the decoders take for a ma_vfs
    std::ifstream file;
};

ma_result OpenSong(ma_vfs* vfs, const char*, ma_uint32, ma_vfs_file* file)
{
    *file = &static_cast<SongFile*>(vfs)->file;
    return MA_SUCCESS;
}

ma_result CloseSong(ma_vfs*, ma_vfs_file)
{
    return MA_SUCCESS; // SongFile closes it
}

ma_result ReadSong(ma_vfs*, ma_vfs_file handle, void* buffer, size_t bytes, size_t* read)
{
    auto& file = File(handle);
    file.read(static_cast<char*>(buffer), std::streamsize(bytes));
    const auto count = std::size_t(file.gcount());
    file.clear(); // the end of the file is no error: the song starts again
    if (read) *read = count;
    return count > 0 || bytes == 0 ? MA_SUCCESS : MA_AT_END;
}

ma_result SeekSong(ma_vfs*, ma_vfs_file handle, ma_int64 offset, ma_seek_origin origin)
{
    auto& file = File(handle);
    file.seekg(std::streamoff(offset), origin == ma_seek_origin_start ? std::ios::beg
                   : origin == ma_seek_origin_end                     ? std::ios::end
                                                                      : std::ios::cur);
    const bool done = bool(file);
    file.clear();
    return done ? MA_SUCCESS : MA_ERROR;
}

ma_result TellSong(ma_vfs*, ma_vfs_file handle, ma_int64* position)
{
    *position = ma_int64(File(handle).tellg());
    return *position >= 0 ? MA_SUCCESS : MA_ERROR;
}
}

bool SongFileName(std::string_view name)
{
    const auto dot = name.rfind('.');
    if (dot == std::string_view::npos || dot == 0) return false; // "._song.mp3" has a stem, ".mp3" has none
    const auto extension = Lower(name.substr(dot));
    return std::find(kExtensions.begin(), kExtensions.end(), extension) != kExtensions.end();
}

struct SongDecoder::State
{
    SongFile song;
    ma_decoder decoder{};
    bool open = false;
    ~State()
    {
        if (open) ma_decoder_uninit(&decoder);
    }
};

SongDecoder::SongDecoder(std::unique_ptr<State> state) : state_(std::move(state)) {}
SongDecoder::~SongDecoder() = default;

std::unique_ptr<SongDecoder> SongDecoder::Open(const std::filesystem::path& file)
{
    auto state = std::make_unique<State>();
    state->song.file.open(file, std::ios::binary);
    if (!state->song.file) return nullptr;
    auto& callbacks = state->song.callbacks;
    callbacks.onOpen = OpenSong;
    callbacks.onClose = CloseSong;
    callbacks.onRead = ReadSong;
    callbacks.onSeek = SeekSong;
    callbacks.onTell = TellSong;
    // Stereo at the song's own rate: SDL makes the output's rate of it.
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 2, 0);
    config.encodingFormat = FormatOf(state->song.file);
    if (ma_decoder_init_vfs(&state->song, "song", &config, &state->decoder) != MA_SUCCESS) return nullptr;
    state->open = true;
    if (state->decoder.outputSampleRate < 4000 || state->decoder.outputSampleRate > 384000) return nullptr;
    return std::unique_ptr<SongDecoder>(new SongDecoder(std::move(state)));
}

int SongDecoder::Rate() const
{
    return int(state_->decoder.outputSampleRate);
}

std::size_t SongDecoder::Read(float* samples, std::size_t frames)
{
    ma_uint64 read = 0;
    ma_decoder_read_pcm_frames(&state_->decoder, samples, frames, &read);
    return std::size_t(read);
}

bool SongDecoder::Rewind()
{
    return ma_decoder_seek_to_pcm_frame(&state_->decoder, 0) == MA_SUCCESS;
}
}
