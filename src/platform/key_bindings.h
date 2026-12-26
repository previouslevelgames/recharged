#pragma once

#include "bootstrap/key_actions.h"
#include "platform/steam_deck.h"

#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace mscharged::platform {
// A keyboard & mouse input: an SDL scancode, or one of the mouse buttons an
// action can take (kMouseKeyBase + SDL button: left, right, middle, and the
// side buttons X1 and X2, named "Mouse 4" and "Mouse 5"; issue #62). Left and
// right click are A and B while no action takes them.
// kKeyNone (SDL_SCANCODE_UNKNOWN) = unused.
using KeyInput = int;
inline constexpr KeyInput kKeyNone = SDL_SCANCODE_UNKNOWN;
inline constexpr KeyInput kMouseKeyBase = SDL_SCANCODE_COUNT;
// The input of mouse button `button` (SDL_BUTTON_*), or kKeyNone for a button
// no action can take.
KeyInput MouseKeyInput(Uint8 button);
// The mouse button (SDL_BUTTON_*) of `input`, or 0 for a key.
Uint8 MouseButtonOf(KeyInput input);
// "Return", "Mouse 4"; "" for kKeyNone or an unknown input. SDL's names of
// the key positions on a US keyboard: what the settings file stores, so it
// works with every keyboard layout.
std::string KeyInputName(KeyInput input);
// The name of `input` as the player's keyboard layout shows it, for display
// (issue #225): a key that types a letter, digit or sign shows that character
// (a letter its capital), so on a German keyboard the key stored as "Z" shows
// "Y" and the one stored as ";" shows "Ö". Other keys and the mouse buttons
// keep their names; "" when KeyInputName is "".
std::string KeyInputLabel(KeyInput input);
// KeyInputLabel's rule for a key whose layout types `key` alone and `shifted`
// with Shift (SDL keycodes): the character when it is one the fonts draw (the
// shifted one when that is the same letter's capital), else KeyInputName.
std::string LayoutKeyLabel(KeyInput input, SDL_Keycode key, SDL_Keycode shifted);

// One or two inputs per keyboard & mouse action; kKeyNone = unused.
using KeyBinding = std::array<KeyInput, 2>;
using KeyBindings = std::array<KeyBinding, KeyActionCount>;

// "Return | Mouse 4" (KeyInputName's names, or mouse button names). Unknown
// names are left out.
KeyBinding ParseKeyBinding(std::string_view text);
// Whether an action of `bindings` takes `input`.
bool BindsInput(const KeyBindings& bindings, KeyInput input);
std::string FormatKeyBinding(const KeyBinding& binding);

// A hotkey of the game window: a key, pressed with exactly the Ctrl, Shift and
// Alt (Option on a Mac) in `modifiers` (SDL_KMOD_CTRL, SDL_KMOD_SHIFT,
// SDL_KMOD_ALT; either side counts). The Windows and Command keys stay the
// system's. SDL_SCANCODE_UNKNOWN leaves it unused.
struct Hotkey {
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
    SDL_Keymod modifiers = SDL_KMOD_NONE;
    bool operator==(const Hotkey& other) const { return key == other.key && modifiers == other.modifiers; }
    bool operator!=(const Hotkey& other) const { return !(*this == other); }
};
// The Ctrl, Shift and Alt held in `mod`, as a Hotkey names them.
SDL_Keymod HotkeyModifiers(SDL_Keymod mod);

