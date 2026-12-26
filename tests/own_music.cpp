// The player's own songs (issue #186): the formats, the music folder, which
// song sounds where as the game's music starts, pauses and ends, which of the
// game's tracks go silent, and what is really played (SDL's disk driver writes
// it to a file, set in cmake/OwnMusic.cmake).
#include "platform/own_music.h"
#include "platform/path.h"
#include "platform/song_decoder.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using namespace mscharged;
using platform::MusicPlayer;
using platform::OwnMusic;
using platform::SongDecoder;

int failures = 0;

void Check(bool ok, const std::string& what)
{
    if (ok) return;
    std::fprintf(stderr, "FAILED: %s\n", what.c_str());
    ++failures;
}

const fs::path kSongs = MSCHARGED_TEST_SONGS;

// A 16-bit stereo tone of 441 Hz (at 44100 Hz: 441 whole waves a second).
void WriteWave(const fs::path& file, int rate, int frames, int amplitude = 16384)
{
    std::ofstream out(file, std::ios::binary);
    const auto word = [&](unsigned value, int bytes) {
        for (int n = 0; n < bytes; ++n) out.put(char(value >> (8 * n)));
    };
    const unsigned size = unsigned(frames) * 4;
    out << "RIFF"; word(36 + size, 4); out << "WAVEfmt "; word(16, 4); word(1, 2); word(2, 2);
    word(unsigned(rate), 4); word(unsigned(rate) * 4, 4); word(4, 2); word(16, 2); out << "data"; word(size, 4);
    for (int n = 0; n < frames; ++n)
        for (int side = 0; side < 2; ++side)
            word(unsigned(int(amplitude * std::sin(2.0 * 3.14159265358979 * 441.0 * n / rate))) & 0xffff, 2);
}

float Peak(const std::vector<float>& samples)
{
    float peak = 0.0f;
    for (const float sample : samples) peak = std::max(peak, std::fabs(sample));
    return peak;
}

void Decoders()
{
    for (const char* name : {"tone.mp3", "tone.ogg", "tone.flac"})
    {
        const auto song = SongDecoder::Open(kSongs / name);
        Check(song != nullptr, std::string(name) + " opens");
        if (!song) continue;
        Check(song->Rate() == 22050, std::string(name) + " keeps its rate");
        std::vector<float> samples(2 * 44100);
        const auto length = song->Read(samples.data(), 44100);
        // Lossy formats round their length up to a block.
        Check(length >= 10900 && length <= 13500, std::string(name) + " is half a second: " + std::to_string(length));
        samples.resize(2 * length);
        Check(std::fabs(Peak(samples) - 0.5f) < 0.1f, std::string(name) + " at half of full scale");
        Check(samples[2 * 5000] == samples[2 * 5000 + 1], std::string(name) + ": mono on both sides");
        float more[8];
        Check(song->Read(more, 4) == 0, std::string(name) + " ends");
        std::vector<float> again(samples.size());
        Check(song->Rewind() && song->Read(again.data(), length) == length && again == samples,
              std::string(name) + " starts again the same");
    }
    Check(!SongDecoder::Open(kSongs / "README.md"), "a text file is no song");
    Check(!SongDecoder::Open(kSongs / "none.mp3"), "a missing file is no song");

    Check(platform::SongFileName("a.mp3") && platform::SongFileName("A B.OGG") && platform::SongFileName("x.y.Flac")
              && platform::SongFileName("z.wav"),
          "song names");
    Check(!platform::SongFileName(".mp3") && !platform::SongFileName("a.mp4") && !platform::SongFileName("mp3")
              && !platform::SongFileName("a.mp3.part"),
          "other names");
}

void Places()
{
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
    {
        Check(MusicPlaceIndex(kMusicPlaces[n].key) == int(n), std::string("one key ") + kMusicPlaces[n].key);
        Check(MusicPlaceOfCue(kMusicPlaces[n].cue) == int(n), std::string("one cue ") + kMusicPlaces[n].key);
    }
    Check(std::count_if(kMusicPlaces.begin(), kMusicPlaces.end(), [](const auto& place) { return place.crowd; }) == 7,
          "seven stadiums have no music of their own");
    Check(std::count_if(kMusicPlaces.begin(), kMusicPlaces.end(),
                        [](const auto& place) { return place.kind == MusicPlaceKind::Stadium; }) == 16,
          "sixteen stadiums");
    Check(ValidSongName("") && ValidSongName("Caf\xC3\xA9 #1.mp3") && !ValidSongName("../a.mp3")
              && !ValidSongName("a\\b.mp3") && !ValidSongName("a\nb.mp3") && !ValidSongName(".."),
          "song names are file names of the folder");
}

