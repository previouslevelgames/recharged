#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string_view>

namespace mscharged::platform
{
// Whether a file of this name can be a song: .mp3, .ogg, .flac or .wav.
bool SongFileName(std::string_view name);

// Decodes a song (MP3, OGG Vorbis, FLAC or WAV) to stereo float samples at its
// own sample rate. For one thread at a time.
class SongDecoder
{
public:
    // Null when the file is not a song it can read.
    static std::unique_ptr<SongDecoder> Open(const std::filesystem::path& file);
    ~SongDecoder();
    SongDecoder(const SongDecoder&) = delete;
    SongDecoder& operator=(const SongDecoder&) = delete;

    int Rate() const;
    // The next `frames` left and right samples into `samples`; fewer at the
    // song's end, 0 past it.
    std::size_t Read(float* samples, std::size_t frames);
    // Back to the start; false when that fails.
    bool Rewind();

private:
    struct State;
    explicit SongDecoder(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};
}
