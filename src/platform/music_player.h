#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace mscharged::platform
{
// Plays the player's own songs beside the game's sound, each on a channel of
// its own (issue #186): a song starts again when it ends, keeps its place
// while its channel is paused, and fades in and out. Files are read and
// decoded on a thread of its own, and SDL mixes the channels into the default
// playback device. Until a song plays it opens no device. Everything here is
// for the main thread; destroy it before SDL_Quit.
class MusicPlayer
{
public:
    static constexpr std::size_t kChannels = 4;
    enum class State { Stopped, Paused, Playing };
    enum class Check { Waiting, Good, Bad };

    MusicPlayer();
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    // Whether `song` plays: Waiting until its start has been decoded once. A
    // changed file (`stamp`: its time and size) is read again.
    Check CheckSong(const std::filesystem::path& song, std::uint64_t stamp);
    // What a channel plays. The same song goes on; another one starts at its
    // beginning. Cheap when nothing changes.
    void Set(std::size_t channel, const std::filesystem::path& song, State state);
    // 0..1, for every channel.
    void SetGain(float gain) { gain_ = gain; }

private:
    struct Voice;
    struct Wanted
    {
        std::filesystem::path song;
        State state = State::Stopped;
    };
    struct Checked
    {
        std::uint64_t stamp = 0;
        Check check = Check::Waiting;
    };

    void Run();
    bool HoldAudio(); // SDL's audio, once a song plays
    static void Fill(Voice& voice);
    std::unique_ptr<Voice> Start(const std::filesystem::path& song);
    // One round of the thread's work; whether voices still need it.
    bool Work(const std::array<Wanted, kChannels>& wanted);

    std::atomic<float> gain_{1.0f};
    // The main thread's copy of what it asked for.
    std::array<Wanted, kChannels> asked_;
    bool audio_held_ = false;
    bool audio_failed_ = false;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::array<Wanted, kChannels> wanted_;        // mutex_
    std::map<std::filesystem::path, Checked> checks_; // mutex_
    std::vector<std::filesystem::path> to_check_; // mutex_
    bool changed_ = false;                        // mutex_
    bool stop_ = false;                           // mutex_

    // The thread's own.
    std::array<std::unique_ptr<Voice>, kChannels> voices_;
    std::vector<std::unique_ptr<Voice>> leaving_;
    std::array<std::chrono::steady_clock::time_point, kChannels> retry_{};
    std::thread thread_;
};
}
