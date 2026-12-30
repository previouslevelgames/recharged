#pragma once

#include "platform/desktop_dpd.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace mscharged::platform {

// Supply host system preferences before original KPADInit requests WPADInit.
// These are the Wii sensor-bar (0=bottom, 1=top) and sensitivity (1..5) values.
struct WpadSDLSettings {
    std::uint8_t sensor_bar_position;
    std::uint8_t dpd_sensitivity;
    // Selected host profiles may defer physical remotes while retaining their
    // existing default discovery policy for all other callers.
    bool physical_wii_remotes = true;
    // Staged native system preference read by original Options. Keyboard and
    // mouse profiles disable the unavailable physical motor by default.
    bool motor_enabled = true;
    // Staged BT.SPKV preference. The original SC getter uses 89 when the
    // record is absent; WPAD clamps this byte to 127 at initialization.
    // Only Wii Remotes of the native HID driver have a speaker
    // (WiimoteHidSettings::speaker).
    std::uint8_t speaker_volume = 89;
    // Wii Remotes play the game's speaker sounds (controls.speaker_volume
    // above 0).
    bool remote_speaker = false;
    // The running game's WPAD byte for speaker register 0xa20001
    // (WiimoteHidSettings::speaker_reg01).
    std::uint8_t remote_speaker_reg01 = 0x08;
    // The Nunchuk's stick points instead of the sensor bar
    // (WiimoteHidSettings::nunchuk_pointer).
    bool nunchuk_pointer = false;
    // Continuous scanning for the players' Wii Remotes over Bluetooth
    // (WiimoteHidSettings::bluetooth_search).
    bool bluetooth_search = false;
};
void ConfigureWpadSDL(WpadSDLSettings settings);
// The Wii Remote HID driver sent a speaker command WiimoteHidControlSpeaker
// queued for this joystick (in order). The caller's callback follows on the
// next service, as original WPAD completes its command queue.
void CompleteNativeWpadSpeaker(std::uint32_t joystick_id, bool ok);

// Call from the SDL owner while servicing host events. Bare Wii Remote and
// explicitly registered desktop virtual-device reports use this raw provider.
// Original connect/sampling callbacks run on this owner through the shared IRQ
// boundary. No callbacks are executed by an SDL watcher or device worker.
void ServiceWpadSDL();
// WPAD channel (player - 1) of an SDL joystick, or -1 while it has none.
int GetNativeWpadChannel(std::uint32_t joystick_id);
// Whether original WPAD has the camera (DPD) of that joystick's channel enabled.
bool GetNativeWpadCameraEnabled(std::uint32_t joystick_id);
// Whether the game itself wants that joystick's channel to point now: in menus
// and in the goalie's Mega Strike save. The camera alone does not tell: the KPAD
// of the American, European and Japanese games switches it on again right after
// the game switched it off, so it runs through their matches.
bool GetNativeWpadPointerWanted(std::uint32_t joystick_id);
// Player assignment for native providers (controls.player1-4). A joystick
// with a fixed channel connects only to that WPAD channel (player - 1) and
// waits while it is busy; -1 removes the assignment. Joysticks without one
// take the lowest free channel outside the reserved mask. A connected
// joystick whose place changes (its fixed channel, or its channel becoming
// reserved) leaves its channel at the next service and connects again where
// it belongs: the game sees a disconnect and a connect, as on a Wii.
void SetNativeWpadFixedChannel(std::uint32_t joystick_id, int channel);
void SetNativeWpadReservedChannels(std::uint32_t mask);
// Players a joystick without a fixed channel could still take: channels that
// are neither played on, reserved nor fixed for a waiting joystick, minus the
// joysticks already waiting for one. A controller outside the lineup joins
// only while this is above 0, so a fifth one never becomes a device.
int NativeWpadFreePlayers();
std::size_t WpadSDLConnectedChannels();
// The game's WPAD runs and no controller is connected on `channel` (player - 1).
bool WpadSDLChannelEmpty(int channel);

