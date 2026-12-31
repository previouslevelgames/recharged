#pragma once

#include "bootstrap/music_places.h"
#include "platform/music_player.h"
#include "platform/music_tracks.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

namespace mscharged::platform
{
// The player's own songs in place of the game's music (issue #186): the files
// of the music folder, which one plays at which place ([music]), and what
// sounds now. It follows the game's own music, which runs on silent, so a song
// starts, pauses and ends where the game's track does. In the seven stadiums
// whose track is only a recording of the crowd, the song plays over it.
class OwnMusic
{
public:
    // `folder`: the music folder; made when a song is added or it is opened.
    explicit OwnMusic(std::filesystem::path folder);
    ~OwnMusic();

    const std::filesystem::path& Folder() const { return folder_; }
    // [music]: takes effect with the next Frame.
    void Configure(bool enabled, const MusicSongs& songs);
    // Once a frame, after the game's (`game` null: it has no music): what
    // plays now, at `gain` (0..1: the master volume and the Music level).
    void Frame(const ChargedMusicSnapshot* game, float gain);
    // The cues of the game's tracks that play silent (charged_configure_own_music),
    // when they are others than the last ones taken.
    std::optional<std::vector<unsigned>> TakeSilentCues();

    // The songs of the folder by file name, in alphabetical order, as of the
    // last Refresh, and how a page shows one: without its extension, unless
    // two of them differ in nothing else.
    const std::vector<std::string>& Songs() const { return names_; }
    std::string Title(const std::string& song) const;
    // Lists the folder and looks at the picked songs again.
    void Refresh();
    // The same, at most once a second (while a page shows them).
    void KeepFresh();

    enum class Status { Original, Waiting, Plays, Missing, Unreadable };
    // What `place` plays while own music is on.
    Status StatusOf(std::size_t place) const;
    // Lets the song of `place` be heard now, wherever the game is (-1: no more).
    // A place whose music plays anyway needs none.
    void Preview(int place) { preview_ = place; }
    int Previewed() const { return preview_; }

    // Copies a song into the folder, apart from the main thread; the result
    // comes with TakeAdded.
    struct Added
    {
        enum class Result { Done, NoSong, Failed } result = Result::Done;
        std::string name; // the song's name in the folder, or the refused file's
    };
    void Add(const std::filesystem::path& file);
    std::optional<Added> TakeAdded();

private:
    struct Picked
    {
        std::filesystem::path file; // empty: none, or it is gone
        std::uint64_t stamp = 0;
        bool missing = false;
    };
    void LookAtPicked();
    bool Usable(int place) const;
    static Added CopySong(const std::filesystem::path& folder, const std::filesystem::path& file);

    std::filesystem::path folder_;
    MusicPlayer player_;
    bool enabled_ = true;
    MusicSongs songs_{};
    std::array<Picked, kMusicPlaces.size()> picked_{};
    std::array<MusicPlayer::Check, kMusicPlaces.size()> checks_{};
    std::vector<std::string> names_;
    std::chrono::steady_clock::time_point refreshed_{};
    int preview_ = -1;
    std::optional<std::vector<unsigned>> silent_, taken_;
    std::vector<std::future<Added>> adding_;
};
}
