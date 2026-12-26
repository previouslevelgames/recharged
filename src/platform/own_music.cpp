#include "platform/own_music.h"
#include "platform/path.h"
#include "platform/song_decoder.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <system_error>

namespace mscharged::platform
{
namespace
{
// Songs are mastered far louder than the game's music: this brings a usual one
// to the level the game's own tracks play at.
constexpr float kSongTrim = 0.5f;

enum Channel : std::size_t { kMenu, kMatch, kOvertime, kPreview };
static_assert(kPreview + 1 == MusicPlayer::kChannels);

std::string Stem(const std::string& name)
{
    return name.substr(0, name.rfind('.'));
}

bool SameLetters(const std::string& a, const std::string& b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
    });
}

bool Before(const std::string& a, const std::string& b)
{
    const auto less = [](unsigned char x, unsigned char y) { return std::tolower(x) < std::tolower(y); };
    if (std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), less)) return true;
    if (std::lexicographical_compare(b.begin(), b.end(), a.begin(), a.end(), less)) return false;
    return a < b;
}
}

OwnMusic::OwnMusic(std::filesystem::path folder) : folder_(std::move(folder))
{
    Refresh();
}

OwnMusic::~OwnMusic() = default;

void OwnMusic::Configure(bool enabled, const MusicSongs& songs)
{
    enabled_ = enabled;
    if (songs_ == songs) return;
    songs_ = songs;
    LookAtPicked();
}

void OwnMusic::LookAtPicked()
{
    for (std::size_t n = 0; n < songs_.size(); ++n)
    {
        auto& picked = picked_[n];
        picked = {};
        if (songs_[n].empty() || !ValidSongName(songs_[n])) continue;
        const auto file = folder_ / PathFromUtf8(songs_[n]);
        std::error_code error;
        const auto size = std::filesystem::file_size(file, error);
        if (error) { picked.missing = true; continue; }
        const auto time = std::filesystem::last_write_time(file, error);
        picked.file = file;
        picked.stamp = std::uint64_t(time.time_since_epoch().count()) * 1099511628211ull ^ std::uint64_t(size) ^ 1;
        if (picked.stamp == 0) picked.stamp = 1;
        checks_[n] = player_.CheckSong(picked.file, picked.stamp);
    }
}

void OwnMusic::Refresh()
{
    refreshed_ = std::chrono::steady_clock::now();
    names_.clear();
    std::error_code error;
    for (std::filesystem::directory_iterator entry(folder_, error), end; !error && entry != end; entry.increment(error))
    {
        const auto name = PathUtf8(entry->path().filename());
        // "._song.mp3" is a Mac's note beside a song it copied, not a song.
        std::error_code kind;
        if (name.rfind("._", 0) == 0 || !SongFileName(name) || !ValidSongName(name) || !entry->is_regular_file(kind))
            continue;
        names_.push_back(name);
    }
    std::sort(names_.begin(), names_.end(), Before);
    LookAtPicked();
}

void OwnMusic::KeepFresh()
{
    if (std::chrono::steady_clock::now() - refreshed_ >= std::chrono::seconds(1)) Refresh();
}

std::string OwnMusic::Title(const std::string& song) const
{
    const auto stem = Stem(song);
    const auto same = std::count_if(names_.begin(), names_.end(),
                                    [&](const auto& other) { return SameLetters(Stem(other), stem); });
    return same > 1 ? song : stem;
}

OwnMusic::Status OwnMusic::StatusOf(std::size_t place) const
{
    if (place >= songs_.size() || songs_[place].empty()) return Status::Original;
    if (picked_[place].file.empty()) return Status::Missing;
    switch (checks_[place])
    {
    case MusicPlayer::Check::Good: return Status::Plays;
    case MusicPlayer::Check::Bad: return Status::Unreadable;
    default: return Status::Waiting;
    }
}

bool OwnMusic::Usable(int place) const
{
    return enabled_ && place >= 0 && StatusOf(std::size_t(place)) == Status::Plays;
}

