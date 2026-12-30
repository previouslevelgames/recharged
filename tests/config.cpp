#include "bootstrap/config.h"
#include "platform/path.h"

#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace mscharged;

void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

template <typename F> void Reject(F function)
{
    try { function(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected configuration operation to fail");
}

int main()
{
    const auto directory = fs::temp_directory_path() / ("mscharged-config-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(directory);
    try
    {
        const auto path = directory / "local.ini";
        std::ofstream(path, std::ios::binary)
            << "\xEF\xBB\xBF; keep my comment\r\n[game]\r\ndisc = \"disc with spaces.rvz\"\r\n"
               "[future]\r\noption = keep me\r\n";
        auto file = LoadConfig(path);
        auto settings = file.settings;
        Require(ResolveDiscPath(settings, path) == directory / "disc with spaces.rvz", "Relative disc path");
        settings.width = 1920;
        settings.height = 1080;
        settings.fullscreen = true;
        Require(settings.fullscreen_resolution == "desktop", "Fullscreen keeps the desktop resolution by default");
        settings.fullscreen_resolution = "1280x720";
        settings.master_volume = 65;
        settings.sound_volumes = {20, 80, 35, 50, 70, 0, 60};
        settings.players = {"remote2", "keyboard", "remote1", "off"};
        settings.rumble = false;
        settings.rumble_strength = 40;
        settings.pointer_speed = 175;
        settings.nunchuk_pointer = true;
        settings.ir_sensitivity = 5;
        settings.speaker_volume = 0;
        settings.backend = "d3d12";
        // Where matches to watch open: until the player ticked or cleared the
        // box, a new window from the game and the launcher's place from it.
        Require(!settings.replays_new_window && settings.WatchInNewWindow(true) && !settings.WatchInNewWindow(false),
                "Matches to watch do not open where they did");
        settings.replays_new_window = false;
        SaveConfig(file, settings);
        Require(LoadConfig(path).settings.replays_new_window == std::optional<bool>(false)
                    && !LoadConfig(path).settings.WatchInNewWindow(true), "The cleared new-window box");
        file = LoadConfig(path);
        settings.replays_new_window = true;
        SaveConfig(file, settings);
        Require(LoadConfig(path).settings.WatchInNewWindow(false), "The ticked new-window box");
        file = LoadConfig(path);
        settings.replays_new_window.reset();
        SaveConfig(file, settings);
        Require(!LoadConfig(path).settings.replays_new_window, "The new-window box back on auto");
        const auto reloaded = LoadConfig(path);
        Require(reloaded.settings.width == 1920 && reloaded.settings.height == 1080
            && reloaded.settings.fullscreen && reloaded.settings.fullscreen_resolution == "1280x720"
            && reloaded.settings.master_volume == 65
            && reloaded.settings.sound_volumes == settings.sound_volumes
            && reloaded.settings.players == settings.players
            && !reloaded.settings.rumble && reloaded.settings.rumble_strength == 40
            && reloaded.settings.pointer_speed == 175 && reloaded.settings.nunchuk_pointer
            && reloaded.settings.ir_sensitivity == 5 && reloaded.settings.speaker_volume == 0
            && reloaded.settings.backend == "d3d12", "Settings round trip");
        Require(reloaded.contents.find("; keep my comment\r\n") != std::string::npos
            && reloaded.contents.find("option = keep me\r\n") != std::string::npos
            && reloaded.contents.compare(0, 3, "\xEF\xBB\xBF") == 0, "Preserve comments, unknown keys, BOM and CRLF");
        const auto saved = file.contents;
        SaveConfig(file, settings);
        Require(file.contents == saved, "Repeated saves must be stable");
        settings.master_volume = 101;
        Reject([&] { SaveConfig(file, settings); });
        Require(LoadConfig(path).contents == saved, "Invalid settings must not overwrite the file");
        settings.master_volume = 65;
        // The game's overlay saves one gameplay option and leaves the rest.
        SaveGameTweak(path, GameTweak::FastTerrain, true);
        {
            const auto overlay = LoadConfig(path);
            Require(overlay.settings.tweaks[GameTweakIndex(GameTweak::FastTerrain)]
                && !overlay.settings.tweaks[GameTweakIndex(GameTweak::NoMegaStrikes)]
                && overlay.settings.width == 1920 && overlay.settings.master_volume == 65
                && overlay.contents.find("; keep my comment\r\n") != std::string::npos
                && overlay.contents.find("option = keep me\r\n") != std::string::npos,
                "An overlay option saved alone");
            SaveGameTweak(path, GameTweak::FastTerrain, false);
            Require(!LoadConfig(path).settings.tweaks[GameTweakIndex(GameTweak::FastTerrain)], "And off again");
            Reject([&] { SaveGameTweak(path, GameTweak::NoHud, true); });
            file = LoadConfig(path);
        }
        std::ofstream(path, std::ios::app) << "; edited elsewhere\r\n";
        Reject([&] { SaveConfig(file, settings); });
        Require(LoadConfig(path).contents.find("edited elsewhere") != std::string::npos, "External edits survive");
        Require(Settings{}.sound_volumes == DefaultSoundVolumes()
            && DescribeSoundVolumes(Settings{}.sound_volumes) == "original"
            && DescribeSoundVolumes(settings.sound_volumes).find("Music 20%") == 0, "Sound group volumes");
        {
            // A save's own volume bars (music, effects, voices, 0-10) become sound levels: each group at most as
            // loud as its bar, the effects bar also the crowd's and the menus', cutscenes and movies none; once.
            constexpr auto full = DefaultSoundVolumes();
            static_assert(GameVolumes{}.Full() && !GameVolumes{10, 9, 10}.Full());
            static_assert(TakeGameVolumes(full, {})[0] == 100);
            const auto taken = TakeGameVolumes(full, {5, 8, 0});
            Require(TakeGameVolumes(full, {}) == full && taken == SoundVolumes{35, 70, 0, 70, 70, 100, 100}
                && TakeGameVolumes(taken, {5, 8, 0}) == taken, "The game's own volume bars taken over");
            Require(TakeGameVolumes({20, 80, 35, 50, 70, 0, 60}, {5, 8, 10}) == SoundVolumes{20, 70, 35, 50, 70, 0, 60},
                "Lower sound levels stay");
            Require(TakeGameVolumes(full, {-3, 12, 1}) == SoundVolumes{0, 100, 5, 100, 100, 100, 100},
                "Bars out of range");
        }
        const auto missing = directory / "new.ini";
        auto fresh = LoadConfig(missing, true);
        Require(!fs::exists(missing), "Opening defaults must not create a file");
        SaveConfig(fresh, Settings{});
        Require(LoadConfig(missing).settings.width == 1280, "Create configuration on explicit save");
        std::ofstream(path) << "[display]\nwidth = 1920junk\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[game]\ndisc = a.iso\ndisc = b.iso\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[audio]\nmusic_volume = 20\ncutscene_volume = 0\n";
        Require(LoadConfig(path).settings.sound_volumes == SoundVolumes{20, 100, 100, 100, 100, 0, 100},
                "Sound group keys");
        std::ofstream(path) << "[audio]\nmovie_volume = 101\n";
        Reject([&] { LoadConfig(path); });
        // [music]: a song of the music folder by place; none is the game's own.
        {
            Require(Settings{}.own_music && Settings{}.music_songs == MusicSongs{}, "Own music without a song by default");
            const auto place = [](std::string_view key) { return std::size_t(MusicPlaceIndex(key)); };
            Require(MusicPlaceIndex("the_vice") >= 0 && MusicPlaceIndex("enabled") < 0 && MusicPlaceOfCue(0) < 0
                    && MusicPlaceOfCue(kMusicPlaces[place("overtime")].cue) == int(place("overtime")), "Music places");
            std::ofstream(path) << "[music]\nenabled = false\ntitle = \"My; song #1 = \\\"x\\\".mp3\"\n";
            Reject([&] { LoadConfig(path); }); // a path's backslash is no song name
            std::ofstream(path) << "[music]\nenabled = false\nmain_menu = \"\"\nthe_vice = \" Stadium; #1 = \xC3\xBC.ogg\"\n";
            auto music = LoadConfig(path);
            Require(!music.settings.own_music && music.settings.music_songs[place("the_vice")] == " Stadium; #1 = \xC3\xBC.ogg"
                    && music.settings.music_songs[place("main_menu")].empty(), "Songs did not load");
            auto changed = music.settings;
            changed.own_music = true;
            changed.music_songs[place("title")] = "a song .flac";
            changed.music_songs[place("the_vice")].clear();
            SaveConfig(music, changed);
            const auto saved = LoadConfig(path).settings;
            Require(saved.own_music && saved.music_songs == changed.music_songs, "Songs did not round trip");
            for (const char* invalid : {"[music]\ntitle = \"../song.mp3\"\n", "[music]\ntitle = \"..\"\n",
                                        "[music]\ntitle = \"C:\\song.mp3\"\n", "[music]\nenabled = maybe\n"}) {
                std::ofstream(path) << invalid;
                Reject([&] { LoadConfig(path); });
            }
        }
        std::ofstream(path) << "[display]\nvsync = maybe\n";
        Reject([&] { LoadConfig(path); });
        // Players fill in order from player 1 and each device plays once;
        // an old controls.input line is ignored.
        Require(Settings{}.players == std::array<std::string, 4>{"keyboard", "off", "off", "off"},
                "Keyboard & mouse alone is the default player");
        std::ofstream(path) << "[controls]\ninput = controller\nplayer1 = remote1\nplayer2 = keyboard\n";
        Require(LoadConfig(path).settings.players[1] == "keyboard", "Ordered players load");
        std::ofstream(path) << "[controls]\nplayer1 = off\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[controls]\nplayer1 = keyboard\nplayer3 = remote1\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[controls]\nplayer1 = remote1\nplayer2 = remote1\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[controls]\nplayer2 = gamepad\n";
        Reject([&] { LoadConfig(path); });
        // Gamepads are players too.
        std::ofstream(path) << "[controls]\nplayer1 = gamepad1\nplayer2 = keyboard\n";
        Require(LoadConfig(path).settings.players[0] == "gamepad1", "Gamepad player loads");
        std::ofstream(path) << "[controls]\nplayer1 = gamepad1\nplayer2 = gamepad1\n";
        Reject([&] { LoadConfig(path); });
        // So are the controllers in a GameCube adapter, by port (#243), each
        // with its own profile; the other gamepads keep theirs.
        std::ofstream(path) << "[controls]\nplayer1 = gamecube2\nplayer2 = gamepad2\nplayer3 = gamecube4\n"
                               "gamepad2_profile = Pad\ngamecube2_profile = Cube\n"
                               "[gamepad_profile1]\nname = Cube\na = x\n[gamepad_profile2]\nname = Pad\na = y\n";
        {
            const auto config = LoadConfig(path);
            const auto& loaded = config.settings;
            Require(loaded.players == std::array<std::string, 4>{"gamecube2", "gamepad2", "gamecube4", "off"},
                    "Adapter controllers load as players");
            const std::size_t port2 = std::size_t(mscharged::GamepadSlotOf("gamecube2"));
            Require(port2 == 5 && loaded.PadProfileOf(port2).name == "Cube" && loaded.PadProfileOf(1).name == "Pad"
                        && loaded.pad_profile_names[0] == "Default" && loaded.pad_profile_names[4] == "Default",
                    "An adapter port's profile is not its own");
            auto changed = loaded;
            changed.players = {"gamecube1", "keyboard", "off", "off"};
            changed.pad_profile_names[4] = "Pad";
            auto file = config;
            SaveConfig(file, changed);
            const auto again = LoadConfig(path);
            Require(again.settings.players == changed.players && again.settings.pad_profile_names == changed.pad_profile_names
                        && again.contents.find("player1 = gamecube1\n") != std::string::npos
                        && again.contents.find("gamecube1_profile = Pad\n") != std::string::npos
                        && again.contents.find("gamecube2_profile = Cube\n") != std::string::npos,
                    "Adapter controllers do not survive saving");
        }
        for (const char* device : {"gamecube0", "gamecube5", "gamecube", "gamepad5", "GameCube1", "gamecube1 "})
        {
            std::ofstream(path) << "[controls]\nplayer1 = \"" << device << "\"\n";
            Reject([&] { LoadConfig(path); });
        }
        std::ofstream(path) << "[controls]\nplayer1 = gamecube3\nplayer2 = gamecube3\n";
        Reject([&] { LoadConfig(path); });
        // Wii Remote settings: the Wii's defaults (sensitivity 3, speaker 70 %).
        Require(Settings{}.ir_sensitivity == 3 && Settings{}.speaker_volume == 70 && Settings{}.rumble_strength == 100,
                "Wii Remote defaults");
        std::ofstream(path) << "[controls]\nir_sensitivity = 0\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[controls]\nir_sensitivity = 6\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[controls]\nspeaker_volume = 101\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[controls]\nrumble_strength = -1\n";
        Reject([&] { LoadConfig(path); });
        Require(Settings{}.pointer_speed == 100, "Gamepad pointer speed default");
        for (const char* speed : {"24", "301"})
        {
            std::ofstream(path) << "[controls]\npointer_speed = " << speed << "\n";
            Reject([&] { LoadConfig(path); });
        }
        Require(!Settings{}.nunchuk_pointer, "Nunchuk pointer default");
        Require(Settings{}.mouse_pointer, "Mouse pointer default");
        std::ofstream(path) << "[controls]\nmouse_pointer = false\n";
        Require(!LoadConfig(path).settings.mouse_pointer, "Mouse pointer off loads");
        // [keyboard]: one or two key names per action.
        Require(Settings{}.keys[mscharged::KeyActionA] == "Return | Space", "Default keys");
        std::ofstream(path) << "[keyboard]\na = F1\nb = Escape | Left Shift\n";
        Require(LoadConfig(path).settings.keys[mscharged::KeyActionB] == "Escape | Left Shift", "Custom keys load");
        std::ofstream(path) << "[keyboard]\na = F1 | F2 | F3\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[keyboard]\na = F1 |\n";
        Reject([&] { LoadConfig(path); });
        // Gamepad profiles: the built-in Default plus [gamepad_profileN] with a unique name.
        Require(Settings{}.pad_profiles.empty() && Settings{}.PadProfileIndex(2) == -1
                    && Settings{}.PadProfileOf(2).name == "Default"
                    && Settings{}.PadProfileOf(2).inputs[mscharged::GamepadActionA] == "a",
                "Gamepads play with the built-in Default profile");
        // Built-in profiles beside Default, Classic 1.1 first: never stored, and
        // their names are taken.
        Require(!Settings::BuiltinPadProfiles().empty() && Settings::BuiltinPadProfiles()[0].name == "Classic 1.1"
                    && Settings::BuiltinPadProfiles()[0].follows == mscharged::GamepadLayout::Classic
                    && Settings::DefaultPadProfile().follows == mscharged::GamepadLayout::Default
                    && !ValidPadProfileName("classic 1.1") && !ValidPadProfileName("Default")
                    && ValidPadProfileName("Classic"),
                "Classic 1.1 is built in");
        {
            const auto shipped = ParseBuiltinPadProfiles(
                "[gamepad_profile1]\nname = Sample\ncontroller = nintendo\na = b | x\nsticks = shared\n");
            Require(shipped.size() == 1 && shipped[0].name == "Sample" && shipped[0].controller == "nintendo"
                        && shipped[0].inputs[mscharged::GamepadActionA] == "b | x"
                        && shipped[0].sticks == mscharged::GamepadSticks::Shared && !shipped[0].follows,
                    "A built-in profile written as in recharged.ini did not load");
            // The profiles shipped with the game load, and come after Classic 1.1.
            const auto& builtins = Settings::BuiltinPadProfiles();
            Require(builtins.size() >= 2 && builtins[1].name == "iceVirtue" && builtins[1].controller == "xbox"
                        && builtins[1].inputs[mscharged::GamepadActionB] == "righttrigger"
                        && builtins[1].inputs[mscharged::GamepadActionRight] == "b"
                        && builtins[1].sticks == mscharged::GamepadSticks::Split && !builtins[1].follows,
                    "The built-in profile of iceVirtue did not load");
            Require(builtins.size() >= 3 && builtins[2].name == "ImSpiker"
                        && builtins[2].inputs[mscharged::GamepadActionC] == "rightshoulder"
                        && builtins[2].inputs[mscharged::GamepadActionPlus] == "rightshoulder"
                        && builtins[2].inputs[mscharged::GamepadActionShakeNunchuk] == "x | b"
                        && builtins[2].sticks == mscharged::GamepadSticks::Shared,
                    "The built-in profile of ImSpiker did not load");
            Require(builtins.size() >= 4 && builtins[3].name == "Jok3r"
                        && builtins[3].inputs[mscharged::GamepadActionC] == "righttrigger | b"
                        && builtins[3].inputs[mscharged::GamepadActionHome] == "none"
                        && builtins[3].sticks == mscharged::GamepadSticks::Shared,
                    "The built-in profile of Jok3r did not load");
            Reject([] { ParseBuiltinPadProfiles("[gamepad_profile1]\nname = classic 1.1\n"); });
            Reject([] { ParseBuiltinPadProfiles("[gamepad_profile1]\nname = Default\n"); });
        }
        std::ofstream(path) << "[controls]\ngamepad1_profile = classic 1.1\n";
        {
            const auto loaded = LoadConfig(path).settings;
            Require(loaded.PadProfileIndex(0) == Settings::BuiltinPadProfileIndex(0)
                        && loaded.pad_profile_names[0] == "Classic 1.1"
                        && loaded.PadProfileOf(0).follows == mscharged::GamepadLayout::Classic,
                    "A gamepad did not find the built-in Classic 1.1 by name");
        }
        // A profile of a player named like a built-in one gets a number, and its gamepads keep it.
        std::ofstream(path) << "[controls]\ngamepad1_profile = classic 1.1\n"
                               "[gamepad_profile1]\nname = Classic 1.1\nb = x\n[gamepad_profile2]\nname = Classic 1.1 2\n";
        {
            const auto loaded = LoadConfig(path).settings;
            Require(loaded.pad_profiles.size() == 2 && loaded.pad_profiles[0].name == "Classic 1.1 3"
                        && loaded.PadProfileIndex(0) == 0 && loaded.pad_profile_names[0] == "Classic 1.1 3"
                        && loaded.pad_profiles[0].inputs[mscharged::GamepadActionB] == "x",
                    "A profile named like a built-in one was not renamed or lost its gamepad");
        }
        std::ofstream(path) << "; my pads\n[controls]\ngamepad2_profile = kyle\ngamepad3_profile = Gone\n"
                               "[gamepad_profile1]\n; Kyle's layout\nname = Kyle\na = b | start\nswap_sticks = true\n"
                               "inner_deadzone = 22\nouter_deadzone = 90\ntrigger_press = 30\noctagon_stick = true\n"
                               "gyro_pointer = true\ngyro_speed = 150\nrecenter_pointer = leftstick\n"
                               "[gamepad_profile2]\nname = Spare\nb = x\ncontroller = gamecube\n";
        {
            auto file = LoadConfig(path);
            const auto& loaded = file.settings;
            Require(loaded.pad_profiles.size() == 2 && loaded.pad_profiles[0].name == "Kyle"
                        && loaded.pad_profiles[0].inputs[mscharged::GamepadActionA] == "b | start"
                        && loaded.pad_profiles[0].inputs[mscharged::GamepadActionB]
                               == Settings::DefaultPadInputs()[mscharged::GamepadActionB]
                        && loaded.pad_profiles[0].sticks == mscharged::GamepadSticks::Swapped
                        && loaded.pad_profiles[1].sticks == mscharged::GamepadSticks::Split
                        && loaded.pad_profiles[0].controller == "xbox"
                        && loaded.pad_profiles[1].controller == "gamecube",
                    "Gamepad profiles load, with their controller kind");
            Require(loaded.pad_profiles[0].inner_deadzone == 22 && loaded.pad_profiles[0].outer_deadzone == 90
                        && loaded.pad_profiles[0].trigger_press == 30 && loaded.pad_profiles[1].inner_deadzone == 15
                        && loaded.pad_profiles[1].outer_deadzone == 71 && loaded.pad_profiles[1].trigger_press == 50
                        && Settings{}.PadProfileOf(0).outer_deadzone == 71 && loaded.pad_profiles[0].octagon_stick
                        && !loaded.pad_profiles[1].octagon_stick,
                    "Gamepad profiles keep their dead zones; missing ones are the Wii Nunchuk's");
            Require(loaded.pad_profiles[0].gyro_pointer && loaded.pad_profiles[0].gyro_speed == 150
                        && loaded.pad_profiles[0].inputs[mscharged::GamepadActionRecenterPointer] == "leftstick"
                        && !loaded.pad_profiles[1].gyro_pointer && loaded.pad_profiles[1].gyro_speed == 100
                        && loaded.pad_profiles[1].inputs[mscharged::GamepadActionRecenterPointer] == "rightstick"
                        && !Settings{}.PadProfileOf(0).gyro_pointer,
                    "Gamepad profiles keep their gyro pointer; it is off unless asked for");
            Require(loaded.PadProfileIndex(1) == 0 && loaded.pad_profile_names[1] == "Kyle",
                    "A gamepad finds its profile by name, ignoring case");
            Require(loaded.PadProfileIndex(2) == -1 && loaded.pad_profile_names[2] == "Default",
                    "A gamepad whose profile is gone plays with Default");
            // Delete Kyle: Spare moves up and the old second section must not come back.
            auto changed = loaded;
            changed.pad_profiles.erase(changed.pad_profiles.begin());
            changed.pad_profile_names[1] = "Default";
            changed.pad_profile_names[3] = "Spare";
            changed.pad_profiles[0].inner_deadzone = 0;
            changed.pad_profiles[0].outer_deadzone = 100;
            changed.pad_profiles[0].trigger_press = 90;
            changed.pad_profiles[0].octagon_stick = true;
            changed.pad_profiles[0].gyro_pointer = true;
            changed.pad_profiles[0].gyro_speed = 25;
            changed.pad_profiles[0].sticks = mscharged::GamepadSticks::Shared;
            SaveConfig(file, changed);
            const auto saved = LoadConfig(path);
            Require(saved.settings.pad_profiles.size() == 1 && saved.settings.pad_profiles[0].name == "Spare"
                        && saved.settings.pad_profiles[0].inputs[mscharged::GamepadActionB] == "x"
                        && saved.settings.pad_profiles[0].sticks == mscharged::GamepadSticks::Shared
                        && saved.settings.pad_profiles[0].controller == "gamecube"
                        && saved.settings.pad_profiles[0].inner_deadzone == 0
                        && saved.settings.pad_profiles[0].outer_deadzone == 100
                        && saved.settings.pad_profiles[0].trigger_press == 90
                        && saved.settings.pad_profiles[0].octagon_stick
                        && saved.settings.pad_profiles[0].gyro_pointer
                        && saved.settings.pad_profiles[0].gyro_speed == 25
                        && saved.settings.PadProfileIndex(3) == 0
                        && saved.settings.PadProfileIndex(1) == -1,
                    "A deleted gamepad profile stays deleted");
            Require(saved.contents.find("[gamepad_profile2]") == std::string::npos
                        && saved.contents.find("name = Kyle") == std::string::npos
                        && saved.contents.find("; my pads") != std::string::npos,
                    "Deleting a profile removes only its section");
            auto again = saved;
            SaveConfig(again, saved.settings);
            Require(again.contents == saved.contents, "Saving gamepad profiles again changes nothing");
            auto none = saved.settings;
            none.pad_profiles.clear();
            none.pad_profile_names[3] = "Default";
            SaveConfig(again, none);
            Require(LoadConfig(path).settings.pad_profiles.empty()
                        && again.contents.find("[gamepad_profile") == std::string::npos,
                    "Deleting every profile leaves the built-in Default");
        }
        std::ofstream(path) << "[gamepad_profile1]\na = a\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[gamepad_profile1]\nname = A\n[gamepad_profile2]\nname = a\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[gamepad_profile1]\nname = default\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[gamepad_profile1]\nname = Pad\ncontroller = playstation\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[gamepad_profile17]\nname = Many\n";
        Reject([&] { LoadConfig(path); });
        std::ofstream(path) << "[gamepad_profile1]\nname = Pad\na = a | b | x\n";
        Require(LoadConfig(path).settings.pad_profiles[0].inputs[mscharged::GamepadActionA] == "a | b | x",
                "A gamepad action takes three inputs");
        std::ofstream(path) << "[gamepad_profile1]\nname = Pad\na = a | b | x | y\n";
        Reject([&] { LoadConfig(path); });
        // sticks wins over the older swap_sticks; an unknown value is refused.
        std::ofstream(path) << "[gamepad_profile1]\nname = Pad\nswap_sticks = true\nsticks = shared\n";
        Require(LoadConfig(path).settings.pad_profiles[0].sticks == mscharged::GamepadSticks::Shared,
                "sticks = shared did not load");
        std::ofstream(path) << "[gamepad_profile1]\nname = Pad\nsticks = both\n";
        Reject([&] { LoadConfig(path); });
        for (const char* range : {"inner_deadzone = 31", "inner_deadzone = -1", "outer_deadzone = 69",
                                  "outer_deadzone = 101", "trigger_press = 9", "trigger_press = 91",
                                  "gyro_speed = 24", "gyro_speed = 301", "gyro_pointer = maybe"})
        {
            std::ofstream(path) << "[gamepad_profile1]\nname = Pad\n" << range << "\n";
            Reject([&] { LoadConfig(path); });
        }
        // Calibrated sticks (#284), by controller.
        std::string whole = "800";
        for (std::size_t n = 1; n < mscharged::kStickDirections; ++n) whole += " " + std::to_string(800 + int(n));
        std::ofstream(path) << "; mine\n[stick_calibration1]\ncontroller = 054c:0ce6:0123456789ab\nname = DualSense\n"
                               "left_center = 102 -4\nleft_range = " << whole << "\n"
                               "[stick_calibration3]\ncontroller = 057e:0337:port2\nright_center = 0 -31\n"
                               "[stick_calibration4]\ncontroller = 045e:028e\n";
        {
            auto file = LoadConfig(path);
            const auto& all = file.settings.stick_calibrations;
            Require(all.size() == 2 && all[0].controller == "054c:0ce6:0123456789ab" && all[0].name == "DualSense"
                        && all[0].sticks[0].center == std::array<int, 2>{102, -4} && all[0].sticks[0].reach[0] == 800
                        && all[0].sticks[0].reach[31] == 831 && !all[0].sticks[1].Any()
                        && all[1].sticks[1].center == std::array<int, 2>{0, -31} && !all[1].sticks[1].HasRange(),
                    "Calibrated sticks load; one without a value is none");
            auto changed = file.settings;
            SaveConfig(file, changed);
            const auto saved = LoadConfig(path);
            Require(saved.settings.stick_calibrations == all && saved.contents.find("; mine") != std::string::npos
                        && saved.contents.find("[stick_calibration3]") == std::string::npos,
                    "Calibrated sticks are saved as they were loaded, numbered in order");
            // A range measured later joins its controller's section.
            auto ranged = changed;
            ranged.stick_calibrations[1].sticks[1].reach.fill(900);
            auto once = saved;
            SaveConfig(once, ranged);
            const auto second = once.contents.find("[stick_calibration2]");
            Require(LoadConfig(path).settings.stick_calibrations == ranged.stick_calibrations
                        && second != std::string::npos
                        && once.contents.find("[stick_calibration2]", second + 1) == std::string::npos,
                    "A controller has one section");
            SaveConfig(once, changed);
            file = LoadConfig(path);
            // A name that would not read back stays on its line.
            mscharged::ControllerCalibration odd{"1234:5678", "Pad\n[game] \"x\"", {}};
            odd.sticks[1].center = {-400, 400};
            mscharged::SetStickCalibrations(changed.stick_calibrations, odd);
            SaveConfig(file, changed);
            const auto with = LoadConfig(path);
            Require(with.settings.stick_calibrations.size() == 3
                        && with.settings.stick_calibrations[2].sticks == odd.sticks
                        && with.settings.stick_calibrations[2].name == "Pad [game]  x",
                    "A controller's name is kept on one line");
            changed.stick_calibrations.clear();
            SaveConfig(file, changed);
            Require(LoadConfig(path).settings.stick_calibrations.empty()
                        && file.contents.find("stick_calibration") == std::string::npos,
                    "A reset takes the sections out of the file");
        }
        const std::string known = "[stick_calibration1]\ncontroller = 1234:5678\n";
        for (const std::string& bad : {std::string("left_center = 5"), std::string("left_center = 1 2 3"),
                                       std::string("left_center = 401 0"), std::string("right_center = 1 x"),
                                       "left_range = " + whole + " 900", "left_range = 399" + whole.substr(3),
                                       "right_range = 2001" + whole.substr(3), std::string("left_range = 800")})
        {
            std::ofstream(path) << known << bad << "\n";
            Reject([&] { LoadConfig(path); });
        }
        Require(mscharged::ValidPadProfileName("Kyle's pad") && !mscharged::ValidPadProfileName(" Kyle")
                    && !mscharged::ValidPadProfileName("a|b") && !mscharged::ValidPadProfileName("")
                    && !mscharged::ValidPadProfileName("DEFAULT"),
                "Profile name rules");
        // Wii Remotes paired over Bluetooth play by their address.
        {
            std::ofstream(path) << "[controls]\nplayer1 = remote-9ce635c69076\nplayer2 = remote1\n";
            auto bluetooth = LoadConfig(path);
            Require(bluetooth.settings.players[0] == "remote-9ce635c69076" && bluetooth.settings.players[1] == "remote1",
                    "A Bluetooth remote loads");
            auto changed = bluetooth.settings;
            changed.players[2] = "remote-001122334455";
            SaveConfig(bluetooth, changed);
            Require(LoadConfig(path).settings.players == changed.players, "Bluetooth remotes round trip");
            Require(Settings{}.bluetooth_search && LoadConfig(path).settings.bluetooth_search, "Bluetooth search is on");
            auto off = LoadConfig(path);
            auto searchless = off.settings;
            searchless.bluetooth_search = false;
            SaveConfig(off, searchless);
            Require(!LoadConfig(path).settings.bluetooth_search, "Bluetooth search off round trips");
            std::ofstream(path) << "[controls]\nplayer1 = remote-9CE635C69076\n";
            Reject([&] { LoadConfig(path); });
            std::ofstream(path) << "[controls]\nplayer1 = remote-9ce635c69076\nplayer2 = remote-9ce635c69076\n";
            Reject([&] { LoadConfig(path); });
        }
        // Pointer calibrations of earlier versions still load; they are kept
        // in the file untouched and no longer used.
        {
            const std::string old = "[controls]\nremote2_calibration = -0.0024 1e-05 1.68 0 -0.0026 1.58\n"
                                    "remote-9ce635c69076_calibration = 1 0 0 0 1 0\n";
            std::ofstream(path) << old;
            auto file = LoadConfig(path);
            auto changed = file.settings;
            changed.rumble = !changed.rumble;
            SaveConfig(file, changed);
            const auto saved = LoadConfig(path).contents;
            Require(saved.find("remote2_calibration = -0.0024 1e-05 1.68 0 -0.0026 1.58") != std::string::npos
                    && saved.find("remote-9ce635c69076_calibration = 1 0 0 0 1 0") != std::string::npos,
                    "An old calibration is kept in the file");
        }
        // Save folder: empty is the default next to the executable; a relative
        // folder counts from the settings file and is written in quotes.
        {
            const fs::path executable = directory / "bin";
            Require(Settings{}.save_folder.empty()
                    && ResolveSaveFolder(Settings{}, path, executable)
                        == executable / "data" / "nand", "Default save folder");
            // Earlier builds' data folder stays in use until it has been moved.
            fs::create_directories(executable / "original-main-credits-data" / "nand");
            std::ofstream(executable / "original-main-credits-data" / "nand" / "save.bin") << "save";
            Require(DefaultSaveFolder(executable) == executable / "original-main-credits-data" / "nand",
                    "The old data folder is used before the move");
            Require(MoveOldDataFolder(executable) && DataFolder(executable) == executable / "data"
                        && fs::exists(executable / "data" / "nand" / "save.bin")
                        && !fs::exists(executable / "original-main-credits-data"),
                    "The old data folder moves to data");
            fs::create_directories(executable / "original-main-credits-data");
            Require(!MoveOldDataFolder(executable) && DataFolder(executable) == executable / "data",
                    "An existing data folder is kept");
            fs::remove_all(executable);
            std::ofstream(path) << "[game]\nsave_folder = \"My Saves/charged\"\n";
            auto saves = LoadConfig(path);
            Require(saves.settings.save_folder == "My Saves/charged"
                    && ResolveSaveFolder(saves.settings, saves.path, executable)
                        == saves.path.parent_path() / "My Saves/charged", "A relative save folder loads");
            auto changed = saves.settings;
            changed.save_folder = mscharged::PathUtf8(directory / "absolute saves");
            SaveConfig(saves, changed);
            Require(LoadConfig(path).settings.save_folder == changed.save_folder
                    && ResolveSaveFolder(changed, path, executable) == directory / "absolute saves",
                    "An absolute save folder round trips");
        }
        // The Super Team's GameCube disc and robot side.
        {
            Require(Settings{}.gamecube_disc.empty() && ResolveGameCubeDiscPath(Settings{}, path).empty()
                    && Settings{}.super_team_side == "away", "Super Team defaults");
            std::ofstream(path) << "[game]\ngamecube_disc = \"game/Strikers.rvz\"\n[gameplay]\nsuper_team = true\n"
                                   "super_team_side = both\n";
            auto loaded = LoadConfig(path);
            Require(loaded.settings.gamecube_disc == "game/Strikers.rvz"
                    && ResolveGameCubeDiscPath(loaded.settings, path) == path.parent_path() / "game/Strikers.rvz"
                    && loaded.settings.super_team_side == "both"
                    && loaded.settings.tweaks[mscharged::GameTweakIndex(mscharged::GameTweak::SuperTeam)],
                    "The Super Team settings load");
            auto changed = loaded.settings;
            changed.super_team_side = "home";
            changed.gamecube_disc = "other.iso";
            SaveConfig(loaded, changed);
            const auto saved = LoadConfig(path);
            Require(saved.settings.super_team_side == "home" && saved.settings.gamecube_disc == "other.iso"
                    && saved.contents.find("gamecube_disc = \"other.iso\"") != std::string::npos,
                    "The Super Team settings round trip");
            std::ofstream(path) << "[gameplay]\nsuper_team_side = left\n";
            bool rejected = false;
            try { LoadConfig(path); } catch (const std::runtime_error&) { rejected = true; }
            Require(rejected, "An unknown Super Team side is rejected");
        }
        // Training's item, and its opponent.
        {
            Require(Settings{}.training_item == "green_shell", "Training defaults");
            // Start training's keys, from before Training was the game's only,
            // are accepted and dropped on save.
            std::ofstream(path) << "[gameplay]\ntraining_item = giant_bobomb\ntraining_captain = petey\n"
                                   "training_stadium = lavapit\ntraining_away_captain = wario\ntraining_side = away\n";
            auto loaded = LoadConfig(path);
            Require(loaded.settings.training_item == "giant_bobomb", "The Training settings load");
            auto changed = loaded.settings;
            changed.training_item = "none";
            SaveConfig(loaded, changed);
            Require(LoadConfig(path).settings.training_item == "none", "The Training settings round trip");
            {
                std::ifstream saved(path);
                const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
                Require(text.find("training_captain") == std::string::npos
                            && text.find("training_stadium") == std::string::npos
                            && text.find("training_away_captain") == std::string::npos
                            && text.find("training_side") == std::string::npos,
                        "Start training's keys are dropped on save");
            }
            std::ofstream(path) << "[gameplay]\ntraining_item = golden_shell\n";
            bool rejected = false;
            try { LoadConfig(path); } catch (const std::runtime_error&) { rejected = true; }
            Require(rejected, "An unknown Training item is rejected");
            Require(Settings{}.training_away_fielders == 0 && Settings{}.training_away_goalie
                    && Settings{}.training_skip_goals && Settings{}.training_away_skill == "rookie",
                    "Training opponent defaults");
            std::ofstream(path) << "[gameplay]\ntraining_away_fielders = 2\n"
                                   "training_away_goalie = false\ntraining_skip_goals = true\n"
                                   "training_away_skill = megastriker\n";
            const auto opponent = LoadConfig(path).settings;
            Require(opponent.training_away_fielders == 2 && !opponent.training_away_goalie
                    && opponent.training_skip_goals && opponent.training_away_skill == "megastriker",
                    "The Training opponent settings load");
            std::ofstream(path) << "[gameplay]\ntraining_away_fielders = 5\n";
            rejected = false;
            try { LoadConfig(path); } catch (const std::runtime_error&) { rejected = true; }
            Require(rejected, "Too many Training opponent fielders are rejected");
        }
        // The game folder (#65): game beside the settings file by default, in
        // quotes, with its subfolders; the first builds' [library] list moves to it.
        {
            Require(Settings{}.folder == "game" && Settings{}.folder_subfolders, "Default game folder");
            Require(ResolveGameFolder(Settings{}, path) == path.parent_path() / "game", "The game folder is relative");
            const std::string sd = mscharged::PathUtf8(directory / "sd card" / "Wii");
            std::ofstream(path) << "[game]\ndisc = \"game/R4QE01.rvz\"\nfolder = \"" << sd << "\"\n"
                                   "folder_subfolders = false\n";
            auto loaded = LoadConfig(path);
            Require(loaded.settings.folder == sd && !loaded.settings.folder_subfolders
                        && ResolveGameFolder(loaded.settings, path) == directory / "sd card" / "Wii",
                    "An absolute game folder loads");
            auto changed = loaded.settings;
            changed.folder = "Wii games";
            changed.folder_subfolders = true;
            SaveConfig(loaded, changed);
            Require(loaded.contents.find("folder = \"Wii games\"") != std::string::npos
                        && loaded.contents.find("folder_subfolders = true") != std::string::npos
                        && LoadConfig(path).settings.folder == "Wii games",
                    "The game folder round trips in quotes");
            std::ofstream(path) << "[game]\ndisc = \"x.rvz\"\n\n[library]\nfolder1 = \"" << sd
                                << "\"\nfolder1_subfolders = false\nfolder2 = \"other\"\n";
            auto old = LoadConfig(path);
            Require(old.settings.folder == sd && !old.settings.folder_subfolders, "The first library folder is taken");
            SaveConfig(old, old.settings);
            Require(old.contents.find("[library]") == std::string::npos && old.contents.find("folder2") == std::string::npos
                        && old.contents.find("folder = \"" + sd + "\"") != std::string::npos,
                    "Saving replaces the old folder list");
            std::ofstream(path) << "[game]\nfolder = \"\"\n";
            Require(LoadConfig(path).settings.folder == "game", "An empty game folder is the default");
            std::ofstream(path) << "[game]\nfolder = \"x\"\nfolder_subfolders = maybe\n";
            Reject([&] { LoadConfig(path); });
        }

        // Host presentation/diagnostic settings: defaults keep the previous
        // behaviour, values round trip and out-of-range input is rejected.
        const Settings defaults;
        Require(!defaults.fps_overlay && defaults.fps_overlay_corner == "top-right"
            && defaults.monitor == 0 && !defaults.graphics_validation
            && defaults.log_level == "info" && !defaults.verbose_console && !defaults.frame_logging && !defaults.log_window
            && defaults.ui_scale == "auto" && defaults.interface_language == "auto" && defaults.hud == "straight-captain" && defaults.update_channel == "auto"
            && defaults.test_build == 0 && defaults.reopen_after_game && defaults.show_welcome && defaults.gpu == "auto"
            && !defaults.performance_mode,
            "Host setting defaults");
        const auto host = directory / "host.ini";
        auto hostFile = LoadConfig(host, true);
        Settings hostSettings;
        hostSettings.fps_overlay = true;
        hostSettings.fps_overlay_corner = "bottom-left";
        hostSettings.performance_mode = true;
        hostSettings.monitor = 2;
        hostSettings.graphics_validation = true;
        hostSettings.log_level = "warning";
        hostSettings.verbose_console = true;
        hostSettings.frame_logging = true;
        hostSettings.log_window = true;
        hostSettings.ui_scale = "150";
        hostSettings.interface_language = "pt-BR";
        hostSettings.hud = "slanted-captain";
        hostSettings.update_channel = "test";
        hostSettings.test_build = 72;
        hostSettings.reopen_after_game = false;
        hostSettings.show_welcome = false;
        hostSettings.gpu = "10de:1f99";
        SaveConfig(hostFile, hostSettings);
        const auto hostReloaded = LoadConfig(host).settings;
        Require(hostReloaded.fps_overlay && hostReloaded.fps_overlay_corner == "bottom-left"
            && hostReloaded.performance_mode
            && hostReloaded.monitor == 2 && hostReloaded.graphics_validation
            && hostReloaded.log_level == "warning" && hostReloaded.verbose_console && hostReloaded.frame_logging
            && hostReloaded.log_window
            && hostReloaded.ui_scale == "150" && hostReloaded.interface_language == "pt-BR" && hostReloaded.hud == "slanted-captain" && hostReloaded.update_channel == "test"
                && hostReloaded.test_build == 72 && !hostReloaded.reopen_after_game && !hostReloaded.show_welcome && hostReloaded.gpu == "10de:1f99",
            "Host settings round trip");
        const auto hostText = LoadConfig(host).contents;
        Require(hostText.find("[advanced]") != std::string::npos && hostText.find("[launcher]") != std::string::npos
            && hostText.find("show_fps") == std::string::npos
            && hostText.find("fps_overlay = true") != std::string::npos
            && hostText.find("performance_mode = true") != std::string::npos
            && hostText.find("fps_overlay_corner = bottom-left") != std::string::npos
            && hostText.find("frame_logging = true") != std::string::npos
            && hostText.find("log_window = true") != std::string::npos, "Host settings sections");
        hostSettings.frame_logging = false;
        SaveConfig(hostFile, hostSettings);
        Require(!LoadConfig(host).settings.frame_logging, "Frame logging can be disabled after enabling");
        // [display] picture shape, TV border and the remembered window (#91).
        {
            Require(defaults.aspect == "16:9" && !defaults.tv_border && defaults.remember_window
                    && defaults.position.empty(), "Display defaults");
            std::ofstream(path) << "[display]\naspect = stretch\ntv_border = true\nremember_window = false\n"
                                   "position = -1280, 40\n";
            auto display = LoadConfig(path);
            Require(display.settings.aspect == "stretch" && display.settings.tv_border
                    && !display.settings.remember_window && display.settings.position == "-1280, 40"
                    && ParseWindowPosition(display.settings.position) == std::array<int, 2>{-1280, 40},
                    "Display settings read");
            auto moved = display.settings;
            moved.position = FormatWindowPosition(100, -20);
            moved.width = 1500;
            moved.height = 844;
            SaveConfig(display, moved);
            const auto remembered = LoadConfig(path);
            Require(remembered.settings.position == "100,-20" && remembered.settings.width == 1500
                    && remembered.settings.height == 844 && remembered.settings.tv_border
                    && remembered.contents.find("position = 100,-20") != std::string::npos
                    && remembered.contents.find("aspect = stretch") != std::string::npos,
                    "The window's size and position did not round trip");
            for (const char* invalid : {"[display]\nposition = 10\n", "[display]\nposition = a,b\n",
                                        "[display]\nposition = 1,2,3\n", "[display]\nposition = 40000,0\n",
                                        "[display]\ntv_border = maybe\n", "[display]\nremember_window = 2\n",
                                        "[display]\naspect = wide\n"})
            {
                std::ofstream(path) << invalid;
                Reject([&] { LoadConfig(path); });
            }
            std::ofstream(path) << "[display]\nposition =\n";
            Require(LoadConfig(path).settings.position.empty(), "An empty position does not centre the window");
        }
        // [discord]: the status and the pictures are on by default and round
        // trip; an application ID in the INI (testing) is read but never
        // written.
        Require(defaults.discord_status && defaults.discord_pictures && defaults.discord_application_id.empty(),
                "Discord defaults");
        std::ofstream(path)
            << "[discord]\nrich_presence = false\npictures = false\napplication_id = 123456789012345678\n";
        auto discordFile = LoadConfig(path);
        Require(!discordFile.settings.discord_status && !discordFile.settings.discord_pictures
                && discordFile.settings.discord_application_id == "123456789012345678", "Discord settings read");
        auto discordSettings = discordFile.settings;
        discordSettings.discord_status = true;
        discordSettings.discord_pictures = true;
        discordSettings.discord_application_id.clear();
        SaveConfig(discordFile, discordSettings);
        const auto discordReloaded = LoadConfig(path);
        Require(discordReloaded.settings.discord_status && discordReloaded.settings.discord_pictures
                && discordReloaded.contents.find("rich_presence = true") != std::string::npos
                && discordReloaded.contents.find("pictures = true") != std::string::npos
                && discordReloaded.settings.discord_application_id == "123456789012345678",
                "Saving changed or dropped the Discord application ID");
        hostFile = LoadConfig(host);
        Require(hostFile.contents.find("application_id") == std::string::npos
                && hostFile.contents.find("[discord]") != std::string::npos, "Saving wrote a Discord application ID");
        // [online] rollback: on, no test and no log by default; saving writes
        // rollback (a file without it gains it, one with it off keeps it off),
        // never rollback_test and rollback_log. The starting input delay is no
        // setting: an old rollback_delay is ignored.
        Require(defaults.rollback && !defaults.rollback_test && defaults.rollback_log.empty(), "Rollback defaults");
        // [online] server: the project's server when left out or empty (as
        // earlier builds saved it); another one is kept.
        Require(defaults.online_server == "2.31.48.136", "Online server default");
        std::ofstream(path) << "[online]\nserver =\n";
        auto emptyServer = LoadConfig(path);
        Require(emptyServer.settings.online_server == "2.31.48.136", "An empty online server is the default");
        SaveConfig(emptyServer, emptyServer.settings);
        Require(LoadConfig(path).contents.find("server = 2.31.48.136") != std::string::npos,
                "Saving wrote the default online server");
        std::ofstream(path) << "[online]\nserver = example.org\n";
        Require(LoadConfig(path).settings.online_server == "example.org", "Another online server kept");
        // [online] profile_server: the project's server when left out or
        // empty; only the file sets it, so saving neither writes nor drops it.
        Require(defaults.profile_server == "https://rechargedwfc.net", "Profile server default");
        std::ofstream(path) << "[online]\nprofile_server =\n";
        auto emptyProfiles = LoadConfig(path);
        Require(emptyProfiles.settings.profile_server == "https://rechargedwfc.net",
                "An empty profile server is the default");
        SaveConfig(emptyProfiles, emptyProfiles.settings);
        Require(LoadConfig(path).contents.find("profile_server =\n") != std::string::npos,
                "Saving wrote the default profile server");
        std::ofstream(path) << "[online]\nprofile_server = http://127.0.0.1:8080\n";
        auto ownProfiles = LoadConfig(path);
        Require(ownProfiles.settings.profile_server == "http://127.0.0.1:8080", "Another profile server read");
        ownProfiles.settings.profile_server = "https://other.example";
        SaveConfig(ownProfiles, ownProfiles.settings);
        Require(LoadConfig(path).settings.profile_server == "http://127.0.0.1:8080",
                "Saving changed the profile server of the file");
        Require(LoadConfig(host).contents.find("profile_server") == std::string::npos,
                "Saving added a profile server");
        // [online] challenge_rules: empty by default (the server's first rule
        // set); a chosen one is kept and saved.
        Require(defaults.challenge_rules.empty(), "Challenge rules default");
        std::ofstream(path) << "[online]\nchallenge_rules = Best of 5\n";
        auto rulesFile = LoadConfig(path);
        Require(rulesFile.settings.challenge_rules == "Best of 5", "Challenge rules read");
        rulesFile.settings.challenge_rules = "Competitive";
        SaveConfig(rulesFile, rulesFile.settings);
        Require(LoadConfig(path).contents.find("challenge_rules = Competitive") != std::string::npos,
                "Saving wrote the challenge rules");
        // The game's overlay saves the challenges' rules alone, the rest of the file as it is.
        std::ofstream(path) << "; my note\r\n[online]\r\nchallenge_rules = Competitive ; chosen\r\nmystery = 1\r\n"
                               "[display]\r\nwidth = 1920\r\n";
        SaveChallengeRules(path, "Best of 5 (Legend)");
        {
            const auto overlay = LoadConfig(path);
            Require(overlay.settings.challenge_rules == "Best of 5 (Legend)" && overlay.settings.width == 1920
                    && overlay.contents.find("; my note\r\n") != std::string::npos
                    && overlay.contents.find("mystery = 1\r\n") != std::string::npos
                    && overlay.contents.find("challenge_rules = Best of 5 (Legend)") != std::string::npos,
                    "The challenges' rules saved alone");
            const auto before = overlay.contents;
            Reject([&] { SaveChallengeRules(path, "Two\nlines"); });
            Require(LoadConfig(path).contents == before, "A refused name leaves the file");
            SaveChallengeRules(path, "");
            Require(LoadConfig(path).settings.challenge_rules.empty(), "And back to the server's first");
        }
        // [online] challenge_viewable: off until the player lets anyone watch.
        Require(!defaults.challenge_viewable, "Challenges are private by default");
        std::ofstream(path) << "; mine\n[online]\nchallenge_viewable = true\n";
        Require(LoadConfig(path).settings.challenge_viewable, "Viewable challenges read");
        SaveSettings(path, [](Settings& settings) { settings.challenge_viewable = false; });
        Require(!LoadConfig(path).settings.challenge_viewable
                && LoadConfig(path).contents.find("challenge_viewable = false") != std::string::npos
                && LoadConfig(path).contents.find("; mine") != std::string::npos,
                "Saving wrote the viewable challenges alone");
        std::ofstream(path) << "[online]\nchallenge_viewable = maybe\n";
        Reject([&] { LoadConfig(path); });
        // The challenge sound always plays: its old switch is retired.
        std::ofstream(path) << "[online]\nchallenge_sound = false\nrollback = true\n";
        auto soundFile = LoadConfig(path);
        SaveConfig(soundFile, soundFile.settings);
        const auto soundSaved = LoadConfig(path).contents;
        Require(soundSaved.find("challenge_sound") == std::string::npos
            && soundSaved.find("rollback = true") != std::string::npos, "The challenge sound's old switch is removed");
        // [audio] notification_sound (the queue's bell): on by default, off read and saved.
        Require(defaults.notification_sound, "Notification sound default");
        std::ofstream(path) << "[audio]\nnotification_sound = false\n";
        auto bellFile = LoadConfig(path);
        Require(!bellFile.settings.notification_sound, "Notification sound off read");
        bellFile.settings.notification_sound = true;
        SaveConfig(bellFile, bellFile.settings);
        Require(LoadConfig(path).settings.notification_sound
                    && LoadConfig(path).contents.find("notification_sound = true") != std::string::npos,
                "Saving wrote the notification sound");
        // [online] mii: none by default; a create ID read in lowercase and
        // saved, anything else refused.
        Require(defaults.online_mii.empty(), "Online Mii default");
        std::ofstream(path) << "[online]\nmii = 82C6FC69A1B2C3D4\n";
        auto miiFile = LoadConfig(path);
        Require(miiFile.settings.online_mii == "82c6fc69a1b2c3d4", "Online Mii read");
        miiFile.settings.online_mii = "80ae6afc5551b321";
        SaveConfig(miiFile, miiFile.settings);
        Require(LoadConfig(path).contents.find("mii = 80ae6afc5551b321") != std::string::npos
                    && LoadConfig(path).settings.online_mii == "80ae6afc5551b321",
                "Saving wrote the online Mii");
        miiFile = LoadConfig(path);
        miiFile.settings.online_mii.clear();
        SaveConfig(miiFile, miiFile.settings);
        Require(LoadConfig(path).settings.online_mii.empty(), "The online Mii cleared");
        for (const char* bad : {"82c6fc69", "82c6fc69a1b2c3d4ff", "82c6fc69a1b2c3dz", "Nelly"})
        {
            std::ofstream(path) << "[online]\nmii = " << bad << "\n";
            Reject([&] { LoadConfig(path); });
        }
        std::ofstream(path) << "[online]\nrollback = true\nrollback_test = true\nrollback_delay = 9\nrollback_log = rb.txt\n";
        auto rollbackFile = LoadConfig(path);
        Require(rollbackFile.settings.rollback && rollbackFile.settings.rollback_test
                && rollbackFile.settings.rollback_log == "rb.txt", "Rollback settings read");
        SaveConfig(rollbackFile, rollbackFile.settings);
        Require(LoadConfig(path).contents.find("rollback_log = rb.txt") != std::string::npos,
                "Saving dropped the rollback settings");
        const auto hostContents = LoadConfig(host).contents;
        Require(hostContents.find("rollback = true") != std::string::npos, "Saving did not add rollback");
        Require(hostContents.find("rollback_test") == std::string::npos
                && hostContents.find("rollback_log") == std::string::npos, "Saving wrote the rollback test or log");
        // [online] wii_online (WII ONLINE (LEGACY), gone with issue #219): an
        // old file's line, even an odd value, reads without complaint and
        // stays as it is; saving never writes it.
        std::ofstream(path) << "[online]\nwii_online = yes\n";
        auto wiiOnline = LoadConfig(path);
        SaveConfig(wiiOnline, wiiOnline.settings);
        Require(LoadConfig(path).contents.find("wii_online = yes") != std::string::npos, "Saving dropped wii_online");
        Require(hostContents.find("wii_online") == std::string::npos, "Saving wrote wii_online");
        std::ofstream(path) << "[online]\nrollback = false\n";
        auto rollbackOff = LoadConfig(path);
        Require(!rollbackOff.settings.rollback, "Rollback off read");
        SaveConfig(rollbackOff, rollbackOff.settings);
        Require(LoadConfig(path).contents.find("rollback = false") != std::string::npos
                && !LoadConfig(path).settings.rollback, "Saving turned rollback back on");
        // [mods]: texture packs on, their folder beside the settings file, no
        // order or switched-off packs and no texture dumps by default; each
        // round trips, and the folder is written in quotes.
        Require(defaults.texture_packs && defaults.texture_folder == "texture_packs" && defaults.texture_pack_order.empty()
                && defaults.texture_packs_off.empty() && !defaults.dump_textures,
                "Texture pack defaults");
        Require(ResolveTextureFolder(defaults, directory / "recharged.ini") == directory / "texture_packs",
                "The texture packs folder counts from the settings file");
        std::ofstream(path) << "[mods]\ntexture_packs = false\ntexture_folder = \"../packs\"\n"
                               "texture_pack_order = R4Q.zip | HD Pack\ntexture_packs_off = Old Pack\n"
                               "dump_textures = true\n";
        auto modsFile = LoadConfig(path);
        const auto& mods = modsFile.settings;
        Require(!mods.texture_packs && mods.texture_folder == "../packs" && mods.texture_pack_order == "R4Q.zip | HD Pack"
                && mods.texture_packs_off == "Old Pack" && mods.dump_textures,
                "Texture pack settings read");
        Require(ResolveTextureFolder(mods, directory / "recharged.ini") == directory / "../packs",
                "A relative texture packs folder");
        auto modsSettings = mods;
        modsSettings.texture_packs = true;
        modsSettings.texture_folder = "/srv/packs";
        modsSettings.texture_pack_order.clear();
        modsSettings.texture_packs_off = "R4Q.zip";
        modsSettings.dump_textures = false;
        SaveConfig(modsFile, modsSettings);
        const auto modsReloaded = LoadConfig(path);
        Require(modsReloaded.settings.texture_packs && modsReloaded.settings.texture_folder == "/srv/packs"
                && modsReloaded.settings.texture_pack_order.empty() && modsReloaded.settings.texture_packs_off == "R4Q.zip"
                && !modsReloaded.settings.dump_textures
                && modsReloaded.contents.find("texture_folder = \"/srv/packs\"") != std::string::npos,
                "Texture pack settings round trip");
        std::ofstream(path) << "[mods]\ntexture_folder =\n";
        Require(LoadConfig(path).settings.texture_folder == "texture_packs", "An empty texture packs folder is the default");
        // Old title-bar settings are accepted, ignored and retired on explicit save.
        std::ofstream(path) << "[display]\nshow_fps = true\nfps_overlay = false\ncustom = preserved\n";
        auto legacyFps = LoadConfig(path);
        Require(!legacyFps.settings.fps_overlay, "Old title FPS does not opt into the overlay");
        SaveConfig(legacyFps, legacyFps.settings);
        Require(legacyFps.contents.find("show_fps") == std::string::npos
            && legacyFps.contents.find("custom = preserved") != std::string::npos, "Retired title key is removed alone");
        // The update check always runs since updates are enforced: its old switch is retired.
        std::ofstream(path) << "[launcher]\ncheck_updates = false\nui_scale = 125\n";
        auto legacyCheck = LoadConfig(path);
        SaveConfig(legacyCheck, legacyCheck.settings);
        Require(legacyCheck.settings.ui_scale == "125" && legacyCheck.contents.find("check_updates") == std::string::npos
            && legacyCheck.contents.find("ui_scale = 125") != std::string::npos, "The update check's old switch is removed");
        // Texture packs are always preloaded: the old switch is retired.
        std::ofstream(path) << "[mods]\npreload_textures = false\ntexture_packs_off = Old Pack\n";
        auto legacyPreload = LoadConfig(path);
        SaveConfig(legacyPreload, legacyPreload.settings);
        Require(legacyPreload.settings.texture_packs_off == "Old Pack"
            && legacyPreload.contents.find("preload_textures") == std::string::npos
            && legacyPreload.contents.find("texture_packs_off = Old Pack") != std::string::npos,
            "The texture preload's old switch is removed");
        // The old controls.deadzone was never read; gamepad profiles have their own (#62).
        std::ofstream(path) << "[controls]\ndeadzone = 40\nrumble = false\n";
        auto legacyDeadzone = LoadConfig(path);
        SaveConfig(legacyDeadzone, legacyDeadzone.settings);
        Require(legacyDeadzone.contents.find("deadzone") == std::string::npos
            && legacyDeadzone.contents.find("rumble = false") != std::string::npos, "Retired dead zone key is removed");
        // A 1.0.12 test build sent the Wii Remote speaker PCM on request (#60).
        std::ofstream(path) << "[controls]\nspeaker_format = pcm\nrumble = false\n";
        auto legacySpeaker = LoadConfig(path);
        SaveConfig(legacySpeaker, legacySpeaker.settings);
        Require(legacySpeaker.contents.find("speaker_format") == std::string::npos
            && legacySpeaker.contents.find("rumble = false") != std::string::npos, "Retired speaker format key is removed");
        for (const char* invalid : {"[display]\nmonitor = 16\n",
                                    "[display]\nfps_overlay = maybe\n", "[display]\nfps_overlay_corner = center\n",
                                    "[display]\nperformance_mode = maybe\n",
                                    "[advanced]\nlog_level = verbose\n", "[launcher]\nui_scale = 110\n",
                                    "[advanced]\ngraphics_validation = 2\n", "[advanced]\nverbose_console = yes\n",
                                    "[advanced]\nframe_logging = maybe\n", "[advanced]\nlog_window = on\n",
                                    "[launcher]\nupdate_channel = nightly\n", "[launcher]\ntest_build = -1\n",
                                    "[launcher]\nreopen_after_game = later\n", "[launcher]\nshow_welcome = later\n",
                                    "[display]\ngpu = nvidia\n", "[display]\ngpu = 10de-1f99\n",
                                    "[display]\ngpu = 0000:1f99\n", "[display]\ngpu = 10de:1f9\n",
                                    "[launcher]\ntest_build = pr72\n", "[discord]\nrich_presence = maybe\n",
                                    "[discord]\napplication_id = 1234\n",
                                    "[discord]\napplication_id = 12345678901234567x8\n",
                                    "[mods]\ntexture_packs = maybe\n", "[mods]\ndump_textures = 2\n"})
        {
            std::ofstream(path) << invalid;
            Reject([&] { LoadConfig(path); });
        }
        // [gameplay] tweaks: only the recommended ones on by default and
        // without the section, and those turn off; each round trips on its
        // own and invalid values are rejected.
        const unsigned recommended = GameTweakBit(GameTweak::MatchPoint) | GameTweakBit(GameTweak::OverrideRetailMenus);
        Require(defaults.GameTweakMask() == recommended, "Only recommended tweaks are on by default");
        std::ofstream(path) << "[game]\ndisc = game.rvz\n";
        Require(LoadConfig(path).settings.GameTweakMask() == recommended,
            "No [gameplay] section means the recommended tweaks");
        std::ofstream(path) << "[game]\ndisc = game.rvz\n[gameplay]\nmatch_point = false\n"
                                "override_retail_menus = false\n";
        Require(LoadConfig(path).settings.GameTweakMask() == 0, "A recommended tweak turns off");
        // Defence priority, which no match has any more (issue #256): an old
        // INI's key does nothing and goes with the next save.
        {
            Require(GameTweakIndex(GameTweak::FairBallContests) == kGameTweaks.size(), "Defence priority is listed");
            std::ofstream(path) << "[game]\ndisc = game.rvz\n[gameplay]\nfair_ball_contests = true\n";
            auto old = LoadConfig(path);
            Require(old.settings.ModuleTweakMask() == recommended, "gameplay.fair_ball_contests did something");
            SaveConfig(old, old.settings);
            const auto saved = LoadConfig(path);
            Require(saved.contents.find("fair_ball_contests") == std::string::npos
                    && saved.contents.find("match_point = true") != std::string::npos,
                    "gameplay.fair_ball_contests was kept");
        }
        for (std::size_t n = 0; n < kGameTweaks.size(); ++n)
        {
            const auto tweaks = directory / ("tweaks" + std::to_string(n) + ".ini");
            auto tweakFile = LoadConfig(tweaks, true);
            Settings tweakSettings;
            tweakSettings.tweaks = {};
            tweakSettings.tweaks[n] = true;
            SaveConfig(tweakFile, tweakSettings);
            const auto reloaded = LoadConfig(tweaks);
            Require(reloaded.settings.GameTweakMask() == GameTweakBit(kGameTweaks[n].tweak), "Tweak round trip");
            Require(reloaded.contents.find(std::string("[gameplay]")) != std::string::npos
                && reloaded.contents.find(std::string(kGameTweaks[n].key) + " = true") != std::string::npos,
                "Tweak saved in [gameplay]");
        }
        // [hotkeys]: the screenshot and HUD keys and No HUD's start state,
        // which an old [gameplay] no_hud still sets until the next save.
        {
            Require(defaults.hotkeys
                        == std::array<std::string, HotkeyCount>{"P", "H", "F", "PageUp", "PageDown", "Alt+Return", "F1", "F2",
                                                                "F3"}
                    && defaults.show_hud && defaults.ModuleTweakMask() == defaults.GameTweakMask(), "Hotkey defaults");
            Require(GameTweakIndex(GameTweak::NoHud) == kGameTweaks.size(), "No HUD is listed as a tweak");
            std::ofstream(path) << "[game]\ndisc = game.rvz\n[gameplay]\nno_hud = true\nskip_intro = true\n";
            auto old = LoadConfig(path);
            const unsigned tweaks = recommended | GameTweakBit(GameTweak::SkipIntro);
            Require(!old.settings.show_hud && old.settings.GameTweakMask() == tweaks
                    && old.settings.ModuleTweakMask() == (tweaks | GameTweakBit(GameTweak::NoHud)),
                    "gameplay.no_hud did not hide the HUD");
            auto changed = old.settings;
            changed.hotkeys[HotkeyScreenshot] = "F12";
            changed.hotkeys[HotkeyHud] = "G";
            changed.hotkeys[HotkeyFullscreen] = "Ctrl+Shift+F11";
            SaveConfig(old, changed);
            const auto saved = LoadConfig(path);
            Require(!saved.settings.show_hud && saved.settings.hotkeys[HotkeyScreenshot] == "F12"
                    && saved.settings.hotkeys[HotkeyHud] == "G" && saved.contents.find("stretch = F") != std::string::npos
                    && saved.settings.hotkeys[HotkeyFullscreen] == "Ctrl+Shift+F11"
                    && saved.contents.find("fullscreen = Ctrl+Shift+F11") != std::string::npos
                    && saved.contents.find("no_hud") == std::string::npos
                    && saved.contents.find("[hotkeys]") != std::string::npos
                    && saved.contents.find("show_hud = false") != std::string::npos
                    && saved.contents.find("skip_intro = true") != std::string::npos,
                    "The hotkeys did not round trip, or no_hud stayed");
            std::ofstream(path) << "[gameplay]\nno_hud = true\n[hotkeys]\nshow_hud = true\n";
            Require(LoadConfig(path).settings.show_hud, "gameplay.no_hud overrode hotkeys.show_hud");
            std::ofstream(path) << "[gameplay]\nno_hud = false\n";
            Require(LoadConfig(path).settings.show_hud, "gameplay.no_hud = false hid the HUD");
            // The menu's keys in the corner until the game turns them off
            // (issue #191).
            Require(defaults.panel_hint && LoadConfig(path).settings.panel_hint, "The menu's hint is off by default");
            SaveSettings(path, [](Settings& s) { s.panel_hint = false; });
            const auto hintOff = LoadConfig(path);
            Require(!hintOff.settings.panel_hint && hintOff.contents.find("panel_hint = false") != std::string::npos
                        && hintOff.settings.show_hud,
                    "hotkeys.panel_hint = false did not round trip");
            std::ofstream(path) << "[hotkeys]\npanel_hint = maybe\n";
            bool rejected = false;
            try { LoadConfig(path); } catch (const std::runtime_error&) { rejected = true; }
            Require(rejected, "hotkeys.panel_hint = maybe was accepted");
            // A hotkey an older INI does not name stays unused where a
            // [keyboard] action has its default key; one it names keeps it,
            // and none leaves a hotkey unused.
            std::ofstream(path) << "[keyboard]\nc = f\nz = V | PageDown\n[hotkeys]\nscreenshot = P\n";
            const auto older = LoadConfig(path).settings;
            Require(older.hotkeys[HotkeyStretch] == kNoHotkey && older.hotkeys[HotkeyResolutionDown] == kNoHotkey
                    && older.hotkeys[HotkeyResolutionUp] == "PageUp" && older.hotkeys[HotkeyScreenshot] == "P"
                    && older.hotkeys[HotkeyHud] == "H" && older.hotkeys[HotkeyFullscreen] == "Alt+Return"
                    && older.hotkeys[HotkeyPanel] == "F1" && older.hotkeys[HotkeyOptions] == "F2",
                    "A new hotkey took an older INI's keyboard key");
            std::ofstream(path) << "[keyboard]\nc = F\n[hotkeys]\nstretch = F\nresolution_up = none\n";
            const auto named = LoadConfig(path).settings;
            Require(named.hotkeys[HotkeyStretch] == "F" && named.hotkeys[HotkeyResolutionUp] == kNoHotkey,
                    "A hotkey the INI names, or none, did not stay");
            // Nor does a new one take the key of a hotkey it names.
            std::ofstream(path) << "[hotkeys]\nscreenshot = f3\n";
            const auto taken = LoadConfig(path).settings;
            Require(taken.hotkeys[HotkeyScreenshot] == "f3" && taken.hotkeys[HotkeyMusic] == kNoHotkey
                    && taken.hotkeys[HotkeyOptions] == "F2",
                    "A new hotkey took the key of one the INI names");
            for (const char* invalid : {"[display]\nfullscreen_resolution = big\n",
                                        "[display]\nfullscreen_resolution = 1280 x 720\n",
                                        "[display]\nfullscreen_resolution = 100x100\n",
                                        "[hotkeys]\nscreenshot = P | O\n", "[hotkeys]\nhud =\n",
                                        "[hotkeys]\nstretch = F | G\n", "[hotkeys]\nresolution_down =\n",
                                        "[hotkeys]\nshow_hud = maybe\n", "[gameplay]\nno_hud = 2\n"})
            {
                std::ofstream(path) << invalid;
                Reject([&] { LoadConfig(path); });
            }
        }
        Require(DescribeGameTweaks(0) == "none"
            && DescribeGameTweaks(GameTweakBit(GameTweak::SkipIntro) | GameTweakBit(GameTweak::UnlockAll))
                == "Skip intro, Unlock everything", "Tweak descriptions");
        for (const char* invalid : {"[gameplay]\nskip_intro = yes\n", "[gameplay]\nfast_menus = 2\n"})
        {
            std::ofstream(path) << invalid;
            Reject([&] { LoadConfig(path); });
        }
        // display.frame_rate: the original by default; named rates and 30-1000
        // round trip, anything else is rejected.
        Require(defaults.frame_rate == "original", "Frame rate is the original by default");
        for (const char* rate : {"original", "display", "unlimited", "30", "144", "1000"})
        {
            const auto paced = directory / (std::string("rate-") + rate + ".ini");
            auto rateFile = LoadConfig(paced, true);
            Settings rateSettings;
            rateSettings.frame_rate = rate;
            SaveConfig(rateFile, rateSettings);
            const auto reloaded = LoadConfig(paced);
            Require(reloaded.settings.frame_rate == rate
                && reloaded.contents.find(std::string("frame_rate = ") + rate) != std::string::npos, "Frame rate round trip");
        }
        for (const char* invalid : {"[display]\nframe_rate = 29\n", "[display]\nframe_rate = 1001\n",
                                    "[display]\nframe_rate = uncapped\n", "[display]\nframe_rate = 60.0\n",
                                    "[display]\nframe_rate =\n"})
        {
            std::ofstream(path) << invalid;
            Reject([&] { LoadConfig(path); });
        }
        // display.background_throttle: on at 30 FPS by default; 15, 30 and 60
        // round trip, anything else is rejected.
        Require(defaults.background_throttle && defaults.background_frame_rate == 30,
            "Background throttle is on at 30 FPS by default");
        for (const int hz : {15, 60})
        {
            const auto background = directory / ("background-" + std::to_string(hz) + ".ini");
            auto backgroundFile = LoadConfig(background, true);
            Settings backgroundSettings;
            backgroundSettings.background_throttle = false;
            backgroundSettings.background_frame_rate = hz;
            SaveConfig(backgroundFile, backgroundSettings);
            const auto reloaded = LoadConfig(background);
            Require(!reloaded.settings.background_throttle && reloaded.settings.background_frame_rate == hz
                && reloaded.contents.find("background_throttle = false") != std::string::npos
                && reloaded.contents.find("background_frame_rate = " + std::to_string(hz)) != std::string::npos,
                "Background frame rate round trip");
        }
        for (const char* invalid : {"[display]\nbackground_frame_rate = 20\n", "[display]\nbackground_frame_rate = 0\n",
                                    "[display]\nbackground_frame_rate = 120\n", "[display]\nbackground_throttle = 30\n"})
        {
            std::ofstream(path) << invalid;
            Reject([&] { LoadConfig(path); });
        }
        fs::remove_all(directory);
        std::cout << "Configuration round trips, preservation, validation, host settings, tweaks and write protection passed.\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        fs::remove_all(directory);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
