#pragma once

// Own music: the places in the game that can play a song of the player, [music]
// in recharged.ini (issue #186). Each is one of the game's own music cues: the
// game keeps running its track, silent while a song plays for it (the module's
// src/platform/music_tracks.cpp, tweak patch 0143), and the host's player
// follows it (src/platform/own_music.h).

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace mscharged
{
// The builds that have own music: Windows and Linux. The others have no player
// (cmake/OwnMusic.cmake, checked against this), no page and no hotkey; its
// settings stay as they are. A Steam Deck runs the Linux build without it:
// platform::OwnMusicSupported (platform/steam_deck.h) is what to ask.
#if defined(_WIN32) || (defined(__linux__) && !defined(__SWITCH__))
inline constexpr bool kOwnMusic = true;
#else
inline constexpr bool kOwnMusic = false;
#endif

enum class MusicPlaceKind
{
    Menu,     // the menus' music
    Stadium,  // a match in that stadium
    Overtime, // sudden death and a match point
};

struct MusicPlace
{
    const char* key;  // [music] key
    const char* name; // English name (log lines; the pages take the texts')
    unsigned cue;     // the game's sound cue
    MusicPlaceKind kind;
    // The stadium has no music of its own: its cue is a recording of the crowd,
    // which plays on under the song.
    bool crowd = false;
};

// Append only within a kind; the module gets cues, never positions.
inline constexpr std::array<MusicPlace, 27> kMusicPlaces{{
    {"title", "Title screen", 0xE326F931, MusicPlaceKind::Menu},
    {"main_menu", "Main menu", 0x445ABF3A, MusicPlaceKind::Menu},
    {"pause_menu", "Pause menu", 0x89992DA1, MusicPlaceKind::Menu},
    {"online", "Online and cups", 0x244C90C8, MusicPlaceKind::Menu},
    {"strikers_101", "Strikers 101 and results", 0x11EAB39F, MusicPlaceKind::Menu},
    {"hall_of_fame", "Hall of Fame", 0x96384A12, MusicPlaceKind::Menu},
    {"cup_news_good", "Cup news: a good round", 0xAE597F5E, MusicPlaceKind::Menu},
    {"cup_news_bad", "Cup news: a bad round", 0x2447F290, MusicPlaceKind::Menu},
    {"cup_news_other", "Cup news: other rounds", 0x2341D569, MusicPlaceKind::Menu},
    {"cup_won", "Cup won", 0x244A44AE, MusicPlaceKind::Menu},
    {"battle_dome", "Battle Dome", 0x8B6C14E4, MusicPlaceKind::Stadium, true},
    {"bowser_stadium", "Bowser Stadium", 0x862772EC, MusicPlaceKind::Stadium, true},
    {"crater_field", "Crater Field", 0x215ED3A8, MusicPlaceKind::Stadium, true},
    {"crystal_canyon", "Crystal Canyon", 0xA82E624D, MusicPlaceKind::Stadium},
    {"the_dump", "The Dump", 0x437A5819, MusicPlaceKind::Stadium},
    {"galactic_stadium", "Galactic Stadium", 0x68B728DB, MusicPlaceKind::Stadium},
    {"konga_coliseum", "Konga Coliseum", 0x97040F14, MusicPlaceKind::Stadium, true},
    {"lava_pit", "Lava Pit", 0xB34FCC14, MusicPlaceKind::Stadium},
    {"pipeline_central", "Pipeline Central", 0x4F188DC2, MusicPlaceKind::Stadium, true},
    {"storm_ship", "Storm Ship", 0x8D8D9F6C, MusicPlaceKind::Stadium},
    {"the_palace", "The Palace", 0x9D12C1CA, MusicPlaceKind::Stadium, true},
    {"thunder_island", "Thunder Island", 0x20B59138, MusicPlaceKind::Stadium},
    {"the_underground", "The Underground", 0xC97F4330, MusicPlaceKind::Stadium, true},
    {"the_vice", "The Vice", 0x4384028A, MusicPlaceKind::Stadium},
    {"the_wastelands", "The Wastelands", 0xE4429879, MusicPlaceKind::Stadium},
    {"sand_tomb", "Sand Tomb", 0x80A56FBB, MusicPlaceKind::Stadium},
    {"overtime", "Overtime", 0x1326CB0C, MusicPlaceKind::Overtime},
}};

// [music] <place>: the song's file name in the music folder, or empty for the
// game's own music (kMusicPlaces order).
using MusicSongs = std::array<std::string, kMusicPlaces.size()>;

// The place of a [music] key or of a cue of the game, or -1.
inline constexpr int MusicPlaceIndex(std::string_view key)
{
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
        if (key == kMusicPlaces[n].key) return int(n);
    return -1;
}
inline constexpr int MusicPlaceOfCue(unsigned cue)
{
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
        if (cue == kMusicPlaces[n].cue) return int(n);
    return -1;
}

// Whether `name` can be a song: a file name of the music folder itself (no
// path, no line break), or empty for none.
inline bool ValidSongName(const std::string& name)
{
    if (name.empty()) return true;
    if (name == "." || name == ".." || name.size() > 512) return false;
    for (const unsigned char c : name)
        if (c < 0x20 || c == 0x7f || c == '/' || c == '\\') return false;
    return true;
}
} // namespace mscharged
