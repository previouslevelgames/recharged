#pragma once

#include "bootstrap/key_actions.h"

#include <cstdint>
#include <optional>

struct SDL_Window;

namespace mscharged::platform
{
struct Hotkeys;

// The game window's hotkeys ([hotkeys]; issues #58, #77, #91): each a key,
// pressed with exactly the Ctrl, Shift and Alt it names. An SDL event filter,
// which runs before every event watch, takes a hotkey's press in the window
// out of the event stream, with its key's repeats and release, so the game
// never sees it: the keyboard player's Return stays A while Alt+Return
// switches to fullscreen.
void InitializeHotkeys(SDL_Window* window);
void ShutdownHotkeys();
// The [hotkeys] keys; the defaults until set.
void SetHotkeys(const Hotkeys& hotkeys);
// Whether F11 alone switches fullscreen too, whatever the fullscreen hotkey is
// (F11Free); a hotkey set to F11 keeps it. Off until set.
void SetFullscreenF11(bool on);
// What `hotkey` does, called where its press is taken out (in SDL's event
// processing, on the window's thread); null leaves it doing nothing. The
// fullscreen hotkey is ServiceFullscreenHotkey's.
void SetHotkeyAction(HotkeyIndex hotkey, void (*action)());
// While a text field of the host panel has the keyboard, only the panel and
// fullscreen hotkeys act; the other hotkeys' keys type (a P types a P).
void SetHotkeysTyping(bool typing);
// While the Recharged Game Menu is open, its keys are the menu's (F there
// searches, not stretches): only the menu's own, fullscreen and screenshot
// hotkeys act.
void SetHotkeysInMenu(bool in_menu);
// The game's KEYS page waits for a key (on the window's thread): while
// `waiting`, the next key pressed in the window (not a repeat), or a press of
// the middle or a side mouse button, is kept for TakeKeyCapture and taken out
// of the event stream with its release, so neither the game nor the pages see
// it; a left or right click stops the wait (also taken out). Hotkeys don't act
// while it waits: their keys are kept like any other. False forgets the wait.
// For the HOTKEYS page (`hotkey`) the Ctrl, Shift, Alt, Windows and Command
// keys are taken out without ending the wait: the key pressed with them is
// kept, they come in its modifiers; any mouse button stops it.
void SetKeyCapture(bool waiting, bool hotkey = false);
// A key the wait got: the key or mouse button (a KeyInput,
// platform/key_bindings.h), kKeyNone for a click that stopped it; and the
// modifiers held with it (SDL_Keymod).
struct CapturedKey
{
    int input = 0;
    std::uint16_t mod = 0;
};
// What the wait got, once: nothing while it still waits or nothing waits.
std::optional<CapturedKey> TakeKeyCapture();
// The host's buttons over the game that the mouse clicks: a watched match's in
// its bottom-right corner (OPTIONS and a replay's speeds, runtime/watch_bar.h:
// over everything else, so they come first); the status cards'
// (CANCEL, LEAVE, TAKE IT, SHOW: up to three cards), and WATCH AGAIN and EXIT
// under a watched match's last results. (On the main menu its player's hand
// and A press the status cards' too, and the buttons at its left edge take
// only them, as the game's buttons do.)
enum HostClickArea
{
    HostClickWatch,
    HostClickWatchLast = HostClickWatch + 4,
    HostClickStatus,
    HostClickStatusLast = HostClickStatus + 2,
    HostClickAgain,
    HostClickExit,
    HostClickAreaCount
};
// A button of the host's over the game: a left click in its area (window
// coordinates) is taken out of the event stream, press and release, so the
// game never sees it, and its release there calls `action` (in SDL's event
// processing, on the window's thread). An empty area or a null action: none.
void SetHotkeyClickArea(HostClickArea which, float left, float top, float right, float bottom, void (*action)());
#if defined(MSCHARGED_AUTOPILOT)
// Test builds' autopilot (src/platform/autopilot.cpp): what C, P and U held
// together in the window do, called where the chord's last key comes down;
// null (the default) leaves the three keys as they are. With an action, a
// lone press of one of them reaches the game a moment late and a hotkey on
// one acts on its release, so the chord never presses or does what they do.
void SetAutopilotChord(void (*action)());
#endif

enum class FullscreenSwitch
{
    None,       // no press since the last call
    Fullscreen, // the window went fullscreen
    Windowed,   // the window left fullscreen
    Failed,     // SDL refused; SDL_GetError() says why
};
// On the window's thread, after its events were pumped: carries out a press
// of the fullscreen hotkey (fullscreen or a window, for this run).
FullscreenSwitch ServiceFullscreenHotkey();
}
