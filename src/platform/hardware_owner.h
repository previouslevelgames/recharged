#pragma once

#include "platform/wpad_sdl.h"
#include "platform/desktop_wpad.h"
#include "platform/start_players.h"
#include "platform/stm_device.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct SDL_Window;

namespace mscharged::platform {

// Optional host-window lifecycle, installed before the first event pump. It
// observes queued/watch close events without consuming or changing them and
// coalesces one close intent for this exact window lifetime. No source callback
// or physical/reset input is deferred. Initialization that never completes
// still needs a separate host-abort policy.
struct NativeHardwareWindowCloseStatus {
    bool retaining{}, armed{}, requested{}, submitted{};
    std::uint32_t window_id{}, event_type{};
    std::uint64_t event_timestamp{}, stm_generation{};
};
void RetainNativeHardwareWindowClose(SDL_Window* window);
// Call on the inactive owning thread after the matching STM power-removal
// policy is genuinely configured; this function never services/delivers it.
void ArmNativeHardwareWindowClose();
NativeHardwareWindowCloseStatus GetNativeHardwareWindowCloseStatus();

// Compose input with an existing SDK hardware owner. The exact STM input is
// borrowed from that owner's initialized device and is never retired here.
// These functions do not register/replace any SDK hardware endpoint.
// Who plays (controls.player1-4, start_players.h): keyboard & mouse, a Wii
// Remote (by id, wiimote_ids.h: a DolphinBar slot or a Bluetooth address), a
// gamepad (gamepad_slots.h) or off. The connected controllers close up from
// player 1; the others keep the next players and join when they connect, with
// keyboard & mouse standing in as player 1 while nobody is there.
struct NativePlayers {
    bool fixed = false; // false: remotes, then keyboard & mouse, as they connect
    std::array<std::string, 4> lineup{"keyboard", "off", "off", "off"};
    // A Wii Remote or gamepad outside the lineup that connects takes the
    // lowest free player, as on a Wii. A controller in a GameCube adapter in
    // Wii U mode does not: it plays once it is chosen for a player (#243).
    bool free_join = false;
    // controls.mouse_pointer: the mouse also points for player 1 when that
    // player is a Wii Remote or gamepad and keyboard & mouse do not play
    // (start_players.h, MousePointerChannel) or have no use for it now
    // (SetNativeMouseHand).
    bool mouse_with_controller = false;
};
void InitializeNativeHardwareInput(SDL_Window* window, WpadSDLSettings settings,
    StmInput borrowed_stm, DesktopWpadSettings desktop = {}, NativePlayers players = {});
void ServiceNativeHardwareInput();

// The game's PLAYERS page (owner thread, between frames). A controller it can
// offer: keyboard & mouse, each connected Wii Remote and gamepad, and the
// lineup's controllers that are not connected.
struct NativePlayerDevice {
    std::string id;   // lineup id: "keyboard", a Wii Remote id, a gamepad's (gamepad_slots.h)
    std::string name; // a gamepad's name
    bool connected = false;
    bool plus = false, nunchuk = false; // a Wii Remote's
    int battery = -1;                   // percent (a Wii Remote's, a wireless gamepad's); -1: none
};
struct NativePlayersNow {
    // The players can change now: the lineup is fixed and free joining is on
    // (not in a watcher, nor in the second of two test instances).
    bool live = false;
    // Each player's controller (by WPAD channel), also one that joined
    // freely; "off": nobody.
    std::array<std::string, 4> players{"off", "off", "off", "off"};
    // That controller is not connected: it joins as that player when it
    // connects. Meanwhile keyboard & mouse may stand in as player 1.
    std::array<bool, 4> waiting{};
    bool keyboard_stands_in = false;
    std::vector<NativePlayerDevice> devices;
};
NativePlayersNow GetNativePlayers();
// The players become `lineup` (as controls.player1-4) by the rule the game
// started with (start_players.h): the connected controllers close up from
// player 1, the others join when they connect. Connected controllers not in
// it stop playing until they connect again. False while not live.
bool SetNativePlayers(const std::array<std::string, 4>& lineup);
// The keyboard & mouse keys become `keys` (the game's KEYS page), at once.
// False before the input started or off its thread.
bool SetNativeKeys(const KeyBindings& keys);
// The gamepads' profiles become `profiles` (the game's GAMEPAD pages), at once.
bool SetNativeGamepadProfiles(const std::array<GamepadProfile, kGamepadSlots>& profiles);
// The calibrated sticks become `calibrations` (the game's STICK CALIBRATION
// page), at once.
bool SetNativeStickCalibrations(const std::vector<ControllerCalibration>& calibrations);
// controls.mouse_pointer changed (the game's CONTROLS page): the mouse also
// points for player 1's controller at once, or stops. False before the input
// started, off its thread, or without a lineup.
bool SetNativeMousePointer(bool on);
// Whose hand the mouse moves while keyboard & mouse play beside player 1's
// controller and controls.mouse_pointer is on (owner thread): the host tells
// what the game shows (match, match_menu, choosing_sides, sides, waiting; the
// rest is filled in here) after each game frame, and MouseMovesPlayer1
// (start_players.h) decides. NativeMouseHandOpen: whether that is the case now.
bool NativeMouseHandOpen();
void SetNativeMouseHand(MouseHand hand);
// Whether a match is played now (not the title screen's demo; owner thread).
// When player 1's controller leaves, keyboard & mouse that play as another
// player stand in as player 1 only outside a match.
void SetNativeMatchRunning(bool running);
void ShutdownNativeHardwareInput();

// After native SDL/SDK host setup, before loading the original source module.
// The original source still initializes KPAD/pads and registers STM callbacks.
void InitializeNativeHardwareOwner(SDL_Window* window, WpadSDLSettings settings);

// Retire the SDK hook and borrowed hardware callbacks before source storage,
// SDK arenas or the window are released. This does not destroy game managers.
void ShutdownNativeHardwareOwner();

} // namespace mscharged::platform