// The host's hotkeys ([hotkeys], kHotkeys order): a screenshot, the match HUD
// (No HUD, issue #58), the stretched picture and the 3D resolution up and down
// (issue #91), fullscreen or a window (issue #77), the game's overlay, also
// on OPTIONS > GAMEPLAY, and the player's own songs on or off (issue #186).
// They work whoever plays; no keyboard & mouse action takes a hotkey's key
// pressed alone.
struct Hotkeys {
    std::array<Hotkey, HotkeyCount> keys{{{SDL_SCANCODE_P}, {SDL_SCANCODE_H}, {SDL_SCANCODE_F}, {SDL_SCANCODE_PAGEUP},
                                          {SDL_SCANCODE_PAGEDOWN}, {SDL_SCANCODE_RETURN, SDL_KMOD_ALT},
                                          {SDL_SCANCODE_F1}, {SDL_SCANCODE_F2},
                                          {OwnMusicSupported() ? SDL_SCANCODE_F3 : SDL_SCANCODE_UNKNOWN}}};
    const Hotkey& operator[](HotkeyIndex hotkey) const { return keys[hotkey]; }
    Hotkey& operator[](HotkeyIndex hotkey) { return keys[hotkey]; }
    // The hotkey that `input` pressed alone is, or HotkeyCount.
    HotkeyIndex Find(KeyInput input) const;
    // The hotkey that pressing `key` with `mod` held presses, or HotkeyCount;
    // the keypad's Enter presses one on Return. Never with Windows or Command.
    HotkeyIndex Match(SDL_Scancode key, SDL_Keymod mod) const;
};
// Whether `hotkey` can be one: a named key, not a mouse button or a modifier.
bool HotkeyAllowed(const Hotkey& hotkey);
// A [hotkeys] text: "Ctrl+Shift+F12", "Alt+Return", "P" (Control, Option and
// Enter also work); anything else is an unused hotkey.
Hotkey ParseHotkey(std::string_view text);
// [hotkeys] texts: "none" leaves a hotkey unused; one that cannot be a hotkey
// keeps its default, and two hotkeys on the same keys both keep their defaults.
Hotkeys ParseHotkeys(const std::array<std::string, HotkeyCount>& names);
// The [hotkeys] text of a hotkey ("Alt+Return"), or "none".
std::string HotkeyName(const Hotkey& hotkey);
// The keys of a hotkey as a keyboard shows them (its layout's names,
// KeyInputLabel), in the order they are held: "Alt", "Enter" ("Option",
// "Return" on a Mac); none when it is unused.
std::vector<std::string> HotkeyKeys(const Hotkey& hotkey);
// The same joined for text ("Alt+Enter"), or "" when it is unused.
std::string HotkeyLabel(const Hotkey& hotkey);

// The actions' keys without the hotkeys; an action left without a key keeps
// its default keys (also without the hotkeys).
KeyBindings ParseKeyBindings(const std::array<std::string, KeyActionCount>& texts, const Hotkeys& hotkeys);
KeyBindings DefaultKeyBindings();
// Whether F11 is free to switch fullscreen beside its hotkey, as on most PCs:
// no action of these [keyboard] keys has it (a hotkey on it wins anyway). On
// a Mac F11 is the system's.
bool F11Free(const std::array<std::string, KeyActionCount>& texts);

// A key or mouse button given to slot `slot` (0 or 1) of `action` (the
// launcher's keyboard view and the game's KEYS page): it leaves another action
// that has it, unless it is that action's only key; a hotkey's key pressed
// alone is refused. A first slot left empty takes the second key.
struct KeyAssignment {
    enum Result { Unchanged, Set, Moved, IsHotkey, OnlyKey, Unknown };
    Result result = Unchanged;
    KeyBindings bindings{};              // after it (as given unless Set or Moved)
    std::size_t other = KeyActionCount;  // Moved: the action it left; OnlyKey: the one it stays with
    HotkeyIndex hotkey = HotkeyCount;    // IsHotkey: the hotkey it is
};
KeyAssignment AssignKey(const KeyBindings& bindings, const Hotkeys& hotkeys, std::size_t action, int slot,
                        KeyInput input);

// New keys for hotkey `which` (the game's HOTKEYS page): `key` pressed with the
// modifiers in `mod`. Escape alone keeps its keys, Backspace or Delete alone
// leaves it unused; a combination with the Windows or Command key, the keys of
// a hotkey and a keyboard & mouse action's key pressed alone are refused.
struct HotkeyAssignment {
    enum Result { Set, Cleared, Kept, Unchanged, SystemKeys, HotkeyTaken, ActionTaken, Unknown };
    Result result = Unchanged;
    Hotkeys hotkeys;                     // after it (as given unless Set or Cleared)
    Hotkey hotkey;                       // the keys pressed
    HotkeyIndex other = HotkeyCount;     // HotkeyTaken: the hotkey that has them (maybe `which` itself)
    std::size_t action = KeyActionCount; // ActionTaken: the action the key presses
};
HotkeyAssignment AssignHotkey(const Hotkeys& hotkeys, const KeyBindings& bindings, HotkeyIndex which,
                              SDL_Scancode key, SDL_Keymod mod);
// The [hotkeys] defaults for these [keyboard] keys: a hotkey whose default
// key a keyboard & mouse action names stays unused ("none"), as when a
// settings file from before the hotkey is read.
std::array<std::string, HotkeyCount> DefaultHotkeyNames(const std::array<std::string, KeyActionCount>& keys);
} // namespace mscharged::platform