// What SDL has played since `from` (bytes of the file): its loudest sample.
struct Tape
{
    fs::path file;
    SDL_AudioSpec spec{};
    std::streamoff Now() const
    {
        std::error_code error;
        const auto size = fs::file_size(file, error);
        return error ? 0 : std::streamoff(size) & ~std::streamoff(15);
    }
    float Peak(std::streamoff from, std::streamoff to) const
    {
        std::ifstream in(file, std::ios::binary);
        in.seekg(from);
        std::vector<char> bytes(std::size_t(std::max<std::streamoff>(0, to - from)));
        in.read(bytes.data(), std::streamsize(bytes.size()));
        const int count = int(in.gcount()) / (SDL_AUDIO_BYTESIZE(spec.format));
        float peak = 0.0f;
        for (int n = 0; n < count; ++n)
        {
            float value = 0.0f;
            if (spec.format == SDL_AUDIO_S16)
                value = float(reinterpret_cast<const Sint16*>(bytes.data())[n]) / 32768.0f;
            else value = reinterpret_cast<const float*>(bytes.data())[n];
            peak = std::max(peak, std::fabs(value));
        }
        return peak;
    }
};

struct Table
{
    OwnMusic& music;
    ChargedMusicSnapshot game{};
    float gain = 1.0f;
    std::vector<unsigned> silent;
    // Frames of the game for `seconds`.
    void Run(double seconds)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        do
        {
            music.Frame(&game, gain);
            if (auto cues = music.TakeSilentCues()) silent = std::move(*cues);
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        } while (std::chrono::steady_clock::now() < end);
    }
    bool Silent(const char* place) const
    {
        const auto cue = kMusicPlaces[std::size_t(MusicPlaceIndex(place))].cue;
        return std::find(silent.begin(), silent.end(), cue) != silent.end();
    }
};

ChargedMusicTrack Track(const char* place, int state = CHARGED_MUSIC_PLAYING)
{
    return {kMusicPlaces[std::size_t(MusicPlaceIndex(place))].cue, state};
}

std::string& Song(MusicSongs& songs, const char* place)
{
    return songs[std::size_t(MusicPlaceIndex(place))];
}

void Playing(const fs::path& folder, Tape& tape)
{
    fs::create_directories(folder);
    // 0.5 of full scale, trimmed to 0.25 at full volume (kSongTrim).
    WriteWave(folder / "menu.wav", 44100, 4410); // 0.1 s, so it repeats
    WriteWave(folder / "quiet.wav", 32000, 32000, 4096);
    fs::copy_file(kSongs / "tone.mp3", folder / PathFromUtf8("T\xC3\xB6ne.MP3"));
    fs::copy_file(kSongs / "README.md", folder / "broken.mp3");
    fs::copy_file(kSongs / "README.md", folder / "notes.txt");
    fs::create_directories(folder / "album.mp3");

    OwnMusic music(folder);
    Check(music.Songs() == std::vector<std::string>{"broken.mp3", "menu.wav", "quiet.wav", "T\xC3\xB6ne.MP3"},
          "the folder's songs, by name");
    Check(music.Title("menu.wav") == "menu", "a song's title is its name");

    MusicSongs songs{};
    Song(songs, "main_menu") = "menu.wav";
    Song(songs, "title") = "menu.wav";
    Song(songs, "sand_tomb") = "quiet.wav";
    Song(songs, "the_palace") = "quiet.wav";
    Song(songs, "lava_pit") = "broken.mp3";
    Song(songs, "the_vice") = "gone.ogg";
    music.Configure(true, songs);
    Table table{music};
    table.Run(0.3);
    const auto status = [&](const char* place) { return music.StatusOf(std::size_t(MusicPlaceIndex(place))); };
    Check(status("main_menu") == OwnMusic::Status::Plays && status("lava_pit") == OwnMusic::Status::Unreadable
              && status("the_vice") == OwnMusic::Status::Missing && status("overtime") == OwnMusic::Status::Original,
          "what each place plays");
    Check(table.silent.size() == 3 && table.Silent("title") && table.Silent("main_menu") && table.Silent("sand_tomb"),
          "a song's track goes silent, a crowd's recording and a song that cannot play leave theirs");

    // Nothing sounds while the game has no music, or music without a song.
    auto mark = tape.Now();
    table.game.menu = Track("hall_of_fame");
    table.Run(0.3);
    Check(tape.Peak(mark, tape.Now()) == 0.0f, "silent without a song for the place");

    // The main menu's song, over and over, at the volume asked for.
    table.game.menu = Track("main_menu");
    table.Run(0.3);
    mark = tape.Now();
    table.Run(0.5);
    float peak = tape.Peak(mark, tape.Now());
    Check(std::fabs(peak - 0.25f) < 0.02f, "the song plays, again after its end: " + std::to_string(peak));
    table.gain = 0.2f;
    table.Run(0.3);
    mark = tape.Now();
    table.Run(0.2);
    peak = tape.Peak(mark, tape.Now());
    Check(std::fabs(peak - 0.05f) < 0.01f, "at the volume asked for: " + std::to_string(peak));
    table.gain = 1.0f;

    // Paused with the game's track (the HOME menu), and on again.
    table.game.menu.state = CHARGED_MUSIC_PAUSED;
    table.Run(0.5);
    mark = tape.Now();
    table.Run(0.2);
    Check(tape.Peak(mark, tape.Now()) == 0.0f, "paused with the game's track");
    table.game.menu.state = CHARGED_MUSIC_PLAYING;
    table.Run(0.3);
    mark = tape.Now();
    table.Run(0.2);
    Check(tape.Peak(mark, tape.Now()) > 0.2f, "and on again");

    // Into a match: the menu's song goes, the stadium's plays.
    table.game.menu = {};
    table.game.match = Track("the_palace");
    table.Run(0.7);
    mark = tape.Now();
    table.Run(0.3);
    peak = tape.Peak(mark, tape.Now());
    Check(std::fabs(peak - 0.0625f) < 0.01f, "the stadium's song alone: " + std::to_string(peak));

    // A song for another place is heard alone at once; every track is silent.
    music.Preview(MusicPlaceIndex("title"));
    table.Run(0.7);
    Check(table.Silent("hall_of_fame") && !table.Silent("the_palace"), "a preview is heard without the game's music");
    mark = tape.Now();
    table.Run(0.3);
    peak = tape.Peak(mark, tape.Now());
    Check(std::fabs(peak - 0.25f) < 0.02f, "a preview is heard alone: " + std::to_string(peak));
    music.Preview(MusicPlaceIndex("the_palace"));
    table.Run(0.1);
    Check(music.Previewed() == -1, "a place that sounds anyway needs no preview");
    table.Run(0.6);
    Check(!table.Silent("hall_of_fame"), "the game's music is back after a preview");

    // Switched off, everything is the game's own again.
    music.Configure(false, songs);
    table.Run(0.6);
    Check(table.silent.empty(), "off: no track is silent");
    mark = tape.Now();
    table.Run(0.2);
    Check(tape.Peak(mark, tape.Now()) == 0.0f, "off: no song plays");
    music.Configure(true, songs);
    table.Run(0.3);
    Check(table.silent.size() == 3, "on again");

    // A song that is gone gives its place back to the game's track.
    fs::remove(folder / "menu.wav");
    music.Refresh();
    table.Run(0.1);
    Check(status("title") == OwnMusic::Status::Missing && !table.Silent("title"), "a song that is gone");
}

