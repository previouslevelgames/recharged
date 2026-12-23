#pragma once

#include "bootstrap/config.h"
#include "overlay/game_settings.h"
#include "platform/music_tracks.h"
#include "platform/own_music.h"

#include <array>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct SDL_Window;
union SDL_Event;

namespace mscharged::runtime
{
// Own music in the running game (issue #186): the player's songs beside the
// game's own music, their pages (OPTIONS > SETTINGS > SOUND > OWN MUSIC), the
// hotkey that switches them, and songs dropped on the game's window. On the
// host loop's thread.
class OwnMusicHost
{
public:
    using Save = std::function<void(Settings&)>; // what a change does to the saved settings
    using Log = std::function<void(const std::string& line)>;

    // `folder`: the music folder; `settings`: the running game's, whose
    // [music] this changes; `snapshot` and `silence`: the game module's.
    OwnMusicHost(SDL_Window* window, std::filesystem::path folder, Settings& settings,
                 ChargedMusicSnapshotFunction snapshot, ChargedConfigureOwnMusicFunction silence, Log log);
    ~OwnMusicHost();
    OwnMusicHost(const OwnMusicHost&) = delete;
    OwnMusicHost& operator=(const OwnMusicHost&) = delete;

    // The pages' model, while they show.
    void Fill(overlay::GameSettingsModel::OwnMusic& model);
    // A change on the pages (GameSetting::OwnMusic...): applied, and how it is
    // saved (none: nothing to save).
    Save Apply(const overlay::GameSettingChange& change);

    // Once a frame, after the game's own. `gain`: the master volume and the
    // Music level (0..1); `page`: the song page that shows, by its place's key
    // (its song is heard, whatever the game plays), or none.
    void Frame(float gain, const std::optional<std::string>& page);
    // What the hotkey changed, to save, and a message for the player.
    Save TakeSave();
    std::optional<std::string> TakeMessage();

private:
    static bool Dropped(void* self, SDL_Event* event);
    Save SaveNow() const;
    void Switch(bool on, const char* where);
    void OpenFolder();
    void TakeDropped();
    void LogTroubles();

    SDL_Window* window_;
    Settings& settings_;
    ChargedMusicSnapshotFunction snapshot_;
    ChargedConfigureOwnMusicFunction silence_;
    Log log_;
    platform::OwnMusic music_;
    std::string preview_; // the place whose song was picked on the page that shows
    std::string result_;  // what the latest song added or the folder's button did
    Save save_;
    std::optional<std::string> message_;
    std::array<platform::OwnMusic::Status, kMusicPlaces.size()> logged_{};
    std::mutex mutex_;    // the dropped files: SDL's events can come from another thread
    std::vector<std::string> dropped_;
};
}
