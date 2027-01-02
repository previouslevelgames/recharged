#pragma once

#include "bootstrap/gamepad_actions.h"
#include "bootstrap/key_actions.h"
#include "bootstrap/music_places.h"
#include "bootstrap/sound_groups.h"
#include "bootstrap/stick_calibration.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

// The menus' SETTINGS page (src/ui/rui_pages.cpp): the display, sound,
// controller (hotkeys included) and advanced settings that change while the
// game runs. The host applies each change and saves it (recharged.ini). Files
// and folders, the window's size and antialiasing stay in the launcher.
namespace mscharged::overlay
{
struct GameSettingsModel
{
    // On a console (platform/console_build.h): the pages leave out what it has not:
    // windows, keyboard and mouse, Wii Remotes, the launcher, Discord's app.
    bool console = false;
    bool fullscreen = false;
    // The picture's shape: its choices' short names, as the launcher's (16:9
    // or 4:3, Stretch, the wider view when set up), the one used, and what
    // they do.
    std::vector<std::string> pictures;
    int picture = 0;
    std::string picture_about;
    // The 3D resolution: its choices' short names (Full, Native, 2x...), the
    // one used, and what they draw at.
    std::vector<std::string> resolutions;
    int resolution = 0;
    std::string resolution_about;
    bool performance_numbers = false; // FPS, GPU and CPU over the picture
    int performance_corner = 1;       // kPerformanceCorners' order: top left, top right, ...
    bool performance_mode = false;    // lighter stadiums, from the next match
    // The picture's style: 0 modern, 1 the original TV's; modern pictures
    // drawn at another size than the window are smooth or sharp
    // (upscaling_shown), the TV's has its border or not.
    int picture_style = 0;
    bool upscaling_shown = false;
    bool sharp = true;
    bool tv_border = false;
    bool vsync = true;
    // The frame rate: its choices' names (kFrameRates), the one used (-1:
    // another one, from recharged.ini, named in frame_rate_other).
    std::vector<std::string> frame_rates;
    int frame_rate = 0;
    std::string frame_rate_other;
    // In the background: 0 no limit, else 1 + the kBackgroundFrameRates index.
    int background_rate = 0;
    int master_volume = 100;          // 0-100 %
    bool mute = false;
    bool notification_sound = true;   // the chime for challenges and RANKED
    SoundVolumes sound_volumes = DefaultSoundVolumes(); // kSoundGroups' order, 0-100 %
    // The player's own songs in place of the game's music (OWN MUSIC, issue
    // #186; Windows and Linux only), as the pages show them.
    struct OwnMusic
    {
        bool available = false;
        bool on = true;
        bool folder_opens = false;      // the system shows folders (not Steam's Game Mode)
        std::vector<std::string> songs; // the music folder's, in alphabetical order
        // Original: no song, the game's own music. Missing: the song is not in
        // the folder any more; Unreadable: it can't be played.
        enum class State { Original, Plays, Missing, Unreadable };
        struct Place
        {
            State state = State::Original;
            std::string song; // empty: none
            int index = -1;   // in `songs`
        };
        std::array<Place, kMusicPlaces.size()> places; // kMusicPlaces' order
        std::string result; // what the latest song added or the folder's button did
    };
    OwnMusic own_music;
    // The controllers.
    bool rumble = true;
    int rumble_strength = 100;  // gamepads, 0-100 %
    int pointer_speed = 100;    // a stick's pointer, percent
    bool mouse_pointer = true;  // the mouse also points for player 1's controller
    bool show_hud = true;       // a match starts with its HUD shown
    bool watch_new_window = true; // WATCH LIVE's and REPLAYS' matches: in a window of their own, or in the game's place
    bool sensor_bar_top = false; // the sensor bar above the screen (from the next start)
    bool nunchuk_pointer = false; // the Nunchuk's stick points, not the sensor bar
    int ir_sensitivity = 3;     // the Wii Remotes' pointer, 1-5 (from the next start)
    int speaker_volume = 70;    // the Wii Remotes' speakers, 0-100 % (0 off)
    // The players (controls.player1-4): by player, the controller that plays
    // as them now; the controllers to choose from (keyboard & mouse, the
    // connected Wii Remotes and gamepads, the lineup's that are not
    // connected); whether they can change now (not in a watcher, nor while a
    // network match runs).
    struct Controller
    {
        // What it is (its picture).
        enum class Kind { Keyboard, Remote, Nunchuk, Gamepad, Off };
        std::string id;     // "keyboard", a Wii Remote id, a gamepad's (gamepad_slots.h), "off"
        std::string name;   // as shown ("Wii Remote (DolphinBar slot 1) + Nunchuk")
        std::string about;  // a line about it: not connected, its battery
        bool connected = true;
        Kind kind = Kind::Off;
        int battery = -1;   // percent; -1: none known
    };
    bool players_live = false;
    std::array<Controller, 4> players;
    std::vector<Controller> controllers;
    // Controllers are in a GameCube adapter (Wii U mode) and none of them
    // plays: they do once they are chosen.
    bool gamecube_unchosen = false;
    // Bluetooth (Windows, where the game connects and pairs Wii Remotes
    // itself; elsewhere the system does): offered, an adapter found,
    // continuous scanning (controls.bluetooth_search), a Sync or
    // Reset running, and the latest result.
    bool bluetooth = false;
    bool bluetooth_system = false; // the system pairs them (Linux, macOS)
    bool bluetooth_adapter = true;
    bool bluetooth_scanning = true;
    bool bluetooth_syncing = false, bluetooth_resetting = false;
    std::string bluetooth_result;
    // The keyboard & mouse keys ([keyboard]): by action (kKeyActions' order),
    // the names of its one or two keys ("" for none); the action and the key
    // (0 or 1) that wait for a new key (-1: none); whether they are the
    // defaults; what the latest key pressed did.
    std::array<std::array<std::string, 2>, KeyActionCount> keys{};
    int key_waiting_action = -1;
    int key_waiting_slot = -1;
    bool keys_default = true;
    std::string keys_result;
    // The hotkeys ([hotkeys], kHotkeys' order): each one's keys as the
    // keyboard names them ("Alt+Enter", "" when unused); the one waiting for
    // new keys (-1: none) and the Ctrl, Shift and Alt held for it so far
    // ("Ctrl+Shift", ""); whether they are the defaults; what the latest keys
    // pressed there did.
    std::array<std::string, HotkeyCount> hotkeys{};
    int hotkey_waiting = -1;
    std::string hotkey_held;
    bool hotkeys_default = true;
    std::string hotkeys_result;
    // What keeps a controller from playing, with the way out: Wii Remotes the
    // system lists but the game cannot open (`udev`, Linux: the user may not
    // open them, the udev rule helps; elsewhere another program has them), a
    // DolphinBar in a mouse or gamepad mode, a GameCube adapter in Wii U mode
    // the game cannot use; what the latest help did (commands copied).
    bool udev = false;
    int remotes_blocked = 0;
    bool dolphinbar_mode = false;
    enum class Adapter
    {
        Fine,     // none, or one that plays
        NoAccess, // Linux: the user may not open it (the udev rule)
        Driver,   // Windows: a driver libusb cannot use (Zadig's WinUSB)
        PcMode,   // this build cannot use one in Wii U mode
    };
    Adapter adapter = Adapter::Fine;
    std::string devices_result;
    // The gamepads' profiles (controls.gamepad1_profile-gamepad4_profile,
    // gamecube1_profile-gamecube4_profile and [gamepad_profileN]), by slot
    // (gamepad_slots.h): shown when it is connected (one in a GameCube
    // adapter: only as) a player of the lineup; its controller; the profiles to choose from
    // (the built-in ones first) and the one it plays with, which is built in
    // (a change makes an own copy) or not; that profile's sticks
    // (GamepadSticks), dead zones and trigger press point (percent), real
    // Nunchuk stick, gyro pointer and speed; whether the pad has a gyro.
    struct Gamepad
    {
        bool shown = false;
        bool connected = false;
        std::string controller;
        std::vector<std::string> profiles;
        int profile = 0;
        std::string profile_name;
        bool builtin = true;
        int sticks = 0;
        int inner_deadzone = 15, outer_deadzone = 71, trigger_press = 50;
        bool octagon_stick = false;
        bool gyro_pointer = false;
        int gyro_speed = 100;
        bool gyro = false;
        // Its BUTTONS pages: each action's inputs (kGamepadActions; up to
        // three, as this kind of controller names them) and what else they
        // press ("RT also presses B", empty: nothing).
        std::array<std::vector<std::string>, GamepadActionCount> inputs{};
        std::array<std::string, GamepadActionCount> shared{};
        // Its sticks and triggers now (the page's test, while it is
        // connected), as the launcher's dead-zone preview shows them.
        struct Stick
        {
            enum class Role { Unused, Buttons, Nunchuk, Pointer, NunchukPointer };
            Role role = Role::Unused;
            bool octagon = false; // the Nunchuk stick in a real Nunchuk's gate
            float dead = 0;       // then the game's dead band along each axis, a fraction of the gate
            float x = 0, y = 0;   // where it is: -1..1, y down (in the gate for an octagon)
            float pushed = 0;     // how far the game reads it, 0..1 (after the dead zones)
        };
        struct Trigger
        {
            std::string name; // as this controller names it (LT, ZL, L2)
            float travel = 0; // 0..1
            bool pressed = false;
        };
        std::array<Stick, 2> sticks_now{};
        std::array<Trigger, 2> triggers_now{};
        // Its STICK CALIBRATION page (while it is connected): both sticks as
        // the controller reports them, -1..1, y down.
        struct RawStick
        {
            float x = 0, y = 0;             // now
            float rest_x = 0, rest_y = 0;   // the calibrated centre (0: the controller's own)
            // From there to its edge, by direction (kStickDirections); 0: not known.
            std::array<float, kStickDirections> edge{};
            int percent = 0;                // while the range is measured: how much of it is known
        };
        std::array<RawStick, 2> raw_sticks{};
        bool calibrated = false;            // either stick's centre or range
        bool shared_calibration = false;    // every controller of its model has the same one
        int calibrating = 0;                // measured now: 1 the centre, 2 the range
    };
    std::array<Gamepad, kGamepadSlots> gamepads{};
    std::string gamepads_result; // what the latest change did (a copy made, no room for one, a new button)
    std::string calibration_result; // what the latest stick calibration did
    // The gamepad, action and input (0-2) waiting for a press (-1: none).
    int pad_waiting = -1, pad_waiting_action = -1, pad_waiting_input = -1;
    // Discord: the game shown on the player's profile (builds with a Discord application).
    bool discord_available = false;
    bool discord_status = true;
    bool discord_pictures = true; // RANKED's rows show Discord pictures in place of Miis
    bool reopen_launcher = false; // the launcher opens again when the game closes
    bool reopen_known = true;     // the game was started from the launcher: it can open again
    // The launcher's Advanced settings (not its files and folders): the
    // language of Recharged's own texts, the launcher's own (its size), the
    // next start's graphics and the diagnostics. Lists hold their choices'
    // names, the int the one chosen.
    std::vector<std::string> menu_languages; // "Automatic" first, then each by its own name
    int menu_language = 0;
    std::vector<std::string> launcher_sizes;
    int launcher_size = 0;
    std::vector<std::string> hud_styles; // the HUD's styles' names ([interface] hud)
    int hud_style = 0;
    std::vector<std::string> graphics_apis; // one name only: nothing to choose (Linux, macOS)
    int graphics_api = 0;
    bool graphics_cards_shown = false;      // the PC lists its cards (not macOS)
    std::vector<std::string> graphics_cards; // "Automatic (fastest)" first
    int graphics_card = 0;
    bool graphics_cards_listing = false;    // still looking for them
    bool frame_logging = false;
    bool graphics_validation = false;
    int log_detail = 2; // errors, warnings, info, debug
    bool verbose_console = false;
    bool log_window_shown = false; // Windows and macOS
    bool log_window = false;
    // A training match's options (the TRAINING page, the pause menu's
    // TRAINING OPTIONS; [gameplay] training_* in recharged.ini): the item of
    // the team that trains (the kTrainingItems index), how many of the
    // opponent's four fielders play, whether its goalie plays, whether a
    // goal goes straight to the kickoff, and its skill (the kTrainingSkills
    // index).
    int training_item = 1;
    int training_fielders = 0;
    bool training_goalie = true;
    bool training_skip_goals = true;
    int training_skill = 1;
    // A watched match's (WATCH OPTIONS): whether the players' names and flags
    // are known (then they can be shown or not), and whether they show.
    bool watched_players_known = false;
    bool watched_players = true;
};

enum class GameSetting
{
    Fullscreen,
    Picture,        // value: the index in GameSettingsModel::pictures
    Resolution,     // value: the index in GameSettingsModel::resolutions
    PerformanceNumbers,
    MasterVolume,   // value: 0-100
    Mute,
    NotificationSound,
    SoundVolume,    // group: the kSoundGroups index; value: 0-100
    ResetSoundLevels,
    OwnMusic,
    OwnMusicSong,       // group: the kMusicPlaces index; value: the index in OwnMusic::songs, -1 the game's music
    OwnMusicFolder,     // the music folder opens beside the game
    ResetOwnMusic,      // every place plays the game's music again
    MenuLanguage,       // value: the index in menu_languages
    ReopenLauncher,
    LauncherSize,       // value: the index in launcher_sizes
    HudStyle,           // value: the index in hud_styles
    GraphicsApi,        // value: the index in graphics_apis
    GraphicsCard,       // value: the index in graphics_cards
    FrameLogging,
    GraphicsValidation,
    LogDetail,          // value: 0 errors, 1 warnings, 2 info, 3 debug
    VerboseConsole,
    LogWindow,
    PerformanceCorner, // value: the kPerformanceCorners index
    PerformanceMode,
    PictureStyle,      // value: 0 modern, 1 original TV
    Upscaling,         // value: 0 smooth, 1 sharp
    TvBorder,
    VSync,
    FrameRate,         // value: the kFrameRates index
    BackgroundRate,    // value: 0 none, else 1 + the kBackgroundFrameRates index
    Rumble,
    RumbleStrength,    // value: 0-100
    PointerSpeed,      // value: percent
    MousePointer,
    ShowHud,
    WatchNewWindow, // WATCH LIVE's and REPLAYS' matches open in a window of their own
    NunchukPointer,
    SensorBar,         // value: 0 below the screen, 1 above it
    IrSensitivity,     // value: 1-5
    SpeakerVolume,     // value: 0-100
    Player,            // group: the player (0-3); value: the index in controllers, -1 off
    BluetoothScanning,
    BluetoothRefresh,
    BluetoothSync,
    BluetoothReset,
    KeyWait,           // group: the action (kKeyActions); value: its key, 0 or 1, waits for a new one (-1: no more)
    KeyRemove,         // group: the action; its second key goes
    ResetKeys,
    HotkeyWait,        // group: the hotkey (kHotkeys); value: 0 waits for its new keys, -1 no more
    ResetHotkeys,
    CopyUdevRule,      // value: 0 the Wii Remotes' rule, 1 the GameCube adapter's (to the clipboard)
    OpenZadig,         // Zadig's website, for the GameCube adapter's WinUSB driver
    // The GAMEPAD pages; group: the gamepad (0-3).
    PadProfile,        // value: the index in Gamepad::profiles
    PadSticks,         // value: GamepadSticks (0 split, 1 swapped, 2 shared)
    PadOctagon,
    PadInnerDeadzone,  // value: percent
    PadOuterDeadzone,  // value: percent
    PadTriggerPress,   // value: percent
    PadGyro,
    PadGyroSpeed,      // value: percent
    PadProfileRename,  // the gamepad's own profile gets the name in `text`
    PadProfileDelete,  // the gamepad's own profile goes; its gamepads play with Default
    // The STICK CALIBRATION page; group: the gamepad.
    PadCalibrateCenter,
    PadCalibrateRange, // value: 1 start, 0 save what was measured
    PadCalibrateReset,
    // The BUTTONS pages; group: gamepad * kPadActionGroup + action.
    PadButtonWait,     // value: the input (0-2) that waits for a press (-1: no more)
    PadButtonRemove,   // the action's last input goes
    DiscordStatus,
    DiscordPictures,
    TrainingItem,      // value: the kTrainingItems index
    TrainingFielders,  // value: 0-4
    TrainingGoalie,
    TrainingSkipGoals,
    TrainingSkill,     // value: the kTrainingSkills index
    WatchedPlayers,    // a watched match's names and flags
};

// The performance numbers' corners and the frame rates the page offers, as
// recharged.ini has them (display.fps_overlay_corner, display.frame_rate).
inline constexpr const char* kPerformanceCorners[] = {"top-left", "top-right", "bottom-left", "bottom-right"};
inline constexpr const char* kFrameRates[] = {"original", "display", "30", "60", "120", "144", "unlimited"};

// PadButtonWait/PadButtonRemove's group: the gamepad times this plus the action.
inline constexpr int kPadActionGroup = 32;

// A setting changed on the page; switches carry their new state in `value` (0 or 1).
// `live`: a slider being dragged: applied now, saved once it is let go.
// `text`: a name typed (PadProfileRename).
struct GameSettingChange
{
    GameSetting setting;
    int value = 0;
    int group = 0;
    bool live = false;
    std::string text;
};

} // namespace mscharged::overlay
