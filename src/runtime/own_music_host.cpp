#include "runtime/own_music_host.h"

#include "bootstrap/launch_options.h"
#include "bootstrap/table_texts.h"
#include "bootstrap/watch_link.h"
#include "platform/hotkey_filter.h"
#include "platform/match_replay_file.h"
#include "platform/name_glyphs.h"
#include "platform/path.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <filesystem>
#include <system_error>
#include <utility>

namespace mscharged::runtime
{
static_assert(kOwnMusic, "cmake/OwnMusic.cmake and kOwnMusic (bootstrap/music_places.h) differ");

namespace
{
std::atomic<int> sPresses{0}; // the hotkey's

bool AnyPicked(const MusicSongs& songs)
{
    return std::any_of(songs.begin(), songs.end(), [](const std::string& song) { return !song.empty(); });
}

// A song's kind for the log ("mp3"): its name stays the player's.
std::string Kind(const std::string& song)
{
    std::string kind = song.substr(std::min(song.rfind('.'), song.size() - 1) + 1);
    std::transform(kind.begin(), kind.end(), kind.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return kind;
}
} // namespace

OwnMusicHost::OwnMusicHost(SDL_Window* window, std::filesystem::path folder, Settings& settings,
                           ChargedMusicSnapshotFunction snapshot, ChargedConfigureOwnMusicFunction silence, Log log)
    : window_(window), settings_(settings), snapshot_(snapshot), silence_(silence), log_(std::move(log)),
      music_(std::move(folder))
{
    // Steam's Game Mode can't show the folder: it is there once the player looks
    // for it in Desktop Mode.
    if (UnderGamescope())
    {
        std::error_code error;
        std::filesystem::create_directories(music_.Folder(), error);
    }
    music_.Configure(settings_.own_music, settings_.music_songs);
    std::string line;
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
        if (!settings_.music_songs[n].empty())
            line += (line.empty() ? "" : ", ") + std::string(kMusicPlaces[n].key) + " " + Kind(settings_.music_songs[n]);
    log_("Own music: " + (line.empty() ? std::string("no song picked")
                                       : (settings_.own_music ? "on (" : "off (") + line + ")"));
    sPresses = 0;
    platform::SetHotkeyAction(HotkeyMusic, [] { ++sPresses; });
    if (!SDL_AddEventWatch(Dropped, this)) log_(std::string("Own music: no songs by drag and drop: ") + SDL_GetError());
}

OwnMusicHost::~OwnMusicHost()
{
    SDL_RemoveEventWatch(Dropped, this);
    platform::SetHotkeyAction(HotkeyMusic, nullptr);
}

bool OwnMusicHost::Dropped(void* self, SDL_Event* event)
{
    auto& host = *static_cast<OwnMusicHost*>(self);
    // (A replay or a Watch link opens its match instead: original_game.cpp.)
    if (event->type == SDL_EVENT_DROP_FILE && event->drop.data && event->drop.windowID == SDL_GetWindowID(host.window_)
        && !IsWatchLink(event->drop.data) && !replay::IsReplayFile(PathFromUtf8(event->drop.data)))
    {
        const std::lock_guard lock(host.mutex_);
        host.dropped_.emplace_back(event->drop.data);
    }
    return true;
}

OwnMusicHost::Save OwnMusicHost::SaveNow() const
{
    return [on = settings_.own_music, songs = settings_.music_songs](Settings& s) {
        s.own_music = on;
        s.music_songs = songs;
    };
}

void OwnMusicHost::Switch(bool on, const char* where)
{
    settings_.own_music = on;
    music_.Configure(on, settings_.music_songs);
    log_(std::string("Own music: ") + (on ? "on" : "off") + " (" + where + ")");
}

void OwnMusicHost::Fill(overlay::GameSettingsModel::OwnMusic& model)
{
    using Status = platform::OwnMusic::Status;
    using State = overlay::GameSettingsModel::OwnMusic::State;
    music_.KeepFresh();
    model.available = true;
    model.on = settings_.own_music;
    // Steam's Game Mode has no windows beside the game's.
    model.folder_opens = !UnderGamescope();
    model.result = result_;
    model.songs.clear();
    for (const auto& song : music_.Songs())
    {
        model.songs.push_back(music_.Title(song));
        platform::NoteNameGlyphs(model.songs.back());
    }
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
    {
        auto& place = model.places[n];
        place = {};
        const auto& song = settings_.music_songs[n];
        if (song.empty()) continue;
        place.song = music_.Title(song);
        platform::NoteNameGlyphs(place.song);
        const auto& songs = music_.Songs();
        const auto found = std::find(songs.begin(), songs.end(), song);
        if (found != songs.end()) place.index = int(found - songs.begin());
        switch (music_.StatusOf(n))
        {
        case Status::Missing: place.state = State::Missing; break;
        case Status::Unreadable: place.state = State::Unreadable; break;
        default: place.state = State::Plays; break;
        }
    }
}

OwnMusicHost::Save OwnMusicHost::Apply(const overlay::GameSettingChange& change)
{
    using overlay::GameSetting;
    switch (change.setting)
    {
    case GameSetting::OwnMusic: Switch(change.value != 0, "Settings"); return SaveNow();
    case GameSetting::OwnMusicSong:
    {
        if (change.group < 0 || std::size_t(change.group) >= kMusicPlaces.size()) return {};
        const auto& songs = music_.Songs();
        const bool own = change.value >= 0 && std::size_t(change.value) < songs.size();
        const auto place = std::size_t(change.group);
        settings_.music_songs[place] = own ? songs[std::size_t(change.value)] : std::string();
        // Who picks a song wants to hear it.
        if (own) settings_.own_music = true;
        music_.Configure(settings_.own_music, settings_.music_songs);
        preview_ = own ? kMusicPlaces[place].key : "";
        log_(std::string("Own music: ") + kMusicPlaces[place].key + " plays "
             + (own ? "a song (" + Kind(settings_.music_songs[place]) + ")" : std::string("the game's music")));
        return SaveNow();
    }
    case GameSetting::OwnMusicFolder: OpenFolder(); return {};
    case GameSetting::ResetOwnMusic:
        settings_.music_songs = {};
        music_.Configure(settings_.own_music, settings_.music_songs);
        log_("Own music: the game's music everywhere");
        return SaveNow();
    default: return {};
    }
}

void OwnMusicHost::OpenFolder()
{
    std::error_code error;
    std::filesystem::create_directories(music_.Folder(), error);
    if (!error && SDL_OpenURL(FileUrl(music_.Folder()).c_str())) result_.clear();
    else result_ = texts::T("menus.music.not_opened", {{"folder", PathUtf8(music_.Folder())}});
}

void OwnMusicHost::TakeDropped()
{
    std::vector<std::string> files;
    {
        const std::lock_guard lock(mutex_);
        files.swap(dropped_);
    }
    for (const auto& file : files) music_.Add(PathFromUtf8(file));
    while (const auto added = music_.TakeAdded())
    {
        using Result = platform::OwnMusic::Added::Result;
        switch (added->result)
        {
        case Result::Done:
            result_ = texts::T("menus.music.added", {{"song", music_.Title(added->name)}});
            log_("Own music: a song added (" + Kind(added->name) + ")");
            break;
        case Result::NoSong: result_ = texts::T("menus.music.no_song", {{"file", added->name}}); break;
        case Result::Failed:
            result_ = texts::T("menus.music.not_added", {{"file", added->name}});
            log_("Own music: a song could not be copied into the music folder");
            break;
        }
        platform::NoteNameGlyphs(result_);
        message_ = result_;
    }
}

void OwnMusicHost::LogTroubles()
{
    using Status = platform::OwnMusic::Status;
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
    {
        const auto status = music_.StatusOf(n);
        if (status == logged_[n]) continue;
        logged_[n] = status;
        if (status != Status::Missing && status != Status::Unreadable) continue;
        log_(std::string("Own music: ") + kMusicPlaces[n].key + "'s song (" + Kind(settings_.music_songs[n]) + ") "
             + (status == Status::Missing ? "is not in the music folder" : "can't be played") + "; the game's music plays");
    }
}

void OwnMusicHost::Frame(float gain, const std::optional<std::string>& page)
{
    TakeDropped();
    if (sPresses.exchange(0) % 2)
    {
        if (!AnyPicked(settings_.music_songs)) message_ = texts::T("menus.music.none_picked");
        else
        {
            Switch(!settings_.own_music, "hotkey");
            save_ = SaveNow();
            message_ = texts::T(settings_.own_music ? "menus.music.now_on" : "menus.music.now_off");
        }
    }
    if (!page || *page != preview_) preview_.clear();
    music_.Preview(preview_.empty() ? -1 : MusicPlaceIndex(preview_));

    ChargedMusicSnapshot game{};
    const bool known = snapshot_ && snapshot_(&game, sizeof game);
    music_.Frame(known ? &game : nullptr, gain);
    if (const auto cues = music_.TakeSilentCues()) silence_(cues->data(), int(cues->size()));
    LogTroubles();
}

OwnMusicHost::Save OwnMusicHost::TakeSave()
{
    return std::exchange(save_, {});
}

std::optional<std::string> OwnMusicHost::TakeMessage()
{
    return std::exchange(message_, std::nullopt);
}
}
