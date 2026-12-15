#pragma once

#include "bootstrap/gamepad_slots.h"

#include <array>
#include <cstddef>

namespace mscharged
{
// Actions of a standard gamepad playing as a Wii Remote with Nunchuk. Each
// gamepad profile ([gamepad_profileN] in recharged.ini) gives every action
// one to three inputs, written as SDL gamepad names separated by " | ":
// buttons (a, b, x, y = south, east, west, north; start, back, guide,
// leftshoulder, leftstick, dpup, ...) or the triggers lefttrigger/righttrigger.
// The Nunchuk stick and the pointer are the analog sticks (see GamepadSticks);
// with gyro_pointer the controller's gyro points instead (issue #14).
struct GamepadAction
{
    const char* key;      // INI key
    const char* label;    // launcher label
    const char* note;     // launcher description, or nullptr
    const char* defaults; // default inputs
    const char* classic;  // inputs of the built-in Classic 1.1 profile
};

// The first eleven follow the Wii Remote button order of KeyActionIndex. The
// last one is no Wii input: it centres the gyro pointer.
//
// The defaults are the layout of the Classic Controller mod for the Wii game,
// by the controller's labels: the right stick and the right bumper (a deke
// in a match) press the D-pad, the right trigger presses B too, Start and
// Back press 1, and + and - (which switch stadiums) as well, as they do
// nothing in a match; 2 is unused. The left stick moves both the Nunchuk stick
// and the pointer (GamepadLayoutSticks).
enum GamepadActionIndex : std::size_t
{
    GamepadActionA, GamepadActionB, GamepadActionOne, GamepadActionTwo, GamepadActionPlus, GamepadActionMinus,
    GamepadActionHome, GamepadActionUp, GamepadActionDown, GamepadActionLeft, GamepadActionRight,
    GamepadActionC, GamepadActionZ, GamepadActionShakeRemote, GamepadActionShakeNunchuk,
    GamepadActionRecenterPointer,
    GamepadActionCount
};

inline constexpr std::array<GamepadAction, GamepadActionCount> kGamepadActions{{
    {"a", "A", "Pass / Switch Player / Confirm", "a", "a"},
    {"b", "B", "Shoot / Clear / Back", "b | righttrigger", "b"},
    {"one", "1", "Pause Menu", "start | back", "x"},
    {"two", "2", "Not Used", "none", "y"},
    {"plus", "+ (Plus)", "Page Right", "start", "start"},
    {"minus", "\xE2\x88\x92 (Minus)", "Page Left", "back", "back"},
    {"home", "HOME", "Recharged Game Menu", "guide", "guide"},
    {"up", "D-pad up", "Deke / Slide Tackle", "dpup | rightstick_up", "dpup"},
    {"down", "D-pad down", "Deke / Slide Tackle", "dpdown | rightstick_down", "dpdown"},
    {"left", "D-pad left", "Deke / Slide Tackle", "dpleft | rightstick_left", "dpleft"},
    {"right", "D-pad right", "Deke / Slide Tackle", "dpright | rightstick_right | rightshoulder", "dpright"},
    {"c", "C", "Use Item / Super Ability", "x", "leftshoulder"},
    {"z", "Z", "Chip Ahead / Lob Pass / Lob Shot", "lefttrigger", "lefttrigger"},
    {"shake_remote", "Shake Wii Remote", "Big Hit", "y", "righttrigger"},
    {"shake_nunchuk", "Shake Nunchuk", "Switch Items", "leftshoulder", "rightshoulder"},
    {"recenter_pointer", "Recenter pointer", "Back to the middle", "rightstick", "rightstick"},
}};

// Which sticks move the Nunchuk stick and the pointer (sticks = in a gamepad
// profile): split (the left stick moves the Nunchuk stick, the right one
// points), swapped, or shared: the left stick does both, as the Classic
// Controller mod for the Wii game does, and the right stick is free, for the
// D-pad. The gyro pointer, when on, leaves the stick to the Nunchuk.
enum class GamepadSticks { Split, Swapped, Shared };
inline constexpr std::array<const char*, 3> kGamepadSticksNames{"split", "swapped", "shared"};

// Layouts of the built-in profiles that follow the connected controller's
// family (platform::DefaultGamepadInputs): Default, and Classic, the Default
// of versions up to 1.1.5. Their sticks:
enum class GamepadLayout { Default, Classic };
constexpr GamepadSticks GamepadLayoutSticks(GamepadLayout layout)
{
    return layout == GamepadLayout::Default ? GamepadSticks::Shared : GamepadSticks::Split;
}

// Stick dead zones and trigger press point of a gamepad profile, in percent
// of travel (issue #62). Inside the inner dead zone the stick rests; from the
// outer one on it is pushed all the way. The defaults are a real Nunchuk's on
// the Wii: the game drops its first 15 counts and is fully pushed at 71 of the
// stick's 100. A trigger presses its button past the press point.
inline constexpr int kDefaultInnerDeadzone = 15, kMinInnerDeadzone = 0, kMaxInnerDeadzone = 30;
inline constexpr int kDefaultOuterDeadzone = 71, kMinOuterDeadzone = 70, kMaxOuterDeadzone = 100;
inline constexpr int kDefaultTriggerPress = 50, kMinTriggerPress = 10, kMaxTriggerPress = 90;
// Stick pointer speed in percent: at 100 % a stick pushed all the way moves the
// pointer across the picture in 0.8 s. A perfect Mega Strike's balls come every
// 0.44 s, up to two thirds of the picture apart. The Switch build has only the
// stick to aim with (no gyro, no mouse), so there it starts twice as fast
// (issue #244).
#if defined(__SWITCH__)
inline constexpr int kDefaultPointerSpeed = 200;
#else
inline constexpr int kDefaultPointerSpeed = 100;
#endif
inline constexpr int kMinPointerSpeed = 25, kMaxPointerSpeed = 300;
// Gyro pointer speed in percent: at 100 % turning the controller about 25
// degrees moves the pointer across the picture (see platform/gyro_pointer.h).
inline constexpr int kDefaultGyroSpeed = 100, kMinGyroSpeed = 25, kMaxGyroSpeed = 300;

// Named gamepad profiles kept in recharged.ini, beside the built-in ones,
// which are never stored, changed or deleted: "Default" (the defaults above),
// "Classic 1.1" and those of builtin_pad_profiles.h.
inline constexpr std::size_t kMaxGamepadProfiles = 16;
inline constexpr const char* kDefaultGamepadProfile = "Default";
inline constexpr const char* kClassicGamepadProfile = "Classic 1.1";
inline constexpr std::size_t kMaxGamepadProfileName = 32;
} // namespace mscharged