void OwnMusic::Frame(const ChargedMusicSnapshot* game, float gain)
{
    using State = MusicPlayer::State;
    for (std::size_t n = 0; n < picked_.size(); ++n)
        if (!picked_[n].file.empty()) checks_[n] = player_.CheckSong(picked_[n].file, picked_[n].stamp);
    player_.SetGain(gain * kSongTrim);

    static constexpr ChargedMusicTrack kNothing{0, CHARGED_MUSIC_STOPPED};
    const std::array<ChargedMusicTrack, 3> tracks{game ? game->menu : kNothing, game ? game->match : kNothing,
                                                  game ? game->overtime : kNothing};
    // A place that sounds anyway is its own preview.
    for (const auto& track : tracks)
        if (preview_ >= 0 && track.state == CHARGED_MUSIC_PLAYING && MusicPlaceOfCue(track.cue) == preview_)
            preview_ = -1;
    const bool previewing = Usable(preview_);
    for (std::size_t n = 0; n < tracks.size(); ++n)
    {
        const int place = tracks[n].state == CHARGED_MUSIC_STOPPED ? -1 : MusicPlaceOfCue(tracks[n].cue);
        if (!Usable(place)) { player_.Set(n, {}, State::Stopped); continue; }
        player_.Set(n, picked_[std::size_t(place)].file,
                    previewing || tracks[n].state == CHARGED_MUSIC_PAUSED ? State::Paused : State::Playing);
    }
    if (previewing) player_.Set(kPreview, picked_[std::size_t(preview_)].file, State::Playing);
    else player_.Set(kPreview, {}, State::Stopped);

    // The game's tracks a song plays for are silent; the crowd's recordings
    // play on. A preview is heard alone.
    std::vector<unsigned> cues;
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
        if (!kMusicPlaces[n].crowd && (previewing || Usable(int(n)))) cues.push_back(kMusicPlaces[n].cue);
    silent_ = std::move(cues);
}

std::optional<std::vector<unsigned>> OwnMusic::TakeSilentCues()
{
    if (!silent_ || silent_ == taken_ || (!taken_ && silent_->empty())) return std::nullopt;
    taken_ = silent_;
    return silent_;
}

OwnMusic::Added OwnMusic::CopySong(const std::filesystem::path& folder, const std::filesystem::path& file)
{
    // One at a time: several songs dropped at once can have the same name.
    static std::mutex turn;
    const std::lock_guard lock(turn);
    const auto name = PathUtf8(file.filename());
    if (!SongFileName(name) || !ValidSongName(name)) return {Added::Result::NoSong, name};
    const auto decoder = SongDecoder::Open(file);
    float start[2 * 64];
    if (!decoder || decoder->Read(start, 64) == 0) return {Added::Result::NoSong, name};

    std::error_code error;
    std::filesystem::create_directories(folder, error);
    // The same song again (or one dragged out of the folder itself) stays as
    // it is; another one of the same name gets a number.
    const auto size = std::filesystem::file_size(file, error);
    if (error) return {Added::Result::Failed, name};
    auto target = folder / file.filename();
    for (int n = 2; std::filesystem::exists(target, error); ++n)
    {
        if (std::filesystem::equivalent(target, file, error)
            || (std::filesystem::file_size(target, error) == size && !error))
            return {Added::Result::Done, PathUtf8(target.filename())};
        if (n > 99) return {Added::Result::Failed, name};
        target = folder / PathFromUtf8(Stem(name) + " (" + std::to_string(n) + ")" + name.substr(name.rfind('.')));
    }
    // Under another name until it is whole: the list shows whole songs only.
    auto part = target;
    part += ".part";
    if (!std::filesystem::copy_file(file, part, std::filesystem::copy_options::overwrite_existing, error) || error)
    {
        std::filesystem::remove(part, error);
        return {Added::Result::Failed, name};
    }
    std::filesystem::rename(part, target, error);
    if (error)
    {
        std::filesystem::remove(part, error);
        return {Added::Result::Failed, name};
    }
    return {Added::Result::Done, PathUtf8(target.filename())};
}

void OwnMusic::Add(const std::filesystem::path& file)
{
    adding_.push_back(std::async(std::launch::async, &OwnMusic::CopySong, folder_, file));
}

std::optional<OwnMusic::Added> OwnMusic::TakeAdded()
{
    for (auto it = adding_.begin(); it != adding_.end(); ++it)
    {
        if (it->wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        auto added = it->get();
        adding_.erase(it);
        if (added.result == Added::Result::Done) Refresh();
        return added;
    }
    return std::nullopt;
}
}
