#include "platform/desktop_dpd.h"
#include "platform/desktop_nunchuk.h"
#include "platform/desktop_wpad.h"
#include "platform/gamecube_ports.h"
#include "platform/hotkey_filter.h"
#include "platform/key_bindings.h"
#include "platform/gyro_pointer.h"
#include "platform/wpad_sdl.h"
#include "platform/interrupts.h"
#include <SDL3/SDL.h>
#include <revolution/wpad/WPAD.h>
#include <dolphin/os.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
unsigned checks{}, connects{}, samples{}, extension_count{};
s32 extensions[4]{};
SDL_Window* window{};
std::thread::id owner;
void Check(bool value, const char* message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
void Connect(s32, WPADResult result) {
    Check(owner == std::this_thread::get_id() && !mscharged::platform::NativeInterruptsEnabled(),
          "Connection delivery left the owner interrupt scope");
    connects += result == WPAD_ERR_OK;
}
void Sample(s32) {
    Check(owner == std::this_thread::get_id() && !mscharged::platform::NativeInterruptsEnabled(),
          "Sampling delivery left the owner interrupt scope");
    ++samples;
}
void Extension(s32 channel, s32 type) {
    Check(owner == std::this_thread::get_id() && !mscharged::platform::NativeInterruptsEnabled(),
          "Extension delivery left the owner interrupt scope");
    Check(channel == 0, "Extension change reached an unused player port");
    if (extension_count < 4) extensions[extension_count] = type;
    ++extension_count;
}
void Event(Uint32 type, SDL_Scancode key = SDL_SCANCODE_UNKNOWN) {
    SDL_Event e{}; e.type = type;
    if (type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP) {
        e.key.windowID = SDL_GetWindowID(window);
        e.key.scancode = key;
        e.key.down = type == SDL_EVENT_KEY_DOWN;
    } else e.window.windowID = SDL_GetWindowID(window);
    Check(SDL_PushEvent(&e), "Actual SDL event queue rejected input");
}
void Service() {
    SDL_PumpEvents();
    mscharged::platform::ServiceDesktopWpad();
    mscharged::platform::ServiceWpadSDL();
}
WPADStatus Report(int port = 0) {
    WPADStatus s{}; WPADRead(port, &s); return s;
}
WPADFSStatus FreestyleReport() {
    WPADFSStatus s{}; WPADRead(0, reinterpret_cast<WPADStatus*>(&s)); return s;
}
template<class F> void Until(F fn, const char* message, int seconds = 2) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (!fn()) {
        Service();
        Check(std::chrono::steady_clock::now() < deadline, message);
        SDL_Delay(2);
    }
    ++checks;
}
struct GenericPad {
    SDL_JoystickID id{};
    SDL_Joystick* joystick{};
    explicit GenericPad(Uint16 vendor = 0x1234, Uint16 product = 0x4321,
                        const char* name = "Generated desktop controller for raw profile gate") {
        SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.vendor_id = vendor; d.product_id = product;
        d.name = name;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        id = SDL_AttachVirtualJoystick(&d);
        Check(id != 0, "Real SDL generic fixture attach failed");
        joystick = SDL_OpenJoystick(id);
        Check(joystick, "Real SDL generic fixture handle failed");
    }
    ~GenericPad() {
        if (joystick) SDL_CloseJoystick(joystick);
        if (id) SDL_DetachVirtualJoystick(id);
    }
};
// A connected Wii Remote as WPAD sees one: core-Wii buttons and an accelerometer.
struct WiiRemote {
    SDL_JoystickID id{};
    SDL_Joystick* joystick{};
    WiiRemote() {
        static const SDL_VirtualJoystickSensorDesc sensor{SDL_SENSOR_ACCEL, 100.0f};
        SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.vendor_id = 0x057e; d.product_id = 0x0306;
        d.name = "Nintendo Wii Remote";
        d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = int(SDL_GAMEPAD_BUTTON_MISC1) + 11;
        d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        d.nsensors = 1; d.sensors = &sensor;
        id = SDL_AttachVirtualJoystick(&d);
        Check(id != 0, "Real SDL Wii Remote fixture attach failed");
        joystick = SDL_OpenJoystick(id);
        Check(joystick, "Real SDL Wii Remote fixture handle failed");
    }
    ~WiiRemote() {
        if (joystick) SDL_CloseJoystick(joystick);
        if (id) SDL_DetachVirtualJoystick(id);
    }
};
// controls.player1-4: devices connect only on their own player channel, and
// devices without one skip the channels reserved for configured players.
void FixedPlayersCycle() {
    using mscharged::platform::GetNativeWpadChannel;
    using mscharged::platform::SetNativeWpadFixedChannel;
    using mscharged::platform::WpadSDLConnectedChannels;
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.keyboard = true;
    settings.keyboard_channel = 4;
    bool rejected = false;
    try { mscharged::platform::InitializeDesktopWpad(window, settings); }
    catch (const std::invalid_argument&) { rejected = true; }
    Check(rejected, "Keyboard & mouse was given a player outside the Wii ports");

    // Players: 1 = a Wii Remote that is still off, 2 = keyboard & mouse.
    mscharged::platform::SetNativeWpadReservedChannels(0b11);
    settings.keyboard_channel = 1;
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(1, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not become player 2");
    Check(WPADProbe(0, &type) == WPAD_ERR_NO_CONTROLLER, "Keyboard & mouse took player 1's reserved port");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    Until([&] { return Report(1).button == WPAD_BUTTON_A; }, "Keyboard input did not reach player 2");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Until([&] { return Report(1).button == 0; }, "Keyboard kept a press");

    // A remote without a player skips the reserved port 1; player 1's remote
    // then connects on its own port; a remote whose port is busy waits.
    WiiRemote spare;
    Until([&] { return GetNativeWpadChannel(spare.id) == 2; }, "Unassigned remote did not skip reserved ports");
    WiiRemote first;
    SetNativeWpadFixedChannel(first.id, 0);
    Until([&] { return GetNativeWpadChannel(first.id) == 0; }, "Player 1's remote did not get port 1");
    WiiRemote waiting;
    SetNativeWpadFixedChannel(waiting.id, 1);
    for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
    Check(GetNativeWpadChannel(waiting.id) == -1, "A remote took a busy player's port");
    Check(WpadSDLConnectedChannels() == 3, "Fixed players changed the connected ports");
    SetNativeWpadFixedChannel(waiting.id, -1);
    SetNativeWpadFixedChannel(first.id, -1);
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
    mscharged::platform::SetNativeWpadReservedChannels(0);
}
// [keyboard] bindings replace the default keys of an action.
void CustomKeysCycle() {
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.keyboard = true;
    // The hotkeys ([hotkeys]) are no action's keys: P and H unless rebound.
    {
        using mscharged::platform::Hotkeys;
        using mscharged::platform::KeyBinding;
        using mscharged::platform::ParseHotkeys;
        std::array<std::string, mscharged::KeyActionCount> texts{};
        texts[mscharged::KeyActionB] = "Return | P";
        texts[mscharged::KeyActionOne] = "H";
        auto bindings = mscharged::platform::ParseKeyBindings(texts, Hotkeys{});
        Check(bindings[mscharged::KeyActionB] == KeyBinding{SDL_SCANCODE_RETURN, SDL_SCANCODE_UNKNOWN},
              "The screenshot key was bound to an action");
        Check(bindings[mscharged::KeyActionOne] == KeyBinding{SDL_SCANCODE_Z, SDL_SCANCODE_UNKNOWN},
              "An action left with only the HUD key did not keep its default");
        Hotkeys rebound;
        rebound[mscharged::HotkeyScreenshot] = {SDL_SCANCODE_F5};
        rebound[mscharged::HotkeyHud] = {SDL_SCANCODE_Z};
        bindings = mscharged::platform::ParseKeyBindings(texts, rebound);
        Check(bindings[mscharged::KeyActionB] == KeyBinding{SDL_SCANCODE_RETURN, SDL_SCANCODE_P}
                  && bindings[mscharged::KeyActionOne] == KeyBinding{SDL_SCANCODE_H, SDL_SCANCODE_UNKNOWN},
              "Rebound hotkeys did not free P and H");
        texts[mscharged::KeyActionOne] = "";
        Check(mscharged::platform::ParseKeyBindings(texts, rebound)[mscharged::KeyActionOne][0] == SDL_SCANCODE_UNKNOWN,
              "A default key taken by a hotkey stayed bound");
        // The display hotkeys (issue #91) are no action's keys either, unless unused.
        texts[mscharged::KeyActionC] = "F | PageUp";
        Check(mscharged::platform::ParseKeyBindings(texts, Hotkeys{})[mscharged::KeyActionC]
                  == KeyBinding{SDL_SCANCODE_C, SDL_SCANCODE_UNKNOWN},
              "The stretch or 3D resolution key was bound to an action");
        Hotkeys unused;
        unused[mscharged::HotkeyStretch] = {};
        Check(mscharged::platform::ParseKeyBindings(texts, unused)[mscharged::KeyActionC]
                  == KeyBinding{SDL_SCANCODE_F, SDL_SCANCODE_UNKNOWN},
              "An unused hotkey still took its key from an action");
        texts[mscharged::KeyActionC] = "";
        // A hotkey with Ctrl, Shift or Alt leaves its key to the actions.
        rebound[mscharged::HotkeyHud] = {SDL_SCANCODE_H, SDL_KMOD_CTRL};
        texts[mscharged::KeyActionOne] = "H";
        Check(mscharged::platform::ParseKeyBindings(texts, rebound)[mscharged::KeyActionOne]
                  == KeyBinding{SDL_SCANCODE_H, SDL_SCANCODE_UNKNOWN},
              "A Ctrl hotkey took its key from an action");
        texts[mscharged::KeyActionOne] = "";
        using Names = std::array<std::string, mscharged::HotkeyCount>;
        using mscharged::platform::Hotkey;
        const auto keys = [](const Hotkeys& hotkeys, std::array<Hotkey, mscharged::HotkeyCount> expected) {
            return hotkeys.keys == expected;
        };
        const std::array<Hotkey, mscharged::HotkeyCount> defaults = Hotkeys{}.keys;
        Check(defaults[mscharged::HotkeyFullscreen] == Hotkey{SDL_SCANCODE_RETURN, SDL_KMOD_ALT},
              "Fullscreen is not Alt+Return by default");
        Check(defaults[mscharged::HotkeyPanel] == Hotkey{SDL_SCANCODE_F1}, "The panel is not F1 by default");
        Check(defaults[mscharged::HotkeyOptions] == Hotkey{SDL_SCANCODE_F2}, "Game options are not F2 by default");
        // Own music's only where there is own music (Windows and Linux, not on
        // a Steam Deck: the desktop_wpad_profile_deck run).
        const bool deck = mscharged::platform::RunningOnSteamDeck();
        Check(mscharged::platform::OwnMusicSupported() == (mscharged::kOwnMusic && !deck),
              "Own music is not left out on a Steam Deck alone");
        const auto music = [deck](Hotkey hotkey) { return mscharged::kOwnMusic && !deck ? hotkey : Hotkey{}; };
        Check(defaults[mscharged::HotkeyMusic] == music({SDL_SCANCODE_F3}), "Own music is not F3 by default");
        Check(keys(ParseHotkeys(Names{"F12", "G", "T", "F6", "F7", "F11", "F2", "F3", "F8"}),
                   {{{SDL_SCANCODE_F12}, {SDL_SCANCODE_G}, {SDL_SCANCODE_T}, {SDL_SCANCODE_F6}, {SDL_SCANCODE_F7},
                     {SDL_SCANCODE_F11}, {SDL_SCANCODE_F2}, {SDL_SCANCODE_F3}, music({SDL_SCANCODE_F8})}}),
              "Hotkeys did not parse");
        Check(keys(ParseHotkeys(Names{"Ctrl+Shift+F12", "alt + h", "Control+Keypad +", "Option+Return", "Shift+PageDown",
                                      "Ctrl+Alt+Enter", "Shift+F1", "Shift+F2", "Shift+F3"}),
                   {{{SDL_SCANCODE_F12, SDL_KMOD_CTRL | SDL_KMOD_SHIFT}, {SDL_SCANCODE_H, SDL_KMOD_ALT},
                     {SDL_SCANCODE_KP_PLUS, SDL_KMOD_CTRL}, {SDL_SCANCODE_RETURN, SDL_KMOD_ALT},
                     {SDL_SCANCODE_PAGEDOWN, SDL_KMOD_SHIFT}, {SDL_SCANCODE_RETURN, SDL_KMOD_CTRL | SDL_KMOD_ALT},
                     {SDL_SCANCODE_F1, SDL_KMOD_SHIFT}, {SDL_SCANCODE_F2, SDL_KMOD_SHIFT},
                     music({SDL_SCANCODE_F3, SDL_KMOD_SHIFT})}}),
              "Hotkeys with Ctrl, Shift and Alt did not parse");
        Check(keys(ParseHotkeys(Names{"Left Alt", "Mouse 4", "", "Nonsense", "Ctrl+", "Cmd+Q"}), defaults),
              "A modifier, mouse button, unknown name or system key became a hotkey");
        Check(keys(ParseHotkeys(Names{"G", "G", "F", "PageUp", "PageDown", "Alt+Return"}), defaults),
              "Two hotkeys took the same key");
        Check(keys(ParseHotkeys(Names{"P", "H", "Alt+Return", "PageUp", "PageDown", "Alt+Return"}), defaults),
              "Two hotkeys took the same keys");
        Check(keys(ParseHotkeys(Names{"P", "F", "F", "PageUp", "PageDown", "Alt+Return"}), defaults),
              "A hotkey took another one's default key");
        Check(keys(ParseHotkeys(Names{"P", "H", "None", "none", "PageDown", "none", "none", "none", "none"}),
                   {{{SDL_SCANCODE_P}, {SDL_SCANCODE_H}, {}, {}, {SDL_SCANCODE_PAGEDOWN}, {}, {}, {}, {}}}),
              "none did not leave a hotkey unused");
        using mscharged::platform::HotkeyName;
        Check(HotkeyName({}) == "none" && HotkeyName({SDL_SCANCODE_PAGEUP}) == "PageUp"
                  && HotkeyName({SDL_SCANCODE_F12, SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_ALT}) == "Ctrl+Shift+Alt+F12"
                  && ParseHotkeys(Names{"P", "H", "F", "PageUp", "PageDown", "Alt+Return"}).Find(SDL_SCANCODE_PAGEUP)
                         == mscharged::HotkeyResolutionUp
                  && Hotkeys{}.Find(SDL_SCANCODE_RETURN) == mscharged::HotkeyCount
                  && Hotkeys{}.Find(SDL_SCANCODE_UNKNOWN) == mscharged::HotkeyCount,
              "Hotkey names or lookup");
        // A press is a hotkey with exactly its Ctrl, Shift and Alt; never with Windows or Command.
        const Hotkeys standard;
        Check(standard.Match(SDL_SCANCODE_RETURN, SDL_KMOD_LALT) == mscharged::HotkeyFullscreen
                  && standard.Match(SDL_SCANCODE_KP_ENTER, SDL_KMOD_RALT) == mscharged::HotkeyFullscreen
                  && standard.Match(SDL_SCANCODE_P, SDL_KMOD_NUM | SDL_KMOD_CAPS) == mscharged::HotkeyScreenshot
                  && standard.Match(SDL_SCANCODE_F1, SDL_KMOD_NONE) == mscharged::HotkeyPanel
                  && standard.Match(SDL_SCANCODE_F2, SDL_KMOD_NONE) == mscharged::HotkeyOptions,
              "A hotkey press was not its hotkey");
        Check(standard.Match(SDL_SCANCODE_RETURN, SDL_KMOD_NONE) == mscharged::HotkeyCount
                  && standard.Match(SDL_SCANCODE_RETURN, SDL_KMOD_LALT | SDL_KMOD_LSHIFT) == mscharged::HotkeyCount
                  && standard.Match(SDL_SCANCODE_RETURN, SDL_KMOD_LALT | SDL_KMOD_LGUI) == mscharged::HotkeyCount
                  && standard.Match(SDL_SCANCODE_P, SDL_KMOD_LCTRL) == mscharged::HotkeyCount
                  && standard.Match(SDL_SCANCODE_SPACE, SDL_KMOD_LALT) == mscharged::HotkeyCount,
              "Other keys or modifiers made a hotkey");
#if defined(__APPLE__)
        const std::vector<std::string> fullscreen{"Option", "Return"};
#else
        const std::vector<std::string> fullscreen{"Alt", "Enter"};
#endif
        Check(mscharged::platform::HotkeyKeys(standard[mscharged::HotkeyFullscreen]) == fullscreen
                  && mscharged::platform::HotkeyKeys({}).empty() && mscharged::platform::HotkeyLabel({}).empty(),
              "Hotkey labels");
        // Shown names follow the keyboard layout (issue #225); the stored
        // names stay the US positions. The dummy video driver's is the US one.
        {
            using mscharged::platform::KeyInputLabel;
            using mscharged::platform::LayoutKeyLabel;
            Check(LayoutKeyLabel(SDL_SCANCODE_Z, 'y', 'Y') == "Y" && LayoutKeyLabel(SDL_SCANCODE_Y, 'z', 'Z') == "Z"
                      && LayoutKeyLabel(SDL_SCANCODE_SEMICOLON, 0xF6, 0xD6) == "\xC3\x96"
                      && LayoutKeyLabel(SDL_SCANCODE_MINUS, 0xDF, '?') == "\xC3\x9F"
                      && LayoutKeyLabel(SDL_SCANCODE_NONUSBACKSLASH, '<', '>') == "<"
                      && LayoutKeyLabel(SDL_SCANCODE_LEFTBRACKET, 0xFC, 0xE8) == "\xC3\xBC"
                      && LayoutKeyLabel(SDL_SCANCODE_APOSTROPHE, 'i', 0x130) == "\xC4\xB0"
                      && LayoutKeyLabel(SDL_SCANCODE_I, 0x131, 'I') == "I"
                      && LayoutKeyLabel(SDL_SCANCODE_1, '1', '!') == "1",
                  "Layout key names (QWERTZ, Swiss, Turkish)");
            Check(LayoutKeyLabel(SDL_SCANCODE_RETURN, SDLK_RETURN, SDLK_RETURN) == "Return"
                      && LayoutKeyLabel(SDL_SCANCODE_F1, SDLK_F1, SDLK_F1) == "F1"
                      && LayoutKeyLabel(SDL_SCANCODE_A, 0xFFFD, 0xFFFD) == "A"
                      && LayoutKeyLabel(SDL_SCANCODE_A, 0x3061, 0x3061) == "A"
                      && LayoutKeyLabel(SDL_SCANCODE_SPACE, ' ', ' ') == "Space"
                      && LayoutKeyLabel(mscharged::platform::kKeyNone, 'a', 'A').empty()
                      && LayoutKeyLabel(mscharged::platform::MouseKeyInput(SDL_BUTTON_X1), 'a', 'A') == "Mouse 4",
                  "A key without a drawable character kept its name");
            Check(KeyInputLabel(SDL_SCANCODE_Z) == "Z" && KeyInputLabel(SDL_SCANCODE_SEMICOLON) == ";"
                      && KeyInputLabel(SDL_SCANCODE_RETURN) == "Return" && KeyInputLabel(SDL_SCANCODE_KP_1) == "Keypad 1"
                      && KeyInputLabel(mscharged::platform::MouseKeyInput(SDL_BUTTON_MIDDLE)) == "Mouse Middle"
                      && KeyInputLabel(mscharged::platform::kKeyNone).empty(),
                  "US key names changed");
        }
        // A key given to an action (the launcher's keyboard view, the game's
        // KEYS page): a hotkey's key and another action's only key are
        // refused; another action's second key moves.
        using mscharged::platform::AssignKey;
        using Assigned = mscharged::platform::KeyAssignment;
        const auto defaultKeys = mscharged::platform::DefaultKeyBindings();
        auto assigned = AssignKey(defaultKeys, standard, mscharged::KeyActionA, 0, SDL_SCANCODE_F);
        Check(assigned.result == Assigned::IsHotkey && assigned.hotkey == mscharged::HotkeyStretch
                  && assigned.bindings == defaultKeys,
              "A hotkey's key was given to an action");
        assigned = AssignKey(defaultKeys, standard, mscharged::KeyActionA, 1, SDL_SCANCODE_Z);
        Check(assigned.result == Assigned::OnlyKey && assigned.other == mscharged::KeyActionOne
                  && assigned.bindings == defaultKeys,
              "Another action's only key was taken from it");
        assigned = AssignKey(defaultKeys, standard, mscharged::KeyActionB, 1, SDL_SCANCODE_SPACE);
        Check(assigned.result == Assigned::Moved && assigned.other == mscharged::KeyActionA
                  && assigned.bindings[mscharged::KeyActionA] == KeyBinding{SDL_SCANCODE_RETURN, SDL_SCANCODE_UNKNOWN}
                  && assigned.bindings[mscharged::KeyActionB] == KeyBinding{SDL_SCANCODE_ESCAPE, SDL_SCANCODE_SPACE},
              "Another action's second key did not move");
        assigned = AssignKey(defaultKeys, standard, mscharged::KeyActionA, 1, SDL_SCANCODE_RETURN);
        Check(assigned.result == Assigned::Unchanged && assigned.bindings == defaultKeys, "An action's own key changed it");
        assigned = AssignKey(defaultKeys, standard, mscharged::KeyActionA, 0, SDL_SCANCODE_G);
        Check(assigned.result == Assigned::Set
                  && assigned.bindings[mscharged::KeyActionA] == KeyBinding{SDL_SCANCODE_G, SDL_SCANCODE_SPACE},
              "A free key did not take the first key's place");
        const auto middle = mscharged::platform::MouseKeyInput(SDL_BUTTON_MIDDLE);
        assigned = AssignKey(defaultKeys, standard, mscharged::KeyActionZ, 1, middle);
        Check(assigned.result == Assigned::Set
                  && assigned.bindings[mscharged::KeyActionZ] == KeyBinding{SDL_SCANCODE_V, middle},
              "The middle mouse button did not become a second key");
        auto empty = defaultKeys;
        empty[mscharged::KeyActionC] = {SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN};
        assigned = AssignKey(empty, standard, mscharged::KeyActionC, 1, SDL_SCANCODE_G);
        Check(assigned.bindings[mscharged::KeyActionC] == KeyBinding{SDL_SCANCODE_G, SDL_SCANCODE_UNKNOWN},
              "A second key without a first did not become the first");
        Check(AssignKey(defaultKeys, standard, mscharged::KeyActionA, 0, SDL_SCANCODE_UNKNOWN).result
                      == Assigned::Unknown
                  && AssignKey(defaultKeys, standard, mscharged::KeyActionCount, 0, SDL_SCANCODE_G).result
                         == Assigned::Unknown
                  && AssignKey(defaultKeys, standard, mscharged::KeyActionA, 2, SDL_SCANCODE_G).result
                         == Assigned::Unknown,
              "An unknown key, action or slot was assigned");
        // New keys for a hotkey (the game's HOTKEYS page).
        using mscharged::platform::AssignHotkey;
        using Hotkeyed = mscharged::platform::HotkeyAssignment;
        using mscharged::platform::Hotkey;
        auto hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_F12,
                                     SDL_KMOD_NONE);
        Check(hotkeyed.result == Hotkeyed::Set
                  && hotkeyed.hotkeys[mscharged::HotkeyScreenshot] == Hotkey{SDL_SCANCODE_F12, SDL_KMOD_NONE},
              "A free key did not become a hotkey");
        hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_P, SDL_KMOD_RCTRL);
        Check(hotkeyed.result == Hotkeyed::Set
                  && hotkeyed.hotkeys[mscharged::HotkeyScreenshot] == Hotkey{SDL_SCANCODE_P, SDL_KMOD_CTRL},
              "A key with Ctrl did not become a hotkey");
        hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_RETURN,
                                SDL_KMOD_NONE);
        Check(hotkeyed.result == Hotkeyed::ActionTaken && hotkeyed.action == mscharged::KeyActionA
                  && hotkeyed.hotkeys.keys == standard.keys,
              "An action's key alone became a hotkey");
        hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_RETURN,
                                SDL_KMOD_LALT);
        Check(hotkeyed.result == Hotkeyed::HotkeyTaken && hotkeyed.other == mscharged::HotkeyFullscreen,
              "Another hotkey's keys were taken");
        hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_P, SDL_KMOD_NONE);
        Check(hotkeyed.result == Hotkeyed::HotkeyTaken && hotkeyed.other == mscharged::HotkeyScreenshot,
              "A hotkey's own keys changed it");
        hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_S, SDL_KMOD_LGUI);
        Check(hotkeyed.result == Hotkeyed::SystemKeys, "A combination with the Windows key became a hotkey");
        hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE);
        Check(hotkeyed.result == Hotkeyed::Kept && hotkeyed.hotkeys.keys == standard.keys, "Escape changed a hotkey");
        hotkeyed = AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_BACKSPACE,
                                SDL_KMOD_NONE);
        Check(hotkeyed.result == Hotkeyed::Cleared
                  && hotkeyed.hotkeys[mscharged::HotkeyScreenshot].key == SDL_SCANCODE_UNKNOWN,
              "Backspace did not leave a hotkey unused");
        Check(AssignHotkey(hotkeyed.hotkeys, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_DELETE,
                           SDL_KMOD_NONE)
                      .result
                  == Hotkeyed::Unchanged,
              "Delete changed an unused hotkey");
        Check(AssignHotkey(standard, defaultKeys, mscharged::HotkeyScreenshot, SDL_SCANCODE_LCTRL, SDL_KMOD_LCTRL).result
                      == Hotkeyed::Unknown
                  && AssignHotkey(standard, defaultKeys, mscharged::HotkeyCount, SDL_SCANCODE_F12, SDL_KMOD_NONE).result
                         == Hotkeyed::Unknown,
              "A modifier alone or an unknown hotkey was assigned");
        // The defaults leave a hotkey unused whose key an action has.
        std::array<std::string, mscharged::KeyActionCount> ownKeys;
        for (std::size_t n = 0; n < ownKeys.size(); ++n) ownKeys[n] = mscharged::kKeyActions[n].defaults;
        std::array<std::string, mscharged::HotkeyCount> defaultNames;
        for (std::size_t n = 0; n < defaultNames.size(); ++n) defaultNames[n] = mscharged::kHotkeys[n].defaults;
        Check(mscharged::platform::DefaultHotkeyNames(ownKeys) == defaultNames,
              "The default keys changed the default hotkeys");
        ownKeys[mscharged::KeyActionC] = "P";
        const auto names = mscharged::platform::DefaultHotkeyNames(ownKeys);
        Check(names[mscharged::HotkeyScreenshot] == mscharged::kNoHotkey
                  && names[mscharged::HotkeyFullscreen] == "Alt+Return",
              "A hotkey whose key an action has kept it by default");
    }
    settings.keys[mscharged::KeyActionA] = mscharged::platform::ParseKeyBinding("F1");
    settings.keys[mscharged::KeyActionB] = mscharged::platform::ParseKeyBinding("Return");
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard remote did not connect");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F1);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "F1 bound to A did not press A");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_F1);
    Until([&] { return Report().button == 0; }, "F1 release kept A");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    Until([&] { return Report().button == WPAD_BUTTON_B; }, "Return rebound to B did not press B");
    Check(!(Report().button & WPAD_BUTTON_A), "Return still pressed A after rebinding");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Until([&] { return Report().button == 0; }, "Return release kept B");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
