#pragma once

#include "bootstrap/gamepad_slots.h"
#include "platform/gamepad_bindings.h"
#include "platform/key_bindings.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct SDL_Window;

namespace mscharged::platform {
// The caller must supply the rectangle of a successful native Present in
// SDL window coordinates. A desired resize or EFB size is not a projection.
struct DesktopDpdProjection {
    std::uint64_t presented_revision{};
    float left{}, top{}, width{}, height{};
};
using DesktopDpdProjectionQuery = bool (*)(void*, SDL_Window*, DesktopDpdProjection*);

struct DesktopWpadSettings {
    bool keyboard = false;
    bool gamepads = false;
    bool mouse = false;
    DesktopDpdProjectionQuery pointer_projection = nullptr;
    void* pointer_projection_context = nullptr;
    // Attach a virtual Nunchuk to the keyboard remote: W/A/S/D move its stick
    // and C/V press C/Z. Requires the keyboard profile.
    bool nunchuk = false;
    // Lend the mouse camera to physical Wii Remotes, which SDL reports without
    // IR data, so they can point at original menus. Requires the mouse profile.
    bool share_mouse_with_remotes = false;
    // WPAD channel (player - 1) of the keyboard & mouse remote; -1 takes the
    // lowest free channel.
    int keyboard_channel = -1;
    // Keys of each keyboard action ([keyboard] in recharged.ini).
    KeyBindings keys = DefaultKeyBindings();
    // Standard gamepads (Xbox, PlayStation, Switch Pro...) as a Wii Remote
    // with Nunchuk: the n-th connected pad plays on WPAD channel
    // gamepad_channels[n]; -1 leaves that pad out. Requires `gamepads` and,
    // for the right-stick pointer, `pointer_projection`. Without
    // `gamepad_players` every pad takes the lowest free channel, buttons only.
    bool gamepad_players = false;
    std::array<int, kNumberedGamepads> gamepad_channels{-1, -1, -1, -1};
    // With `gamepad_players`: the controller in port n of a GameCube adapter
    // in Wii U mode plays on WPAD channel gamecube_channels[n]. -1: it is
    // listed (DesktopGamepads) but plays only once chosen (SetDesktopPlayers),
    // also with `free_gamepads`: an adapter often stays plugged in (#243).
    std::array<int, kGameCubePorts> gamecube_channels{-1, -1, -1, -1};
    // Buttons and sticks of each gamepad, by slot (gamepad_slots.h): its
    // profile, controls.gamepadN_profile or gamecubeN_profile. With
    // gyro_pointer a pad that has a gyro points with it instead of the stick.
    std::array<GamepadProfile, kGamepadSlots> gamepad_profiles = DefaultProfiles();
    static std::array<GamepadProfile, kGamepadSlots> DefaultProfiles() {
        std::array<GamepadProfile, kGamepadSlots> profiles;
        profiles.fill(GamepadProfile{DefaultGamepadBindings()});
        return profiles;
    }
    // controls.mouse_pointer: with keyboard & mouse not playing, the mouse
    // also points and presses A/B for the controller on this WPAD channel
    // while it is in use (moving or a button held, then 3 s). -1: off.
    // Requires `mouse` without `keyboard`.
    int mouse_player_channel = -1;
    // controls.mouse_pointer while keyboard & mouse stand in: once the
    // controller joins on keyboard_channel and they stop playing, the mouse
    // points for that player (mouse_player_channel). -1: it does not.
    int mouse_after_stand_in = -1;
    // The game's KPAD calibrates the pointer for the sensor-bar position (the
    // USA build); the European build's KPAD does not, so the mouse and
    // gamepad pointers aim with its centre (see KpadPointerCentre).
    bool kpad_sensor_height = true;
    // controls.rumble_strength: how strongly a gamepad's motors run when the
    // game rumbles (0-100 %). Wii Remotes have an on/off motor.
    int rumble_strength = 100;
    // controls.pointer_speed: how fast a gamepad's stick moves the pointer
    // (percent, gamepad_actions.h).
    int pointer_speed = kDefaultPointerSpeed;
    // [stick_calibrationN]: the controllers with calibrated sticks (#284).
    std::vector<ControllerCalibration> stick_calibrations;
    // Keyboard & mouse only stand in on keyboard_channel because no controller
    // of the lineup was there at start: the gamepad that joins on that channel
    // takes it over (a Wii Remote: EndDesktopKeyboardStandIn), and keyboard &
    // mouse stop playing.
    bool keyboard_stands_in = false;
    // While keyboard_stands_in: the player keyboard & mouse played as before
    // they moved to keyboard_channel (StartDesktopKeyboardStandIn with
    // `move`); they go back to it when the controller joins. -1: they did not
    // play before.
    int keyboard_home_channel = -1;
    // With gamepad_players: a pad beyond the lineup's (gamepad_channels -1)
    // plays as the lowest free player, as a controller does on a Wii; not
    // one in a GameCube adapter (gamecube_channels).
    bool free_gamepads = false;
};

// Native desktop buttons are carried by explicit SDL virtual core-Wii devices.
// The existing native WPAD and whole original KPAD/game pads consume their raw
// reports. This profile supplies digital buttons and neutral gravity only;
// gamepad analog/Nunchuk, Classic and motion remain separate prerequisites.
// The opt-in keyboard Nunchuk reports a digital stick (full deflection on a
// circular gate), C/Z and a level Nunchuk's gravity through native WPAD's
// extension sequence; original KPAD and game pads keep every stick decision.
// Opt-in mouse supplies an upright virtual raw IR camera only with an actual
// successful-Present projection. Physical remote IR is still unqualified.
// Focus policy: buttons and camera objects are reported only while the window
// has input focus. Focus loss, hide or minimize reports released buttons and no
// camera objects through the same raw path; a key pressed without focus stays
// released until pressed again. Mouse leave releases mouse buttons and hides
// the camera until a new in-window position arrives. KPAD keeps every edge,
// repeat and invalid-pointer decision. Actual keyboard/mouse removal retires
// only that SDL instance's latched keys/buttons; a retained pointer position is
// invalidated when its producing mouse leaves. Other live instances keep their
// contributions and the virtual core-Wii device remains connected.
void InitializeDesktopWpad(SDL_Window* window, DesktopWpadSettings settings);
void ServiceDesktopWpad();
void ShutdownDesktopWpad();
// The WPAD channel (player - 1) the keyboard & mouse remote plays on, or -1.
int DesktopKeyboardWpadChannel();
// Whether the mouse points in the game: for the keyboard & mouse player, or
// (controls.mouse_pointer) for player 1's controller.
bool DesktopMousePoints();
// controls.rumble_strength changed while the game runs (owner thread): the
// gamepads' next rumble runs at `percent`.
void SetDesktopRumbleStrength(int percent);
// controls.pointer_speed changed while the game runs (owner thread): the
// gamepads' sticks move the pointer at `percent` from now on.
void SetDesktopPointerSpeed(int percent);
// The keys changed while the game runs (the game's KEYS page; owner thread):
// the keyboard & mouse actions take `keys` from the next report.
void SetDesktopKeys(const KeyBindings& keys);
// The players changed while the game runs (the game's PLAYERS page; owner
// thread): the player fields of `players` (keyboard, mouse, nunchuk,
// share_mouse_with_remotes, keyboard_channel, mouse_player_channel, mouse_after_stand_in,
// gamepad_players, gamepad_channels, gamecube_channels, keyboard_stands_in,
// free_gamepads) take effect. Keyboard & mouse start or stop playing or take their new player;
// each open gamepad takes its new player, and one without a player sits out
// (its controller stays open, WPAD sees it leave) until it is chosen again
// or connects again. WPAD moves the devices whose player changed
// (SetNativeWpadFixedChannel).
void SetDesktopPlayers(const DesktopWpadSettings& players);
// controls.mouse_pointer changed while the game runs (owner thread): the
// mouse points for the controller on `channel` (-1: for none) while keyboard
// & mouse do not play; while they stand in, once they stop. Nothing changes
// while they play.
void SetDesktopMousePlayer(int channel);
// Keyboard & mouse play beside player 1's controller (owner thread): while
// `lend`, the mouse points and clicks for player 1 as SetDesktopMousePlayer's
// does, and keyboard & mouse keep only their keys. It changes hands once the
// mouse buttons have been up for half a second, so a click never ends (nor a
// double click goes on) as another player's. Without keyboard & mouse, or with
// them as player 1, it has no effect.
void LendDesktopMouse(bool lend);
// The WPAD channel whose hand the mouse moves; -1: none.
int DesktopMouseChannel();
// The open gamepads by slot (gamepad_slots.h; owner thread): a pad that sits
// out is connected with channel -1; a free pad plays on the channel WPAD gave
// it.
struct DesktopGamepad {
    bool connected = false;
    std::string name;
    int channel = -1;
    int type = 0;      // its SDL_GamepadType
    bool gyro = false; // it has a gyro
    int battery = -1;  // percent, on battery (a wired pad, or none known: -1)
    // Its sticks' calibration goes by this (GamepadCalibrationId).
    GamepadCalibrationKey calibration;
};
std::array<DesktopGamepad, kGamepadSlots> DesktopGamepads();
// The port (0-3) of a GameCube adapter controller that plays for nobody and
// had a button pressed, once for each time it connects or stops playing: its
// player may not know yet that it has to be chosen (owner thread).
std::optional<int> TakeDesktopIdleGameCubePress();
// GameCube controller adapters in PC mode (0079:1843/1844/1846) cannot tell
// which ports have a controller in them, so SDL lists a gamepad for all four.
// Such a port is a controller only once a button is pressed on it (#223).
bool GamepadPortMayBeEmpty(std::uint16_t vendor, std::uint16_t product);
// The game's GAMEPAD page of gamepad `slot` shows and tests its sticks and
// triggers (-1: none; owner thread): until then they press, steer and point
// nothing (neither the buttons bound to them, nor the Nunchuk stick or the
// stick pointer); its other buttons and its gyro play on.
void SetDesktopGamepadTest(int slot);
// Gamepad `slot`'s sticks and triggers as SDL reads them now, without the
// sticks' calibration (SDL_GamepadAxis order: left x, left y, right x, right
// y, left trigger, right trigger), for the game's GAMEPAD page; none while it
// is not connected (owner thread).
std::optional<std::array<Sint16, 6>> DesktopGamepadAxes(int slot);
// Every position of the tested gamepad's sticks (SetDesktopGamepadTest; left,
// right; as the controller reports them) since the last call, oldest first: up
// to 200 a second, whatever the frame rate, so that a stick rolled round its
// edge leaves no gaps (STICK CALIBRATION).
std::vector<std::array<StickTilt, 2>> TakeDesktopStickPath();
// The calibrated sticks ([stick_calibrationN]) changed while the game runs
// (the game's STICK CALIBRATION page; owner thread): at once.
void SetDesktopStickCalibrations(std::vector<ControllerCalibration> calibrations);
// The gamepads' profiles changed while the game runs (the game's GAMEPAD
// pages; owner thread): each open pad plays with its new one at once (a
// built-in one in its controller's layout), and its gyro starts or stops
// pointing.
void SetDesktopGamepadProfiles(const std::array<GamepadProfile, kGamepadSlots>& profiles);
// The game's BUTTONS pages wait for a press on gamepad `slot` (0-7; -1 stops
// waiting). From then until all its inputs are up after the press, that pad
// reports nothing: neither the game nor the menus see it. Its first button,
// trigger past half its travel or stick pushed one way past half its travel
// that was not already held when the wait began (or let go since) is kept for
// TakeDesktopGamepadCapture, and the wait ends. Nothing while the window has no
// focus; a pad that disconnects ends the wait.
void SetDesktopGamepadCapture(int slot);
// The gamepad the wait is for (-1: none, or it got its press).
int DesktopGamepadCaptureSlot();
// The press the wait got, once.
std::optional<GamepadInput> TakeDesktopGamepadCapture();
// The WPAD channel keyboard & mouse stand in on (keyboard_stands_in), or -1.
int DesktopKeyboardStandInChannel();
// The controller keyboard & mouse stood in for connected (`device`, for the
// log): keyboard & mouse stop playing and leave it their channel.
void EndDesktopKeyboardStandIn(const char* device);
// Player `channel`'s controller left and nobody took its place: keyboard &
// mouse (as `profile` has them: keys, mouse, Nunchuk) stand in on that
// channel, as at start, until a controller of that player joins on it (a
// mouse that pointed for a controller points for it again then). Keyboard &
// mouse that play as another player already move to `channel` with `move`
// (with their own settings; back to their player when that controller
// joins). False when they play already and do not move (owner thread).
bool StartDesktopKeyboardStandIn(int channel, const DesktopWpadSettings& profile, bool move = false);
} // namespace mscharged::platform
