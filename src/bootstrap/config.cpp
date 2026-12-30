#include "config.h"
#include "builtin_pad_profiles.h"
#include "display_shape.h"
#include "graphics_card.h"
#include "texts.h"
#include "platform/path.h"
#include "platform/wiimote_ids.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace mscharged
{
namespace
{
using Values = std::map<std::string, std::string>;

std::string Trim(const std::string& value)
{
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    return value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
}

// A gamepad profile name's characters, and not Default (ValidPadProfileName
// without the other built-in profiles).
bool PadProfileNameShape(const std::string& name)
{
    if (name.empty() || name.size() > kMaxGamepadProfileName || name != Trim(name)
        || SamePadProfileName(name, kDefaultGamepadProfile))
        return false;
    return std::none_of(name.begin(), name.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f || c == '"' || c == '[' || c == ']' || c == '=' || c == '|';
    });
}

// Whether a [keyboard] binding ("Return | Space") names the key `name`; SDL
// key names compare case-insensitively.
bool BindingNamesKey(const std::string& binding, const char* name)
{
    std::size_t start = 0;
    while (start <= binding.size())
    {
        const auto bar = std::min(binding.find('|', start), binding.size());
        const auto key = Trim(binding.substr(start, bar - start));
        if (std::equal(key.begin(), key.end(), name, name + std::char_traits<char>::length(name),
                       [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }))
            return true;
        start = bar + 1;
    }
    return false;
}

// The keys of a [stick_calibrationN], by stick.
constexpr const char* kStickNames[] = {"left", "right"};

// "102 -4"
template <std::size_t N>
std::string FormatNumbers(const std::array<int, N>& numbers)
{
    std::string text;
    for (const int number : numbers) text += (text.empty() ? "" : " ") + std::to_string(number);
    return text;
}

// Exactly N whole numbers from `minimum` to `maximum`.
template <std::size_t N>
bool ParseNumbers(const std::string& text, std::array<int, N>& numbers, int minimum, int maximum)
{
    std::istringstream input(text);
    std::string part;
    std::size_t count = 0;
    for (; input >> part; ++count)
    {
        if (count == N) return false;
        int& number = numbers[count];
        const auto result = std::from_chars(part.data(), part.data() + part.size(), number);
        if (result.ec != std::errc{} || result.ptr != part.data() + part.size() || number < minimum || number > maximum)
            return false;
    }
    return count == N;
}

// A controller's name on one line of its own, as the settings file reads it back.
std::string PlainLine(std::string text)
{
    std::replace_if(text.begin(), text.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f || c == '"'; }, ' ');
    return Trim(text);
}