void Cycle(bool gamepads, bool physical) {
    connects = samples = 0;
    mscharged::platform::ConfigureWpadSDL({0,3,physical,gamepads});
    mscharged::platform::InitializeDesktopWpad(window, {true,gamepads});
    WPADInit();
    Check(bool(WPADIsMotorEnabled()) == gamepads,
          "WPAD initialization lost the staged motor preference across profiles");
    for (int n = 0; n != 4; ++n) {
        WPADSetConnectCallback(n, Connect);
        WPADSetSamplingCallback(n, Sample);
    }
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    auto expected = gamepads ? 2u : 1u;
    Until([&] { return connects == expected && Report().err == WPAD_ERR_OK; },
          "Selected raw device profile did not discover actual SDL backing");
    Check(mscharged::platform::WpadSDLConnectedChannels() == expected,
          "Selected raw profile admitted an unexpected controller");
    if (!gamepads) {
        for (int n = 1; n != 4; ++n) {
            WPADDeviceType type{};
            Check(WPADProbe(n,&type) == WPAD_ERR_NO_CONTROLLER,
                  "Keyboard-only profile occupied another player port");
        }
    }
    Check(Report().button == 0, "Initial source report manufactured a press");
    WPADEnableMotor(FALSE);
    WPADControlMotor(0, WPAD_MOTOR_RUMBLE);
    Check(!WPADIsMotorEnabled() && Report().button == 0,
          "Disabled motor request changed the source preference or raw input");
    WPADEnableMotor(gamepads ? TRUE : FALSE);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    auto before = samples;
    auto old = OSDisableInterrupts();
    SDL_Delay(12); Service();
    Check(samples == before && Report().button == 0, "Masked input delivered a report");
    OSRestoreInterrupts(old);
    Until([&] { return Report().button == WPAD_BUTTON_A; },
          "Enter did not reach actual first-port raw Wii A");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Until([&] { return Report().button == 0; }, "Enter release retained a raw press");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_SPACE);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Space raw A mapping failed");
    Event(SDL_EVENT_WINDOW_FOCUS_LOST);
    Until([&] { return Report().button == 0; }, "Focus loss retained a raw press");
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_ESCAPE);
    Until([&] { return Report().button == WPAD_BUTTON_B; }, "Escape raw B mapping failed");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_ESCAPE);
    Until([&] { return Report().button == 0; }, "Escape release retained a raw press");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_LEFT);
    Until([&] { return Report().button == WPAD_BUTTON_LEFT; }, "Left raw D-pad mapping failed");
    Event(SDL_EVENT_WINDOW_FOCUS_LOST);
    Until([&] { return Report().button == 0; }, "Raw D-pad did not clear with focus");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
