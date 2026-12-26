#pragma once

#include <array>
#include <cstddef>

namespace mscharged
{
// Actions of the keyboard & mouse Wii Remote ([keyboard] in recharged.ini).
// Each takes one or two keys, written as SDL key names separated by " | ".
struct KeyAction
{
    const char* key;      // INI key
    const char* label;    // launcher label
    const char* note;     // launcher description, or nullptr
    const char* defaults; // default keys
};

enum KeyActionIndex : std::size_t
{
    KeyActionA, KeyActionB, KeyActionOne, KeyActionTwo, KeyActionPlus, KeyActionMinus, KeyActionHome,
    KeyActionUp, KeyActionDown, KeyActionLeft, KeyActionRight,
    KeyActionStickUp, KeyActionStickLeft, KeyActionStickDown, KeyActionStickRight,
    KeyActionC, KeyActionZ, KeyActionShakeRemote, KeyActionShakeNunchuk,
    KeyActionCount
};

inline constexpr std::array<KeyAction, KeyActionCount> kKeyActions{{
    {"a", "A", "Pass / Switch Player / Confirm", "Return | Space"},
    {"b", "B", "Shoot / Clear / Back", "Escape | Backspace"},
    {"one", "1", "Pause Menu", "Z"},
    {"two", "2", "Not Used", "X"},
    {"plus", "+ (Plus)", "Page Right", "Tab"},
    {"minus", "\xE2\x88\x92 (Minus)", "Page Left", "-"},
    {"home", "HOME", "Recharged Game Menu", "Home"},
    {"up", "D-pad up", "Deke / Slide Tackle", "Up"},
    {"down", "D-pad down", "Deke / Slide Tackle", "Down"},
    {"left", "D-pad left", "Deke / Slide Tackle", "Left"},
    {"right", "D-pad right", "Deke / Slide Tackle", "Right"},
    {"stick_up", "Nunchuk stick up", "Move Player Up", "W"},
    {"stick_left", "Nunchuk stick left", "Move Player Left", "A"},
    {"stick_down", "Nunchuk stick down", "Move Player Down", "S"},
    {"stick_right", "Nunchuk stick right", "Move Player Right", "D"},
    {"c", "C", "Use Item / Super Ability", "C"},
    {"z", "Z", "Chip Ahead / Lob Pass / Lob Shot", "V"},
    {"shake_remote", "Shake Remote", "Big Hit", "E"},
    {"shake_nunchuk", "Shake Nunchuk", "Switch Items", "Q"},
}};

// Hotkeys of the game window, whoever plays ([hotkeys]): an SDL key name each,
// after the Ctrl+, Shift+ and Alt+ the hotkey is pressed with ("Alt+Return"),
// or "none". No keyboard & mouse action takes a hotkey's key pressed alone.
enum HotkeyIndex : std::size_t
{
    HotkeyScreenshot, HotkeyHud, HotkeyStretch, HotkeyResolutionUp, HotkeyResolutionDown, HotkeyFullscreen,
    HotkeyPanel, HotkeyOptions, HotkeyMusic,
    HotkeyCount
};

inline constexpr std::array<KeyAction, HotkeyCount> kHotkeys{{
    {"screenshot", "Screenshot", "Saved in the screenshots folder.", "P"},
    {"hud", "Show or hide the HUD", "Shows or hides the HUD in a match.", "H"},
    {"stretch", "Stretch the picture",
     "Fills the window (stretched, or the wider view in matches), or keeps the 16:9 or 4:3 shape. For this run.", "F"},
    {"resolution_up", "Higher 3D resolution", "Raises the 3D resolution, for this run.", "PageUp"},
    {"resolution_down", "Lower 3D resolution", "Lowers the 3D resolution, for this run.", "PageDown"},
    {"fullscreen", "Fullscreen or window", "Switches between fullscreen and window mode, for this run.", "Alt+Return"},
    {"panel", "Recharged Game Menu", "Opens the game menu, as HOME does; Escape closes it.", "F1"},
    {"game_options", "Gameplay options", "Opens the Recharged Game Menu on OPTIONS > GAMEPLAY.", "F2"},
    {"own_music", "Own music", "Switches between your own songs and the game's music.", "F3"},
}};
// The value that leaves a hotkey without a key.
inline constexpr const char* kNoHotkey = "none";
} // namespace mscharged