Values Encode(const Settings& s)
{
    Values values{{"game.disc", s.disc}, {"game.folder", s.folder},
            {"game.folder_subfolders", s.folder_subfolders ? "true" : "false"},
            {"game.save_folder", s.save_folder}, {"game.gamecube_disc", s.gamecube_disc},
            {"game.language", s.language}, {"gameplay.super_team_side", s.super_team_side},
            {"gameplay.training_item", s.training_item},
            {"gameplay.training_away_fielders", std::to_string(s.training_away_fielders)},
            {"gameplay.training_away_goalie", s.training_away_goalie ? "true" : "false"},
            {"gameplay.training_skip_goals", s.training_skip_goals ? "true" : "false"},
            {"gameplay.training_away_skill", s.training_away_skill},
            {"display.width", std::to_string(s.width)}, {"display.height", std::to_string(s.height)},
            {"display.fullscreen", s.fullscreen ? "true" : "false"},
            {"display.fullscreen_resolution", s.fullscreen_resolution},
            {"display.vsync", s.vsync ? "true" : "false"}, {"display.frame_rate", s.frame_rate},
            {"display.background_throttle", s.background_throttle ? "true" : "false"},
            {"display.background_frame_rate", std::to_string(s.background_frame_rate)},
            {"display.backend", s.backend}, {"display.gpu", s.gpu}, {"display.aspect", s.aspect},
            {"display.picture", s.picture}, {"display.tv_border", s.tv_border ? "true" : "false"},
            {"display.wider_view", s.wider_view ? "true" : "false"},
            {"display.remember_window", s.remember_window ? "true" : "false"}, {"display.position", s.position},
            {"display.performance_mode", s.performance_mode ? "true" : "false"},
            {"display.antialiasing", s.antialiasing}, {"display.resolution", s.resolution},
            {"audio.master_volume", std::to_string(s.master_volume)},
            {"audio.mute", s.mute ? "true" : "false"},
            {"audio.notification_sound", s.notification_sound ? "true" : "false"},
            {"controls.player1", s.players[0]}, {"controls.player2", s.players[1]},
            {"controls.player3", s.players[2]}, {"controls.player4", s.players[3]},
            {"controls.rumble", s.rumble ? "true" : "false"},
            {"controls.rumble_strength", std::to_string(s.rumble_strength)},
            {"controls.pointer_speed", std::to_string(s.pointer_speed)},
            {"controls.nunchuk_pointer", s.nunchuk_pointer ? "true" : "false"},
            {"controls.ir_sensitivity", std::to_string(s.ir_sensitivity)},
            {"controls.speaker_volume", std::to_string(s.speaker_volume)},
            {"controls.mouse_pointer", s.mouse_pointer ? "true" : "false"},
            {"controls.bluetooth_search", s.bluetooth_search ? "true" : "false"},
            {"controls.sensor_bar", s.sensor_bar},
            {"display.fps_overlay", s.fps_overlay ? "true" : "false"},
            {"display.fps_overlay_corner", s.fps_overlay_corner},
            {"display.monitor", std::to_string(s.monitor)},
            {"advanced.graphics_validation", s.graphics_validation ? "true" : "false"},
            {"advanced.log_level", s.log_level},
            {"advanced.verbose_console", s.verbose_console ? "true" : "false"},
            {"advanced.frame_logging", s.frame_logging ? "true" : "false"},
            {"advanced.log_window", s.log_window ? "true" : "false"},
            {"launcher.ui_scale", s.ui_scale},
            {"interface.language", s.interface_language},
            {"interface.hud", s.hud},
            {"online.server", s.online_server}, {"online.rollback", s.rollback ? "true" : "false"},
            {"online.challenge_rules", s.challenge_rules},
            {"online.challenge_viewable", s.challenge_viewable ? "true" : "false"},
            {"online.mii", s.online_mii},
            {"launcher.reopen_after_game", s.reopen_after_game ? "true" : "false"},
            {"launcher.show_welcome", s.show_welcome ? "true" : "false"},
            {"launcher.update_channel", s.update_channel},
            {"launcher.test_build", std::to_string(s.test_build)},
            {"replays.record", s.replays_record ? "true" : "false"},
            {"replays.keep", std::to_string(s.replays_keep)},
            {"replays.show_players", s.replays_show_players ? "true" : "false"},
            {"replays.results_stats", s.replays_results_stats ? "true" : "false"},
            {"replays.results_motion", s.replays_results_motion ? "true" : "false"},
            {"replays.new_window", !s.replays_new_window ? "auto" : *s.replays_new_window ? "true" : "false"},
            {"discord.rich_presence", s.discord_status ? "true" : "false"},
            {"discord.pictures", s.discord_pictures ? "true" : "false"},
            {"mods.texture_packs", s.texture_packs ? "true" : "false"}, {"mods.texture_folder", s.texture_folder},
            {"mods.texture_pack_order", s.texture_pack_order}, {"mods.texture_packs_off", s.texture_packs_off},
            {"mods.dump_textures", s.dump_textures ? "true" : "false"}};
    for (std::size_t n = 0; n < KeyActionCount; ++n)
        values.emplace(std::string("keyboard.") + kKeyActions[n].key, s.keys[n]);
    for (std::size_t n = 0; n < HotkeyCount; ++n)
        values.emplace(std::string("hotkeys.") + kHotkeys[n].key, s.hotkeys[n]);
    values.emplace("hotkeys.show_hud", s.show_hud ? "true" : "false");
    values.emplace("hotkeys.panel_hint", s.panel_hint ? "true" : "false");
    for (std::size_t n = 0; n < kGameTweaks.size(); ++n)
        values.emplace(std::string("gameplay.") + kGameTweaks[n].key, s.tweaks[n] ? "true" : "false");
    for (std::size_t n = 0; n < kSoundGroups.size(); ++n)
        values.emplace(std::string("audio.") + kSoundGroups[n].key, std::to_string(s.sound_volumes[n]));
    values.emplace("music.enabled", s.own_music ? "true" : "false");
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
        values.emplace(std::string("music.") + kMusicPlaces[n].key, s.music_songs[n]);
    for (std::size_t n = 0; n < s.pad_profiles.size(); ++n)
    {
        const auto& profile = s.pad_profiles[n];
        const auto section = "gamepad_profile" + std::to_string(n + 1) + ".";
        values.emplace(section + "name", profile.name);
        for (std::size_t action = 0; action < GamepadActionCount; ++action)
            values.emplace(section + kGamepadActions[action].key, profile.inputs[action]);
        values.emplace(section + "sticks", kGamepadSticksNames[std::size_t(profile.sticks)]);
        // For older versions, which know only swap_sticks.
        values.emplace(section + "swap_sticks", profile.sticks == GamepadSticks::Swapped ? "true" : "false");
        values.emplace(section + "inner_deadzone", std::to_string(profile.inner_deadzone));
        values.emplace(section + "outer_deadzone", std::to_string(profile.outer_deadzone));
        values.emplace(section + "trigger_press", std::to_string(profile.trigger_press));
        values.emplace(section + "octagon_stick", profile.octagon_stick ? "true" : "false");
        values.emplace(section + "gyro_pointer", profile.gyro_pointer ? "true" : "false");
        values.emplace(section + "gyro_speed", std::to_string(profile.gyro_speed));
        values.emplace(section + "controller", profile.controller);
    }
    for (std::size_t n = 0; n < s.stick_calibrations.size(); ++n)
    {
        const auto& calibration = s.stick_calibrations[n];
        const auto section = "stick_calibration" + std::to_string(n + 1) + ".";
        values.emplace(section + "controller", calibration.controller);
        values.emplace(section + "name", PlainLine(calibration.name));
        for (std::size_t stick = 0; stick < calibration.sticks.size(); ++stick)
        {
            const auto& one = calibration.sticks[stick];
            const auto key = section + kStickNames[stick];
            // Always both, so that a later one finds its line in the section.
            values.emplace(key + "_center", FormatNumbers(one.center));
            values.emplace(key + "_range", one.HasRange() ? FormatNumbers(one.reach) : "none");
        }
    }
    for (std::size_t slot = 0; slot < kGamepadSlots; ++slot)
        values.emplace("controls." + GamepadSlotId(slot) + "_profile", s.pad_profile_names[slot]);
    return values;
}