// A standard gamepad as a player: a Wii Remote with Nunchuk on its own channel.
void GamepadPlayerCycle() {
    connects = samples = extension_count = 0;
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {1, -1, -1, -1};
    GenericPad pad;
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    // Extension callbacks are checked on player 1 elsewhere; this pad is player 2.
    for (int n = 0; n != 4; ++n) {
        WPADSetConnectCallback(n, Connect);
        WPADSetSamplingCallback(n, Sample);
    }
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(1, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Gamepad did not connect as player 2 with a Nunchuk");
    Check(WPADProbe(0, &type) != WPAD_ERR_OK, "Gamepad also took player 1");
    Check(WPADSetDataFormat(1, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto report = [] {
        WPADFSStatus status{};
        WPADRead(1, reinterpret_cast<WPADStatus*>(&status));
        return status;
    };
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    Until([&] { return report().button == WPAD_BUTTON_A; }, "Gamepad south did not press A");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    Until([&] { auto r = report(); return r.fsStickX == 71 && r.fsStickY == 0 && r.button == 0; },
          "Left stick did not move the Nunchuk stick right");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_WEST, true);
    Until([&] { auto r = report(); return r.fsStickX == 0 && r.button == (WPAD_BUTTON_FS_Z | WPAD_BUTTON_FS_C); },
          "Left trigger and west did not press Z and C");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0);
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_WEST, false);
    Until([&] { return report().button == 0; }, "Gamepad release kept a button");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
// The game's GAMEPAD page tests a pad (SetDesktopGamepadTest): its sticks and
// triggers press, steer and point nothing meanwhile; its buttons play on.
void GamepadTestCycle() {
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    GenericPad pad;
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Gamepad did not connect as player 1 with a Nunchuk");
    Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto report = [] {
        WPADFSStatus status{};
        WPADRead(0, reinterpret_cast<WPADStatus*>(&status));
        return status;
    };
    mscharged::platform::SetDesktopGamepadTest(0);
    // Default profile: the right trigger is B, the right stick the D-pad.
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, 32767);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    for (int n = 0; n != 10; ++n) { Service(); SDL_Delay(2); }
    Check(report().button == 0, "A tested pad's trigger or stick pressed a button");
    Check(report().fsStickX == 0, "A tested pad's stick moved the Nunchuk stick");
    Check(mscharged::platform::DesktopGamepadAxes(0).value_or(std::array<Sint16, 6>{})[0] == 32767,
          "The test did not read the tested pad's left stick");
    // Every position its sticks had meanwhile, once.
    const auto path = mscharged::platform::TakeDesktopStickPath();
    Check(path.size() >= 10 && path.back()[0].x == 1.0f && path.back()[1].x == 1.0f && path.back()[0].y == 0
              && mscharged::platform::TakeDesktopStickPath().empty(),
          "The tested pad's stick positions were not kept");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    Until([&] { return report().button == WPAD_BUTTON_A; }, "A tested pad's south did not press A");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    Until([&] { return report().button == 0; }, "A tested pad kept A");
    mscharged::platform::SetDesktopGamepadTest(-1);
    Until([&] { auto r = report(); return (r.button & WPAD_BUTTON_B) && (r.button & WPAD_BUTTON_RIGHT) && r.fsStickX == 71; },
          "The pad's trigger and sticks did not play again after the test");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    Until([&] { return report().button == 0; }, "Gamepad release kept a button");
    Check(!mscharged::platform::DesktopGamepadAxes(1), "A pad that is not connected had axes");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
// The game's own processing of the Nunchuk stick (original ClampWiiStick),
// written out again: 15 counts dropped per axis, full push 56 counts further.
std::array<int, 2> GameStick(int x, int y) {
    const auto axis = [](int v) { return v < 15 && v > -15 ? 0 : v > 0 ? v - 15 : v + 15; };
    x = axis(x);
    y = axis(y);
    if (x * x + y * y > 56 * 56) {
        const float scale = 56.0f / std::sqrt(float(x * x + y * y));
        x = int(x * scale);
        y = int(y * scale);
    }
    return {x, y};
}
// Calibrated sticks (issue #284): a worn stick that rests off its centre and
// comes less far one way plays like one in order, told by its controller.
void CalibratedSticksCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    GenericPad pad;
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Gamepad did not connect as player 1 with a Nunchuk");
    Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto report = [] {
        WPADFSStatus status{};
        WPADRead(0, reinterpret_cast<WPADStatus*>(&status));
        return status;
    };
    const auto left = [&](float x, float y) {
        SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, Sint16(std::lround(x * 32767)));
        SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTY, Sint16(std::lround(y * 32767)));
    };
    const auto key = DesktopGamepads()[0].calibration;
    Check(key.id == "1234:4321" && key.shared, "A controller without a serial number is not told by its model");
    Check(GamepadCalibrationId(SDL_GetGamepadFromID(pad.id), 2).id == "1234:4321:port3"
              && !GamepadCalibrationId(SDL_GetGamepadFromID(pad.id), 2).shared,
          "One in a GameCube adapter goes by its port");
    // It rests 0.3 to the right: it walks by itself, and to the left it is
    // only pushed all the way much later than to the right.
    left(0.3f, 0);
    Until([&] { return report().fsStickX > 15; }, "The worn stick did not walk by itself");
    mscharged::ControllerCalibration worn{key.id, "Worn", {}};
    worn.sticks[0].center = {300, 0};
    worn.sticks[0].reach.fill(600);
    SetDesktopStickCalibrations({worn});
    Until([&] { return report().fsStickX == 0; }, "The calibrated stick still walks by itself");
    left(0.3f + 0.6f, 0);
    Until([&] { return report().fsStickX == 71; }, "Its edge to the right was not full tilt");
    left(0.3f - 0.6f, 0);
    Until([&] { return report().fsStickX == -71; }, "Its edge to the left was not full tilt");
    left(0.3f, 0.6f);
    Until([&] { auto r = report(); return r.fsStickX == 0 && r.fsStickY == -71; }, "Its edge down was not full tilt");
    // Half the way between the dead zones (15 and 71 %), the same both ways.
    left(0.3f + 0.6f * 0.43f, 0);
    Until([&] { auto r = report(); return GameStick(r.fsStickX, r.fsStickY)[0] == 28; }, "Half to the right is not half");
    left(0.3f - 0.6f * 0.43f, 0);
    Until([&] { auto r = report(); return GameStick(r.fsStickX, r.fsStickY)[0] == -28; }, "Half to the left is not half");
    Check(DesktopGamepadAxes(0).value_or(std::array<Sint16, 6>{})[0] == Sint16(std::lround((0.3f - 0.6f * 0.43f) * 32767)),
          "The page's axes are not the controller's own");
    // The other stick and another controller are not touched; without the
    // calibration it plays as before.
    left(0.3f, 0);
    Until([&] { return report().fsStickX == 0; }, "The calibrated stick did not come to rest");
    auto other = worn;
    other.controller = "1234:9999";
    SetDesktopStickCalibrations({other});
    Until([&] { return report().fsStickX > 15; }, "Another controller's calibration was used");
    // Pressing the D-pad with a stick, from where it rests: the right stick.
    left(0, 0);
    worn.sticks = {};
    worn.sticks[1].center = {300, 0};
    SetDesktopStickCalibrations({worn});
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, Sint16(0.55f * 32767));
    for (int n = 0; n != 10; ++n) { Service(); SDL_Delay(2); }
    Check(report().button == 0, "A calibrated stick pressed right a third of the way");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, Sint16(0.7f * 32767));
    Until([&] { return report().button == WPAD_BUTTON_RIGHT; }, "A calibrated stick did not press right half way");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    Until([&] { return report().button == 0; }, "A calibrated stick kept right pressed");
    ShutdownDesktopWpad();
    WPADShutdown();
}
// Issue #62: round dead zones, and Nunchuk counts the game turns back into
// exactly the tilt the dead zones give.
void StickDeadzoneChecks() {
    using namespace mscharged::platform;
    const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    Check(ApplyStickDeadzones(0.15f, 0, 15, 71).x == 0 && ApplyStickDeadzones(0.1f, -0.1f, 15, 71).y == 0,
          "The stick moved inside the inner dead zone");
    Check(near(ApplyStickDeadzones(0.43f, 0, 15, 71).x, 0.5f), "Tilt between the dead zones is not linear");
    Check(near(ApplyStickDeadzones(0, -0.71f, 15, 71).y, -1) && near(ApplyStickDeadzones(1, 0, 15, 71).x, 1),
          "The stick is not fully pushed from the outer dead zone on");
    const auto diagonal = ApplyStickDeadzones(1, 1, 15, 71);
    Check(near(diagonal.x, std::sqrt(0.5f)) && near(diagonal.y, std::sqrt(0.5f)),
          "A full diagonal left the round gate");
    Check(near(ApplyStickDeadzones(0.05f, 0, 0, 100).x, 0.05f), "No dead zone changed the tilt");
    float previous = 0;
    for (int n = 0; n <= 1000; ++n) {
        const auto tilt = ApplyStickDeadzones(n / 1000.0f * 0.6f, n / 1000.0f * 0.8f, 20, 90);
        const float length = std::hypot(tilt.x, tilt.y);
        Check(length + 1e-6f >= previous && length <= 1.0f + 1e-6f, "Dead zones are not monotonic");
        previous = length;
    }
    Check(NunchukStickCounts({}) == std::array<std::int8_t, 2>{0, 0}
              && NunchukStickCounts({1, 0}) == std::array<std::int8_t, 2>{71, 0}
              && NunchukStickCounts({0, -1}) == std::array<std::int8_t, 2>{0, -71},
          "Nunchuk counts at rest or fully pushed");
    for (int a = 0; a < 360; a += 3)
        for (int r = 0; r <= 100; ++r) {
            const float x = std::cos(a * 3.14159265f / 180) * r / 100, y = std::sin(a * 3.14159265f / 180) * r / 100;
            const auto counts = NunchukStickCounts({x, y});
            const auto game = GameStick(counts[0], counts[1]);
            Check(std::abs(game[0] - int(std::lround(x * 56))) <= 1 && std::abs(game[1] - int(std::lround(y * 56))) <= 1,
                  "The game does not read the tilt the dead zones gave");
        }
    // A real Nunchuk: corners at the gate's reach in all eight directions, the
    // edges between them closer in, and still fully pushed all around the rim.
    Check(OctagonNunchukStickCounts({}) == std::array<std::int8_t, 2>{0, 0}
              && OctagonNunchukStickCounts({1, 0}) == std::array<std::int8_t, 2>{96, 0}
              && OctagonNunchukStickCounts({0, -2}) == std::array<std::int8_t, 2>{0, -96}
              && OctagonNunchukStickCounts({std::sqrt(0.5f), std::sqrt(0.5f)}) == std::array<std::int8_t, 2>{68, 68},
          "Real Nunchuk corners");
    const float tilted = 22.5f * 3.14159265f / 180;
    const auto edge = OctagonNunchukStickCounts({std::cos(tilted), std::sin(tilted)});
    Check(std::abs(std::hypot(float(edge[0]), float(edge[1])) - 96 * std::cos(tilted)) < 1,
          "The real Nunchuk's gate is not octagonal");
    for (int a = 0; a < 360; ++a) {
        const float x = std::cos(a * 3.14159265f / 180), y = std::sin(a * 3.14159265f / 180);
        Check(NunchukStickPushed(OctagonNunchukStickCounts({x, y})) == 1.0f, "A real Nunchuk's rim is not fully pushed");
    }
    Check(NunchukStickPushed(OctagonNunchukStickCounts({0.15f, 0})) == 0
              && OctagonNunchukStickCounts({1, 0.15f})[1] < kNunchukStickDeadCounts,
          "The game's own dead zone along each axis");
    Check(GamepadTriggerThreshold(50) == kGamepadTriggerPressed && GamepadTriggerThreshold(10) == 3276
              && GamepadTriggerThreshold(100) == 32767,
          "Trigger press points");
}
// [gamepadN]: a gamepad's own layout reaches WPAD as configured.
void CustomGamepadCycle() {
    using namespace mscharged::platform;
    Check(ParseGamepadBinding("b | righttrigger") ==
              GamepadBinding{SDL_GAMEPAD_BUTTON_EAST, kGamepadTriggerBase + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, kGamepadNone},
          "Gamepad input names did not parse");
    // Up to three inputs, each once; a fourth is left out.
    Check(ParseGamepadBinding("dpright | rightstick_right | rightshoulder | a")
                  == GamepadBinding{SDL_GAMEPAD_BUTTON_DPAD_RIGHT, kGamepadStickBase + RightStickRight,
                                    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}
              && ParseGamepadBinding("a | b | a | x") == GamepadBinding{SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
                                                                        SDL_GAMEPAD_BUTTON_WEST}
              && FormatGamepadBinding(ParseGamepadBinding("a|b|x")) == "a | b | x",
          "Three inputs per action did not parse or format");
    {
        GamepadBinding binding = ParseGamepadBinding("a | b | x");
        RemoveGamepadInput(binding, SDL_GAMEPAD_BUTTON_SOUTH);
        const bool moved_up = binding == GamepadBinding{SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, kGamepadNone};
        const bool added = AddGamepadInput(binding, SDL_GAMEPAD_BUTTON_NORTH);
        GamepadBinding single = ParseGamepadBinding("a");
        Check(moved_up && added && GamepadBindingSize(binding) == 3 && !AddGamepadInput(binding, SDL_GAMEPAD_BUTTON_SOUTH)
                  && !AddGamepadInput(single, SDL_GAMEPAD_BUTTON_SOUTH) && GamepadBindingSize(single) == 1,
              "Inputs were not taken away or added");
    }
    Check(ParseGamepadBinding("leftx | nonsense")[0] == kGamepadNone, "A stick axis was accepted as a button");
    Check(FormatGamepadBinding(ParseGamepadBinding(" a |lefttrigger ")) == "a | lefttrigger",
          "Gamepad binding did not format back");
    std::array<std::string, mscharged::GamepadActionCount> texts{};
    texts[mscharged::GamepadActionA] = "b";
    texts[mscharged::GamepadActionB] = "a";
    texts[mscharged::GamepadActionC] = "lefttrigger";
    texts[mscharged::GamepadActionZ] = "leftshoulder";
    // The D-pad without Default's right stick, which moves the Nunchuk stick here.
    texts[mscharged::GamepadActionUp] = "dpup";
    texts[mscharged::GamepadActionDown] = "dpdown";
    texts[mscharged::GamepadActionLeft] = "dpleft";
    texts[mscharged::GamepadActionRight] = "dpright";
    const auto bindings = ParseGamepadBindings(texts);
    Check(bindings[mscharged::GamepadActionPlus] == DefaultGamepadBindings()[mscharged::GamepadActionPlus],
          "An unset gamepad action lost its default");
    connects = samples = extension_count = 0;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {1, -1, -1, -1};
    settings.gamepad_profiles[0] = {bindings, mscharged::GamepadSticks::Swapped, false, 20, 80, 30};
    GenericPad pad;
    InitializeDesktopWpad(window, settings);
    WPADInit();
    for (int n = 0; n != 4; ++n) WPADSetConnectCallback(n, Connect);
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(1, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Custom gamepad did not connect as player 2");
    Check(WPADSetDataFormat(1, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto report = [] {
        WPADFSStatus status{};
        WPADRead(1, reinterpret_cast<WPADStatus*>(&status));
        return status;
    };
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, true);
    Until([&] { return report().button == WPAD_BUTTON_A; }, "Own layout: east did not press A");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, false);
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    Until([&] { return report().button == WPAD_BUTTON_B; }, "Own layout: south did not press B");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, 32767);
    Until([&] { auto r = report(); return r.fsStickX == 71 && r.button == 0; },
          "Swapped sticks: the right stick did not move the Nunchuk stick");
    // Dead zones 20-80 %: half the way between them is half pushed.
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, Sint16(0.5f * 32767));
    Until([&] { auto r = report(); return GameStick(r.fsStickX, r.fsStickY)[0] == 28; },
          "Tilt between the dead zones did not reach the game half pushed");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, Sint16(-0.19f * 32767));
    Until([&] { return report().fsStickX == 0; }, "The stick moved inside the inner dead zone");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, Sint16(-0.85f * 32767));
    Until([&] { return report().fsStickX == -71; }, "The stick was not fully pushed past the outer dead zone");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    Until([&] { return report().fsStickX == 0; }, "Swapped sticks: the left stick still moved the Nunchuk stick");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    // Press point 30 %: a trigger 40 % in presses its button. A virtual pad's
    // trigger travels over the whole raw axis, resting at its minimum.
    const auto trigger = [](float travel) { return Sint16(std::lround(travel * 65535 - 32768)); };
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, trigger(0.4f));
    Until([&] { return report().button == WPAD_BUTTON_FS_C; }, "Own layout: left trigger did not press C");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, trigger(0.25f));
    Until([&] { return report().button == 0; }, "The trigger pressed C before its press point");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, trigger(0));
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
    Until([&] { return report().button == WPAD_BUTTON_FS_Z; }, "Own layout: left bumper did not press Z");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
    Until([&] { return report().button == 0; }, "Custom gamepad release kept a button");
    // The profile changes while the game runs (the game's GAMEPAD page): the
    // open pad plays with the new one at once.
    auto profiles = settings.gamepad_profiles;
    profiles[0] = GamepadProfile{DefaultGamepadBindings()};
    SetDesktopGamepadProfiles(profiles);
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, true);
    Until([&] { return report().button == WPAD_BUTTON_B; }, "A changed profile: east did not press B");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, false);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    Until([&] { return report().fsStickX == 71; }, "A changed profile: the left stick did not move the Nunchuk stick");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    Until([&] { auto r = report(); return r.button == 0 && r.fsStickX == 0; }, "A changed profile kept a press");
    Check(DesktopGamepads()[0].connected && DesktopGamepads()[0].type != 0, "The open pad's type was not listed");
    // A BUTTONS page waits for a press (the game's settings): the pad reports
    // nothing meanwhile; a button held when the wait began does not count,
    // the next press does, and the pad stays quiet until it is let go.
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    Until([&] { return report().button == WPAD_BUTTON_A; }, "Capture: south did not press A");
    SetDesktopGamepadCapture(0);
    Check(DesktopGamepadCaptureSlot() == 0, "Capture: the wait did not start");
    Until([&] { return report().button == 0; }, "Capture: the waiting pad still pressed A");
    for (int n = 0; n < 10; ++n) Service();
    Check(!TakeDesktopGamepadCapture(), "Capture: the button held at the start was taken");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, trigger(0.8f));
    std::optional<GamepadInput> got;
    Until([&] { return bool(got = TakeDesktopGamepadCapture()); }, "Capture: the trigger press was not taken");
    Check(*got == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER && DesktopGamepadCaptureSlot() == -1,
          "Capture: the wrong input, or the wait went on");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    for (int n = 0; n < 10; ++n) Service();
    Check(report().button == 0, "Capture: the pad pressed before its captured trigger was let go");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, trigger(0));
    for (int n = 0; n < 10; ++n) Service();
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    Until([&] { return report().button == WPAD_BUTTON_A; }, "Capture: the pad stayed quiet after the release");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    // A wait that stops (the page closed) gives the pad back once it is up.
    SetDesktopGamepadCapture(0);
    SetDesktopGamepadCapture(-1);
    Until([&] { return report().button == 0; }, "Capture: a stopped wait kept a press");
    Check(!TakeDesktopGamepadCapture(), "Capture: a stopped wait kept a press for the page");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, true);
    Until([&] { return report().button == WPAD_BUTTON_B; }, "Capture: a stopped wait kept the pad quiet");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, false);
    ShutdownDesktopWpad();
    WPADShutdown();
}
// The built-in Default follows the connected controller: a Switch Pro
// controller presses Wii A with its own A, the right face button.
void ControllerFamilyCycle() {
    using namespace mscharged::platform;
    using mscharged::GamepadActionA, mscharged::GamepadActionB, mscharged::GamepadActionOne;
    Check(DefaultGamepadBindings(GamepadFamily::Nintendo)[GamepadActionA][0] == SDL_GAMEPAD_BUTTON_EAST
              && DefaultGamepadBindings(GamepadFamily::Nintendo)[GamepadActionB][0] == SDL_GAMEPAD_BUTTON_SOUTH,
          "Nintendo default does not follow its labels");
    Check(DefaultGamepadBindings(GamepadFamily::GameCube)[GamepadActionB][0] == SDL_GAMEPAD_BUTTON_WEST
              && DefaultGamepadBindings(GamepadFamily::GameCube)[GamepadActionOne][0] == SDL_GAMEPAD_BUTTON_START
              && DefaultGamepadBindings(GamepadFamily::GameCube)[mscharged::GamepadActionMinus][0] == kGamepadNone,
          "GameCube default layout");
    // Default: the Classic Controller mod's layout, by the labels.
    {
        const auto mod = DefaultGamepadBindings(GamepadFamily::Xbox);
        const auto nintendo = DefaultGamepadBindings(GamepadFamily::Nintendo);
        Check(mod[GamepadActionOne] == ParseGamepadBinding("start | back")
                  && mod[mscharged::GamepadActionPlus] == ParseGamepadBinding("start")
                  && mod[mscharged::GamepadActionMinus] == ParseGamepadBinding("back")
                  && mod[mscharged::GamepadActionTwo] == kNoGamepadBinding
                  && mod[GamepadActionB] == ParseGamepadBinding("b | righttrigger")
                  && mod[mscharged::GamepadActionRight] == ParseGamepadBinding("dpright | rightstick_right | rightshoulder")
                  && mod[mscharged::GamepadActionC][0] == SDL_GAMEPAD_BUTTON_WEST
                  && mod[mscharged::GamepadActionShakeRemote][0] == SDL_GAMEPAD_BUTTON_NORTH
                  && mod[mscharged::GamepadActionZ][0] == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_LEFT_TRIGGER
                  && mod[mscharged::GamepadActionShakeNunchuk][0] == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER
                  && nintendo[mscharged::GamepadActionC][0] == SDL_GAMEPAD_BUTTON_NORTH
                  && nintendo[mscharged::GamepadActionShakeRemote][0] == SDL_GAMEPAD_BUTTON_WEST
                  && GamepadLayoutProfile(GamepadFamily::Xbox, mscharged::GamepadLayout::Default).sticks
                         == mscharged::GamepadSticks::Shared,
              "Default does not follow the Classic Controller mod");
    }
    // Classic 1.1: the Default of versions up to 1.1.5.
    {
        const auto classic = GamepadLayoutProfile(GamepadFamily::Xbox, mscharged::GamepadLayout::Classic);
        Check(classic.bindings[GamepadActionOne][0] == SDL_GAMEPAD_BUTTON_WEST
                  && classic.bindings[mscharged::GamepadActionShakeRemote][0]
                         == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER
                  && classic.sticks == mscharged::GamepadSticks::Split && classic.follow_controller
                  && classic.layout == mscharged::GamepadLayout::Classic
                  && DefaultGamepadBindings(GamepadFamily::GameCube, mscharged::GamepadLayout::Classic)
                             [GamepadActionOne][0] == kGamepadNone
                  && DefaultGamepadBindings(GamepadFamily::Nintendo, mscharged::GamepadLayout::Classic)
                             [GamepadActionOne][0] == SDL_GAMEPAD_BUTTON_WEST,
              "Classic 1.1 lost the old Default layout");
    }
    Check(DefaultGamepadBindings(GamepadFamily::PlayStation) == DefaultGamepadBindings(),
          "PlayStation default differs from the positional default");
    Check(GamepadFamilyOf(SDL_GAMEPAD_TYPE_PS5) == GamepadFamily::PlayStation
              && GamepadFamilyOf(SDL_GAMEPAD_TYPE_GAMECUBE) == GamepadFamily::GameCube
              && GamepadFamilyOf(SDL_GAMEPAD_TYPE_UNKNOWN) == GamepadFamily::Xbox,
          "Controller families");
    {
        using mscharged::GamepadActionRight, mscharged::GamepadActionShakeNunchuk, mscharged::GamepadActionZ;
        const auto joyL = GamepadLayoutProfile(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT, mscharged::GamepadLayout::Default);
        const auto joyR = GamepadLayoutProfile(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT, mscharged::GamepadLayout::Default);
        const auto pair = GamepadLayoutProfile(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR, mscharged::GamepadLayout::Default);
        Check(joyL.bindings == joyR.bindings
                  && joyL.bindings[GamepadActionA][0] == SDL_GAMEPAD_BUTTON_EAST
                  && joyL.bindings[GamepadActionB][0] == SDL_GAMEPAD_BUTTON_SOUTH
                  && joyL.bindings[GamepadActionZ][0] == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER
                  && joyL.bindings[GamepadActionRight][0] == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER
                  && joyL.bindings[GamepadActionShakeNunchuk][0] == SDL_GAMEPAD_BUTTON_LEFT_STICK
                  && joyL.bindings[GamepadActionOne][0] == SDL_GAMEPAD_BUTTON_START
                  && pair.bindings[GamepadActionZ][0] == kGamepadTriggerBase + SDL_GAMEPAD_AXIS_LEFT_TRIGGER,
              "Horizontal single Joy-Con layout");
    }
    std::array<std::string, mscharged::GamepadActionCount> texts{};
    texts[GamepadActionOne] = "none";
    Check(ParseGamepadBindings(texts)[GamepadActionOne][0] == kGamepadNone
              && ParseGamepadBindings(texts)[GamepadActionB][0] == SDL_GAMEPAD_BUTTON_EAST
              && FormatGamepadBinding(kNoGamepadBinding) == "none",
          "\"none\" did not leave an action without a button");

    connects = samples = extension_count = 0;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {1, -1, -1, -1};
    settings.gamepad_profiles[0].follow_controller = true;
    SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = 0x057e; d.product_id = 0x2009; // Switch Pro controller
    d.name = "Generated Nintendo Switch Pro Controller";
    d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    Check(id != 0, "Switch Pro fixture attach failed");
    SDL_Joystick* joystick = SDL_OpenJoystick(id);
    Check(joystick, "Switch Pro fixture handle failed");
    Check(SDL_GetGamepadTypeForID(id) == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO, "Fixture is not a Switch Pro type");
    InitializeDesktopWpad(window, settings);
    WPADInit();
    for (int n = 0; n != 4; ++n) WPADSetConnectCallback(n, Connect);
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(1, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Switch Pro controller did not connect as player 2");
    Check(WPADSetDataFormat(1, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto report = [] {
        WPADFSStatus status{};
        WPADRead(1, reinterpret_cast<WPADStatus*>(&status));
        return status;
    };
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_EAST, true);
    Until([&] { return report().button == WPAD_BUTTON_A; }, "Switch Pro A (right) did not press Wii A");
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_EAST, false);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    Until([&] { return report().button == WPAD_BUTTON_B; }, "Switch Pro B (bottom) did not press Wii B");
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_NORTH, true);
    Until([&] { return report().button == WPAD_BUTTON_FS_C; }, "Switch Pro X (top) did not press C");
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_NORTH, false);
    Until([&] { return report().button == 0; }, "Switch Pro release kept a button");
    ShutdownDesktopWpad();
    WPADShutdown();
    SDL_CloseJoystick(joystick);
    SDL_DetachVirtualJoystick(id);
}
// controls.mouse_pointer: the mouse adds A/B (and its pointer) to a gamepad player 1.
bool WholeWindow(void*, SDL_Window* target, mscharged::platform::DesktopDpdProjection* projection) {
    int w = 0, h = 0;
    SDL_GetWindowSize(target, &w, &h);
    *projection = {1, 0.0f, 0.0f, float(w), float(h)};
    return true;
}
void MouseButton(Uint8 button, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID = SDL_GetWindowID(window);
    e.button.which = 1;
    e.button.button = button;
    e.button.down = down;
    e.button.x = 320; e.button.y = 224;
    Check(SDL_PushEvent(&e), "Actual SDL event queue rejected mouse input");
}
// A mouse button at (x, y) of the window; false when an event filter took it.
bool MouseButtonAt(Uint8 button, bool down, float x, float y) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID = SDL_GetWindowID(window);
    e.button.which = 1;
    e.button.button = button;
    e.button.down = down;
    e.button.x = x; e.button.y = y;
    return SDL_PushEvent(&e);
}
int sStatusClicks = 0;
int sOtherCardClicks = 0;
// The host's button over the game (the status box's CANCEL): a left click on
// it never reaches the game, press or release, and its release there acts;
// beside it, and with the right button, the mouse is the player's as before.
void StatusButtonCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    InitializeDesktopWpad(window, settings);
    SetHotkeys({});
    InitializeHotkeys(window);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not connect");
    sStatusClicks = 0;
    SetHotkeyClickArea(HostClickStatus, 300, 200, 340, 240, [] { ++sStatusClicks; });
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, true, 320, 224), "A press on the host's button reached the game");
    for (int n = 0; n < 10; ++n) { Service(); SDL_Delay(2); }
    Check(Report().button == 0 && sStatusClicks == 0, "A press on the host's button pressed A or acted early");
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, false, 320, 224), "The release on the host's button reached the game");
    Check(sStatusClicks == 1, "A click on the host's button did nothing");
    // Pressed on it, released beside it: no click, the release stays out too.
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, true, 330, 230), "A second press on the button reached the game");
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, false, 10, 10), "The release of a press on the button reached the game");
    Check(sStatusClicks == 1, "A press on the button released beside it acted");
    // A second card's button: its own action. One that takes no click yet
    // (its card just came or moved under the mouse): the click does nothing
    // and still stays out of the game.
    const auto second = HostClickArea(HostClickStatus + 1);
    sOtherCardClicks = 0;
    SetHotkeyClickArea(second, 300, 150, 340, 190, [] { ++sOtherCardClicks; });
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, true, 320, 170) && !MouseButtonAt(SDL_BUTTON_LEFT, false, 320, 170),
          "A click on the second card's button reached the game");
    Check(sOtherCardClicks == 1 && sStatusClicks == 1, "A click on the second card's button acted elsewhere");
    SetHotkeyClickArea(second, 300, 150, 340, 190, [] {});
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, true, 320, 170) && !MouseButtonAt(SDL_BUTTON_LEFT, false, 320, 170),
          "A click on a card that just moved reached the game");
    for (int n = 0; n < 10; ++n) { Service(); SDL_Delay(2); }
    Check(Report().button == 0 && sOtherCardClicks == 1 && sStatusClicks == 1,
          "A click on a card that just moved acted or pressed A");
    SetHotkeyClickArea(second, 0, 0, 0, 0, nullptr);
    // Beside it: A, as without the button; its right button: B.
    Check(MouseButtonAt(SDL_BUTTON_LEFT, true, 10, 10), "A click beside the host's button was taken out");
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "A click beside the host's button did not press A");
    Check(MouseButtonAt(SDL_BUTTON_LEFT, false, 10, 10), "A release beside the host's button was taken out");
    Until([&] { return Report().button == 0; }, "A release beside the host's button kept A");
    Check(MouseButtonAt(SDL_BUTTON_RIGHT, true, 320, 224), "The right button on the host's button was taken out");
    Until([&] { return Report().button == WPAD_BUTTON_B; }, "The right button on the host's button did not press B");
    Check(MouseButtonAt(SDL_BUTTON_RIGHT, false, 320, 224), "The right button's release was taken out");
    Until([&] { return Report().button == 0; }, "The right button's release kept B");
    // Without a button every click is the game's again.
    SetHotkeyClickArea(HostClickStatus, 0, 0, 0, 0, nullptr);
    Check(MouseButtonAt(SDL_BUTTON_LEFT, true, 320, 224), "A click without the host's button was taken out");
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "A click without the host's button did not press A");
    Check(MouseButtonAt(SDL_BUTTON_LEFT, false, 320, 224), "Its release was taken out");
    Until([&] { return Report().button == 0; }, "Its release kept A");
    Check(sStatusClicks == 1, "A click acted without the host's button");
    ShutdownHotkeys();
    ShutdownDesktopWpad();
    WPADShutdown();
}
void MousePlayerCycle() {
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    settings.mouse_player_channel = 0;
    GenericPad pad;
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    for (int n = 0; n != 4; ++n) WPADSetConnectCallback(n, Connect);
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Gamepad did not connect as player 1");
    Check(WPADProbe(1, &type) != WPAD_ERR_OK, "The mouse brought its own remote");
    MouseButton(SDL_BUTTON_LEFT, true);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Left click did not press player 1's A");
    MouseButton(SDL_BUTTON_LEFT, false);
    MouseButton(SDL_BUTTON_RIGHT, true);
    Until([&] { return Report().button == WPAD_BUTTON_B; }, "Right click did not press player 1's B");
    MouseButton(SDL_BUTTON_RIGHT, false);
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, true);
    Until([&] { return Report().button == WPAD_BUTTON_B; }, "The gamepad stopped working beside the mouse");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_EAST, false);
    Until([&] { return Report().button == 0; }, "Mouse or gamepad release kept a button");
    // controls.mouse_pointer switched off and on again while the game runs.
    mscharged::platform::SetDesktopMousePlayer(-1);
    Check(!mscharged::platform::DesktopMousePoints(), "The mouse still pointed after it was switched off");
    MouseButton(SDL_BUTTON_LEFT, true);
    for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
    Check(Report().button == 0, "Left click pressed A after the mouse was switched off");
    MouseButton(SDL_BUTTON_LEFT, false);
    mscharged::platform::SetDesktopMousePlayer(0);
    Check(mscharged::platform::DesktopMousePoints(), "The mouse did not point after it was switched on");
    MouseButton(SDL_BUTTON_LEFT, true);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Left click did not press A after the mouse came back");
    MouseButton(SDL_BUTTON_LEFT, false);
    Until([&] { return Report().button == 0; }, "The mouse kept A");
    // Switched off by a click: the menus act on its press, so the release
    // comes while the mouse does not point. It must not stay held.
    MouseButton(SDL_BUTTON_LEFT, true);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Left click did not press A before the switch");
    mscharged::platform::SetDesktopMousePlayer(-1);
    MouseButton(SDL_BUTTON_LEFT, false);
    Until([&] { return Report().button == 0; }, "The mouse kept A after it was switched off");
    mscharged::platform::SetDesktopMousePlayer(0);
    for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
    Check(Report().button == 0, "The click that switched the mouse off still pressed A when it came back");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
