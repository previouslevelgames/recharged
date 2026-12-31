// Own music (issue #186): tells the host what the game's music does, and keeps
// the tracks silent that a song of the player replaces (tweak patch 0143). The
// game's music itself runs on as always, so a match, its rollback and its
// replays are the same with and without songs.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The music tracks belong to the isolated original game module
#endif
#include "platform/music_tracks.h"

#include "Game/Audio/XSoundHandle.h"
#include "Game/DB/StadiumInfo.h"
#include "Game/FE/feMusic.h"
#include "Game/Game.h"
#include "Game/GameInfo.h"
#include "Game/Sys/audio.h"

#include "mscharged_tweaks.h"

namespace FEMusic
{
extern unsigned long mCurrentMusicCue; // feMusic.cpp
}

namespace
{
constexpr unsigned kOvertimeCue = 0x1326CB0C; // PlaySuddenDeathMusic, GameStreams.cpp
constexpr unsigned kCategoryMusic = 2;        // the mix category (game_tweaks.cpp)
constexpr int kMostCues = 64;

unsigned sSilent[kMostCues];
int sSilentCount;

// What each track is tracked with, besides its cue.
void* MenuContext()
{
    return (void*)FEMusic::StartStreamIfDifferent;
}
void* OvertimeContext()
{
    return (void*)-1;
}

ChargedMusicTrack Track(unsigned long cue, void* context)
{
    ChargedMusicTrack track{0, CHARGED_MUSIC_STOPPED};
    if (cue == 0 || !context || !IsSoundTracked(cue, context)) return track;
    track.cue = unsigned(cue);
    // A paused track keeps no handle, or one in its paused state (the HOME
    // menu pauses every sound). One that ended by itself is still wanted.
    const XSoundHandle* handle = FindSoundHandle(cue, context);
    track.state = !handle || handle->m_State == SOUND_HANDLE_PAUSED ? CHARGED_MUSIC_PAUSED : CHARGED_MUSIC_PLAYING;
    return track;
}
} // namespace

extern "C" {

__attribute__((visibility("default"))) bool charged_music_snapshot(ChargedMusicSnapshot* snapshot, unsigned size)
{
    if (!snapshot || size != sizeof(ChargedMusicSnapshot)) return false;
    *snapshot = {};
    snapshot->menu = Track(FEMusic::mCurrentMusicCue, MenuContext());
    if (g_pGame)
        snapshot->match = Track(GetStadiumSoundID(GameInfoManager::Instance()->GetStadium()), g_pGame);
    snapshot->overtime = Track(kOvertimeCue, OvertimeContext());
    return true;
}

__attribute__((visibility("default"))) void charged_configure_own_music(const unsigned* cues, int count)
{
    sSilentCount = 0;
    for (int n = 0; cues && n < count && sSilentCount < kMostCues; ++n)
        if (cues[n] != 0) sSilent[sSilentCount++] = cues[n];
}

bool mscharged_tweak_music_level(const void* handle, unsigned category)
{
    if (category != kCategoryMusic) return false;
    // By its handle, not by what the menus say plays: a track starts before
    // FEMusic notes its cue.
    for (int n = 0; handle && n < sSilentCount; ++n)
    {
        const unsigned long cue = sSilent[n];
        if (FindSoundHandle(cue, MenuContext()) != handle && FindSoundHandle(cue, OvertimeContext()) != handle
            && (!g_pGame || FindSoundHandle(cue, g_pGame) != handle))
            continue;
        mscharged_tweak_silence_sound_level();
        break;
    }
    return true;
}

} // extern "C"