OwnMusic::Added Add(OwnMusic& music, const fs::path& file)
{
    music.Add(file);
    for (int n = 0; n < 400; ++n)
    {
        if (auto added = music.TakeAdded()) return *added;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Check(false, "a copy ends");
    return {};
}

void Adding(const fs::path& folder, const fs::path& outside)
{
    using Result = OwnMusic::Added::Result;
    fs::create_directories(outside / "other");
    WriteWave(outside / "one.wav", 8000, 800);
    WriteWave(outside / "other/one.wav", 8000, 1600);
    fs::copy_file(kSongs / "README.md", outside / "text.mp3");
    OwnMusic music(folder); // a folder that is not there yet
    Check(music.Songs().empty(), "no folder, no songs");
    auto added = Add(music, outside / "one.wav");
    Check(added.result == Result::Done && added.name == "one.wav" && music.Songs().size() == 1, "a song is added");
    added = Add(music, outside / "one.wav");
    Check(added.result == Result::Done && added.name == "one.wav" && music.Songs().size() == 1, "once");
    added = Add(music, outside / "other/one.wav");
    Check(added.result == Result::Done && added.name == "one (2).wav" && music.Songs().size() == 2,
          "another one of that name gets a number");
    Check(Add(music, outside / "text.mp3").result == Result::NoSong && music.Songs().size() == 2,
          "a file that is no song stays out");
    fs::copy_file(kSongs / "tone.ogg", folder / "one.ogg");
    music.Refresh();
    Check(music.Title("one.wav") == "one.wav" && music.Title("one (2).wav") == "one (2)",
          "names that differ in nothing else keep their extensions");
}
}

int main()
{
    Decoders();
    Places();
    if (!SDL_Init(SDL_INIT_AUDIO))
    {
        std::fprintf(stderr, "No audio: %s\n", SDL_GetError());
        return 1;
    }
    // A device of its own keeps SDL's file open and growing for the whole test.
    Tape tape;
    if (const char* file = std::getenv("SDL_AUDIO_DISK_OUTPUT_FILE")) tape.file = file;
    const SDL_AudioDeviceID device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    SDL_GetAudioDeviceFormat(device, &tape.spec, nullptr);
    Check(tape.spec.format == SDL_AUDIO_S16 || tape.spec.format == SDL_AUDIO_F32, "a format this test reads");
    const auto root = fs::temp_directory_path() / ("own-music-" + std::to_string(SDL_GetTicksNS()));
    Playing(root / PathFromUtf8("m\xC3\xBCsic"), tape);
    Adding(root / "new", root / "outside");
    SDL_CloseAudioDevice(device);
    SDL_Quit();
    std::error_code error;
    fs::remove_all(root, error);
    if (failures == 0) std::puts("own music: all checks passed");
    return failures == 0 ? 0 : 1;
}