// controls.mouse_pointer switched on while keyboard & mouse stand in: once the
// gamepad takes player 1, the mouse points and clicks for it.
void LateGamepadMouseCycle() {
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    settings.keyboard_channel = 0;
    settings.keyboard_stands_in = true;
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    mscharged::platform::SetNativeWpadReservedChannels(0b1);
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not stand in as player 1");
    mscharged::platform::SetDesktopMousePlayer(0);
    Check(mscharged::platform::DesktopKeyboardWpadChannel() == 0, "The mouse pointer ended the stand-in");
    {
        GenericPad pad;
        Until([&] { return mscharged::platform::DesktopKeyboardWpadChannel() == -1; },
              "Keyboard & mouse did not hand player 1 to the late gamepad");
        Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
              "The late gamepad did not connect as player 1");
        Check(mscharged::platform::DesktopMousePoints(), "The mouse stopped pointing with the gamepad");
        Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
        const auto report = [] {
            WPADFSStatus status{};
            WPADRead(0, reinterpret_cast<WPADStatus*>(&status));
            return status;
        };
        MouseButton(SDL_BUTTON_LEFT, true);
        Until([&] { return report().button == WPAD_BUTTON_A; }, "Left click did not press the gamepad player's A");
        MouseButton(SDL_BUTTON_LEFT, false);
        Until([&] { return report().button == 0; }, "The mouse kept A");
        mscharged::platform::ShutdownDesktopWpad();
    }
    WPADShutdown();
    mscharged::platform::SetNativeWpadReservedChannels(0);
}
// Player 1's gamepad leaves while the game runs: keyboard & mouse stand in as
// player 1 again (the owner starts it 3 s later), the mouse is theirs
// meanwhile, and the gamepad takes player 1 back, with the mouse beside it,
// when it connects again.
void PlayerOneLeavesCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    settings.keyboard_channel = 0;
    settings.keyboard_stands_in = true;
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    const auto profile = settings;
    SetNativeWpadReservedChannels(0b1);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not stand in as player 1");
    SetDesktopMousePlayer(0);
    const auto gamepadPlays = [&] {
        Until([&] { return DesktopKeyboardWpadChannel() == -1; }, "Keyboard & mouse did not hand player 1 back");
        Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
              "The gamepad did not connect as player 1");
        Check(DesktopMousePoints(), "The mouse did not point for the gamepad");
        Check(!WpadSDLChannelEmpty(0), "Player 1 counted as empty with its gamepad");
    };
    {
        GenericPad pad;
        gamepadPlays();
    }
    Until([&] { return WpadSDLChannelEmpty(0); }, "Player 1 stayed taken after its gamepad left");
    Check(StartDesktopKeyboardStandIn(0, profile), "Keyboard & mouse did not stand in for the gamepad");
    Check(!StartDesktopKeyboardStandIn(0, profile), "Keyboard & mouse stood in twice");
    Check(DesktopKeyboardStandInChannel() == 0, "The stand-in was not on player 1");
    Until([&] { return !WpadSDLChannelEmpty(0) && WPADProbe(0, &type) == WPAD_ERR_OK; },
          "Keyboard & mouse did not connect as player 1");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    Until([&] { return Report(0).button == WPAD_BUTTON_A; }, "Keyboard did not play as player 1 again");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Until([&] { return Report(0).button == 0; }, "Keyboard kept a press");
    {
        GenericPad back;
        gamepadPlays();
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
}
// Keyboard & mouse play as player 2 and player 1's gamepad leaves (PR #217):
// they move to player 1 (the owner asks for it 3 s later, outside a match) and
// go back to player 2 when the gamepad connects again.
void KeyboardMovesToPlayerOneCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    settings.keyboard_channel = 1;
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    const auto profile = settings;
    SetNativeWpadReservedChannels(0b11);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    const auto keyboardOn = [&](int channel, const char* what) {
        Until([&] { return DesktopKeyboardWpadChannel() == channel && WPADProbe(channel, &type) == WPAD_ERR_OK; },
              what);
        Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
        Until([&] { return Report(channel).button == WPAD_BUTTON_A; }, what);
        Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
        Until([&] { return Report(channel).button == 0; }, "Keyboard kept a press");
    };
    const auto gamepadPlays = [&] {
        keyboardOn(1, "Keyboard & mouse did not play as player 2");
        Check(DesktopKeyboardStandInChannel() == -1, "Keyboard & mouse still stood in with player 1's gamepad");
        Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
              "The gamepad did not connect as player 1");
    };
    {
        GenericPad pad;
        gamepadPlays();
    }
    Until([&] { return WpadSDLChannelEmpty(0); }, "Player 1 stayed taken after its gamepad left");
    Check(!StartDesktopKeyboardStandIn(0, profile), "Keyboard & mouse moved to player 1 in a match");
    Check(DesktopKeyboardWpadChannel() == 1, "Keyboard & mouse left player 2 in a match");
    Check(StartDesktopKeyboardStandIn(0, profile, true), "Keyboard & mouse did not move to player 1");
    Check(!StartDesktopKeyboardStandIn(0, profile, true), "Keyboard & mouse moved twice");
    Check(DesktopKeyboardStandInChannel() == 0, "The stand-in was not on player 1");
    keyboardOn(0, "Keyboard did not play as player 1");
    Until([&] { return WpadSDLChannelEmpty(1); }, "Player 2 stayed taken while keyboard & mouse were player 1");
    {
        GenericPad back;
        gamepadPlays();
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
}
// Keyboard & mouse stand in as player 1 while its gamepad is not connected at
// start; the gamepad takes player 1 when it connects (#168), and a pad without
// a player is never opened.
void LateGamepadCycle() {
    using mscharged::platform::DesktopKeyboardWpadChannel;
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    settings.keyboard_channel = 0;
    settings.keyboard_stands_in = true;
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    mscharged::platform::SetNativeWpadReservedChannels(0b1);
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not stand in as player 1");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    Until([&] { return Report(0).button == WPAD_BUTTON_A; }, "Keyboard did not play as player 1");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Until([&] { return Report(0).button == 0; }, "Keyboard kept a press");
    {
        GenericPad pad;
        Until([&] { return DesktopKeyboardWpadChannel() == -1; },
              "Keyboard & mouse did not hand player 1 to the late gamepad");
        Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
              "The late gamepad did not connect as player 1");
        Check(!mscharged::platform::DesktopMousePoints(), "The mouse still pointed after keyboard & mouse stopped");
        Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
        const auto report = [] {
            WPADFSStatus status{};
            WPADRead(0, reinterpret_cast<WPADStatus*>(&status));
            return status;
        };
        SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
        Until([&] { return report().button == WPAD_BUTTON_A; }, "The late gamepad did not play as player 1");
        SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
        Until([&] { return report().button == 0; }, "The late gamepad kept a press");
        Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
        for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
        Check(report().button == 0, "Keyboard still played after the gamepad took player 1");
        Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
        GenericPad extra;
        for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
        Check(!SDL_GetGamepadFromID(extra.id), "A pad without a player was opened");
        mscharged::platform::ShutdownDesktopWpad();
    }
    WPADShutdown();
    mscharged::platform::SetNativeWpadReservedChannels(0);
}
// A real gamepad comes before the keyboard's own remote in SDL's list (here an
// adapter port used late). When it takes player 1 from keyboard & mouse, their
// remote, gone by then, must not count as one more gamepad.
void StandInRemoteCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = true;
    settings.keyboard_channel = 0;
    settings.keyboard_stands_in = true;
    settings.gamepads = settings.gamepad_players = settings.free_gamepads = true;
    settings.gamepad_channels = {0, -1, -1, -1};
    SetNativeWpadReservedChannels(0b1);
    {
        GenericPad pad(0x0079, 0x1844, "Nintendo GameCube Controller");
        InitializeDesktopWpad(window, settings);
        WPADInit();
        Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
        WPADDeviceType type{};
        Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not stand in as player 1");
        SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
        Until([&] { return DesktopKeyboardWpadChannel() == -1; }, "Keyboard & mouse did not hand over player 1");
        for (int n = 0; n != 20; ++n) {
            const auto pads = DesktopGamepads();
            Check(pads[0].connected && std::none_of(pads.begin() + 1, pads.end(),
                                                    [](const DesktopGamepad& other) { return other.connected; }),
                  "The keyboard's former remote counted as a gamepad");
            Check(WPADProbe(1, &type) != WPAD_ERR_OK, "The keyboard's former remote took player 2");
            Service();
            SDL_Delay(2);
        }
        Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "The late gamepad did not connect as player 1");
        ShutdownDesktopWpad();
    }
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
}
// Mouse buttons press the keyboard actions bound to them (#62); left and right
// click are A and B while no action takes them.
// A pad outside the lineup (free_gamepads) plays as the lowest free player
// that no lineup controller keeps, like a controller switched on at a Wii;
// the lineup's gamepad still comes first in gamepad order, and a free pad
// that leaves gives its player back.
void FreeGamepadCycle() {
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = settings.free_gamepads = true;
    // Player 1 is the lineup's gamepad, player 2 the keyboard's (kept free of pads).
    settings.keyboard = true;
    settings.keyboard_channel = 1;
    settings.gamepad_channels = {0, -1, -1, -1};
    mscharged::platform::SetNativeWpadReservedChannels(0b11);
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    const auto connected = [&](int port) { return WPADProbe(port, &type) == WPAD_ERR_OK; };
    const auto pressed = [](int port) {
        WPADFSStatus status{};
        WPADRead(port, reinterpret_cast<WPADStatus*>(&status));
        return status.button;
    };
    {
        GenericPad first;
        Until([&] { return connected(0); }, "The lineup's gamepad did not connect as player 1");
        {
            GenericPad extra;
            Until([&] { return connected(2); }, "A pad outside the lineup did not take the next free player (3)");
            Check(WPADSetDataFormat(2, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
            SDL_SetJoystickVirtualButton(extra.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
            Until([&] { return pressed(2) == WPAD_BUTTON_A; }, "The free pad did not play as player 3");
            SDL_SetJoystickVirtualButton(extra.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
            Until([&] { return pressed(2) == 0; }, "The free pad kept a press");
            Check(connected(0) && connected(1), "The free pad moved a lineup player");
        }
        Until([&] { return !connected(2); }, "The free pad's player stayed taken after it left");
        GenericPad again;
        Until([&] { return connected(2); }, "A free pad did not take player 3 again");
    }
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
    mscharged::platform::SetNativeWpadReservedChannels(0);
}
// #223: Wii Remotes and keyboard & mouse hold players too. With player 1
// taken, pads outside the lineup take players 2-4 only; a fifth controller
// (an adapter in PC mode lists a pad for every port, empty or not) stays
// closed and takes the player one of them gives back.
void FullPlayersCycle(bool keyboard) {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = settings.free_gamepads = true;
    settings.keyboard = settings.nunchuk = keyboard;
    settings.keyboard_channel = keyboard ? 0 : -1;
    settings.gamepad_channels = {-1, -1, -1, -1};
    SetNativeWpadReservedChannels(0b1);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    const auto connected = [&](int port) { return WPADProbe(port, &type) == WPAD_ERR_OK; };
    {
        // Player 1: keyboard & mouse, or the lineup's Wii Remote with a Nunchuk.
        std::optional<WiiRemote> remote;
        NativeNunchukSource nunchuk{};
        if (!keyboard) {
            remote.emplace();
            SetNativeWpadFixedChannel(remote->id, 0);
            nunchuk = AttachNativeWpadNunchukSource(remote->id);
        }
        Until([&] { return connected(0); }, "Player 1 did not connect");
        Check(NativeWpadFreePlayers() == 3, "Players 2-4 were not free");
        {
            // A joystick waiting for a player counts at once.
            WiiRemote spare;
            Check(NativeWpadFreePlayers() == 2, "A waiting joystick did not take a free player");
        }
        Check(NativeWpadFreePlayers() == 3, "A joystick that left kept a free player");
        {
            std::vector<std::unique_ptr<GenericPad>> adapter;
            for (int n = 0; n != 4; ++n) adapter.push_back(std::make_unique<GenericPad>());
            Until([&] { return connected(1) && connected(2) && connected(3); }, "The pads did not take players 2-4");
            for (int n = 0; n != 10; ++n) { Service(); SDL_Delay(2); }
            int open = 0;
            for (const auto& pad : DesktopGamepads()) open += pad.connected;
            Check(open == 3 && !SDL_GetGamepadFromID(adapter[3]->id), "A fifth controller was opened");
            Check(NativeWpadFreePlayers() == 0, "A player stayed free with four players");
            // The first pad leaves: the fifth controller takes its player.
            adapter[0].reset();
            Until([&] { return SDL_GetGamepadFromID(adapter[3]->id) && connected(1); },
                  "The waiting pad did not take the free player");
            SDL_SetJoystickVirtualButton(adapter[3]->joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
            Until([&] { return Report(1).button == WPAD_BUTTON_A; }, "The waiting pad did not play as player 2");
            SDL_SetJoystickVirtualButton(adapter[3]->joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
            Until([&] { return Report(1).button == 0; }, "The waiting pad kept a press");
        }
        if (nunchuk.generation) DetachNativeWpadNunchukSource(nunchuk);
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
}
// #223: a GameCube adapter in PC mode lists all four ports, used or empty.
// With player 1 on a Wii Remote and controllers in ports 1 and 4, those two
// take players 2 and 3 in the order they are used, as the next free players
// or the lineup's gamepads 1 and 2; ports 2 and 3 take none, and the press
// that makes a port a gamepad does not reach the game.
void AdapterPortsCycle(bool lineup) {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.free_gamepads = !lineup;
    settings.gamepad_channels = lineup ? std::array<int, 4>{1, 2, -1, -1} : std::array<int, 4>{-1, -1, -1, -1};
    SetNativeWpadReservedChannels(lineup ? 0b111 : 0b1);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    const auto connected = [&](int port) { return WPADProbe(port, &type) == WPAD_ERR_OK; };
    const auto gamepads = [] {
        int open = 0;
        for (const auto& pad : DesktopGamepads()) open += pad.connected;
        return open;
    };
    {
        WiiRemote remote;
        SetNativeWpadFixedChannel(remote.id, 0);
        Until([&] { return connected(0); }, "The Wii Remote did not connect as player 1");
        Check(GamepadPortMayBeEmpty(0x0079, 0x1844) && !GamepadPortMayBeEmpty(0x045e, 0x028e),
              "Adapter ports are not told from other controllers");
        std::vector<std::unique_ptr<GenericPad>> ports;
        for (int n = 0; n != 4; ++n)
            ports.push_back(std::make_unique<GenericPad>(0x0079, 0x1844, "Nintendo GameCube Controller"));
        for (int n = 0; n != 20; ++n) { Service(); SDL_Delay(2); }
        Check(gamepads() == 0 && !connected(1) && !connected(2) && !connected(3),
              "An adapter port took a player before it was used");
        const auto use = [&](GenericPad& port, int player) {
            SDL_SetJoystickVirtualButton(port.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
            Until([&] { return connected(player); }, "A used adapter port did not take the next player");
            for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
            Check(Report(player).button == 0, "The press that made a port a gamepad reached the game");
            SDL_SetJoystickVirtualButton(port.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
            for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
            SDL_SetJoystickVirtualButton(port.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
            Until([&] { return Report(player).button == WPAD_BUTTON_A; }, "A used adapter port did not play");
            SDL_SetJoystickVirtualButton(port.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
            Until([&] { return Report(player).button == 0; }, "A used adapter port kept a press");
        };
        use(*ports[3], 1);
        use(*ports[0], 2);
        for (int n = 0; n != 20; ++n) { Service(); SDL_Delay(2); }
        Check(gamepads() == 2 && !connected(3), "An unused adapter port took a player");
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
}
// #243: which controller of a GameCube adapter in Wii U mode is in which port.
void GameCubePortChecks() {
    using namespace mscharged::platform;
    Check(IsGameCubeAdapterPad(0x057e, 0x0337) && !IsGameCubeAdapterPad(0x0079, 0x1844) &&
              !IsGameCubeAdapterPad(0x057e, 0x0306) && !IsGameCubeAdapterPad(0x057e, 0x2009),
          "Controllers in an adapter in Wii U mode are not told from others");
    GameCubePorts ports{};
    UpdateGameCubePorts(ports, nullptr, 0);
    Check(ports == GameCubePorts{} && GameCubePortOf(ports, 0) == -1, "No controller is in a port");
    GenericPad xbox;
    std::vector<std::unique_ptr<GenericPad>> pads;
    for (int n = 0; n != 5; ++n)
        pads.push_back(std::make_unique<GenericPad>(0x057e, 0x0337, "Nintendo GameCube Controller"));
    const auto index = [](const GenericPad& pad) { return SDL_GetJoystickPlayerIndexForID(pad.id); };
    // SDL gives generated controllers the first free player indices in order,
    // as its adapter driver gives the ports.
    Check(index(xbox) == 0 && index(*pads[0]) == 1 && index(*pads[2]) == 3 && index(*pads[3]) == 4,
          "The generated controllers have other player indices");
    // Another controller takes the second one's index, as an Xbox controller
    // can on Windows, and SDL gives that one another (here port 1's): its
    // port stays the one it was added in.
    Check(SDL_SetJoystickPlayerIndex(xbox.joystick, 2) && index(*pads[1]) == 0, "The index was not taken");
    const std::array<SDL_JoystickID, 3> two{xbox.id, pads[1]->id, pads[0]->id};
    UpdateGameCubePorts(ports, two.data(), int(two.size()));
    Check(ports == GameCubePorts{0, pads[0]->id, pads[1]->id, 0}, "Controllers are not in the port they were added in");
    Check(GameCubePortOf(ports, pads[1]->id) == 2 && GameCubePortOf(ports, xbox.id) == -1,
          "A controller's port is not found");
    // One with no port of its own (a second adapter) takes the first free
    // one, after the ones that have theirs; the ones there keep theirs.
    const std::array<SDL_JoystickID, 5> five{pads[3]->id, pads[2]->id, pads[1]->id, xbox.id, pads[0]->id};
    UpdateGameCubePorts(ports, five.data(), int(five.size()));
    Check(ports == GameCubePorts{pads[3]->id, pads[0]->id, pads[1]->id, pads[2]->id},
          "The controllers of a second adapter do not take the free ports");
    // Every port taken: it has none, until one is free.
    const std::array<SDL_JoystickID, 5> full{pads[4]->id, pads[3]->id, pads[2]->id, pads[1]->id, pads[0]->id};
    UpdateGameCubePorts(ports, full.data(), int(full.size()));
    Check(GameCubePortOf(ports, pads[4]->id) == -1, "A fifth controller took another's port");
    UpdateGameCubePorts(ports, full.data(), 4);
    Check(ports == GameCubePorts{pads[3]->id, pads[4]->id, pads[1]->id, pads[2]->id},
          "A port that became free was not taken");
    UpdateGameCubePorts(ports, nullptr, 0);
    Check(ports == GameCubePorts{}, "Controllers that left keep their ports");
}
// #243: a GameCube adapter in Wii U mode often stays plugged in. Its
// controllers are open and listed but play for nobody, even with a free
// player, until they are chosen for one; other gamepads still join.
// `keyboard`: keyboard & mouse alone, the default players; else a Wii Remote
// is player 1.
void GameCubeAdapterCycle(bool keyboard) {
    using namespace mscharged;
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = settings.free_gamepads = true;
    settings.keyboard = settings.nunchuk = keyboard;
    settings.keyboard_channel = keyboard ? 0 : -1;
    SetNativeWpadReservedChannels(0b1);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    const auto connected = [&](int port) { return WPADProbe(port, &type) == WPAD_ERR_OK; };
    const auto wait = [] { for (int n = 0; n != 20; ++n) { Service(); SDL_Delay(2); } };
    const auto press = [](const GenericPad& pad, bool down) {
        SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, down);
    };
    const auto plays = [&](const GenericPad& pad, int player) {
        press(pad, true);
        Until([&] { return Report(player).button == WPAD_BUTTON_A; }, "The controller does not play as that player");
        press(pad, false);
        Until([&] { return Report(player).button == 0; }, "The controller kept a press");
    };
    {
        std::optional<WiiRemote> remote;
        if (!keyboard) {
            remote.emplace();
            SetNativeWpadFixedChannel(remote->id, 0);
        }
        Until([&] { return connected(0); }, "Player 1 did not connect");
        auto left = std::make_unique<GenericPad>(0x057e, 0x0337, "Nintendo GameCube Controller");
        const auto right = std::make_unique<GenericPad>(0x057e, 0x0337, "Nintendo GameCube Controller");
        const auto slotOf = [](const GenericPad& pad) {
            return GameCubePortSlot(std::size_t(SDL_GetJoystickPlayerIndexForID(pad.id)));
        };
        const std::size_t first = slotOf(*left), second = slotOf(*right);
        Check(IsGameCubeSlot(first) && IsGameCubeSlot(second) && first != second, "The generated ports do not fit");
        Until([&] { return DesktopGamepads()[first].connected && DesktopGamepads()[second].connected; },
              "The adapter's controllers are not listed by their ports");
        wait();
        const auto listed = [&](std::size_t slot, int channel) { return DesktopGamepads()[slot].channel == channel; };
        Check(listed(first, -1) && listed(second, -1), "An adapter controller has a player nobody chose");
        Check(!connected(1) && !connected(2) && !connected(3) && NativeWpadFreePlayers() == 3,
              "An adapter controller took a free player");
        Check(DesktopGamepads()[first].name == "Nintendo GameCube Controller", "The controller's name is not listed");
        for (std::size_t slot = 0; slot < kNumberedGamepads; ++slot)
            Check(!DesktopGamepads()[slot].connected, "An adapter controller took a gamepad number");

        // A press says once that it plays for nobody, and reaches nobody.
        Check(!TakeDesktopIdleGameCubePress(), "A press was told before one");
        press(*right, true);
        std::optional<int> told;
        Until([&] { return (told = TakeDesktopIdleGameCubePress()).has_value(); }, "A press on it was not told");
        Check(GameCubePortSlot(std::size_t(*told)) == second, "Another controller's press was told");
        wait();
        Check(!TakeDesktopIdleGameCubePress() && Report(0).button == 0 && !connected(1),
              "A press was told twice, reached the game or joined");
        press(*right, false);
        wait();
        press(*right, true);
        wait();
        Check(!TakeDesktopIdleGameCubePress(), "A second press was told too");
        press(*right, false);
        wait();

        // Other gamepads join as before, as gamepad 1.
        {
            GenericPad pad;
            Until([&] { return connected(1); }, "A gamepad beside the adapter did not join");
            Check(listed(0, 1) && listed(first, -1), "The gamepad that joined is not gamepad 1");
            plays(pad, 1);
        }
        Until([&] { return !connected(1); }, "The gamepad's player stayed taken");
        wait();
        Check(!connected(1), "An adapter controller took the player a gamepad left");

        // Chosen for player 2, the other still plays for nobody.
        settings.gamecube_channels[second - kNumberedGamepads] = 1;
        SetNativeWpadReservedChannels(0b11);
        SetDesktopPlayers(settings);
        Until([&] { return connected(1); }, "The chosen controller did not connect");
        Check(listed(second, 1) && listed(first, -1), "The chosen controller's player is not listed");
        plays(*right, 1);
        wait();
        Check(!connected(2) && !TakeDesktopIdleGameCubePress(), "Choosing one brought the other in, or its press was told");

        // Both chosen. The first leaves and comes back (the same port): it
        // plays as the same player again.
        settings.gamecube_channels[first - kNumberedGamepads] = 2;
        SetNativeWpadReservedChannels(0b111);
        SetDesktopPlayers(settings);
        Until([&] { return connected(2); }, "The second chosen controller did not connect");
        plays(*left, 2);
        left.reset();
        Until([&] { return !connected(2); }, "The controller that left kept its player");
        Check(!DesktopGamepads()[first].connected && listed(second, 1), "The controller that left is still listed");
        plays(*right, 1);
        left = std::make_unique<GenericPad>(0x057e, 0x0337, "Nintendo GameCube Controller");
        Check(slotOf(*left) == first, "The generated controller came back in another port");
        Until([&] { return connected(2); }, "The controller that came back did not take its player");
        plays(*left, 2);

        // Taken out while A is held (the press that chose OFF): it sits out,
        // and only a new press is told.
        press(*right, true);
        Until([&] { return Report(1).button == WPAD_BUTTON_A; }, "The controller does not press A");
        settings.gamecube_channels.fill(-1);
        settings.gamecube_channels[first - kNumberedGamepads] = 1;
        SetNativeWpadReservedChannels(0b11);
        SetDesktopPlayers(settings);
        Until([&] { return listed(first, 1) && listed(second, -1) && connected(1); }, "The players did not change");
        wait();
        Check(!TakeDesktopIdleGameCubePress() && !connected(2), "The press that chose OFF was told, or it joined again");
        press(*right, false);
        for (int n = 0; n != 5; ++n) { Service(); Check(!TakeDesktopIdleGameCubePress(), "A release was told"); SDL_Delay(2); }
        press(*right, true);
        Until([&] { return (told = TakeDesktopIdleGameCubePress()).has_value(); }, "A later press was not told");
        Check(GameCubePortSlot(std::size_t(*told)) == second, "Another controller's press was told");
        press(*right, false);
        wait();
        plays(*left, 1);

        // Plugged in again it is told again, but not while another window has
        // the focus.
        Event(SDL_EVENT_WINDOW_FOCUS_LOST);
        {
            const GenericPad third(0x057e, 0x0337, "Nintendo GameCube Controller");
            Until([&] { return DesktopGamepads()[slotOf(third)].connected; }, "A third controller is not listed");
            wait();
            Check(!TakeDesktopIdleGameCubePress(), "A press was told before one");
            press(third, true);
            wait();
            Check(!TakeDesktopIdleGameCubePress(), "A press was told while another window has the focus");
            Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
            Until([&] { return TakeDesktopIdleGameCubePress().has_value(); }, "A press was not told with the focus back");
        }
        wait();
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    // A lineup without free gamepads: only the chosen port's controller is
    // opened, the other stays closed.
    settings.keyboard = settings.nunchuk = false;
    settings.keyboard_channel = -1;
    settings.free_gamepads = false;
    {
        const GenericPad left(0x057e, 0x0337, "Nintendo GameCube Controller");
        const GenericPad right(0x057e, 0x0337, "Nintendo GameCube Controller");
        const auto port = [](const GenericPad& pad) { return std::size_t(SDL_GetJoystickPlayerIndexForID(pad.id)); };
        settings.gamecube_channels.fill(-1);
        settings.gamecube_channels[port(right)] = 0;
        SetNativeWpadReservedChannels(0b1);
        InitializeDesktopWpad(window, settings);
        WPADInit();
        Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
        Until([&] { return connected(0); }, "The lineup's adapter controller did not connect");
        plays(right, 0);
        wait();
        Check(!SDL_GetGamepadFromID(left.id) && !connected(1), "A controller nobody chose was opened");
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
    // A channel that does not exist is refused.
    settings.gamecube_channels.fill(4);
    bool refused = false;
    try { InitializeDesktopWpad(window, settings); } catch (const std::invalid_argument&) { refused = true; }
    Check(refused, "A player outside the Wii's was accepted");
}
// The game's PLAYERS page changes the players while the game runs
// (SetDesktopPlayers): keyboard & mouse and a gamepad swap players, keyboard
// & mouse stop playing, and a gamepad without a player sits out (still open,
// not a free player) until it is chosen again.
void LivePlayersCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = settings.free_gamepads = true;
    settings.keyboard = true;
    settings.keyboard_channel = 0;
    settings.gamepad_channels = {1, -1, -1, -1};
    SetNativeWpadReservedChannels(0b11);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    const auto connected = [&](int port) { return WPADProbe(port, &type) == WPAD_ERR_OK; };
    const auto keyboardOn = [&](int port) {
        Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
        Until([&] { return Report(port).button == WPAD_BUTTON_A; }, "Keyboard & mouse did not play as that player");
        Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
        Until([&] { return Report(port).button == 0; }, "Keyboard kept a press");
    };
    {
        GenericPad pad;
        const auto padOn = [&](int port) {
            SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
            Until([&] { return Report(port).button == WPAD_BUTTON_A; }, "The gamepad did not play as that player");
            SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
            Until([&] { return Report(port).button == 0; }, "The gamepad kept a press");
        };
        Until([&] { return connected(0) && connected(1); }, "Keyboard & mouse and the gamepad did not connect");
        keyboardOn(0);
        padOn(1);
        Check(DesktopGamepads()[0].connected && DesktopGamepads()[0].channel == 1, "The gamepad's player is not listed");

        // They swap: the gamepad is player 1, keyboard & mouse player 2.
        settings.keyboard_channel = 1;
        settings.gamepad_channels = {0, -1, -1, -1};
        SetDesktopPlayers(settings);
        Until([&] { return DesktopKeyboardWpadChannel() == 1 && DesktopGamepads()[0].channel == 0; },
              "The swap did not move both players");
        Until([&] { return connected(0) && connected(1); }, "The swapped players did not connect again");
        padOn(0);
        keyboardOn(1);

        // Keyboard & mouse stop playing: player 2 leaves.
        settings.keyboard = false;
        settings.keyboard_channel = -1;
        SetNativeWpadReservedChannels(0b1);
        SetDesktopPlayers(settings);
        Until([&] { return !connected(1); }, "Keyboard & mouse kept player 2");
        Check(DesktopKeyboardWpadChannel() == -1, "Keyboard & mouse still have a player");
        padOn(0);

        // The gamepad sits out, keyboard & mouse are player 1 again: the
        // pad stays open but is no free player.
        settings.keyboard = true;
        settings.keyboard_channel = 0;
        settings.gamepad_channels = {-1, -1, -1, -1};
        SetDesktopPlayers(settings);
        Until([&] { return DesktopKeyboardWpadChannel() == 0 && DesktopGamepads()[0].channel == -1; },
              "The gamepad did not sit out");
        Check(DesktopGamepads()[0].connected, "The gamepad that sits out was closed");
        for (int n = 0; n != 10; ++n) { Service(); SDL_Delay(2); }
        Check(!connected(1) && !connected(2), "The gamepad that sits out joined as a free player");
        keyboardOn(0);

        // Chosen again: it plays as player 2.
        settings.gamepad_channels = {1, -1, -1, -1};
        SetNativeWpadReservedChannels(0b11);
        SetDesktopPlayers(settings);
        Until([&] { return connected(1); }, "The gamepad chosen again did not connect");
        padOn(1);
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
}
// A click on the PLAYERS page gives player 1 to a gamepad the mouse does not
// point for: its release is never seen, and keyboard & mouse that play again
// later do not still press A.
void ChoosingClickCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = settings.free_gamepads = true;
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    settings.keyboard_channel = 0;
    SetNativeWpadReservedChannels(0b1);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    const auto connected = [&] { return WPADProbe(0, &type) == WPAD_ERR_OK; };
    Until(connected, "Keyboard & mouse did not connect");
    {
        GenericPad pad;
        Until([&] { return DesktopGamepads()[0].connected; }, "The gamepad was not opened");
        MouseButton(SDL_BUTTON_LEFT, true);
        Until([&] { return Report(0).button == WPAD_BUTTON_A; }, "Left click did not press A");
        settings.keyboard = settings.mouse = false;
        settings.keyboard_channel = -1;
        settings.gamepad_channels = {0, -1, -1, -1};
        SetDesktopPlayers(settings);
        MouseButton(SDL_BUTTON_LEFT, false);
        Until([&] { return DesktopGamepads()[0].channel == 0 && connected() && Report(0).button == 0; },
              "The gamepad did not become player 1");
        settings.keyboard = settings.mouse = true;
        settings.keyboard_channel = 0;
        settings.gamepad_channels = {-1, -1, -1, -1};
        SetDesktopPlayers(settings);
        Until([&] { return DesktopKeyboardWpadChannel() == 0 && connected(); }, "Keyboard & mouse did not play again");
        for (int n = 0; n != 10; ++n) { Service(); SDL_Delay(2); }
        Check(Report(0).button == 0, "The click that chose the gamepad still pressed A for keyboard & mouse");
    }
    ShutdownDesktopWpad();
    WPADShutdown();
    SetNativeWpadReservedChannels(0);
}
void MouseKeysCycle() {
    using namespace mscharged::platform;
    Check(ParseKeyBinding("mouse 4 | Return") == KeyBinding{kMouseKeyBase + SDL_BUTTON_X1, SDL_SCANCODE_RETURN}
              && FormatKeyBinding(ParseKeyBinding("Mouse Middle|mouse 5")) == "Mouse Middle | Mouse 5"
              && FormatKeyBinding(ParseKeyBinding("mouse left | MOUSE RIGHT")) == "Mouse Left | Mouse Right"
              && MouseButtonOf(MouseKeyInput(SDL_BUTTON_LEFT)) == SDL_BUTTON_LEFT
              && MouseKeyInput(SDL_BUTTON_X2 + 1) == kKeyNone && MouseButtonOf(SDL_SCANCODE_A) == 0,
          "Mouse button names");
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    settings.keys[mscharged::KeyActionOne] = ParseKeyBinding("Mouse 4");
    settings.keys[mscharged::KeyActionB] = ParseKeyBinding("Escape | Mouse 5");
    settings.keys[mscharged::KeyActionUp] = ParseKeyBinding("Mouse Middle");
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not connect");
    MouseButton(SDL_BUTTON_X1, true);
    Until([&] { return Report().button == WPAD_BUTTON_1; }, "Mouse 4 bound to 1 did not press 1");
    MouseButton(SDL_BUTTON_X1, false);
    MouseButton(SDL_BUTTON_X2, true);
    Until([&] { return Report().button == WPAD_BUTTON_B; }, "Mouse 5 as B's second input did not press B");
    MouseButton(SDL_BUTTON_X2, false);
    MouseButton(SDL_BUTTON_MIDDLE, true);
    Until([&] { return Report().button == WPAD_BUTTON_UP; }, "Middle click bound to up did not press up");
    MouseButton(SDL_BUTTON_MIDDLE, false);
    MouseButton(SDL_BUTTON_LEFT, true);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Left click stopped pressing A");
    MouseButton(SDL_BUTTON_LEFT, false);
    MouseButton(SDL_BUTTON_RIGHT, true);
    Until([&] { return Report().button == WPAD_BUTTON_B; }, "Right click stopped pressing B");
    MouseButton(SDL_BUTTON_RIGHT, false);
    Until([&] { return Report().button == 0; }, "A mouse button release kept a press");
    ShutdownDesktopWpad();
    WPADShutdown();
    // Left and right click bound to actions press those, and no longer A or B.
    settings.keys[mscharged::KeyActionTwo] = ParseKeyBinding("Mouse Left");
    settings.keys[mscharged::KeyActionA] = ParseKeyBinding("Return | Mouse Right");
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not reconnect");
    MouseButton(SDL_BUTTON_LEFT, true);
    Until([&] { return Report().button == WPAD_BUTTON_2; }, "Left click bound to 2 did not press only 2");
    MouseButton(SDL_BUTTON_LEFT, false);
    MouseButton(SDL_BUTTON_RIGHT, true);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Right click bound to A did not press only A");
    MouseButton(SDL_BUTTON_RIGHT, false);
    Until([&] { return Report().button == 0; }, "A bound click release kept a press");
    ShutdownDesktopWpad();
    WPADShutdown();
}
void MouseMotion(float x, float y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = SDL_GetWindowID(window);
    e.motion.which = 1;
    e.motion.x = x; e.motion.y = y;
    Check(SDL_PushEvent(&e), "Actual SDL event queue rejected mouse motion");
}
// The host panel (F1 or HOME): HOME is the panel's, and while it holds the
// game sees the player stand still while the panel reads the buttons.
void PanelHoldCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not connect");
    Check(DesktopKeyboardWpadChannel() == 0, "The keyboard remote's channel is not player 1's");
    SetNativeWpadHomeTaken(true);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_HOME);
    std::uint32_t homes = 0;
    Until([&] { homes |= TakeNativeWpadHomePresses(); return homes == 1u; }, "HOME did not go to the panel");
    Check(!(Report().button & WPAD_BUTTON_HOME), "HOME still reached the game");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_HOME);
    Check(WPADControlDpd(0, WPAD_DPD_STANDARD, nullptr) == WPAD_ERR_OK, "Pointer camera request was rejected");
    Until([&] { return bool(WPADIsDpdEnabled(0)); }, "Pointer camera did not turn on");
    MouseMotion(100, 100);
    Until([&] { return Report().obj[0].size != 0; }, "The mouse did not point");
    const DPDObject pointed = Report().obj[0];
    SetNativeWpadPanelHold(true);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    std::uint16_t pressed = 0;
    Until([&] { pressed |= TakeNativeWpadPanelButtons().pressed[0]; return (pressed & WPAD_BUTTON_A) != 0; },
          "The panel did not read A");
    Check(Report().button == 0, "A reached the game while the panel held");
    MouseMotion(500, 300);
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    Check(Report().obj[0].x == pointed.x && Report().obj[0].y == pointed.y, "The game's pointer moved under the panel");
    Check(PressNativeWpadButton(0, WPAD_BUTTON_1) == 0, "The panel's pause press found no player");
    Until([&] { return Report().button == WPAD_BUTTON_1; }, "The game did not see the panel's 1");
    Until([&] { return Report().button == 0; }, "The panel's 1 stayed down");
    // Closed with Return still down: the game sees it only once released.
    SetNativeWpadPanelHold(false);
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    Check(Report().button == 0, "A button held through the panel reached the game");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    // A few reports with every button up end the hold for the game.
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    Until([&] { return Report().obj[0].x != pointed.x; }, "The pointer stayed still after the panel");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "A did not reach the game after the panel");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Until([&] { return Report().button == 0; }, "A release after the panel kept A");
    Check(PressNativeWpadButton(0, WPAD_BUTTON_1) == -1, "A button was pressed without the panel");
    SetNativeWpadHomeTaken(false);
    ShutdownDesktopWpad();
    WPADShutdown();
}
// A replay plays: held from before the game's first report, the game sees the
// player stand still and point nowhere (no skip, no pause), whatever the
// keyboard, the Nunchuk keys or the mouse do; a card still reads its presses,
// and the panel presses nothing for the game.
void WatchHoldCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = settings.nunchuk = true;
    settings.pointer_projection = WholeWindow;
    SetNativeWpadWatchHold(true);
    InitializeDesktopWpad(window, settings);
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Keyboard & mouse with its Nunchuk did not connect under the replay's hold");
    Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    Check(WPADControlDpd(0, WPAD_DPD_STANDARD, nullptr) == WPAD_ERR_OK, "Pointer camera request was rejected");
    Until([&] { return bool(WPADIsDpdEnabled(0)); }, "Pointer camera did not turn on");
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    const WPADFSStatus still = FreestyleReport();
    MouseMotion(100, 100);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN); // A
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_Z);      // 1: the game's pause
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W);      // the Nunchuk stick up
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_E);      // a Remote shake
    std::uint32_t pauses = 0;
    for (int n = 0; n < 40; ++n) {
        Service();
        pauses |= TakeNativeWpadPausePresses();
        const WPADFSStatus report = FreestyleReport();
        Check(report.err == WPAD_ERR_OK && report.button == 0, "A button reached the game while a replay plays");
        Check(report.fsStickX == 0 && report.fsStickY == 0, "The Nunchuk stick moved while a replay plays");
        Check(report.obj[0].size == 0 && report.obj[1].size == 0, "The mouse pointed while a replay plays");
        Check(report.accX == still.accX && report.accY == still.accY && report.accZ == still.accZ,
              "The Remote moved while a replay plays");
        SDL_Delay(2);
    }
    ++checks;
    Check(pauses == 0, "The game's pause counted while a replay plays");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_E);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_W);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_Z);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    // A card over the replay reads A; closed, the replay still holds.
    SetNativeWpadHold(true);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    int a = 0;
    Until([&] { a += TakeNativeWpadHeldPresses().a; return a == 1; }, "A card did not read A over a replay");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    SetNativeWpadHold(false);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    Check(Report().button == 0, "A reached the game after a card closed over a replay");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    SetNativeWpadPanelHold(true);
    Check(PressNativeWpadButton(0, WPAD_BUTTON_1) == -1, "The panel pressed the game's pause during a replay");
    SetNativeWpadPanelHold(false);
    // Released (a test's own end), the player's input reaches the game again.
    SetNativeWpadWatchHold(false);
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "A did not reach the game after the replay's hold");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Until([&] { return FreestyleReport().obj[0].size != 0; }, "The mouse did not point after the replay's hold");
    ShutdownDesktopWpad();
    WPADShutdown();
}
void NunchukCycle() {
    connects = samples = extension_count = 0;
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.nunchuk = true;
    bool rejected = false;
    try { mscharged::platform::InitializeDesktopWpad(window, settings); }
    catch (const std::invalid_argument&) { rejected = true; }
    Check(rejected, "A Nunchuk was attached without the keyboard remote");
    settings.keyboard = true;
    mscharged::platform::InitializeDesktopWpad(window, settings);
    WPADInit();
    for (int n = 0; n != 4; ++n) {
        WPADSetConnectCallback(n, Connect);
        WPADSetExtensionCallback(n, Extension);
        WPADSetSamplingCallback(n, Sample);
    }
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return connects == 1 && WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Virtual Nunchuk did not complete the original extension sequence");
    Check(extension_count == 2 && extensions[0] == WPAD_DEV_INITIALIZING && extensions[1] == WPAD_DEV_FREESTYLE,
          "Extension callbacks skipped INITIALIZING or FREESTYLE");
    WPADAccGravityUnit unit{};
    WPADGetAccGravityUnit(0, WPAD_ACC_GRAVITY_UNIT_FS, &unit);
    Check(unit.x == 200 && unit.y == 200 && unit.z == 200, "Identified Nunchuk lacks its nominal calibration");

    // Core formats carry no extension bytes and copy only the core layout.
    // A, pressed with C, proves the report was latched after both presses.
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_C);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    unsigned char raw[sizeof(WPADFSStatus)];
    Until([&] {
        std::memset(raw, 0xA5, sizeof raw);
        WPADRead(0, reinterpret_cast<WPADStatus*>(raw));
        const auto* core = reinterpret_cast<WPADStatus*>(raw);
        return core->err == WPAD_ERR_OK && core->dev == WPAD_DEV_FREESTYLE && (core->button & WPAD_BUTTON_A);
    }, "Core-format report lost the identified device or remote A");
    for (std::size_t n = sizeof(WPADStatus); n != sizeof raw; ++n)
        Check(raw[n] == 0xA5, "Core-format read copied the freestyle layout");
    Check(reinterpret_cast<WPADStatus*>(raw)->button == WPAD_BUTTON_A, "Core format reported a Nunchuk button");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_C);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);

    Check(WPADSetDataFormat(0, WPAD_FMT_CLASSIC_BTN_ACC_DPD) == WPAD_ERR_INVALID,
          "Classic format admitted without a classic device");
    Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    Until([&] { auto r = FreestyleReport(); return r.fsAccZ == 200; }, "Freestyle report lacks level gravity");
    auto idle = FreestyleReport();
    Check(idle.fsStickX == 0 && idle.fsStickY == 0 && idle.fsAccX == 0 && idle.fsAccY == 0 && idle.button == 0,
          "Idle Nunchuk manufactured input");
    auto stick = [&](int x, int y, const char* message) {
        Until([&] { auto r = FreestyleReport(); return r.fsStickX == x && r.fsStickY == y; }, message);
    };
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W);
    stick(0, 100, "W did not push the stick fully up");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_D);
    stick(71, 71, "W+D left the circular gate");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A);
    stick(0, 100, "Opposite A+D did not cancel");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_A);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_D);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_W);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_S);
    stick(0, -100, "S did not push the stick fully down");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_S);
    stick(0, 0, "Released stick kept a deflection");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_C);
    Until([&] { return FreestyleReport().button == WPAD_BUTTON_FS_C; }, "C did not press Nunchuk C");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_V);
    Until([&] { return FreestyleReport().button == (WPAD_BUTTON_FS_C | WPAD_BUTTON_FS_Z); },
          "V did not press Nunchuk Z");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_C);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_V);
    // Q flicks the Nunchuk and E the Remote along X: +2.5 g, then -2.5 g, then
    // rest. A tap released before the next service still flicks once.
    Until([&] { auto r = FreestyleReport(); return r.accX == 0 && r.accZ == 100; }, "Remote is not level at rest");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_Q);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_Q);
    Until([&] { return FreestyleReport().fsAccX == 500; }, "Q did not flick the Nunchuk");
    Check(FreestyleReport().accX == 0, "A Nunchuk flick moved the Remote");
    Until([&] { return FreestyleReport().fsAccX == -500; }, "The Nunchuk flick did not swing back");
    Until([&] { auto r = FreestyleReport(); return r.fsAccX == 0 && r.fsAccZ == 200; },
          "The Nunchuk flick did not come to rest");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_E);
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_E);
    Until([&] { return FreestyleReport().accX == -250; }, "E did not flick the Remote");
    Check(FreestyleReport().fsAccX == 0, "A Remote flick moved the Nunchuk");
    Until([&] { return FreestyleReport().accX == 250; }, "The Remote flick did not swing back");
    Until([&] { auto r = FreestyleReport(); return r.accX == 0 && r.accZ == 100; },
          "The Remote flick did not come to rest");
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN);
    Until([&] { return FreestyleReport().button == WPAD_BUTTON_A; }, "Remote A changed with the Nunchuk");
    Event(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W);
    Event(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_C);
    stick(0, 100, "Stick did not move before focus loss");
    Event(SDL_EVENT_WINDOW_FOCUS_LOST);
    Until([&] { auto r = FreestyleReport(); return r.fsStickY == 0 && r.button == 0 && r.fsAccZ == 200; },
          "Focus loss retained a Nunchuk deflection or press");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
