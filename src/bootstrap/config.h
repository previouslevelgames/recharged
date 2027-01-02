#pragma once

#include "bootstrap/frame_rate.h"
#include "bootstrap/game_tweaks.h"
#include "bootstrap/gamepad_actions.h"
#include "bootstrap/key_actions.h"
#include "bootstrap/music_places.h"
#include "bootstrap/sound_groups.h"
#include "bootstrap/stick_calibration.h"

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <set>
#include <vector>
#include <utility>

namespace mscharged
{
inline constexpr const char* kDefaultOnlineServer = "2.31.48.136";
inline constexpr const char* kDefaultProfileServer = "https://rechargedwfc.net";

struct Settings
{
    // game.disc: the image the game starts with (the launcher's pinned image).
    // A relative path counts from the settings file.
    std::string disc;
    // game.folder: the game folder, whose Mario Strikers Charged images the
    // launcher lists (`game` beside the settings file by default; relative
    // paths count from the settings file, like the disc), and
    // game.folder_subfolders: whether it also looks in its subfolders.
    std::string folder = "game";
    bool folder_subfolders = true;
    // game.save_folder: where the game keeps its Wii storage (saves). Empty
    // uses the default folder next to the executable; a relative path
    // counts from the settings file, like the disc.
    std::string save_folder;
    // game.gamecube_disc: a Super Mario Strikers image (GameCube), for the
    // Super Team tweak: its robot model and textures come from that disc. A
    // relative path counts from the settings file, like the disc.
    std::string gamecube_disc;
    std::string language = "auto";
    int width = 1280;
    int height = 720;
#if defined(__SWITCH__)
    bool fullscreen = true; // the console's screen
#else
    bool fullscreen = false;
#endif
    // display.fullscreen_resolution: the display mode fullscreen switches the
    // display to while the game runs ("1280x720"), or desktop (the default):
    // the display keeps its own resolution.
    std::string fullscreen_resolution = "desktop";
    bool vsync = true;
#if defined(__SWITCH__)
    std::string frame_rate = "60";
#else
    // display.frame_rate: original, display, unlimited or 30-1000 frames per
    // second (bootstrap/frame_rate.h). Above the original the host paces and
    // presents every frame; the game keeps its own speed.
    std::string frame_rate = "original";
#endif
    // display.background_throttle: at most display.background_frame_rate
    // (15, 30 or 60) frames per second while the game's window is minimized
    // or another window has the focus; the full rate again at once on return.
    bool background_throttle = true;
    int background_frame_rate = kDefaultBackgroundFrameRate;
    std::string backend = "auto";
    // display.gpu: auto (the fastest graphics card) or a card's PCI ID, such as 10de:1f99.
    std::string gpu = "auto";
    // display.aspect: the game's layout and the picture's shape. 16:9 (its
    // widescreen layout) or 4:3 keep that shape in any window; stretch fills
    // the window (layout by the screen's shape); auto picks 16:9 or 4:3 by
    // the screen's shape and keeps it.
    std::string aspect = "16:9";
    // display.picture: soft (the TV signal, as on a Wii), clean (one smooth
    // pass to the window, no TV flicker filter) or sharp (square pixels).
    std::string picture = "sharp";
    // display.tv_border: soft shows the TV signal's blank border around the
    // picture, as a Wii sends it; off shows only the picture, as a TV does.
    bool tv_border = false;
    // display.wider_view: with the 16:9 layout, a screen of another shape
    // shows more of the stadium in matches instead of bars, the HUD in its
    // 16:9 middle; menus keep 16:9 (a game-module option, off by default).
    bool wider_view = false;
    // display.remember_window: the window reopens at the size and position it
    // was left at (display.width, display.height, display.position).
    bool remember_window = true;
    // display.position: the window's last position "X,Y" on the desktop,
    // empty to centre it on its display.
    std::string position;
    // display.performance_mode: lighter matches. Turns off multisampling, and
    // the game module skips purely decorative work (crowd, world NPCs, ambient
    // effects, bloom, heat distortion, depth of field, stadium shadow volumes);
    // the 3D render size stays as chosen.
#if defined(__SWITCH__)
    bool performance_mode = true;
#else
    bool performance_mode = false;
#endif
    // display.antialiasing: off, fxaa, 4x (multisampling of the game's frame),
    // 4x_fxaa or 4x_ssaa (supersampling); see kAntialiasingChoices.
#if defined(__SWITCH__)
    std::string antialiasing = "off"; // multisampling costs the console's GPU too much
#else
    std::string antialiasing = "4x";
#endif
    // display.resolution: the game's 3D render size. window renders one pixel
    // per window pixel of the picture; native the Wii's 640x448; 2x-4x fixed
    // multiples of it. Viewport and projection stay the game's own.
    std::string resolution = "window";
    int master_volume = 100;
    // [audio] <group>_volume: each group of the game's sounds (kSoundGroups
    // order), 0-100 % of the levels the game sets itself.
    SoundVolumes sound_volumes = DefaultSoundVolumes();
    bool mute = false;
    // audio.notification_sound: the chime for a challenge, an accepted one and
    // someone who wants to play RANKED (at the master volume, not when muted).
    bool notification_sound = true;
    // [music]: the player's own songs (Windows and Linux, issue #186), each a
    // file of the music folder beside the program: which one plays at each
    // place (kMusicPlaces order; empty for the game's own music), and
    // music.enabled: whether they play at all.
    bool own_music = true;
    MusicSongs music_songs{};
    // controls.player1-4: keyboard, remote1-remote4 (Wii Remote in that
    // DolphinBar slot), remote-<Bluetooth address> (a Wii Remote paired over
    // Bluetooth, e.g. remote-9ce635c69076), gamepad1-gamepad4, gamecube1-
    // gamecube4 (the controller in that port of a GameCube adapter in Wii U
    // mode, gamepad_slots.h) or off. Players fill in order; each device plays
    // once.
#if defined(__SWITCH__)
    // The Switch has no keyboard: its controllers play, in the console's player order.
    std::array<std::string, 4> players{"gamepad1", "gamepad2", "gamepad3", "gamepad4"};
#else
    std::array<std::string, 4> players{"keyboard", "off", "off", "off"};
#endif
    // [keyboard]: keys of each keyboard & mouse action ("Return | Space").
    std::array<std::string, KeyActionCount> keys = DefaultKeys();
    static std::array<std::string, KeyActionCount> DefaultKeys()
    {
        std::array<std::string, KeyActionCount> keys;
        for (std::size_t n = 0; n < KeyActionCount; ++n) keys[n] = kKeyActions[n].defaults;
        return keys;
    }
    // [hotkeys]: keys of the game window, whoever plays, one SDL key name each
    // after the Ctrl+, Shift+ and Alt+ it is pressed with, or none (no
    // [keyboard] action takes a hotkey's key pressed alone; kHotkeys order): a
    // screenshot, the match HUD, the stretched picture, the 3D resolution up
    // and down, and fullscreen or a window. hotkeys.show_hud = false starts
    // every match with the HUD hidden (No HUD, issue #58; formerly
    // gameplay.no_hud = true).
    std::array<std::string, HotkeyCount> hotkeys = DefaultHotkeys();
    static std::array<std::string, HotkeyCount> DefaultHotkeys()
    {
        std::array<std::string, HotkeyCount> keys;
        for (std::size_t n = 0; n < HotkeyCount; ++n) keys[n] = kHotkeys[n].defaults;
        return keys;
    }
    bool show_hud = true;
    // hotkeys.panel_hint: the corner shows the Recharged Game Menu's keys for
    // a few seconds once the game's menus show, until the menu has been opened
    // once; the game then sets it false (issue #191).
    bool panel_hint = true;
    // Gamepad profiles ([gamepad_profile1], [gamepad_profile2], ...): a name
    // and the inputs of each action ("a | start"); sticks = split, swapped or
    // shared (GamepadSticks), and from before it swap_sticks = true for
    // swapped. The built-in "Default" profile is not among them.
    using PadInputs = std::array<std::string, GamepadActionCount>;
    struct PadProfile
    {
        std::string name = "Default";
        PadInputs inputs = DefaultPadInputs();
        GamepadSticks sticks = GamepadSticks::Split;
        // The controllers it is made for: xbox (Xbox and PlayStation, whose
        // buttons sit in the same places), nintendo or gamecube.
        std::string controller = "xbox";
        // inner_deadzone, outer_deadzone (both sticks) and trigger_press, in
        // percent of travel (see gamepad_actions.h).
        int inner_deadzone = kDefaultInnerDeadzone;
        int outer_deadzone = kDefaultOuterDeadzone;
        int trigger_press = kDefaultTriggerPress;
        // octagon_stick: the Nunchuk stick plays like a real one, with its
        // octagonal gate and the game's own dead zone; the dead zones above
        // then shape the pointer stick only.
        bool octagon_stick = false;
        // gyro_pointer: a controller with a gyro points by turning it, at
        // gyro_speed percent (issue #14); recenter_pointer centres it.
        bool gyro_pointer = false;
        int gyro_speed = kDefaultGyroSpeed;
        // A built-in profile that follows the connected controller (Default,
        // Classic 1.1): its inputs are those of this layout for the
        // controller's family. Never set in recharged.ini's profiles.
        std::optional<GamepadLayout> follows;
        // Spelled out: charged_host is C++17.
        bool operator==(const PadProfile& other) const
        {
            return name == other.name && inputs == other.inputs && sticks == other.sticks
                && controller == other.controller && inner_deadzone == other.inner_deadzone
                && outer_deadzone == other.outer_deadzone && trigger_press == other.trigger_press
                && octagon_stick == other.octagon_stick && gyro_pointer == other.gyro_pointer && gyro_speed == other.gyro_speed
                && follows == other.follows;
        }
        bool operator!=(const PadProfile& other) const { return !(*this == other); }
    };
    std::vector<PadProfile> pad_profiles;
    // controls.gamepad1_profile-gamepad4_profile and gamecube1_profile-
    // gamecube4_profile (by slot, gamepad_slots.h): the profile each gamepad
    // plays with; "Default" or a missing profile is the built-in one, which
    // follows the layout of the connected controller's family (Xbox,
    // PlayStation, Nintendo, GameCube).
    std::array<std::string, kGamepadSlots> pad_profile_names = DefaultPadProfileNames();
    static std::array<std::string, kGamepadSlots> DefaultPadProfileNames()
    {
        std::array<std::string, kGamepadSlots> names;
        names.fill(kDefaultGamepadProfile);
        return names;
    }
    // [stick_calibration1], [stick_calibration2], ...: the controllers whose
    // sticks the player calibrated (issue #284), whichever profile and slot
    // they play with; the newest last.
    std::vector<ControllerCalibration> stick_calibrations;
    // A layout's inputs for Xbox controllers.
    static PadInputs DefaultPadInputs(GamepadLayout layout = GamepadLayout::Default)
    {
        PadInputs inputs;
        for (std::size_t n = 0; n < GamepadActionCount; ++n)
            inputs[n] = layout == GamepadLayout::Classic ? kGamepadActions[n].classic : kGamepadActions[n].defaults;
        return inputs;
    }
    // Profile indices: 0 and up the named profiles above, -1 the built-in
    // Default, -2 and down the other built-in profiles (BuiltinPadProfiles,
    // -2 being the first).
    const PadProfile& PadProfileAt(int index) const;
    // The profile gamepad `slot` (0-7) plays with: its named profile, else
    // the built-in profile of that name, else Default (-1).
    int PadProfileIndex(std::size_t slot) const;
    const PadProfile& PadProfileOf(std::size_t slot) const;
    static const PadProfile& DefaultPadProfile();
    // Classic 1.1, then those of builtin_pad_profiles.h.
    static const std::vector<PadProfile>& BuiltinPadProfiles();
    static int BuiltinPadProfileIndex(std::size_t n) { return -2 - int(n); }
    // controls.rumble: the Wii's rumble setting (Wii Remotes and gamepads);
    // controls.rumble_strength (0-100 %) scales gamepad motors only, as a
    // Wii Remote's motor is either on or off.
    bool rumble = true;
    int rumble_strength = 100;
    // controls.pointer_speed (percent): how fast a stick moves the pointer, a
    // gamepad's with every profile (issue #244) or the Nunchuk's.
    int pointer_speed = kDefaultPointerSpeed;
    // controls.nunchuk_pointer: the stick of a Wii Remote's Nunchuk moves the
    // pointer instead of the sensor bar, at pointer_speed (issue #279).
    bool nunchuk_pointer = false;
    // controls.ir_sensitivity: the Wii's sensor bar sensitivity (1-5), the
    // camera settings a Wii Remote gets.
    int ir_sensitivity = 3;
    // controls.speaker_volume: Wii Remote speaker volume (0-100 %, 70 = the
    // Wii's default); 0 sends no sound to the Remotes.
    int speaker_volume = 70;
    // The mouse also points for player 1 on a Wii Remote or gamepad.
    bool mouse_pointer = true;
    // controls.bluetooth_search (continuous scanning): on Windows a game
    // while a player's Remote is missing connects Wii Remotes over Bluetooth
    // when 1+2 or SYNC is pressed.
    bool bluetooth_search = true;
    std::string sensor_bar = "bottom"; // controls.sensor_bar: bottom | top (sensor bar / DolphinBar position)
    // Host presentation and diagnostics (never game behaviour).
    bool fps_overlay = false;         // display.fps_overlay: FPS and system usage over the game picture
    // display.fps_overlay_corner: top-left | top-right | bottom-left | bottom-right
    std::string fps_overlay_corner = "top-right";
    int monitor = 0;                  // display.monitor: 0 = default display, N = Nth connected display
    bool graphics_validation = false; // advanced.graphics_validation: backend graphics debug layers (off: fastest)
    std::string log_level = "info";   // advanced.log_level: error | warning | info | debug
    bool verbose_console = false;     // advanced.verbose_console: development traces and game debug output
    bool frame_logging = false;       // advanced.frame_logging: CSV timings and summary in logs/ beside the executable
    // advanced.log_window (Windows and macOS): a separate window that follows the log while the program runs.
    bool log_window = false;
    std::string ui_scale = "auto";    // launcher.ui_scale: auto or a percentage (75 to 200)
    // interface.language: the language of Recharged's own texts (the launcher's,
    // the in-game menus'; never the game's): auto (the PC's) or one of the
    // folders of assets/lang ("de", "pt-BR").
    std::string interface_language = "auto";
    // interface.hud (the game's Settings > Advanced): the match's scoreboard,
    // classic (the game's own), straight, straight-captain, slanted or
    // slanted-captain (Recharged's, in the captains' colours with -captain).
#if defined(__SWITCH__)
    std::string hud = "classic"; // the game's own, which costs the console nothing more
#else
    std::string hud = "straight-captain";
#endif
    // launcher.reopen_after_game: open the launcher again when a game started
    // from it closes normally.
    bool reopen_after_game = true;
    // launcher.show_welcome: the welcome guide (assets/launcher/welcome.md)
    // opens at the next start; closing it switches this off.
    bool show_welcome = true;
    // launcher.update_channel: release (official releases), test (also test
    // builds of pull requests) or auto (where this build comes from).
    std::string update_channel = "auto";
    // launcher.test_build: the pull request whose test builds the test channel
    // follows, chosen on the Play page; 0 for the running test build's own.
    int test_build = 0;
    // replays.record: every offline match is kept as a replay
    // (replays/replay_<time>.msc beside the program).
    bool replays_record = true;
    // replays.keep: the replays the folder keeps, the oldest going first; 0 keeps all.
    int replays_keep = 100;
    // replays.show_players: a match watched from the online server shows its
    // players and the set so far at the bottom; O switches it while watching.
    bool replays_show_players = true;
    // replays.results_stats: between a watched set's games and after its
    // last, the results screen also shows pages of the game's stats in turn;
    // false shows the score alone.
    bool replays_results_stats = true;
    // replays.results_motion: the results screen's pages fly in; false shows
    // them still.
    bool replays_results_motion = true;
    // replays.new_window: whether a live match or a replay opens in a window of
    // its own (true) or in the Recharged that is open already (false). Until
    // the player ticked or cleared the box ("auto"), the game's own menus open
    // a new one, so the game stays as it is, and everything else (the
    // launcher, a Watch link, a replay file) uses the open one.
    std::optional<bool> replays_new_window;
    bool WatchInNewWindow(bool from_game) const { return replays_new_window.value_or(from_game); }
    // discord.rich_presence: show what is being played as the Discord status
    // (issue #71), when the Discord app runs on this computer.
    bool discord_status = true;
    // discord.pictures: the rows of the game's RANKED search and draft show
    // the players' Discord pictures in place of their Miis (for this player
    // only: what the opponent sees is theirs to choose).
    bool discord_pictures = true;
    // discord.application_id: the Discord application to show it under
    // instead of the build's own (testing; the ID is public, not a secret).
    // Read only: saving never writes it.
    std::string discord_application_id;
    // [mods] HD texture packs (Dolphin's format): mods.texture_packs uses the
    // packs (folders and .zip files) in mods.texture_folder (`texture_packs`
    // beside the settings file by default; relative paths count from the
    // settings file, like the disc). mods.texture_pack_order lists pack names
    // first to last ("A | B"; the first one wins where two replace the same
    // texture; packs not listed follow by name), mods.texture_packs_off the
    // packs switched off. mods.dump_textures saves the game's textures to
    // data/texture_dumps for pack makers.
    bool texture_packs = true;
    std::string texture_folder = "texture_packs";
    std::string texture_pack_order;
    std::string texture_packs_off;
    bool dump_textures = false;
    // [gameplay]: game tweaks (kGameTweaks order), off by default except the
    // recommended ones.
    std::array<bool, kGameTweaks.size()> tweaks = DefaultGameTweaks();
    // [online] server: where the game's Nintendo Wi-Fi Connection names
    // (*.nintendowifi.net) resolve. Left out or empty, the project's server:
    // earlier builds wrote an empty one into every saved file.
    std::string online_server = kDefaultOnlineServer;
    // online.profile_server: the address of the WFC server's profile service
    // for competitive play (https://, or http:// for a test server on this
    // computer or network). Left out or empty, the project's server. Only the
    // file sets it: the launcher shows it and saving leaves it as it is.
    // Players sign in to it with Discord on the launcher's Online pages.
    std::string profile_server = kDefaultProfileServer;
    // [online] challenge_rules: the rule set (by its name on the profile
    // server) the player's challenges go out with, from the launcher's Online
    // -> Match settings. Empty, or a name the server doesn't have: its first.
    std::string challenge_rules;
    // [online] challenge_viewable (off by default): the player lets anyone
    // watch their challenges, live and as replays afterwards. A set is open to
    // spectators only when both sides do; ANYONE CAN WATCH sets it wherever a
    // challenge goes out or is answered.
    bool challenge_viewable = false;
    // [online] mii: the Mii a player who plays online with a Mii (without
    // Discord) plays their sets with, by its create ID (16 hex digits,
    // written in lowercase); Player profile chooses it. Empty: none chosen,
    // and a Discord player's Mii is made from their Discord name.
    std::string online_mii;
    // [online] rollback (on by default): network matches predict the inputs
    // still on their way and roll back when they differ, instead of waiting
    // for them. Every machine in the match must have it on (the input delay
    // starts at one step everywhere, and adapts). Saving writes it, so an
    // existing file gains it. rollback_log names a log file (its counts go
    // to <file>.summary). The environment's RECHARGED_ROLLBACK, when set, wins.
    // rollback_test instead rolls every match back while it is played,
    // offline too (RECHARGED_ROLLBACK_TEST, with the same log); saving never
    // writes rollback_test and rollback_log.
    bool rollback = true;
    bool rollback_test = false;
    std::string rollback_log;
    // gameplay.super_team_side: the team the Super Team tweak dresses as
    // robots: away, home or both.
    std::string super_team_side = "away";
    // gameplay.training_item, training_away_fielders, training_away_goalie,
    // training_skip_goals, training_away_skill (Training, the pause menu's
    // TRAINING OPTIONS): the item the team that trains starts every kickoff
    // with (kTrainingItems), how many of the other team's four fielders play,
    // whether its goalie plays, whether a goal goes straight to the kickoff,
    // and the other team's skill (kTrainingSkills).
    std::string training_item = "green_shell";
    int training_away_fielders = 0;
    bool training_away_goalie = true;
    bool training_skip_goals = true;
    std::string training_away_skill = "rookie";
    unsigned GameTweakMask() const
    {
        unsigned mask = 0;
        for (std::size_t n = 0; n < tweaks.size(); ++n)
            if (tweaks[n]) mask |= GameTweakBit(kGameTweaks[n].tweak);
        return mask;
    }
    // What the game module receives: the tweaks and the HUD's start state.
    unsigned ModuleTweakMask() const
    {
        return GameTweakMask() | (show_hud ? 0u : GameTweakBit(GameTweak::NoHud));
    }
};

struct ConfigFile
{
    std::filesystem::path path;
    std::string contents;
    bool exists = false;
    Settings settings;
    std::set<std::string> configured_keys; // Parsed INI provenance; run overrides never enter this set.
};

// display.position "X,Y": the window's position on the desktop; nullopt when
// it is not two whole numbers from -32768 to 32767.
std::optional<std::array<int, 2>> ParseWindowPosition(std::string_view text);
std::string FormatWindowPosition(int x, int y);

// A gamepad profile name: 1-32 characters, no surrounding spaces, quotes,
// brackets, '=', '|' or control characters, and not the name of a built-in
// profile. Names compare case-insensitively.
bool ValidPadProfileName(const std::string& name);
// The profiles of `ini`, written as in recharged.ini (see
// builtin_pad_profiles.h); throws when one is invalid or named like Default
// or Classic 1.1.
std::vector<Settings::PadProfile> ParseBuiltinPadProfiles(const std::string& ini);
bool SamePadProfileName(const std::string& a, const std::string& b);

ConfigFile LoadConfig(const std::filesystem::path& path, bool allow_missing = false);
void SaveConfig(ConfigFile& file, const Settings& settings);
// The game's overlay (Game options): one gameplay option of `path` saved, the
// rest of the file as it is (run overrides such as --no-tweaks never reach it).
// Throws when the file cannot be read or written, or `tweak` is not listed.
void SaveGameTweak(const std::filesystem::path& path, GameTweak tweak, bool on);
// The game's overlay (Online, "Your challenges"): [online] challenge_rules of
// `path` saved, the rest of the file as it is. Throws when the file cannot be
// read or written, or `name` has a line break or NUL.
void SaveChallengeRules(const std::filesystem::path& path, const std::string& name);
// Settings as `change` leaves them, saved over the file (the game's Settings tab).
void SaveSettings(const std::filesystem::path& path, const std::function<void(Settings&)>& change);
std::filesystem::path ResolveDiscPath(const Settings& settings, const std::filesystem::path& config);
// game.gamecube_disc's path, empty when none is set.
std::filesystem::path ResolveGameCubeDiscPath(const Settings& settings, const std::filesystem::path& config);
// Saves, shader caches and the game clock, in the player folder (PlayerFolder,
// beside the executable unless RecompLauncher names another): data/, or
// the original-main-credits-data/ of earlier builds until it has been moved.
std::filesystem::path DataFolder(const std::filesystem::path& executable_directory);
// Renames the earlier builds' folder to data/ once. Returns false and leaves
// the old folder in use when there is nothing to move or the rename fails.
bool MoveOldDataFolder(const std::filesystem::path& executable_directory);
// The game's Wii storage folder: game.save_folder, or by default
// <data folder>/nand.
std::filesystem::path DefaultSaveFolder(const std::filesystem::path& executable_directory);
std::filesystem::path ResolveSaveFolder(const Settings& settings, const std::filesystem::path& config,
                                        const std::filesystem::path& executable_directory);
std::filesystem::path LoadDiscPath(const std::filesystem::path& config);
// The game folder's path: a relative one counts from the settings file.
std::filesystem::path ResolveGameFolder(const Settings& settings, const std::filesystem::path& config);
// The texture packs folder's path: a relative one counts from the settings file.
std::filesystem::path ResolveTextureFolder(const Settings& settings, const std::filesystem::path& config);
}