// Lend the desktop mouse camera to connected remotes without their own camera
// source: SDL reports physical Wii Remotes without IR data. nullptr withdraws
// it. Call from the SDL owner; original DPD enable/disable still applies.
void SetNativeWpadSharedPointer(const NativeDpdObservation* observation);
// The desktop mouse alongside a controller (controls.mouse_pointer): on WPAD
// channel `channel` its camera observation replaces the controller's while
// `observation` is non-null, and the mouse buttons add A and B. -1 ends it.
// Call from the SDL owner; original DPD enable/disable still applies.
void SetNativeWpadMousePlayer(int channel, const NativeDpdObservation* observation, bool a, bool b);
// Whether the controller on `channel` points by itself now: its own camera (not
// the mouse's) sees the sensor bar, as a gamepad's stick pointer always does.
bool NativeWpadCameraSees(int channel);
// A host card (an incoming challenge) asks the player something: while held,
// the game sees no buttons and a centred Nunchuk stick from every player, and
// their new A and B presses (also the mouse buttons of the mouse player) go
// to the card. Released, a player's buttons reach the game again once all of
// them are up. On the game's thread, between frames.
void SetNativeWpadHold(bool hold);
struct NativeWpadHeldPresses
{
    int a = 0, b = 0;
};
// The A and B presses since the last call, while held (not while the host
// panel holds too).
NativeWpadHeldPresses TakeNativeWpadHeldPresses();

// A replay plays (a file or a Watch link): this computer only watches, so
// the game sees every player stand still as under a card's hold (no buttons,
// a centred stick, no shake) and point nowhere; nothing a player does reaches
// the match (no skipped cutscene, no pause), and PressNativeWpadButton
// presses nothing. Cards still read their presses. For the whole run: set
// before the game reads its first report.
void SetNativeWpadWatchHold(bool hold);
// Whether a card, the panel or a replay holds the players' input now.
bool NativeWpadHeld();

// The host panel (src/runtime/menu_input.h), on the game's thread between
// frames. Taken, HOME never reaches the game: its presses are the panel's.
void SetNativeWpadHomeTaken(bool taken);
// The channels (bit n: WPAD channel n) that pressed HOME since the last call.
std::uint32_t TakeNativeWpadHomePresses();
// The channels that pressed the game's pause (WPAD 1) since the last call,
// while the host held nothing; the game sees those presses too.
std::uint32_t TakeNativeWpadPausePresses();
// The channels whose controller had a button pressed since the last call
// (its own buttons: not the mouse's A and B, nor those it held when it
// connected), also under a hold.
std::uint32_t TakeNativeWpadButtonPresses();
// While the panel holds, the game sees every player stand still (no buttons,
// a centred stick, and the pointer and motion of their last report before the
// hold, also while a card holds) and the panel reads their buttons; released,
// a player's buttons reach the game again once all of them are up.
void SetNativeWpadPanelHold(bool hold);
struct NativeWpadPanelButtons
{
    // Each channel's WPAD_BUTTON_* bits held, without the mouse's A and B and
    // without the buttons already down when the panel opened (until released).
    std::array<std::uint16_t, 4> down{};
    // The bits pressed since the last call, so a short tap is not missed.
    std::array<std::uint16_t, 4> pressed{};
    // Each channel's Nunchuk stick (about +-100 at full tilt).
    std::array<std::int8_t, 4> stick_x{}, stick_y{};
    // What each channel's own camera sees now (a Wii Remote's, a gamepad's
    // pointer stick or gyro), for a hand of the panel's own: the game keeps
    // seeing the pointer of before the hold. Bit n of `cameras`: channel n
    // has one (the mouse's camera, lent to remotes or alongside a
    // controller, is not one).
    std::array<NativeDpdObservation, 4> camera{};
    std::uint32_t cameras = 0;
    // The Wii's sensor-bar position (0 below, 1 above the screen).
    std::uint8_t sensor_bar_position = 0;
};
NativeWpadPanelButtons TakeNativeWpadPanelButtons();
// While the panel holds: the game's own `button` (WPAD_BUTTON_*) pressed alone
// on `channel` (-1: the lowest connected one) for about 100 ms, such as its
// pause in an offline match. The channel pressed, or -1 for none.
int PressNativeWpadButton(int channel, std::uint16_t button);
// The menus' CONTROLS page (owner thread), as the HOME Menu's Wii Remote
// settings change them: rumble on or off (WPADEnableMotor) and the speakers'
// volume (WPADSetSpeakerVolume, 0-127).
void SetNativeWpadMotorEnabled(bool enabled);
void SetNativeWpadSpeakerVolume(std::uint8_t volume);

} // namespace mscharged::platform