// `builtin`: the profiles of builtin_pad_profiles.h, which the built-in
// names do not apply to yet.
Settings Decode(const Values& values, bool builtin = false)
{
    Settings s;
    auto choice = [&](const char* key, std::string& value, std::initializer_list<const char*> options) {
        const auto it = values.find(key);
        if (it == values.end()) return;
        for (const char* option : options)
            if (it->second == option) { value = it->second; return; }
        throw std::runtime_error(std::string("Invalid configuration: unsupported ") + key);
    };
    auto number = [&](const char* key, int& value, int minimum, int maximum) {
        const auto it = values.find(key);
        if (it == values.end()) return;
        const auto& text = it->second;
        int parsed = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size()
            || parsed < minimum || parsed > maximum)
            throw std::runtime_error(std::string("Invalid configuration: ") + key
                + " must be between " + std::to_string(minimum) + " and " + std::to_string(maximum));
        value = parsed;
    };
    auto boolean = [&](const char* key, bool& value) {
        const auto it = values.find(key);
        if (it == values.end()) return;
        if (it->second == "true" || it->second == "1") value = true;
        else if (it->second == "false" || it->second == "0") value = false;
        else throw std::runtime_error(std::string("Invalid configuration: ") + key + " must be true or false");
    };
    if (const auto it = values.find("game.disc"); it != values.end()) s.disc = it->second;
    if (s.disc.find_first_of("\r\n") != std::string::npos || s.disc.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: the disc path contains a line break or NUL");
    // The first builds of #65 kept a list of folders in [library]: the first one
    // becomes the game folder.
    const auto folder = values.count("game.folder") ? values.find("game.folder") : values.find("library.folder1");
    if (folder != values.end() && !folder->second.empty()) s.folder = folder->second;
    if (s.folder.find_first_of("\r\n") != std::string::npos || s.folder.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: the game folder contains a line break or NUL");
    if (values.count("game.folder")) boolean("game.folder_subfolders", s.folder_subfolders);
    else if (const auto old = values.find("library.folder1_subfolders"); old != values.end())
        s.folder_subfolders = old->second != "false" && old->second != "0";
    if (const auto it = values.find("game.save_folder"); it != values.end()) s.save_folder = it->second;
    if (s.save_folder.find_first_of("\r\n") != std::string::npos || s.save_folder.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: the save folder contains a line break or NUL");
    if (const auto it = values.find("game.gamecube_disc"); it != values.end()) s.gamecube_disc = it->second;
    if (s.gamecube_disc.find_first_of("\r\n") != std::string::npos || s.gamecube_disc.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: the GameCube disc path contains a line break or NUL");
    choice("game.language", s.language, {"auto", "english", "french", "spanish", "german", "italian", "japanese", "korean"});
    number("display.width", s.width, 1, 16384);
    number("display.height", s.height, 1, 16384);
    boolean("display.fullscreen", s.fullscreen);
    if (const auto it = values.find("display.fullscreen_resolution"); it != values.end())
    {
        if (it->second != kDesktopResolution && ParseResolution(it->second).width == 0)
            throw std::runtime_error("Invalid configuration: display.fullscreen_resolution must be desktop or "
                                     "WIDTHxHEIGHT, such as 1920x1080");
        s.fullscreen_resolution = it->second;
    }
    boolean("display.vsync", s.vsync);
    if (const auto it = values.find("display.frame_rate"); it != values.end())
    {
        if (!ParseFrameRate(it->second))
            throw std::runtime_error("Invalid configuration: display.frame_rate must be original, display, unlimited "
                "or a number of frames per second from " + std::to_string(kMinFrameRate) + " to "
                + std::to_string(kMaxFrameRate));
        s.frame_rate = it->second;
    }
    boolean("display.background_throttle", s.background_throttle);
    number("display.background_frame_rate", s.background_frame_rate, kBackgroundFrameRates[0],
           kBackgroundFrameRates[std::size(kBackgroundFrameRates) - 1]);
    if (!ValidBackgroundFrameRate(s.background_frame_rate))
        throw std::runtime_error("Invalid configuration: display.background_frame_rate must be 15, 30 or 60");
    choice("display.backend", s.backend, {"auto", "vulkan", "metal", "d3d12"});
    if (const auto it = values.find("display.gpu"); it != values.end())
    {
        try
        {
            ParseGraphicsCard(it->second);
        }
        catch (const std::invalid_argument&)
        {
            throw std::runtime_error("Invalid configuration: display.gpu must be auto or a graphics card's PCI ID "
                                     "such as 10de:1f99");
        }
        s.gpu = it->second;
    }
    choice("display.aspect", s.aspect, {"auto", "4:3", "16:9", "stretch", "16:10", "21:9"});
    choice("display.picture", s.picture, {"soft", "clean", "sharp"});
    boolean("display.tv_border", s.tv_border);
    boolean("display.wider_view", s.wider_view);
    boolean("display.remember_window", s.remember_window);
    if (const auto it = values.find("display.position"); it != values.end())
    {
        if (!it->second.empty() && !ParseWindowPosition(it->second))
            throw std::runtime_error("Invalid configuration: display.position must be X,Y (the window's position on "
                                     "the desktop) or empty");
        s.position = it->second;
    }
    boolean("display.performance_mode", s.performance_mode);
    choice("display.antialiasing", s.antialiasing, {"off", "fxaa", "4x", "4x_fxaa", "4x_ssaa"});
    choice("display.resolution", s.resolution, {"window", "native", "2x", "3x", "4x"});
    number("audio.master_volume", s.master_volume, 0, 100);
    for (std::size_t n = 0; n < kSoundGroups.size(); ++n)
        number((std::string("audio.") + kSoundGroups[n].key).c_str(), s.sound_volumes[n], 0, 100);
    boolean("audio.mute", s.mute);
    boolean("audio.notification_sound", s.notification_sound);
    boolean("music.enabled", s.own_music);
    for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
    {
        const auto key = std::string("music.") + kMusicPlaces[n].key;
        const auto it = values.find(key);
        if (it == values.end()) continue;
        if (!ValidSongName(it->second))
            throw std::runtime_error("Invalid configuration: " + key
                + " must be the name of a song in the music folder, or empty");
        s.music_songs[n] = it->second;
    }
    for (int n = 0; n < 4; ++n)
    {
        const auto key = "controls.player" + std::to_string(n + 1);
        const auto it = values.find(key);
        if (it == values.end()) continue;
        if (platform::IsBluetoothWiimoteId(it->second)) { s.players[n] = it->second; continue; }
        if (GamepadSlotOf(it->second) >= 0) { s.players[n] = it->second; continue; }
        choice(key.c_str(), s.players[n], {"keyboard", "remote1", "remote2", "remote3", "remote4", "off"});
    }
    // [keyboard] and [gamepad_profileN]: up to `most` names per action (two
    // keys, three gamepad inputs), separated by " | ".
    const auto names = [&](const std::string& key, std::string& value, const char* what, std::size_t most) {
        const auto it = values.find(key);
        if (it == values.end()) return;
        std::size_t count = 0, start = 0;
        bool valid = !it->second.empty();
        while (valid && start <= it->second.size())
        {
            const auto bar = std::min(it->second.find('|', start), it->second.size());
            valid = !Trim(it->second.substr(start, bar - start)).empty() && ++count <= most;
            start = bar + 1;
        }
        if (!valid)
            throw std::runtime_error("Invalid configuration: " + key + " must be one to " + std::to_string(most) + " "
                + what + " separated by |");
        value = it->second;
    };
    for (std::size_t n = 0; n < KeyActionCount; ++n)
        names(std::string("keyboard.") + kKeyActions[n].key, s.keys[n], "key names", 2);
    // [hotkeys]: one key name each, after the Ctrl+, Shift+ and Alt+ it is
    // pressed with, or none. A hotkey an older INI does not name yet stays
    // unused when a [keyboard] action or another hotkey has its default key.
    for (std::size_t n = 0; n < HotkeyCount; ++n)
    {
        const auto key = std::string("hotkeys.") + kHotkeys[n].key;
        const auto it = values.find(key);
        if (it == values.end())
        {
            for (const auto& keys : s.keys)
                if (BindingNamesKey(keys, kHotkeys[n].defaults)) s.hotkeys[n] = kNoHotkey;
            for (const auto& other : kHotkeys)
                if (const auto theirs = values.find(std::string("hotkeys.") + other.key);
                    theirs != values.end() && BindingNamesKey(theirs->second, kHotkeys[n].defaults))
                    s.hotkeys[n] = kNoHotkey;
            continue;
        }
        if (it->second.empty() || it->second.find('|') != std::string::npos)
            throw std::runtime_error("Invalid configuration: " + key
                + " must be one key name, after Ctrl+, Shift+ or Alt+ if needed, or none");
        s.hotkeys[n] = it->second;
    }
    // No HUD was the [gameplay] tweak no_hud until it moved beside its key.
    if (values.count("hotkeys.show_hud")) boolean("hotkeys.show_hud", s.show_hud);
    else if (bool no_hud = false; values.count("gameplay.no_hud"))
    {
        boolean("gameplay.no_hud", no_hud);
        s.show_hud = !no_hud;
    }
    boolean("hotkeys.panel_hint", s.panel_hint);
    // [gamepad_profileN]: numbered from 1, each with a unique name.
    for (auto it = values.lower_bound("gamepad_profile"); it != values.end() && it->first.rfind("gamepad_profile", 0) == 0;
         ++it)
    {
        const auto section = it->first.substr(0, it->first.find('.'));
        const auto digits = section.substr(std::string("gamepad_profile").size());
        std::size_t number = 0;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
        if (digits.empty() || digits[0] == '0' || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size()
            || number < 1 || number > kMaxGamepadProfiles)
            throw std::runtime_error("Invalid configuration: gamepad profiles are [gamepad_profile1] to [gamepad_profile"
                + std::to_string(kMaxGamepadProfiles) + "], not [" + section + "]");
    }
    std::vector<Settings::PadProfile> profiles;
    for (std::size_t index = 1; index <= kMaxGamepadProfiles; ++index)
    {
        const auto section = "gamepad_profile" + std::to_string(index) + ".";
        const auto first = values.lower_bound(section);
        if (first == values.end() || first->first.rfind(section, 0) != 0) continue;
        const auto name = values.find(section + "name");
        if (name == values.end() || !PadProfileNameShape(name->second))
            throw std::runtime_error("Invalid configuration: " + section
                + "name must be 1-32 characters without quotes, brackets, = or |, and not Default");
        for (const auto& other : profiles)
            if (SamePadProfileName(other.name, name->second))
                throw std::runtime_error("Invalid configuration: two gamepad profiles are named " + name->second);
        Settings::PadProfile profile;
        profile.name = name->second;
        for (std::size_t action = 0; action < GamepadActionCount; ++action)
            names(section + kGamepadActions[action].key, profile.inputs[action], "gamepad inputs", 3);
        bool swap_sticks = false;
        boolean((section + "swap_sticks").c_str(), swap_sticks);
        profile.sticks = swap_sticks ? GamepadSticks::Swapped : GamepadSticks::Split;
        if (const auto sticks = values.find(section + "sticks"); sticks != values.end())
        {
            const auto name = std::find(kGamepadSticksNames.begin(), kGamepadSticksNames.end(), sticks->second);
            if (name == kGamepadSticksNames.end())
                throw std::runtime_error("Invalid configuration: " + section + "sticks must be split, swapped or shared");
            profile.sticks = GamepadSticks(name - kGamepadSticksNames.begin());
        }
        number((section + "inner_deadzone").c_str(), profile.inner_deadzone, kMinInnerDeadzone, kMaxInnerDeadzone);
        number((section + "outer_deadzone").c_str(), profile.outer_deadzone, kMinOuterDeadzone, kMaxOuterDeadzone);
        number((section + "trigger_press").c_str(), profile.trigger_press, kMinTriggerPress, kMaxTriggerPress);
        boolean((section + "octagon_stick").c_str(), profile.octagon_stick);
        boolean((section + "gyro_pointer").c_str(), profile.gyro_pointer);
        number((section + "gyro_speed").c_str(), profile.gyro_speed, kMinGyroSpeed, kMaxGyroSpeed);
        choice((section + "controller").c_str(), profile.controller, {"xbox", "nintendo", "gamecube"});
        profiles.push_back(std::move(profile));
    }
    // A profile named like one that is now built in gets a number added, and
    // its gamepads keep playing with it.
    std::vector<std::pair<std::string, std::string>> renamed;
    if (!builtin)
        for (auto& profile : profiles)
        {
            if (ValidPadProfileName(profile.name)) continue;
            for (int n = 2;; ++n)
            {
                const auto number = " " + std::to_string(n);
                const auto name = Trim(profile.name.substr(0, kMaxGamepadProfileName - number.size())) + number;
                if (ValidPadProfileName(name)
                    && std::none_of(profiles.begin(), profiles.end(),
                                    [&](const auto& other) { return SamePadProfileName(other.name, name); }))
                {
                    renamed.emplace_back(profile.name, name);
                    profile.name = name;
                    break;
                }
            }
        }
    s.pad_profiles = std::move(profiles);
    // A gamepad whose profile no longer exists plays with the built-in Default.
    for (std::size_t slot = 0; slot < kGamepadSlots; ++slot)
    {
        const auto it = values.find("controls." + GamepadSlotId(slot) + "_profile");
        if (it != values.end()) s.pad_profile_names[slot] = it->second;
        for (const auto& [from, to] : renamed)
            if (SamePadProfileName(s.pad_profile_names[slot], from)) s.pad_profile_names[slot] = to;
        if (!builtin) s.pad_profile_names[slot] = s.PadProfileOf(slot).name;
    }
    for (std::size_t index = 1; index <= kMaxControllerCalibrations; ++index)
    {
        const auto section = "stick_calibration" + std::to_string(index) + ".";
        const auto controller = values.find(section + "controller");
        if (controller == values.end()) continue;
        ControllerCalibration calibration;
        calibration.controller = controller->second;
        if (const auto name = values.find(section + "name"); name != values.end()) calibration.name = name->second;
        for (std::size_t stick = 0; stick < calibration.sticks.size(); ++stick)
        {
            const auto key = section + kStickNames[stick];
            auto& one = calibration.sticks[stick];
            if (const auto center = values.find(key + "_center");
                center != values.end() && !ParseNumbers(center->second, one.center, -kMaxStickCenter, kMaxStickCenter))
                throw std::runtime_error("Invalid configuration: " + key + "_center must be 2 whole numbers from "
                    + std::to_string(-kMaxStickCenter) + " to " + std::to_string(kMaxStickCenter));
            if (const auto range = values.find(key + "_range");
                range != values.end() && range->second != "none"
                    && !ParseNumbers(range->second, one.reach, kMinStickReach, kMaxStickReach))
                throw std::runtime_error("Invalid configuration: " + key + "_range must be none or "
                    + std::to_string(kStickDirections) + " whole numbers from " + std::to_string(kMinStickReach)
                    + " to " + std::to_string(kMaxStickReach));
        }
        SetStickCalibrations(s.stick_calibrations, calibration);
    }
    // Players fill in order from player 1, and each device plays once.
    if (s.players[0] == "off")
        throw std::runtime_error("Invalid configuration: controls.player1 must be keyboard, a Wii Remote or a gamepad");
    for (int n = 1; n < 4; ++n)
    {
        if (s.players[n] == "off") continue;
        if (s.players[n - 1] == "off")
            throw std::runtime_error("Invalid configuration: players must be filled in order (controls.player"
                + std::to_string(n + 1) + ")");
        for (int m = 0; m < n; ++m)
            if (s.players[n] == s.players[m])
                throw std::runtime_error("Invalid configuration: " + s.players[n] + " is assigned to two players");
    }
    boolean("controls.rumble", s.rumble);
    number("controls.rumble_strength", s.rumble_strength, 0, 100);
    number("controls.pointer_speed", s.pointer_speed, kMinPointerSpeed, kMaxPointerSpeed);
    boolean("controls.nunchuk_pointer", s.nunchuk_pointer);
    number("controls.ir_sensitivity", s.ir_sensitivity, 1, 5);
    number("controls.speaker_volume", s.speaker_volume, 0, 100);
    boolean("controls.mouse_pointer", s.mouse_pointer);
    boolean("controls.bluetooth_search", s.bluetooth_search);
    choice("controls.sensor_bar", s.sensor_bar, {"bottom", "top"});
    boolean("display.fps_overlay", s.fps_overlay);
    choice("display.fps_overlay_corner", s.fps_overlay_corner, {"top-left", "top-right", "bottom-left", "bottom-right"});
    number("display.monitor", s.monitor, 0, 15);
    boolean("advanced.graphics_validation", s.graphics_validation);
    choice("advanced.log_level", s.log_level, {"error", "warning", "info", "debug"});
    boolean("advanced.verbose_console", s.verbose_console);
    boolean("advanced.frame_logging", s.frame_logging);
    boolean("advanced.log_window", s.log_window);
    choice("launcher.ui_scale", s.ui_scale, {"auto", "75", "100", "125", "150", "175", "200"});
    if (const auto it = values.find("interface.language"); it != values.end()) {
        if (!texts::LanguageCode(it->second))
            throw std::runtime_error("Invalid configuration: unsupported interface.language");
        s.interface_language = it->second;
    }
    choice("interface.hud", s.hud, {"classic", "straight", "straight-captain", "slanted", "slanted-captain"});
    boolean("launcher.reopen_after_game", s.reopen_after_game);
    boolean("launcher.show_welcome", s.show_welcome);
    choice("launcher.update_channel", s.update_channel, {"auto", "release", "test"});
    number("launcher.test_build", s.test_build, 0, 999999999);
    boolean("replays.record", s.replays_record);
    number("replays.keep", s.replays_keep, 0, 100000);
    boolean("replays.show_players", s.replays_show_players);
    boolean("replays.results_stats", s.replays_results_stats);
    boolean("replays.results_motion", s.replays_results_motion);
    if (const auto it = values.find("replays.new_window"); it != values.end() && it->second != "auto")
    {
        bool on = false;
        boolean("replays.new_window", on);
        s.replays_new_window = on;
    }
    boolean("discord.rich_presence", s.discord_status);
    boolean("discord.pictures", s.discord_pictures);
    if (const auto it = values.find("discord.application_id"); it != values.end() && !it->second.empty())
    {
        const auto& id = it->second;
        if (id.size() < 17 || id.size() > 20 || id.find_first_not_of("0123456789") != std::string::npos)
            throw std::runtime_error("Invalid configuration: discord.application_id must be a Discord application ID "
                "(17 to 20 digits)");
        s.discord_application_id = id;
    }
    boolean("mods.texture_packs", s.texture_packs);
    if (const auto it = values.find("mods.texture_folder"); it != values.end() && !it->second.empty())
        s.texture_folder = it->second;
    if (const auto it = values.find("mods.texture_pack_order"); it != values.end()) s.texture_pack_order = it->second;
    if (const auto it = values.find("mods.texture_packs_off"); it != values.end()) s.texture_packs_off = it->second;
    for (const auto* text : {&s.texture_folder, &s.texture_pack_order, &s.texture_packs_off})
        if (text->find_first_of("\r\n") != std::string::npos || text->find('\0') != std::string::npos)
            throw std::runtime_error("Invalid configuration: a [mods] setting contains a line break or NUL");
    boolean("mods.dump_textures", s.dump_textures);
    for (std::size_t n = 0; n < kGameTweaks.size(); ++n)
    {
        bool value = kGameTweaks[n].on_by_default;
        boolean((std::string("gameplay.") + kGameTweaks[n].key).c_str(), value);
        s.tweaks[n] = value;
    }
    if (const auto it = values.find("online.server"); it != values.end() && !it->second.empty())
        s.online_server = it->second;
    if (const auto it = values.find("online.profile_server"); it != values.end() && !it->second.empty())
        s.profile_server = it->second;
    if (const auto it = values.find("online.challenge_rules"); it != values.end()) s.challenge_rules = it->second;
    if (s.challenge_rules.find_first_of("\r\n") != std::string::npos || s.challenge_rules.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: online.challenge_rules contains a line break or NUL");
    boolean("online.challenge_viewable", s.challenge_viewable);
    if (s.profile_server.find_first_of("\r\n") != std::string::npos || s.profile_server.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: online.profile_server contains a line break or NUL");
    boolean("online.rollback", s.rollback);
    // A Mii's create ID: 16 hex digits, kept in lowercase; empty for none.
    auto create_id = [&](const char* key, std::string& value) {
        const auto it = values.find(key);
        if (it == values.end()) return;
        std::string id = it->second;
        for (auto& c : id) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (!id.empty()
            && (id.size() != 16 || id.find_first_not_of("0123456789abcdef") != std::string::npos))
            throw std::runtime_error(std::string("Invalid configuration: ") + key
                                     + " is not a Mii's create ID (16 hex digits)");
        value = id;
    };
    create_id("online.mii", s.online_mii);
    boolean("online.rollback_test", s.rollback_test);
    if (const auto it = values.find("online.rollback_log"); it != values.end()) s.rollback_log = it->second;
    if (s.rollback_log.find_first_of("\r\n") != std::string::npos || s.rollback_log.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: online.rollback_log contains a line break or NUL");
    if (s.online_server.find_first_of("\r\n") != std::string::npos || s.online_server.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid configuration: the online server redirect contains a line break or NUL");

    choice("gameplay.super_team_side", s.super_team_side, {"away", "home", "both"});
    auto training = [&](const char* key, std::string& value, const auto& names) {
        const auto it = values.find(key);
        if (it == values.end()) return;
        if (TrainingIndex(names, it->second) < 0)
            throw std::runtime_error(std::string("Invalid configuration: unsupported ") + key);
        value = it->second;
    };
    training("gameplay.training_item", s.training_item, kTrainingItems);
    number("gameplay.training_away_fielders", s.training_away_fielders, 0, 4);
    boolean("gameplay.training_away_goalie", s.training_away_goalie);
    boolean("gameplay.training_skip_goals", s.training_skip_goals);
    training("gameplay.training_away_skill", s.training_away_skill, kTrainingSkills);
    return s;
}

// Preserve comments and unknown settings when rewriting known keys.
// Sections the settings own completely: on save, their keys that the
// settings no longer contain are removed (a deleted gamepad profile).
bool OwnedSection(const std::string& section)
{
    // [library]: the folder list of the first #65 builds, now game.folder; saving drops it.
    if (section == "library") return true;
    for (const std::string prefix : {"gamepad_profile", "stick_calibration"})
        if (section.size() > prefix.size() && section.compare(0, prefix.size(), prefix) == 0
            && std::all_of(section.begin() + std::ptrdiff_t(prefix.size()), section.end(),
                           [](unsigned char c) { return std::isdigit(c); }))
            return true;
    return false;
}

// Paths are written in quotes.
bool QuotedKey(const std::string& key)
{
    return key == "game.disc" || key == "game.folder" || key == "game.save_folder" || key == "game.gamecube_disc"
        || key == "mods.texture_folder"
        // Song files' names, which may begin or end with a space.
        || (key.rfind("music.", 0) == 0 && key != "music.enabled");
}

Values Parse(const std::string& contents, std::string* updated = nullptr, Values replacements = {})
{
    Values values;
    std::set<std::string> kept;
    for (const auto& [key, value] : replacements) kept.insert(key);
    // An owned section's header (and comments) wait for its first kept key.
    std::string held;
    bool holding = false;
    std::istringstream input(contents);
    std::string section, line;
    size_t number = 0;
    const std::string newline = contents.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    while (std::getline(input, line))
    {
        ++number;
        const bool bom = number == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0;
        if (bom) line.erase(0, 3);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto text = Trim(line);
        bool header = false, key_line = false, drop = false;
        if (!text.empty() && text[0] != '#' && text[0] != ';')
        {
            if (text.front() == '[' && text.back() == ']')
            {
                section = Trim(text.substr(1, text.size() - 2));
                header = true;
            }
            else
            {
                const auto equals = line.find('=');
                const auto key = equals == std::string::npos ? "" : Trim(line.substr(0, equals));
                if (section.empty() || key.empty())
                    throw std::runtime_error("Invalid configuration at line " + std::to_string(number));
                const auto full_key = section + "." + key;
                auto value = Trim(line.substr(equals + 1));
                if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
                    value = value.substr(1, value.size() - 2);
                if (!values.emplace(full_key, value).second)
                    throw std::runtime_error("Invalid configuration: duplicate " + full_key);
                key_line = true;
                // Retired keys, accepted in old INIs: the title-bar counter, a
                // dead zone nothing read (gamepad profiles have their own, #62),
                // a 1.0.12 test build's Wii Remote speaker format (#60), No
                // HUD's tweak key, now hotkeys.show_hud, the switch for the
                // update check, which always runs since updates are enforced,
                // the challenge sound's, which always plays, the texture
                // packs' preload's, which always runs, the launcher's Start
                // training's captains, stadium and side (training starts
                // from Strikers 101's TRAINING), and Defence priority, which
                // no match has any more (#256).
                drop = updated && ((OwnedSection(section) && !kept.count(full_key))
                    || full_key == "display.show_fps" || full_key == "controls.deadzone"
                    || full_key == "controls.speaker_format" || full_key == "gameplay.no_hud"
                    || full_key == "launcher.check_updates" || full_key == "online.challenge_sound"
                    || full_key == "mods.preload_textures"
                    || full_key == "gameplay.training_captain" || full_key == "gameplay.training_stadium"
                    || full_key == "gameplay.training_away_captain" || full_key == "gameplay.training_side"
                    || full_key == "gameplay.fair_ball_contests");
                if (const auto it = replacements.find(full_key); it != replacements.end())
                {
                    if (it->second != value)
                        line = line.substr(0, equals + 1) + " "
                            + (QuotedKey(full_key) ? "\"" + it->second + "\"" : it->second);
                    replacements.erase(it);
                }
            }
        }
        if (!updated) continue;
        const std::string piece = (bom ? "\xEF\xBB\xBF" : "") + line + newline;
        if (header)
        {
            // The previous owned section kept no key: leave it out entirely.
            held.clear();
            holding = OwnedSection(section);
            if (holding) { held = piece; continue; }
        }
        if (drop) continue;
        if (holding && !key_line) { held += piece; continue; }
        if (holding) { *updated += held; held.clear(); holding = false; }
        *updated += piece;
    }
    if (updated)
    {
        section.clear();
        for (const auto& [full_key, value] : replacements)
        {
            const auto dot = full_key.find('.');
            const auto next = full_key.substr(0, dot);
            if (next != section) { *updated += newline + "[" + next + "]" + newline; section = next; }
            *updated += full_key.substr(dot + 1) + " = "
                + (QuotedKey(full_key) ? "\"" + value + "\"" : value) + newline;
        }
    }
    return values;
}

std::string Read(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("Cannot read " + PathUtf8(path)
            + ". Copy recharged.ini.example to recharged.ini and set [game] disc.");
    if (std::filesystem::file_size(path) > 1024 * 1024)
        throw std::runtime_error("Configuration file is unexpectedly large: " + PathUtf8(path));
    std::ostringstream result;
    result << input.rdbuf();
    if (input.bad()) throw std::runtime_error("Failed to read configuration: " + PathUtf8(path));
    return result.str();
}
}

std::optional<std::array<int, 2>> ParseWindowPosition(std::string_view text)
{
    const auto comma = text.find(',');
    if (comma == std::string_view::npos) return std::nullopt;
    std::array<int, 2> position{};
    for (int n = 0; n < 2; ++n)
    {
        const auto part = Trim(std::string(n == 0 ? text.substr(0, comma) : text.substr(comma + 1)));
        const auto result = std::from_chars(part.data(), part.data() + part.size(), position[std::size_t(n)]);
        if (part.empty() || result.ec != std::errc{} || result.ptr != part.data() + part.size()
            || position[std::size_t(n)] < -32768 || position[std::size_t(n)] > 32767)
            return std::nullopt;
    }
    return position;
}

std::string FormatWindowPosition(int x, int y)
{
    return std::to_string(x) + "," + std::to_string(y);
}

bool ValidPadProfileName(const std::string& name)
{
    const auto& builtins = Settings::BuiltinPadProfiles();
    return PadProfileNameShape(name) && std::none_of(builtins.begin(), builtins.end(), [&](const auto& profile) {
        return SamePadProfileName(profile.name, name);
    });
}

std::vector<Settings::PadProfile> ParseBuiltinPadProfiles(const std::string& ini)
{
    auto profiles = Decode(Parse(ini), true).pad_profiles;
    for (const auto& profile : profiles)
        if (SamePadProfileName(profile.name, kClassicGamepadProfile))
            throw std::runtime_error("Invalid built-in gamepad profile: " + profile.name + " is taken");
    return profiles;
}

bool SamePadProfileName(const std::string& a, const std::string& b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
    });
}

const Settings::PadProfile& Settings::PadProfileAt(int index) const
{
    if (index >= 0) return pad_profiles[std::size_t(index)];
    if (index == -1) return DefaultPadProfile();
    return BuiltinPadProfiles()[std::size_t(-2 - index)];
}

int Settings::PadProfileIndex(std::size_t slot) const
{
    for (std::size_t n = 0; n < pad_profiles.size(); ++n)
        if (SamePadProfileName(pad_profiles[n].name, pad_profile_names[slot])) return int(n);
    const auto& builtins = BuiltinPadProfiles();
    for (std::size_t n = 0; n < builtins.size(); ++n)
        if (SamePadProfileName(builtins[n].name, pad_profile_names[slot])) return BuiltinPadProfileIndex(n);
    return -1;
}

const Settings::PadProfile& Settings::PadProfileOf(std::size_t slot) const
{
    return PadProfileAt(PadProfileIndex(slot));
}

const Settings::PadProfile& Settings::DefaultPadProfile()
{
    static const PadProfile profile = [] {
        PadProfile own{kDefaultGamepadProfile, DefaultPadInputs(), GamepadLayoutSticks(GamepadLayout::Default)};
        own.follows = GamepadLayout::Default;
        return own;
    }();
    return profile;
}

const std::vector<Settings::PadProfile>& Settings::BuiltinPadProfiles()
{
    static const std::vector<PadProfile> profiles = [] {
        PadProfile classic{kClassicGamepadProfile, DefaultPadInputs(GamepadLayout::Classic),
                           GamepadLayoutSticks(GamepadLayout::Classic)};
        classic.follows = GamepadLayout::Classic;
        std::vector<PadProfile> all{classic};
        for (auto& profile : ParseBuiltinPadProfiles(kBuiltinPadProfilesIni)) all.push_back(std::move(profile));
        return all;
    }();
    return profiles;
}

ConfigFile LoadConfig(const std::filesystem::path& path, bool allow_missing)
{
    ConfigFile file;
    file.path = std::filesystem::absolute(path);
    file.exists = std::filesystem::exists(file.path);
    if (allow_missing && !file.exists) return file;
    file.contents = Read(file.path);
    const auto values = Parse(file.contents);
    file.settings = Decode(values);
    for (const auto& [key, value] : values) file.configured_keys.insert(key);
    return file;
}

void SaveConfig(ConfigFile& file, const Settings& settings)
{
    const auto values = Encode(settings);
    Decode(values);
    const bool exists = std::filesystem::exists(file.path);
    if (exists != file.exists || (exists && Read(file.path) != file.contents))
        throw std::runtime_error("Configuration changed on disk. Reload it before saving.");
    std::string contents;
    Parse(file.contents, &contents, values);
    auto temporary = file.path;
    temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    if (std::filesystem::exists(temporary))
        throw std::runtime_error("Temporary configuration file already exists");
    try
    {
        std::ofstream output(temporary, std::ios::binary);
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.close();
        if (!output) throw std::runtime_error("Cannot write configuration: " + PathUtf8(file.path));
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), file.path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace configuration: " + PathUtf8(file.path));
#else
        std::filesystem::rename(temporary, file.path);
#endif
    }
    catch (...)
    {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw;
    }
    file.contents = contents;
    file.settings = settings;
    file.configured_keys.clear();
    for (const auto& [key, value] : Parse(contents)) file.configured_keys.insert(key);
    file.exists = true;
}

void SaveGameTweak(const std::filesystem::path& path, GameTweak tweak, bool on)
{
    auto file = LoadConfig(path, true);
    const auto index = GameTweakIndex(tweak);
    if (index >= file.settings.tweaks.size()) throw std::invalid_argument("Not a gameplay option");
    auto settings = file.settings;
    settings.tweaks[index] = on;
    SaveConfig(file, settings);
}

void SaveChallengeRules(const std::filesystem::path& path, const std::string& name)
{
    auto file = LoadConfig(path, true);
    auto settings = file.settings;
    settings.challenge_rules = name;
    SaveConfig(file, settings);
}

void SaveSettings(const std::filesystem::path& path, const std::function<void(Settings&)>& change)
{
    auto file = LoadConfig(path, true);
    auto settings = file.settings;
    change(settings);
    SaveConfig(file, settings);
}

std::filesystem::path ResolveDiscPath(const Settings& settings, const std::filesystem::path& config)
{
    if (settings.disc.empty())
        throw std::runtime_error("Set [game] disc to an ISO, RVZ or WBFS path in " + PathUtf8(config));
    const auto path = PathFromUtf8(settings.disc);
    return path.is_absolute() ? path : config.parent_path() / path;
}

namespace
{
constexpr const char* kDataFolder = "data";
constexpr const char* kOldDataFolder = "original-main-credits-data";
}

std::filesystem::path DataFolder(const std::filesystem::path& executable_directory)
{
    auto folder = PlayerFolder(executable_directory) / kDataFolder;
    auto old = PlayerFolder(executable_directory) / kOldDataFolder;
    std::error_code error;
    if (!std::filesystem::exists(folder, error) && std::filesystem::is_directory(old, error)) return old;
    return folder;
}

bool MoveOldDataFolder(const std::filesystem::path& executable_directory)
{
    const auto folder = PlayerFolder(executable_directory) / kDataFolder;
    const auto old = PlayerFolder(executable_directory) / kOldDataFolder;
    std::error_code error;
    if (std::filesystem::exists(folder, error) || !std::filesystem::is_directory(old, error)) return false;
    std::filesystem::rename(old, folder, error);
    return !error;
}

std::filesystem::path DefaultSaveFolder(const std::filesystem::path& executable_directory)
{
    return DataFolder(executable_directory) / "nand";
}

std::filesystem::path ResolveGameCubeDiscPath(const Settings& settings, const std::filesystem::path& config)
{
    if (settings.gamecube_disc.empty()) return {};
    const auto path = PathFromUtf8(settings.gamecube_disc);
    return path.is_absolute() ? path : config.parent_path() / path;
}

std::filesystem::path ResolveSaveFolder(const Settings& settings, const std::filesystem::path& config,
                                        const std::filesystem::path& executable_directory)
{
    if (settings.save_folder.empty()) return DefaultSaveFolder(executable_directory);
    const auto path = PathFromUtf8(settings.save_folder);
    return path.is_absolute() ? path : config.parent_path() / path;
}

std::filesystem::path ResolveGameFolder(const Settings& settings, const std::filesystem::path& config)
{
    const auto path = PathFromUtf8(settings.folder.empty() ? "game" : settings.folder);
    return path.is_absolute() ? path : config.parent_path() / path;
}

std::filesystem::path ResolveTextureFolder(const Settings& settings, const std::filesystem::path& config)
{
    const auto path = PathFromUtf8(settings.texture_folder.empty() ? "texture_packs" : settings.texture_folder);
    return path.is_absolute() ? path : config.parent_path() / path;
}

std::filesystem::path LoadDiscPath(const std::filesystem::path& config)
{
    const auto file = LoadConfig(config);
    return ResolveDiscPath(file.settings, file.path);
}
}