// Stick directions as buttons (issue #14): the right stick presses the D-pad.
void StickDirectionCycle() {
    using namespace mscharged::platform;
    Check(ParseGamepadBinding("dpup | rightstick_up") ==
              GamepadBinding{SDL_GAMEPAD_BUTTON_DPAD_UP, kGamepadStickBase + RightStickUp, kGamepadNone}
              && ParseGamepadInput("leftstick_left") == kGamepadStickBase + LeftStickLeft
              && ParseGamepadInput("rightstick") == SDL_GAMEPAD_BUTTON_RIGHT_STICK
              && FormatGamepadBinding(ParseGamepadBinding("dpright|rightstick_right")) == "dpright | rightstick_right",
          "Stick direction names did not parse or format");
    std::array<std::string, mscharged::GamepadActionCount> texts{};
    texts[mscharged::GamepadActionUp] = "dpup | rightstick_up";
    texts[mscharged::GamepadActionDown] = "dpdown | rightstick_down";
    texts[mscharged::GamepadActionLeft] = "dpleft | rightstick_left";
    texts[mscharged::GamepadActionRight] = "dpright | rightstick_right";
    connects = samples = extension_count = 0;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {1, -1, -1, -1};
    settings.gamepad_profiles[0] = GamepadProfile{ParseGamepadBindings(texts)};
    GenericPad pad;
    InitializeDesktopWpad(window, settings);
    WPADInit();
    for (int n = 0; n != 4; ++n) WPADSetConnectCallback(n, Connect);
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(1, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Stick-direction gamepad did not connect as player 2");
    Check(WPADSetDataFormat(1, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto report = [] {
        WPADFSStatus status{};
        WPADRead(1, reinterpret_cast<WPADStatus*>(&status));
        return status;
    };
    const auto stick = [&](float x, float y) {
        SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, Sint16(std::lround(x * 32767)));
        SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTY, Sint16(std::lround(y * 32767)));
    };
    const auto settle = [] { for (int n = 0; n < 10; ++n) { Service(); SDL_Delay(2); } };
    stick(0, -1);
    Until([&] { return report().button == WPAD_BUTTON_UP; }, "Right stick up did not press D-pad up");
    stick(0, -0.45f);
    settle();
    Check(report().button == WPAD_BUTTON_UP, "Up was let go above 40 % of the stick's travel");
    stick(0, -0.35f);
    Until([&] { return report().button == 0; }, "Up stayed pressed below 40 % of the stick's travel");
    stick(0, -0.45f);
    settle();
    Check(report().button == 0, "Up was pressed below half the stick's travel");
    stick(0.8f, -0.8f);
    Until([&] { return report().button == (WPAD_BUTTON_UP | WPAD_BUTTON_RIGHT); },
          "Right stick up-right did not press up and right");
    stick(-1, 0);
    Until([&] { return report().button == WPAD_BUTTON_LEFT; }, "Right stick left did not press D-pad left");
    stick(0, 1);
    Until([&] { return report().button == WPAD_BUTTON_DOWN; }, "Right stick down did not press D-pad down");
    stick(0, 0);
    Until([&] { return report().button == 0; }, "The resting stick kept a D-pad direction");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
    Until([&] { return report().button == WPAD_BUTTON_UP; }, "The D-pad stopped pressing up beside the stick");
    SDL_SetJoystickVirtualButton(pad.joystick, SDL_GAMEPAD_BUTTON_DPAD_UP, false);
    Until([&] { return report().button == 0; }, "D-pad release kept a button");
    ShutdownDesktopWpad();
    WPADShutdown();
}
// The gyro pointer's own sums (issue #14): readings 10 ms apart, SDL's axes.
void GyroPointerChecks() {
    using namespace mscharged::platform;
    constexpr float degree = 3.14159265f / 180.0f;
    const std::array<float, 3> flat{0.0f, 9.80665f, 0.0f};
    std::uint64_t ns = 1'000'000'000;
    const auto feed = [&](GyroMotion& motion, std::array<float, 3> rate, float seconds,
                          const std::array<float, 3>* accel) {
        for (int n = 0; n < int(std::lround(seconds * 100)); ++n) {
            ns += 10'000'000;
            if (accel) AddAccelReading(motion, accel->data(), ns);
            AddGyroReading(motion, rate.data(), ns);
        }
    };
    // Everything a motion has left to show, taken 10 ms at a time.
    const auto shown = [](GyroMotion& motion) {
        GyroTurn sum;
        for (int n = 0; n < 300; ++n) {
            const auto turn = TakeGyroTurn(motion, 0.01f);
            sum.yaw += turn.yaw;
            sum.pitch += turn.pitch;
        }
        return sum;
    };
    const auto start = [&](const std::array<float, 3>* accel = nullptr) {
        GyroMotion motion;
        feed(motion, {}, 0.01f, accel);
        (void)shown(motion);
        return motion;
    };
    // Turning right 5 degrees moves the pointer a fifth of the way across (25 per picture).
    auto motion = start(&flat);
    feed(motion, {0, -5 * degree, 0}, 1.0f, &flat);
    float x = 0.5f, y = 0.5f;
    MoveGyroPointer(x, y, shown(motion), 100, 0.5625f);
    Check(std::fabs(x - 0.7f) < 0.002f && std::fabs(y - 0.5f) < 1e-5f,
          "A 5 degree turn right did not move the pointer a fifth of the picture right");
    // Up and down take the same angle per distance: 2.5 degrees up at 200 %
    // on a 16:9 picture is 2.5 / (12.5 * 0.5625) of its height.
    feed(motion, {5 * degree, 0, 0}, 0.5f, &flat);
    x = y = 0.5f;
    MoveGyroPointer(x, y, shown(motion), 200, 0.5625f);
    Check(std::fabs(y - (0.5f - 2.5f / (12.5f * 0.5625f))) < 0.002f && std::fabs(x - 0.5f) < 1e-5f,
          "Tilting up did not move the pointer up by the same angle per distance");
    // Rolling a flat controller does not move the pointer.
    feed(motion, {0, 0, 10 * degree}, 1.0f, &flat);
    const auto rolled = shown(motion);
    Check(std::fabs(rolled.yaw) < 1e-5f && std::fabs(rolled.pitch) < 1e-5f, "Rolling a flat controller pointed");
    // Held with its front 45 degrees up, a turn about the room's vertical
    // still moves the pointer the whole amount.
    const float c = std::sqrt(0.5f);
    const std::array<float, 3> tilted{0.0f, 9.80665f * c, -9.80665f * c};
    auto held = start(&tilted);
    feed(held, {0, -5 * degree * c, 5 * degree * c}, 1.0f, &tilted);
    x = y = 0.5f;
    MoveGyroPointer(x, y, shown(held), 100, 0.5625f);
    Check(std::fabs(x - 0.7f) < 0.002f && std::fabs(y - 0.5f) < 1e-5f,
          "A tilted controller turning about the vertical did not point the whole amount");
    // A gyro that reads 1 degree a second at rest: after a while still, its
    // offset is taken off and the pointer stops creeping.
    auto resting = start(&flat);
    feed(resting, {0, 1 * degree, 0}, 5.0f, &flat);
    (void)shown(resting);
    feed(resting, {0, 1 * degree, 0}, 5.0f, &flat);
    x = y = 0.5f;
    MoveGyroPointer(x, y, shown(resting), 100, 0.5625f);
    Check(std::fabs(x - 0.5f) < 0.01f && std::fabs(resting.bias[1] - 1 * degree) < 0.2f * degree,
          "The gyro's offset at rest was not taken off");
    // Moving faster than 2 degrees a second is never taken for an offset.
    auto moving = start(&flat);
    feed(moving, {0, -3 * degree, 0}, 5.0f, &flat);
    Check(moving.bias[1] == 0.0f && std::fabs(shown(moving).yaw + 15 * degree) < 0.1f * degree,
          "A slow steady turn was taken for the gyro's offset");
    // Readings after a gap (a pause, a reconnect) add no turn.
    ns += 500'000'000;
    const float fast[3]{0, 90 * degree, 0};
    AddGyroReading(moving, fast, ns);
    Check(std::fabs(shown(moving).yaw) < 1e-6f, "A reading after a gap added a turn");
    // The pointer stops at the edges; speeds stay within 25-300 %.
    x = y = 0.5f;
    MoveGyroPointer(x, y, {-90 * degree, -90 * degree}, 100, 0.5625f);
    Check(x == 1.0f && y == 1.0f, "The pointer left the picture");
    float a = 0.5f, b = 0.5f, ay = 0.5f, by = 0.5f;
    MoveGyroPointer(a, ay, {1 * degree, 0}, 1000, 0.75f);
    MoveGyroPointer(b, by, {1 * degree, 0}, 300, 0.75f);
    Check(a == b, "Gyro speed was not kept within its range");
    // Readings 4 ms apart handed over in bunches of 20 ms every other 10 ms
    // still move the pointer evenly, at the turning speed, and in the end
    // exactly as far as the controller turned. It stops with the controller.
    auto even = start(&flat);
    const float right[3]{0, -30 * degree, 0}, still[3]{};
    float total = 0, least = 1, most = 0;
    for (int take = 0; take < 100; ++take) {
        if (take % 2 == 0)
            for (int n = 0; n < 5; ++n) {
                ns += 4'000'000;
                AddAccelReading(even, flat.data(), ns);
                AddGyroReading(even, right, ns);
            }
        const float yaw = -TakeGyroTurn(even, 0.01f).yaw;
        total += yaw;
        if (take >= 10) least = std::min(least, yaw), most = std::max(most, yaw);
    }
    Check(least > 0.27f * degree && most < 0.33f * degree, "Readings in bunches moved the gyro pointer unevenly");
    float after = 0;
    for (int take = 0; take < 30; ++take) {
        for (int n = 0; n < 2; ++n) {
            ns += 5'000'000;
            AddAccelReading(even, flat.data(), ns);
            AddGyroReading(even, still, ns);
        }
        const float yaw = -TakeGyroTurn(even, 0.01f).yaw;
        if (take >= 2) after = std::max(after, std::fabs(yaw));
        total += yaw;
    }
    Check(after < 0.03f * degree, "The gyro pointer kept moving after the controller stopped");
    Check(std::fabs(total - 30 * degree) < 0.01f * degree, "Turns shown evenly did not add up to the turn");
    // Going back to the middle forgets the turn not shown yet.
    auto cleared = start(&flat);
    feed(cleared, {0, -30 * degree, 0}, 0.5f, &flat);
    (void)TakeGyroTurn(cleared, 0.01f);
    ClearGyroTurn(cleared);
    feed(cleared, {}, 0.1f, &flat);
    Check(std::fabs(shown(cleared).yaw) < 0.05f * degree, "Centring the pointer kept the turn not shown yet");
}
// A gamepad with a gyro and an accelerometer, like a PlayStation controller.
struct GyroPad {
    SDL_JoystickID id{};
    SDL_Joystick* joystick{};
    std::uint64_t ns = 1'000'000'000;
    GyroPad() {
        static const SDL_VirtualJoystickSensorDesc sensors[2]{{SDL_SENSOR_GYRO, 100.0f}, {SDL_SENSOR_ACCEL, 100.0f}};
        SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.vendor_id = 0x1234; d.product_id = 0x4322;
        d.name = "Generated gyro controller for raw profile gate";
        d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        d.nsensors = 2; d.sensors = sensors;
        id = SDL_AttachVirtualJoystick(&d);
        Check(id != 0, "Real SDL gyro fixture attach failed");
        joystick = SDL_OpenJoystick(id);
        Check(joystick, "Real SDL gyro fixture handle failed");
    }
    ~GyroPad() {
        if (joystick) SDL_CloseJoystick(joystick);
        if (id) SDL_DetachVirtualJoystick(id);
    }
    // One reading 10 ms after the last: turning at `yaw` rad/s, lying flat.
    void Turn(float yaw) {
        ns += 10'000'000;
        const float rate[3]{0, yaw, 0}, accel[3]{0, 9.80665f, 0};
        SDL_SendJoystickVirtualSensorData(joystick, SDL_SENSOR_ACCEL, ns, accel, 3);
        SDL_SendJoystickVirtualSensorData(joystick, SDL_SENSOR_GYRO, ns, rate, 3);
    }
};
// Gamepad player 2 pointing with the gyro: the pointer camera's raw objects
// follow the turns, the recentre button and the game turning the camera on
// centre it, and the right stick no longer points. Without a gyro the
// stick points as before.
void GyroPadCycle(bool has_gyro) {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {1, -1, -1, -1};
    settings.pointer_projection = WholeWindow;
    settings.gamepad_profiles[0] = GamepadProfile{DefaultGamepadBindings()};
    settings.gamepad_profiles[0].gyro_pointer = true;
    std::unique_ptr<GyroPad> gyro_pad;
    std::unique_ptr<GenericPad> plain_pad;
    if (has_gyro) gyro_pad = std::make_unique<GyroPad>();
    else plain_pad = std::make_unique<GenericPad>();
    SDL_Joystick* joystick = has_gyro ? gyro_pad->joystick : plain_pad->joystick;
    InitializeDesktopWpad(window, settings);
    WPADInit();
    for (int n = 0; n != 4; ++n) WPADSetConnectCallback(n, Connect);
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(1, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Gyro gamepad did not connect as player 2");
    Check(WPADSetDataFormat(1, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto camera = [] {
        WPADFSStatus status{};
        WPADRead(1, reinterpret_cast<WPADStatus*>(&status));
        return status.obj[0];
    };
    const auto centre = MakeDesktopDpdObservation(0.5f, 0.5f, 0, true)[0];
    const auto right = MakeDesktopDpdObservation(0.6f, 0.5f, 0, true)[0];
    const int toward = right.x > centre.x ? 1 : -1;
    const auto moved_right = [&] { return (camera().x - centre.x) * toward >= (right.x - centre.x) * toward; };
    const auto centred = [&] { auto o = camera(); return o.x == centre.x && o.y == centre.y; };
    const auto camera_on = [&](bool on) {
        Check(WPADControlDpd(1, on ? WPAD_DPD_STANDARD : WPAD_DPD_DISABLE, nullptr) == WPAD_ERR_OK,
              "Pointer camera request was rejected");
        Until([&] { return bool(WPADIsDpdEnabled(1)) == on; }, "Pointer camera did not change");
    };
    camera_on(true);
    Until(centred, "The pointer did not start in the middle");
    if (has_gyro) {
        // 20 degrees a second to the right: a tenth of the picture in 0.125 s of readings.
        Until([&] { gyro_pad->Turn(-20.0f * 3.14159265f / 180.0f); return moved_right(); },
              "Turning the controller right did not move the pointer right");
        SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_STICK, true);
        Until(centred, "The recentre button did not centre the gyro pointer");
        SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_STICK, false);
        SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 32767);
        for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
        Check(centred(), "The right stick still moved the gyro pointer");
        SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
        Until([&] { gyro_pad->Turn(-20.0f * 3.14159265f / 180.0f); return moved_right(); },
              "The gyro pointer stopped moving");
        // The game turning the camera off and on (a goalie's Mega Strike defence) centres it.
        camera_on(false);
        camera_on(true);
        Until(centred, "Turning the pointer camera on did not centre the gyro pointer");
    } else {
        SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 32767);
        Until(moved_right, "Without a gyro the right stick did not move the pointer");
        SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    }
    ShutdownDesktopWpad();
    WPADShutdown();
}
// Shared sticks: the left stick moves the Nunchuk stick and the pointer, the
// right stick neither.
void SharedSticksCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.gamepads = settings.gamepad_players = true;
    settings.gamepad_channels = {1, -1, -1, -1};
    settings.pointer_projection = WholeWindow;
    settings.gamepad_profiles[0] = GamepadProfile{DefaultGamepadBindings()};
    settings.gamepad_profiles[0].sticks = mscharged::GamepadSticks::Shared;
    GenericPad pad;
    InitializeDesktopWpad(window, settings);
    WPADInit();
    for (int n = 0; n != 4; ++n) WPADSetConnectCallback(n, Connect);
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(1, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Shared-sticks gamepad did not connect as player 2");
    Check(WPADSetDataFormat(1, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto report = [] {
        WPADFSStatus status{};
        WPADRead(1, reinterpret_cast<WPADStatus*>(&status));
        return status;
    };
    Check(WPADControlDpd(1, WPAD_DPD_STANDARD, nullptr) == WPAD_ERR_OK, "Pointer camera request was rejected");
    Until([] { return bool(WPADIsDpdEnabled(1)); }, "Pointer camera did not turn on");
    const auto centre = MakeDesktopDpdObservation(0.5f, 0.5f, 0, true)[0];
    const auto right = MakeDesktopDpdObservation(0.6f, 0.5f, 0, true)[0];
    const int toward = right.x > centre.x ? 1 : -1;
    Until([&] { auto o = report().obj[0]; return o.x == centre.x && o.y == centre.y; },
          "The pointer did not start in the middle");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    Until([&] { auto r = report(); return r.fsStickX == 71 && (r.obj[0].x - centre.x) * toward >= (right.x - centre.x) * toward; },
          "Shared sticks: the left stick did not move both the Nunchuk stick and the pointer");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    Until([&] { return report().fsStickX == 0; }, "Shared sticks: the Nunchuk stick did not come back");
    const auto rested = report().obj[0];
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, -32767);
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    const auto status = report();
    Check(status.fsStickX == 0 && status.obj[0].x == rested.x && status.obj[0].y == rested.y,
          "Shared sticks: the right stick still moved the Nunchuk stick or the pointer");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    // A match turns the camera off while the stick runs; turning it on again
    // (a goalie's Mega Strike defence) starts the pointer in the middle.
    Check(WPADControlDpd(1, WPAD_DPD_DISABLE, nullptr) == WPAD_ERR_OK, "Pointer camera request was rejected");
    Until([] { return !WPADIsDpdEnabled(1); }, "Pointer camera did not turn off");
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    for (int n = 0; n < 20; ++n) { Service(); SDL_Delay(2); }
    SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    Check(WPADControlDpd(1, WPAD_DPD_STANDARD, nullptr) == WPAD_ERR_OK, "Pointer camera request was rejected");
    Until([&] { auto o = report().obj[0]; return WPADIsDpdEnabled(1) && o.x == centre.x && o.y == centre.y; },
          "Turning the pointer camera on did not centre the stick pointer");
    // pointer_speed, changed while the game runs (the CONTROLS page): from the
    // middle a fifth of the picture takes 0.64 s at 25 % and 0.05 s at 300 %.
    const auto fifth = MakeDesktopDpdObservation(0.7f, 0.5f, 0, true)[0];
    const auto push = [&](int speed) {
        SetDesktopPointerSpeed(speed);
        Check(WPADControlDpd(1, WPAD_DPD_DISABLE, nullptr) == WPAD_ERR_OK, "Pointer camera request was rejected");
        Until([] { return !WPADIsDpdEnabled(1); }, "Pointer camera did not turn off");
        Check(WPADControlDpd(1, WPAD_DPD_STANDARD, nullptr) == WPAD_ERR_OK, "Pointer camera request was rejected");
        Until([&] { return WPADIsDpdEnabled(1) && report().obj[0].x == centre.x; }, "The pointer did not centre");
        const auto start = std::chrono::steady_clock::now();
        SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
        Until([&] { return (report().obj[0].x - centre.x) * toward >= (fifth.x - centre.x) * toward; },
              "The stick did not move the pointer at its speed");
        SDL_SetJoystickVirtualAxis(pad.joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    };
    Check(push(25) > 0.6f, "The pointer was faster than its pointer speed");
    Check(push(300) < 0.6f, "A higher pointer speed did not move the pointer faster");
    ShutdownDesktopWpad();
    WPADShutdown();
}
// A key event with modifiers; false when an event filter took it out.
bool Key(Uint32 type, SDL_Scancode key, SDL_Keymod mod, bool repeat = false, SDL_WindowID target = 0) {
    SDL_Event e{}; e.type = type;
    e.key.windowID = target ? target : SDL_GetWindowID(window);
    e.key.scancode = key;
    e.key.mod = mod;
    e.key.down = type == SDL_EVENT_KEY_DOWN;
    e.key.repeat = repeat;
    return SDL_PushEvent(&e);
}
// The game's KEYS page waits for a key (SetKeyCapture): the next press,
// its repeats and its release stay out of the game, hotkeys included; the
// middle or a side mouse button is a key too, a left click stops the wait.
// The keys then change while the game runs (SetDesktopKeys).
void KeyCaptureCycle() {
    using namespace mscharged::platform;
    ConfigureWpadSDL({0,3,false,false});
    DesktopWpadSettings settings{};
    settings.keyboard = settings.mouse = true;
    settings.pointer_projection = WholeWindow;
    InitializeDesktopWpad(window, settings);
    SetHotkeys({});
    InitializeHotkeys(window);
    int screenshots = 0;
    static int* sScreenshots = nullptr;
    sScreenshots = &screenshots;
    SetHotkeyAction(mscharged::HotkeyScreenshot, [] { ++*sScreenshots; });
    WPADInit();
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard & mouse did not connect");
    const auto quiet = [] { for (int n = 0; n < 10; ++n) { Service(); SDL_Delay(2); } };
    Check(!TakeKeyCapture(), "A key was kept without a wait");
    // The key that chose the row: pressed before the wait, its release is the game's.
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "Return was taken out without a wait");
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Return did not press A");
    SetKeyCapture(true);
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_NONE, true), "A held key's repeat was kept");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "The release of a key pressed before was kept");
    Until([&] { return Report().button == 0; }, "Return's release kept A");
    Check(!TakeKeyCapture(), "A repeat or release ended the wait");
    // The next press is kept, with its repeats and release.
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_G, SDL_KMOD_NONE), "The key pressed while waiting reached the game");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_G, SDL_KMOD_NONE, true), "Its repeat reached the game");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_G, SDL_KMOD_NONE), "Its release reached the game");
    auto kept = TakeKeyCapture();
    Check(kept && kept->input == SDL_SCANCODE_G, "The key pressed while waiting was not kept");
    Check(!TakeKeyCapture(), "A kept key was taken twice");
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_G, SDL_KMOD_NONE), "A key after the wait was taken out");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_G, SDL_KMOD_NONE), "Its release was taken out");
    // A hotkey's key is kept, not done.
    SetKeyCapture(true);
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_P, SDL_KMOD_NONE), "The screenshot key reached the game");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_P, SDL_KMOD_NONE), "The screenshot key's release reached the game");
    kept = TakeKeyCapture();
    Check(kept && kept->input == SDL_SCANCODE_P && screenshots == 0, "A hotkey acted while a key waited");
    // The middle mouse button is a key; a left click stops the wait.
    SetKeyCapture(true);
    Check(!MouseButtonAt(SDL_BUTTON_MIDDLE, true, 320, 224), "The middle button reached the game while waiting");
    Check(!MouseButtonAt(SDL_BUTTON_MIDDLE, false, 320, 224), "Its release reached the game");
    kept = TakeKeyCapture();
    Check(kept && kept->input == MouseKeyInput(SDL_BUTTON_MIDDLE), "The middle button was not kept");
    SetKeyCapture(true);
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, true, 320, 224), "A left click reached the game while waiting");
    quiet();
    Check(Report().button == 0, "A left click that stopped the wait pressed A");
    Check(!MouseButtonAt(SDL_BUTTON_LEFT, false, 320, 224), "Its release reached the game");
    kept = TakeKeyCapture();
    Check(kept && kept->input == kKeyNone, "A left click did not stop the wait");
    // A wait given up keeps nothing.
    SetKeyCapture(true);
    SetKeyCapture(false);
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_G, SDL_KMOD_NONE), "A key was taken out after the wait was given up");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_G, SDL_KMOD_NONE), "Its release was taken out");
    Check(!TakeKeyCapture(), "A wait given up kept a key");
    // The HOTKEYS page's wait: Ctrl and Shift stay out of the game and keep it
    // waiting, the key pressed with them is kept with them; a mouse button
    // stops it.
    SetKeyCapture(true, true);
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_LCTRL, SDL_KMOD_LCTRL), "Ctrl reached the game while a hotkey waited");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_LCTRL, SDL_KMOD_LCTRL, true), "Ctrl's repeat reached the game");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RSHIFT, SDL_KMOD_LCTRL | SDL_KMOD_RSHIFT),
          "Shift reached the game while a hotkey waited");
    Check(!TakeKeyCapture(), "A modifier ended a hotkey's wait");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_P, SDL_KMOD_LCTRL | SDL_KMOD_RSHIFT),
          "The hotkey's key reached the game");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_P, SDL_KMOD_LCTRL | SDL_KMOD_RSHIFT), "Its release reached the game");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RSHIFT, SDL_KMOD_LCTRL), "Shift's release reached the game");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_LCTRL, SDL_KMOD_NONE), "Ctrl's release reached the game");
    kept = TakeKeyCapture();
    Check(kept && kept->input == SDL_SCANCODE_P && (kept->mod & SDL_KMOD_LCTRL) && (kept->mod & SDL_KMOD_RSHIFT)
              && screenshots == 0,
          "A hotkey's keys were not kept with their modifiers");
    SetKeyCapture(true, true);
    Check(!MouseButtonAt(SDL_BUTTON_MIDDLE, true, 320, 224), "The middle button reached the game");
    Check(!MouseButtonAt(SDL_BUTTON_MIDDLE, false, 320, 224), "Its release reached the game");
    kept = TakeKeyCapture();
    Check(kept && kept->input == kKeyNone, "A mouse button did not stop a hotkey's wait");
    // A key wait after a hotkey's keeps Shift as its key.
    SetKeyCapture(true);
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT), "Shift reached the game while a key waited");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_LSHIFT, SDL_KMOD_NONE), "Shift's release reached the game");
    kept = TakeKeyCapture();
    Check(kept && kept->input == SDL_SCANCODE_LSHIFT, "Shift was not kept as a key");
    // The new keys count at once: A is now G alone, Return presses nothing.
    auto keys = DefaultKeyBindings();
    keys[mscharged::KeyActionA] = {SDL_SCANCODE_G, kKeyNone};
    SetDesktopKeys(keys);
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_G, SDL_KMOD_NONE), "G was taken out");
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "G given to A did not press A");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_G, SDL_KMOD_NONE), "G's release was taken out");
    Until([&] { return Report().button == 0; }, "G's release kept A");
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "Return was taken out");
    quiet();
    Check(Report().button == 0, "Return still pressed A after the keys changed");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "Return's release was taken out");
    SetHotkeyAction(mscharged::HotkeyScreenshot, nullptr);
    ShutdownHotkeys();
    ShutdownDesktopWpad();
    WPADShutdown();
}
// Hotkeys pressed with Ctrl, Shift or Alt (issue #91): Alt+Enter (Option+Return
// on a Mac) switches the window between fullscreen and a window (issue #77)
// and its Enter never presses the keyboard's A; a hotkey set to another
// combination does its action and keeps its key from the game too.
int gHotkeyActions = 0;
void FullscreenShortcutCycle() {
    using mscharged::platform::FullscreenSwitch;
    using mscharged::platform::ServiceFullscreenHotkey;
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.keyboard = true;
    mscharged::platform::InitializeDesktopWpad(window, settings);
    mscharged::platform::SetHotkeys({});
    mscharged::platform::InitializeHotkeys(window);
    WPADInit();
    Check(SDL_ShowWindow(window), "Actual SDL fixture window did not show");
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK; }, "Keyboard remote did not connect");
    const auto fullscreen = [] { return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0; };
    Check(!fullscreen() && ServiceFullscreenHotkey() == FullscreenSwitch::None, "The window switched without a press");

    // The window goes fullscreen; Enter's press, repeats and release stay out of the game.
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_LALT, SDL_KMOD_LALT), "Alt was taken out");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_LALT), "Alt+Enter reached the game");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_LALT, true), "Alt+Enter's repeat reached the game");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_LALT, SDL_KMOD_NONE), "Alt's release was taken out");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_NONE, true),
          "The shortcut's Enter repeated into the game after Alt's release");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "The shortcut's Enter release reached the game");
    for (int n = 0; n != 10; ++n) { Service(); SDL_Delay(2); }
    Check(Report().button == 0, "Alt+Enter pressed A");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::Fullscreen && fullscreen(), "Alt+Enter did not go fullscreen");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::None, "One press switched twice");

    // Enter alone, and Enter with Ctrl+Alt, stay A.
    for (const SDL_Keymod mod : {SDL_Keymod(SDL_KMOD_NONE), SDL_Keymod(SDL_KMOD_LALT | SDL_KMOD_LCTRL)}) {
        Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, mod), "Enter without the shortcut was taken out");
        Until([&] { return Report().button == WPAD_BUTTON_A; }, "Enter without the shortcut did not press A");
        Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, mod), "Enter's release was taken out");
        Until([&] { return Report().button == 0; }, "Enter's release kept A");
    }
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::None && fullscreen(), "Enter without the shortcut switched");

    // The keypad's Enter goes back to a window. A release lost with the focus
    // does not take the next press, and another window's shortcut is not ours.
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_KP_ENTER, SDL_KMOD_RALT), "Alt+keypad Enter reached the game");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::Windowed && !fullscreen(), "Alt+keypad Enter did not leave fullscreen");
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_KP_ENTER, SDL_KMOD_NONE), "A new keypad Enter press was taken out");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_KP_ENTER, SDL_KMOD_NONE), "A new keypad Enter release was taken out");
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_LALT, false, SDL_GetWindowID(window) + 1000),
          "Another window's Alt+Enter was taken out");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::None && !fullscreen(), "Another window's Alt+Enter switched");

    // A hotkey set to Ctrl+Return does its action without pressing A; Return
    // alone stays A, and a fullscreen hotkey set to F11 alone switches.
    mscharged::platform::Hotkeys custom;
    custom[mscharged::HotkeyScreenshot] = {SDL_SCANCODE_RETURN, SDL_KMOD_CTRL};
    custom[mscharged::HotkeyFullscreen] = {SDL_SCANCODE_F11};
    mscharged::platform::SetHotkeys(custom);
    mscharged::platform::SetHotkeyAction(mscharged::HotkeyScreenshot, [] { ++gHotkeyActions; });
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_RCTRL), "Ctrl+Return reached the game");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "Ctrl+Return's release reached the game");
    for (int n = 0; n != 10; ++n) { Service(); SDL_Delay(2); }
    Check(gHotkeyActions == 1 && Report().button == 0, "Ctrl+Return did not do its action alone");
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_LALT), "The former Alt+Enter was taken out");
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Alt+Enter no longer pressed A");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "Enter's release was taken out");
    Until([&] { return Report().button == 0; }, "Enter's release kept A");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F11, SDL_KMOD_NONE), "F11 reached the game");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F11, SDL_KMOD_NONE), "F11's release reached the game");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::Fullscreen && fullscreen(), "F11 did not go fullscreen");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F11, SDL_KMOD_NONE), "F11 reached the game");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::Windowed && !fullscreen(), "F11 did not leave fullscreen");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F11, SDL_KMOD_NONE), "F11's release reached the game");
    mscharged::platform::SetHotkeyAction(mscharged::HotkeyScreenshot, nullptr);
    mscharged::platform::SetHotkeys({});

    // F11 switches beside the hotkey (Alt+Enter here) where it is free: alone,
    // not with a modifier, and not once it is off or a game key.
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F11, SDL_KMOD_NONE) && Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F11, SDL_KMOD_NONE),
          "F11 was taken out before it was a key");
    mscharged::platform::SetFullscreenF11(true);
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F11, SDL_KMOD_NONE) && !Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F11, SDL_KMOD_NONE),
          "F11 beside Alt+Enter reached the game");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::Fullscreen && fullscreen(), "F11 did not go fullscreen beside Alt+Enter");
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_LALT) && !Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, SDL_KMOD_NONE)
              && ServiceFullscreenHotkey() == FullscreenSwitch::Windowed && !fullscreen(),
          "Alt+Enter no longer switched beside F11");
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F11, SDL_KMOD_LSHIFT) && Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F11, SDL_KMOD_NONE)
              && ServiceFullscreenHotkey() == FullscreenSwitch::None,
          "Shift+F11 switched");
    mscharged::platform::Hotkeys shot;
    shot[mscharged::HotkeyScreenshot] = {SDL_SCANCODE_F11};
    mscharged::platform::SetHotkeys(shot);
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F11, SDL_KMOD_NONE) && !Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F11, SDL_KMOD_NONE)
              && ServiceFullscreenHotkey() == FullscreenSwitch::None,
          "F11 switched as another hotkey's key");
    mscharged::platform::SetHotkeys({});
    mscharged::platform::SetFullscreenF11(false);
    std::array<std::string, mscharged::KeyActionCount> keyTexts{};
    for (std::size_t n = 0; n < keyTexts.size(); ++n) keyTexts[n] = mscharged::kKeyActions[n].defaults;
