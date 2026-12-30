#pragma once

#include "bootstrap/gamepad_actions.h"
#include "platform/stick_calibration.h"

#include <SDL3/SDL_gamepad.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace mscharged::platform {
// A gamepad input: an SDL button (0 .. SDL_GAMEPAD_BUTTON_COUNT - 1), a
// trigger (kGamepadTriggerBase + its SDL axis), a stick direction
// (kGamepadStickBase + GamepadStickDirection) or kGamepadNone.
using GamepadInput = int;
inline constexpr GamepadInput kGamepadNone = -1;
inline constexpr GamepadInput kGamepadTriggerBase = 64;
inline constexpr GamepadInput kGamepadStickBase = 80;
// Pushing a stick one way presses a button (issue #14), e.g. the right stick
// for the D-pad: leftstick_up ... rightstick_right in recharged.ini.
enum GamepadStickDirection {
    LeftStickUp, LeftStickDown, LeftStickLeft, LeftStickRight,
    RightStickUp, RightStickDown, RightStickLeft, RightStickRight,
    GamepadStickDirectionCount
};
// Up to three inputs per gamepad action, the used ones first; kGamepadNone =
// unused. Three fit the D-pad directions of a stick as D-pad plus one more
// button (Default's D-pad right: the D-pad, the right stick and the right
// bumper).
inline constexpr std::size_t kGamepadBindingInputs = 3;
using GamepadBinding = std::array<GamepadInput, kGamepadBindingInputs>;
using GamepadBindings = std::array<GamepadBinding, GamepadActionCount>;
inline constexpr GamepadBinding kNoGamepadBinding{kGamepadNone, kGamepadNone, kGamepadNone};
// The number of inputs of a binding, whether it has `input`, `input` taken
// away (the others move up) and `input` added at the end (false when it is
// there already or the binding is full).
std::size_t GamepadBindingSize(const GamepadBinding& binding);
bool GamepadBindingHas(const GamepadBinding& binding, GamepadInput input);
void RemoveGamepadInput(GamepadBinding& binding, GamepadInput input);
bool AddGamepadInput(GamepadBinding& binding, GamepadInput input);

// Settings of one gamepad player.
struct GamepadProfile {
    GamepadBindings bindings{};
    // The sticks of the Nunchuk stick and the pointer.
    GamepadSticks sticks = GamepadSticks::Split;
    // A built-in profile that follows the controller (Default, Classic 1.1):
    // the profile is replaced by `layout` for the controller that connects
    // (GamepadLayoutProfile).
    bool follow_controller = false;
    // Dead zones of both sticks and the triggers' press point, in percent of
    // travel (see gamepad_actions.h).
    int inner_deadzone = kDefaultInnerDeadzone;
    int outer_deadzone = kDefaultOuterDeadzone;
    int trigger_press = kDefaultTriggerPress;
    // The Nunchuk stick plays like a real one (OctagonNunchukStickCounts); the
    // dead zones then shape the pointer stick only.
    bool octagon_stick = false;
    // The controller's gyro moves the pointer instead of the stick, when it
    // has one (issue #14); gyro_speed in percent (see gamepad_actions.h).
    bool gyro_pointer = false;
    int gyro_speed = kDefaultGyroSpeed;
    GamepadLayout layout = GamepadLayout::Default;
};

// Controller families with their own default layout and button names.
enum class GamepadFamily { Xbox, PlayStation, Nintendo, GameCube };
inline constexpr int kGamepadFamilyCount = 4;
GamepadFamily GamepadFamilyOf(SDL_GamepadType type);
// A typical SDL type of the family, for its button names.
SDL_GamepadType GamepadFamilyType(GamepadFamily family);
const char* GamepadFamilyName(GamepadFamily family);
// Profiles are kept per kind: "xbox" (Xbox and PlayStation share button
// positions), "nintendo" or "gamecube". A kind's family for names/defaults.
const char* GamepadProfileKind(GamepadFamily family);
GamepadFamily GamepadFamilyOfKind(std::string_view kind);
// "Xbox and PlayStation", "Nintendo" or "GameCube".
const char* GamepadKindName(std::string_view kind);
// A built-in layout for a family as INI text per action. Every family keeps
// the Wii buttons where that controller's own labels suggest: Nintendo's A
// is its right face button; GameCube lacks buttons for 1, - and HOME.
std::array<std::string, GamepadActionCount> DefaultGamepadInputs(GamepadFamily family,
                                                                 GamepadLayout layout = GamepadLayout::Default);
std::array<std::string, GamepadActionCount> DefaultGamepadInputs(SDL_GamepadType type,
                                                                 GamepadLayout layout = GamepadLayout::Default);

