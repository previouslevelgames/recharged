#include "platform/music_player.h"
#include "platform/song_decoder.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace mscharged::platform
{
namespace
{
using Clock = std::chrono::steady_clock;
constexpr int kFrameBytes = 2 * int(sizeof(float));
constexpr float kFadeIn = 0.03f, kFadePause = 0.12f, kFadeStop = 0.25f; // seconds
constexpr float kVolumeSweep = 0.05f;                                   // seconds from silent to full
constexpr auto kRound = std::chrono::milliseconds(20);
}

// One song playing: the thread decodes into its ring, SDL's callback plays it.
struct MusicPlayer::Voice
{
    std::filesystem::path song;
    std::unique_ptr<SongDecoder> decoder;
    SDL_AudioStream* stream = nullptr;
    int rate = 0;
    std::size_t frames = 0;   // the ring's length, about a second
    std::vector<float> ring;  // left and right samples
    std::atomic<std::size_t> written{0}, played{0}; // frames, ever growing
    std::atomic<bool> audible{false};       // wanted to sound
    std::atomic<float> fade_out{kFadeStop}; // seconds it takes to go silent
    std::atomic<bool> silent{true};         // it has gone silent
    const std::atomic<float>* gain = nullptr;
    // The callback's own.
    float level = 0.0f;
    float volume = -1.0f; // the gain it has reached
    // The thread's own.
    Clock::time_point leaves; // when a voice that goes is dropped at the latest
    bool broken = false;      // the file stopped decoding

    ~Voice()
    {
        // Waits for a callback under way; none comes after it.
        if (stream) SDL_DestroyAudioStream(stream);
    }

    void Give(SDL_AudioStream* out, int bytes)
    {
        const bool on = audible.load(std::memory_order_relaxed);
        const float rise = 1.0f / (kFadeIn * float(rate));
        const float fall = 1.0f / (std::max(0.001f, fade_out.load(std::memory_order_relaxed)) * float(rate));
        const float sweep = 1.0f / (kVolumeSweep * float(rate));
        const float loud = std::clamp(gain->load(std::memory_order_relaxed), 0.0f, 1.0f);
        if (volume < 0.0f) volume = loud;
        float chunk[2 * 256];
        for (int left = bytes / kFrameBytes; left > 0;)
        {
            // Silent, it keeps its place in the song.
            if (!on && level <= 0.0f) { silent.store(true, std::memory_order_release); return; }
            const auto from = played.load(std::memory_order_relaxed);
            const auto ready = written.load(std::memory_order_acquire) - from;
            const std::size_t count = std::min({std::size_t(left), std::size_t(256), ready});
            if (count == 0) return; // not decoded yet: SDL plays silence meanwhile
            std::size_t given = 0;
            for (; given < count; ++given)
            {
                level = on ? std::min(1.0f, level + rise) : std::max(0.0f, level - fall);
                volume += std::clamp(loud - volume, -sweep, sweep);
                const float* sample = &ring[2 * ((from + given) % frames)];
                chunk[2 * given] = sample[0] * level * volume;
                chunk[2 * given + 1] = sample[1] * level * volume;
                if (!on && level <= 0.0f) { ++given; break; }
            }
            played.store(from + given, std::memory_order_release);
            SDL_PutAudioStreamData(out, chunk, int(given) * kFrameBytes);
            left -= int(given);
        }
    }

    static void SDLCALL Callback(void* userdata, SDL_AudioStream* stream, int additional, int)
    {
        static_cast<Voice*>(userdata)->Give(stream, additional);
    }
};

MusicPlayer::MusicPlayer() = default;

MusicPlayer::~MusicPlayer()
{
    if (thread_.joinable())
    {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        wake_.notify_one();
        thread_.join();
    }
    for (auto& voice : voices_) voice.reset();
    leaving_.clear();
    if (audio_held_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

bool MusicPlayer::HoldAudio()
{
    if (audio_held_ || audio_failed_) return audio_held_;
    // A hold of its own: the game's sound comes and goes with the game, and the
    // last one gone quits SDL's audio.
    audio_held_ = SDL_InitSubSystem(SDL_INIT_AUDIO);
    audio_failed_ = !audio_held_;
    if (audio_failed_) std::fprintf(stderr, "Own music: no audio (%s)\n", SDL_GetError());
    return audio_held_;
}

MusicPlayer::Check MusicPlayer::CheckSong(const std::filesystem::path& song, std::uint64_t stamp)
{
    {
        std::lock_guard lock(mutex_);
        auto& known = checks_[song];
        if (known.stamp == stamp && stamp != 0) return known.check;
        known = {stamp, Check::Waiting};
        to_check_.push_back(song);
        changed_ = true;
        if (!thread_.joinable()) thread_ = std::thread([this] { Run(); });
    }
    wake_.notify_one();
    return Check::Waiting;
}

void MusicPlayer::Set(std::size_t channel, const std::filesystem::path& song, State state)
{
    auto& asked = asked_[channel];
    if (song.empty()) state = State::Stopped;
    if (asked.state == state && (state == State::Stopped || asked.song == song)) return;
    if (state != State::Stopped && !HoldAudio()) return;
    asked = {song, state};
    {
        std::lock_guard lock(mutex_);
        wanted_[channel] = asked;
        changed_ = true;
        if (!thread_.joinable()) thread_ = std::thread([this] { Run(); });
    }
    wake_.notify_one();
}

void MusicPlayer::Fill(Voice& voice)
{
    while (!voice.broken)
    {
        const auto at = voice.written.load(std::memory_order_relaxed);
        const auto free = voice.frames - (at - voice.played.load(std::memory_order_acquire));
        const auto count = std::min({free, voice.frames - at % voice.frames, std::size_t(4096)});
        if (count == 0) return;
        float* to = &voice.ring[2 * (at % voice.frames)];
        std::size_t read = voice.decoder->Read(to, count);
        // The song's end: from its start again, without a pause.
        if (read == 0 && voice.decoder->Rewind()) read = voice.decoder->Read(to, count);
        if (read == 0) voice.broken = true;
        voice.written.store(at + read, std::memory_order_release);
    }
}

std::unique_ptr<MusicPlayer::Voice> MusicPlayer::Start(const std::filesystem::path& song)
{
    auto voice = std::make_unique<Voice>();
    voice->song = song;
    voice->decoder = SongDecoder::Open(song);
    if (!voice->decoder) return nullptr;
    voice->rate = voice->decoder->Rate();
    voice->frames = std::size_t(voice->rate);
    voice->ring.resize(2 * voice->frames);
    voice->gain = &gain_;
    Fill(*voice);
    if (voice->written.load() == 0) return nullptr;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, voice->rate};
    voice->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Voice::Callback, voice.get());
    if (voice->stream) SDL_ResumeAudioStreamDevice(voice->stream);
    return voice;
}

bool MusicPlayer::Work(const std::array<Wanted, kChannels>& wanted)
{
    const auto now = Clock::now();
    bool busy = false;
    for (std::size_t n = 0; n < kChannels; ++n)
    {
        auto& voice = voices_[n];
        const auto& want = wanted[n];
        if (voice && (want.state == State::Stopped || voice->song != want.song || voice->broken))
        {
            const bool broken = voice->broken;
            if (broken)
            {
                std::lock_guard lock(mutex_);
                checks_[voice->song].check = Check::Bad;
            }
            voice->fade_out = kFadeStop;
            voice->audible = false;
            voice->leaves = now + std::chrono::seconds(1);
            leaving_.push_back(std::move(voice));
            if (broken) { retry_[n] = now + std::chrono::seconds(3); continue; }
        }
        // A paused channel's song starts once it plays.
        if (!voice && want.state == State::Playing && now >= retry_[n])
        {
            voice = Start(want.song);
            if (!voice)
            {
                std::lock_guard lock(mutex_);
                checks_[want.song].check = Check::Bad;
                retry_[n] = now + std::chrono::seconds(3);
            }
            else if (!voice->stream)
            {
                std::fprintf(stderr, "Own music: no playback device (%s)\n", SDL_GetError());
                voice.reset();
                retry_[n] = now + std::chrono::seconds(3);
            }
        }
        if (voice)
        {
            const bool plays = want.state == State::Playing;
            if (!plays) voice->fade_out = kFadePause;
            else voice->silent = false;
            voice->audible = plays;
            Fill(*voice);
        }
        busy = busy || voice || want.state == State::Playing;
    }
    leaving_.erase(std::remove_if(leaving_.begin(), leaving_.end(), [&](const auto& voice) {
        if (voice->silent.load(std::memory_order_acquire) || now >= voice->leaves) return true;
        Fill(*voice);
        return false;
    }), leaving_.end());
    return busy || !leaving_.empty();
}

void MusicPlayer::Run()
{
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    std::unique_lock lock(mutex_);
    bool busy = false;
    while (!stop_)
    {
        if (busy) wake_.wait_for(lock, kRound, [this] { return changed_ || stop_; });
        else wake_.wait(lock, [this] { return changed_ || stop_; });
        if (stop_) return;
        changed_ = false;
        const auto wanted = wanted_;
        const auto check = std::move(to_check_);
        to_check_.clear();
        lock.unlock();
        for (const auto& song : check)
        {
            float start[2 * 64];
            const auto decoder = SongDecoder::Open(song);
            const bool good = decoder && decoder->Read(start, 64) > 0;
            std::lock_guard done(mutex_);
            checks_[song].check = good ? Check::Good : Check::Bad;
        }
        busy = Work(wanted);
        lock.lock();
    }
}
}