#if !defined(__APPLE__)
    Check(mscharged::platform::F11Free(keyTexts), "F11 is not free with the default keys");
#endif
    keyTexts[0] = "Return | F11";
    Check(!mscharged::platform::F11Free(keyTexts), "F11 is free as a game key");

    // In the Recharged Game Menu F is the menu's (its search), not Stretch;
    // closed, F stretches again.
    mscharged::platform::SetHotkeyAction(mscharged::HotkeyStretch, [] { ++gHotkeyActions; });
    const int stretched = gHotkeyActions;
    mscharged::platform::SetHotkeysInMenu(true);
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F, SDL_KMOD_NONE), "F was taken out in the menu");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F, SDL_KMOD_NONE), "F's release was taken out in the menu");
    for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
    Check(gHotkeyActions == stretched, "F stretched in the menu");
    mscharged::platform::SetHotkeysInMenu(false);
    Check(!Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F, SDL_KMOD_NONE), "F reached the game outside the menu");
    Check(!Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_F, SDL_KMOD_NONE), "F's release reached the game outside the menu");
    for (int n = 0; n != 5; ++n) { Service(); SDL_Delay(2); }
    Check(gHotkeyActions == stretched + 1, "F did not stretch outside the menu");
    mscharged::platform::SetHotkeyAction(mscharged::HotkeyStretch, nullptr);

    // After shutdown Alt+Enter is A again.
    mscharged::platform::ShutdownHotkeys();
    Check(Key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_RETURN, SDL_KMOD_LALT), "Alt+Enter was taken out after shutdown");
    Until([&] { return Report().button == WPAD_BUTTON_A; }, "Alt+Enter after shutdown did not press A");
    Check(Key(SDL_EVENT_KEY_UP, SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "Enter's release was taken out after shutdown");
    Until([&] { return Report().button == 0; }, "Enter's release kept A after shutdown");
    Check(ServiceFullscreenHotkey() == FullscreenSwitch::None, "The shortcut switched after shutdown");
    Check(SDL_HideWindow(window), "Actual SDL fixture window did not hide");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
}
#if defined(MSCHARGED_AUTOPILOT)
// The autopilot's chord (test builds): C, P and U held
// together act once, in any order, and none of them reaches the game or takes
// a screenshot. Alone, C still presses Nunchuk C (60 ms late, a short tap too)
// and P still takes its screenshot (at its release); a C already in the game
// keeps its release. Without the chord the keys are as ever.
int gChords = 0, gScreenshots = 0;
void AutopilotChordCycle() {
    mscharged::platform::ConfigureWpadSDL({0,3,false,false});
    mscharged::platform::DesktopWpadSettings settings{};
    settings.keyboard = true;
    settings.nunchuk = true;
    mscharged::platform::InitializeDesktopWpad(window, settings);
    mscharged::platform::SetHotkeys({});
    mscharged::platform::InitializeHotkeys(window);
    mscharged::platform::SetHotkeyAction(mscharged::HotkeyScreenshot, [] { ++gScreenshots; });
    WPADInit();
    Check(SDL_ShowWindow(window), "Actual SDL fixture window did not show");
    Event(SDL_EVENT_WINDOW_FOCUS_GAINED);
    WPADDeviceType type{};
    Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
          "Keyboard remote and Nunchuk did not connect");
    Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC_DPD) == WPAD_ERR_OK, "Freestyle format was rejected");
    const auto c = [] { return (FreestyleReport().button & WPAD_BUTTON_FS_C) != 0; };
    const auto none = [&] { return !c(); };
    const auto settle = [] { for (int n = 0; n != 50; ++n) { Service(); SDL_Delay(2); } };
    constexpr auto down = SDL_EVENT_KEY_DOWN, up = SDL_EVENT_KEY_UP;
    constexpr auto C = SDL_SCANCODE_C, P = SDL_SCANCODE_P, U = SDL_SCANCODE_U;

    // Without the chord: C at once, the screenshot at P's press.
    Check(Key(down, C, SDL_KMOD_NONE), "C was taken out without the chord");
    Until(c, "C did not press Nunchuk C");
    Check(Key(up, C, SDL_KMOD_NONE), "C's release was taken out without the chord");
    Until(none, "C's release kept Nunchuk C");
    Check(!Key(down, P, SDL_KMOD_NONE) && gScreenshots == 1, "P did not take its screenshot at its press");
    Check(!Key(up, P, SDL_KMOD_NONE), "P's release reached the game");

    mscharged::platform::SetAutopilotChord([] { ++gChords; });
    // C alone: held back for the chord, then in the game; its release follows at once.
    Check(!Key(down, C, SDL_KMOD_NONE), "C reached the game before the chord's wait");
    Service();
    Check(!c(), "C pressed Nunchuk C during the chord's wait");
    Until(c, "C never reached the game");
    Check(Key(up, C, SDL_KMOD_NONE), "C's release was taken out");
    Until(none, "C's release kept Nunchuk C");
    // A tap shorter than the wait still presses C once.
    Check(!Key(down, C, SDL_KMOD_NONE) && !Key(up, C, SDL_KMOD_NONE), "A short C tap reached the game at once");
    Until(c, "A short C tap was lost");
    Until(none, "A short C tap's release was lost");
    // P alone: the screenshot at its release.
    Check(!Key(down, P, SDL_KMOD_NONE) && gScreenshots == 1, "P took its screenshot at its press");
    Check(!Key(up, P, SDL_KMOD_NONE) && gScreenshots == 2, "P did not take its screenshot at its release");

    // The chord, in two orders: once each, no C, no screenshot.
    for (const auto& keys : {std::array{C, P, U}, std::array{P, U, C}}) {
        const int before = gChords;
        for (const auto key : keys) Check(!Key(down, key, SDL_KMOD_NONE), "A chord key reached the game");
        Check(!Key(down, keys[2], SDL_KMOD_NONE, true), "A chord key's repeat reached the game");
        Check(gChords == before + 1, "The chord did not act once");
        settle();
        Check(!c(), "The chord pressed Nunchuk C");
        // Its last key again, before all three were up: no second act.
        Check(!Key(up, keys[2], SDL_KMOD_NONE) && !Key(down, keys[2], SDL_KMOD_NONE) && gChords == before + 1,
              "The chord acted twice in one hold");
        for (const auto key : keys) Check(!Key(up, key, SDL_KMOD_NONE), "A chord key's release reached the game");
        settle();
        Check(!c() && gScreenshots == 2, "The chord pressed C or took a screenshot");
    }
    // A slow chord: C was already in the game and keeps its release.
    Check(!Key(down, C, SDL_KMOD_NONE), "C reached the game before the chord's wait");
    Until(c, "C never reached the game");
    const int before = gChords;
    Check(!Key(down, U, SDL_KMOD_NONE) && !Key(down, P, SDL_KMOD_NONE) && gChords == before + 1,
          "A slow chord did not act");
    Check(Key(up, C, SDL_KMOD_NONE), "C's release stayed out of the game after a slow chord");
    Until(none, "C stayed pressed after a slow chord");
    Check(!Key(up, U, SDL_KMOD_NONE) && !Key(up, P, SDL_KMOD_NONE) && gScreenshots == 2,
          "A slow chord's keys reached the game or took a screenshot");

    // Without the chord again, C and P are as ever.
    mscharged::platform::SetAutopilotChord(nullptr);
    Check(Key(down, C, SDL_KMOD_NONE), "C was taken out after the chord went");
    Until(c, "C did not press Nunchuk C after the chord went");
    Check(Key(up, C, SDL_KMOD_NONE), "C's release was taken out after the chord went");
    Until(none, "C's release kept Nunchuk C after the chord went");
    Check(!Key(down, P, SDL_KMOD_NONE) && gScreenshots == 3, "P's screenshot did not come back to its press");
    Check(!Key(up, P, SDL_KMOD_NONE), "P's release reached the game");
    mscharged::platform::SetHotkeyAction(mscharged::HotkeyScreenshot, nullptr);
    mscharged::platform::ShutdownHotkeys();
    Check(SDL_HideWindow(window), "Actual SDL fixture window did not hide");
    mscharged::platform::ShutdownDesktopWpad();
    WPADShutdown();
}
#endif
int main() {
    try {
        owner = std::this_thread::get_id();
        mscharged::platform::WatchGameCubePorts();
        Check(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "Actual SDL dummy setup failed");
        window = SDL_CreateWindow("Selected desktop raw profile",640,448,SDL_WINDOW_HIDDEN);
        Check(window, "Actual SDL fixture window creation failed");
        {
            GenericPad generated;
            Cycle(false,false);
            Cycle(true,true);
            NunchukCycle();
            FixedPlayersCycle();
            CustomKeysCycle();
        }
        // With the generic pad above gone, this test's pad is gamepad 1.
        GamepadPlayerCycle();
        StickDeadzoneChecks();
        CustomGamepadCycle();
        ControllerFamilyCycle();
        MousePlayerCycle();
        LateGamepadCycle();
        StandInRemoteCycle();
        LateGamepadMouseCycle();
        PlayerOneLeavesCycle();
        KeyboardMovesToPlayerOneCycle();
        GamepadTestCycle();
        CalibratedSticksCycle();
        FreeGamepadCycle();
        FullPlayersCycle(false);
        FullPlayersCycle(true);
        AdapterPortsCycle(false);
        AdapterPortsCycle(true);
        GameCubePortChecks();
        GameCubeAdapterCycle(true);
        GameCubeAdapterCycle(false);
        LivePlayersCycle();
        ChoosingClickCycle();
        MouseKeysCycle();
        PanelHoldCycle();
        WatchHoldCycle();
        StatusButtonCycle();
        KeyCaptureCycle();
        StickDirectionCycle();
        GyroPointerChecks();
        GyroPadCycle(true);
        GyroPadCycle(false);
        SharedSticksCycle();
        FullscreenShortcutCycle();
#if defined(MSCHARGED_AUTOPILOT)
        AutopilotChordCycle();
#endif
        SDL_DestroyWindow(window); window = nullptr;
        SDL_Quit();
        std::printf("Raw keyboard-first WPAD profile: %u checks; selected keyboard, keyboard Nunchuk, fixed players, custom keys, gamepad players, custom gamepad layouts, stick dead zones and trigger press points, controller-family defaults, GameCube adapter controllers that play once chosen, mouse beside a controller, a late gamepad taking player 1, mouse buttons as keys (left and right click too), the host panel's hold, a replay's hold, the host's button over the game, stick directions as buttons, the gyro pointer, shared sticks, the fullscreen shortcut and retained generic profile pass. No original FE lifecycle/game acceptance.\n", checks);
        return 0;
    } catch (const std::exception& e) {
        mscharged::platform::ShutdownHotkeys();
        try { mscharged::platform::ShutdownDesktopWpad(); } catch (...) {}
        try { WPADShutdown(); } catch (...) {}
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        std::fprintf(stderr,"Raw keyboard profile: %s\n",e.what());
        return 1;
    }
}