// SDL names ("a", "leftshoulder", "righttrigger") and stick directions
// ("rightstick_up"); unknown names, analog stick axes ("leftx") and
// kGamepadNone give kGamepadNone / an empty string.
GamepadInput ParseGamepadInput(std::string_view name);
std::string GamepadInputName(GamepadInput input);
// "a | start", or "none" for no input. Unknown names are left out.
GamepadBinding ParseGamepadBinding(std::string_view text);
std::string FormatGamepadBinding(const GamepadBinding& binding);
// An action without a usable input keeps its default; "none" leaves it
// without one.
GamepadBindings ParseGamepadBindings(const std::array<std::string, GamepadActionCount>& texts);
GamepadBindings DefaultGamepadBindings();
GamepadBindings DefaultGamepadBindings(GamepadFamily family, GamepadLayout layout = GamepadLayout::Default);
GamepadBindings DefaultGamepadBindings(SDL_GamepadType type, GamepadLayout layout = GamepadLayout::Default);
// The profile a built-in layout plays with on a controller of `family` or `type`.
GamepadProfile GamepadLayoutProfile(GamepadFamily family, GamepadLayout layout);
GamepadProfile GamepadLayoutProfile(SDL_GamepadType type, GamepadLayout layout);
// Half a trigger's travel: the launcher takes a trigger press there.
inline constexpr Sint16 kGamepadTriggerPressed = 16384;
// A trigger counts as pressed past `press` percent of its travel.
bool GamepadInputHeld(SDL_Gamepad* pad, GamepadInput input, int press = kDefaultTriggerPress);
bool GamepadBindingHeld(SDL_Gamepad* pad, const GamepadBinding& binding, int press = kDefaultTriggerPress);
// A stick of `pad` where it is now (SDL axes, y down), as the controller
// reports it.
StickTilt GamepadStickRaw(SDL_Gamepad* pad, bool right);
// What tells this controller from others for its sticks' calibration
// ([stick_calibrationN]): "054c:0ce6:<a hash of its serial number>", or its
// model alone when it has no serial number (`shared`: every controller of
// that model then has the same calibration). A controller in a GameCube
// adapter goes by its port ("057e:0337:port2"), which `gamecube_port` gives
// (0-3, else -1).
struct GamepadCalibrationKey {
    std::string id;
    bool shared = false;
};
GamepadCalibrationKey GamepadCalibrationId(SDL_Gamepad* pad, int gamecube_port);
// The trigger value (0-32767) past which it counts as pressed.
Sint16 GamepadTriggerThreshold(int press);
bool IsGamepadStickDirection(GamepadInput input);
// A stick direction is pressed once the stick leans that way past half its
// travel and stays pressed until it falls back below 40 % (`held`: pressed so
// far). Pushed diagonally, the stick presses two directions.
inline constexpr float kStickDirectionPress = 0.5f, kStickDirectionRelease = 0.4f;
bool GamepadStickDirectionHeld(SDL_Gamepad* pad, GamepadInput input, bool held = false,
                               const StickCalibrations& calibrations = {});

// A stick position (each axis -1..1) after a profile's dead zones, which are
// round: 0 up to the inner dead zone, then rising evenly to length 1 at the
// outer one, in the stick's own direction.
StickTilt ApplyStickDeadzones(float x, float y, int inner, int outer);
// Nunchuk stick counts (after WPAD's centre calibration, y up) that the game
// reads as `tilt` (y up). The game itself drops the first 15 counts of each
// axis and is fully pushed 56 counts further (ClampWiiStick, and KPAD's 15 and
// 71), so a moving axis gets those 15 counts added: the dead zones above are
// then the only ones the player feels.
inline constexpr int kNunchukStickDeadCounts = 15;
inline constexpr int kNunchukStickReachCounts = 56;
std::array<std::int8_t, 2> NunchukStickCounts(StickTilt tilt);
// The counts of a real Nunchuk pushed to `tilt` (y up, length up to 1): the
// pad's round travel is stretched onto the Nunchuk's octagonal gate, whose
// corners in the eight directions reach about kNunchukGateCounts, and nothing
// is added, so the game's own dead zone of 15 counts on each axis and its full
// push at 71 (ClampWiiStick) are the ones the player feels.
inline constexpr int kNunchukGateCounts = 96;
std::array<std::int8_t, 2> OctagonNunchukStickCounts(StickTilt tilt);
// How far the game reads Nunchuk `counts` pushed (ClampWiiStick), 0..1.
float NunchukStickPushed(std::array<std::int8_t, 2> counts);
} // namespace mscharged::platform
