#pragma once

// Sound levels: the volume of each group of the game's sounds, [audio] in
// recharged.ini, 0-100 % (issue #59). A group's level scales the levels the
// game itself sets (the levels of its own mixes, and its own volume bars where
// its Audio Options are in use, see GameVolumes) and comes before the master
// volume.
// The game module receives them (charged_configure_sound_volumes) before
// original main starts; its hooks in the tweak series (patch 0020) sort every
// sound into a group by the game's mix category and sound bank.

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace mscharged
{
// Order of the volumes the game module receives (src/platform/game_tweaks.cpp).
// Append only.
enum class SoundGroup : unsigned
{
    Music = 0,
    Effects = 1,
    Voices = 2,
    Crowd = 3,
    Menus = 4,
    Cutscenes = 5,
    Movies = 6,
};

struct SoundGroupInfo
{
    SoundGroup group;
    const char* key;         // [audio] key
    const char* name;        // launcher label and log name
    const char* description; // launcher description
};

inline constexpr std::array<SoundGroupInfo, 7> kSoundGroups{{
    {SoundGroup::Music, "music_volume", "Music", "Menu and match music."},
    {SoundGroup::Effects, "effects_volume", "Sound effects",
     "Kicks, tackles, items, the electric fence, stadium and weather sounds."},
    {SoundGroup::Voices, "voice_volume", "Voices", "The characters' voice lines, also in the menus."},
    {SoundGroup::Crowd, "crowd_volume", "Crowd", "The stadium crowd's cheering and chants."},
    {SoundGroup::Menus, "menu_volume", "Menus & HUD", "Menu clicks, prompts and the match's on-screen display."},
    {SoundGroup::Cutscenes, "cutscene_volume", "Cutscenes",
     "Captain introductions, goal celebrations, Mega Strikes and after-match scenes."},
    {SoundGroup::Movies, "movie_volume", "Movies", "The intro movie, the stadium previews and the credits."},
}};

using SoundVolumes = std::array<int, kSoundGroups.size()>;

inline constexpr SoundVolumes DefaultSoundVolumes()
{
    SoundVolumes volumes{};
    for (auto& volume : volumes) volume = 100;
    return volumes;
}

// The game's own volume bars (its Audio Options, 0-10, kept in its save). With
// Recharged's menus nothing shows or sets them, so they stay full and the sound
// levels are the only ones (issue #257).
struct GameVolumes
{
    int music = 10;
    int effects = 10;
    int voices = 10;

    constexpr bool Full() const { return music >= 10 && effects >= 10 && voices >= 10; }
};

// The sound levels with the bars of a save that has them lowered taken over:
// each group at most as loud as its bar made it (the game's table in decibels,
// UserOptions.cpp, to the next 5 %). Taking the same bars again changes nothing.
// The game's effects bar is also the crowd's and the menus'; cutscenes and
// movies have none.
inline constexpr SoundVolumes TakeGameVolumes(SoundVolumes volumes, const GameVolumes& game)
{
    constexpr std::array<int, 11> kPercent{0, 5, 15, 20, 25, 35, 50, 60, 70, 85, 100};
    const auto take = [&](SoundGroup group, int bar) {
        int& volume = volumes[std::size_t(group)];
        volume = std::min(volume, kPercent[std::size_t(std::clamp(bar, 0, 10))]);
    };
    take(SoundGroup::Music, game.music);
    take(SoundGroup::Effects, game.effects);
    take(SoundGroup::Crowd, game.effects);
    take(SoundGroup::Menus, game.effects);
    take(SoundGroup::Voices, game.voices);
    return volumes;
}

// For the log: "original" with every group at 100 %, else the changed groups
// ("Music 20%, Movies 0%").
inline std::string DescribeSoundVolumes(const SoundVolumes& volumes)
{
    std::string text;
    for (std::size_t n = 0; n < kSoundGroups.size(); ++n)
        if (volumes[n] != 100)
            text += (text.empty() ? "" : ", ") + std::string(kSoundGroups[n].name) + " "
                + std::to_string(volumes[n]) + "%";
    return text.empty() ? "original" : text;
}
}
