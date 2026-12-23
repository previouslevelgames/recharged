#pragma once

// Own music (issue #186): what the game's music does, read by the host after a
// game frame, for the player's songs that play in place of it.

// One of the game's music tracks: its sound cue (0: none) and what it does.
struct ChargedMusicTrack
{
    unsigned cue;
    int state; // ChargedMusicState
};
enum ChargedMusicState
{
    CHARGED_MUSIC_STOPPED = 0,
    CHARGED_MUSIC_PLAYING = 1,
    CHARGED_MUSIC_PAUSED = 2, // it goes on where it was
};

struct ChargedMusicSnapshot
{
    ChargedMusicTrack menu;     // the front end's (FEMusic), the pause menu's too
    ChargedMusicTrack match;    // the stadium's
    ChargedMusicTrack overtime; // sudden death's, a match point's too
};

#ifdef __cplusplus
extern "C" {
#endif
// Game module entry: fills `snapshot` when `size` matches this build's
// struct; false otherwise.
typedef bool (*ChargedMusicSnapshotFunction)(ChargedMusicSnapshot* snapshot, unsigned size);
// Game module entry: the cues of the music tracks that play silent, because
// the host plays a song of the player for them (none: `count` 0). A track
// that plays goes silent, or comes back, at once.
typedef void (*ChargedConfigureOwnMusicFunction)(const unsigned* cues, int count);
#ifdef __cplusplus
}
#endif
