#include "platform/desktop_wpad.h"
#if !defined(__SWITCH__)
#include "platform/controller_updates.h"
#endif
#include "platform/desktop_dpd.h"
#include "platform/desktop_nunchuk.h"
#include "platform/gamecube_ports.h"
#include "platform/gyro_pointer.h"
#include "platform/steam_deck.h"
#include "platform/wpad_sdl.h"
#include <revolution/wpad/WPAD.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
// 200 reports a second, about a real Wii Remote's rate: KPAD counts in steps
// of 1/200 s (button repeat, trusting the pointer's distance), and its pointer
// play radius turns uneven steps into jumps.
constexpr auto ReportPeriod = std::chrono::milliseconds(5);
// A keyboard shake is one flick: +2.5 g then -2.5 g along X for twelve reports
// each (60 ms at the report period), then rest. The original cAIPad smooths the
// accelerometer history and compares five-sample deltas with 1.33 g (Remote)
// and 2.5 g (Nunchuk); the flick clears both, within the sensors' 10-bit
// ranges. The game decides what a shake does.
constexpr int ShakeHalfReports = 12;
constexpr float ShakeG = 2.5f;
constexpr float kGravityMs2 = 9.80665f;
enum Shake { RemoteShake, NunchukShake, ShakeCount };
struct Device {
    SDL_JoystickID input_id{}, virtual_id{};
    SDL_Gamepad* input{};
    SDL_Joystick* virtual_joystick{};
    std::thread::id owner;
    bool sensors_enabled{};
    Clock::time_point next_report{};
    mscharged::platform::NativeDpdSource dpd_source{};
    mscharged::platform::NativeNunchukSource nunchuk_source{};
    std::array<int, ShakeCount> shake_reports{};
    std::array<bool, ShakeCount> shaking{};
    // RECHARGED_TEST_ACCEL_NOISE's draws.
    std::minstd_rand noise{std::random_device{}()};
    // Gamepad player: right-stick pointer position (0..1 of the picture) and
    // the shake buttons' previous state, for press edges.
    float pointer_x = 0.5f, pointer_y = 0.5f;
    std::array<bool, ShakeCount> shake_held{};
    // Gamepad player's WPAD channel, and the gyro pointer (issue #14): on when
    // the profile asks for it and the pad has a gyro. The recentre button's
    // and the game's pointer camera's previous state, for edges.
    // A pad outside the lineup has none (-1) and plays on the lowest free
    // channel; `joined` is that channel as last seen.
    int channel = -1, joined = -1;
    bool gyro = false, recenter_held = false, pointer_camera = false;
    // Stick directions bound like buttons, pressed as of this service.
    std::array<bool, mscharged::platform::GamepadStickDirectionCount> stick_held{};
    // The GAMEPAD page tests it (SetDesktopGamepadTest): its sticks and
    // triggers press, steer and point nothing.
    bool tested = false;
    // An adapter port that joined with a press: it plays nothing until all
    // its buttons are up, so that press does not reach the game.
    bool quiet = false;
    // A GameCube adapter controller that plays for nobody: its buttons were
    // up since, and a press on it was told (TakeDesktopIdleGameCubePress).
    bool idle_released = false, idle_told = false;
    Clock::time_point last_service{};
    // This pad's profile: its buttons and sticks.
    mscharged::platform::GamepadProfile profile{mscharged::platform::DefaultGamepadBindings()};
    // This controller's calibrated sticks, whatever its profile.
    mscharged::platform::GamepadCalibrationKey calibration;
    mscharged::StickCalibrations sticks{};
};
// The positions of a tested pad's sticks kept at most: some seconds of them.
constexpr std::size_t kTestPathMost = 1024;
struct State {
    std::mutex mutex;
    std::thread::id owner;
    SDL_WindowID window{};
    mscharged::platform::DesktopWpadSettings settings{};
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    // Shake presses latched until the next service, so a quick tap still
    // produces one complete flick.
    std::array<unsigned, ShakeCount> shake_requests{};
    std::map<SDL_KeyboardID, std::bitset<SDL_SCANCODE_COUNT>> keyboard_keys;
    std::map<SDL_MouseID, Uint32> mouse_button_sources;
    SDL_MouseID mouse_position_source{};
    bool event_memory_failed{};
    std::unique_ptr<Device> keyboard;
    // By slot (gamepad_slots.h), and the controllers in a GameCube adapter's
    // ports.
    std::array<std::unique_ptr<Device>, mscharged::kGamepadSlots> pads;
    mscharged::platform::GameCubePorts gamecube_ports{};
    // Pads outside the lineup that found no free player, each logged once;
    // they join when a player is free.
    std::vector<SDL_JoystickID> waiting_pads;
    // Adapter ports that may be empty (GamepadPortMayBeEmpty) and are not a
    // gamepad yet: open, so a press shows that one is used. A used port waits
    // here for its player.
    struct IdlePort { SDL_JoystickID id{}; SDL_Gamepad* input{}; bool used{}; };
    std::vector<IdlePort> idle_ports;
    // Gyro pointer pads' motion by SDL instance, fed by the event watch.
    std::map<SDL_JoystickID, mscharged::platform::GyroMotion> gyro_motion;
    // Height over width of the presented picture, for the gyro pointer.
    float picture_aspect = 0.75f;
    bool ready{}, focused{};
    bool mouse_known{}, mouse_inside{};
    float mouse_x{}, mouse_y{};
    Uint32 mouse_buttons{};
    Clock::time_point mouse_used{};
    // LendDesktopMouse: what was asked, whether the mouse is player 1's now,
    // and when one of its buttons was last down (owner thread).
    bool mouse_lend{}, mouse_lent{};
    Clock::time_point mouse_pressed{};
    bool owns_background_hint{}, had_background_hint{};
    std::string background_hint;
    // SetDesktopGamepadCapture: the pad waited on (-1: none), the pad kept
    // quiet until its inputs are up (the one waited on, then the one that
    // got its press), its inputs held as of the last service (once known),
    // and the press the wait got.
    int capture_slot = -1, quiet_slot = -1;
    std::vector<mscharged::platform::GamepadInput> capture_held;
    bool capture_known{};
    std::optional<mscharged::platform::GamepadInput> captured;
    // SetDesktopGamepadTest's pad (-1: none).
    int test_slot = -1;
    std::vector<std::array<mscharged::platform::StickTilt, 2>> test_path; // TakeDesktopStickPath
};
State& Get() { static State state; return state; }
void Require(bool result, const char* operation);
void ClearKeyboard(State& state) {
    state.keyboard_keys.clear();
    state.keys.fill(false);
}
// Also when the mouse stops pointing: Watch ignores it then, so the release of
// a button that is still down (the click that switched it off) is never seen.
void ReleaseMouseButtons(State& state) {
    state.mouse_button_sources.clear();
    state.mouse_buttons = 0;
}
void ClearMouse(State& state) {
    ReleaseMouseButtons(state);
    state.mouse_known = state.mouse_inside = false;
    state.mouse_position_source = 0;
}
void RebuildKeys(State& state) {
    state.keys.fill(false);
    for (const auto& source : state.keyboard_keys)
        for (std::size_t n = 0; n < state.keys.size(); ++n)
            state.keys[n] = state.keys[n] || source.second[n];
}
void RebuildMouseButtons(State& state) {
    state.mouse_buttons = 0;
    for (const auto& source : state.mouse_button_sources)
        state.mouse_buttons |= source.second;
}
void RestoreBackgroundHint() {
    auto& state = Get();
    if (!state.owns_background_hint) return;
    // Raw SDL delivery must remain available to publish a zero-button report
    // when this explicit desktop profile loses window focus. Game input and
    // repeat/edge decisions still come from the original WPAD/KPAD/game code.
    if (state.had_background_hint)
        Require(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,
            state.background_hint.c_str()), "Restore previous SDL raw-device delivery policy");
    else Require(SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS),
        "Restore default SDL raw-device delivery policy");
    state.owns_background_hint = false;
    state.background_hint.clear();
}
void RequireOwner() {
    auto& state = Get();
    if (!state.ready || state.owner != std::this_thread::get_id())
        throw std::logic_error("Desktop WPAD transport requires its initialized SDL owner");
}
void Require(bool result, const char* operation) {
    if (!result) throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
}
bool SDLCALL Sensors(void* opaque, bool enabled) {
    auto& device = *static_cast<Device*>(opaque);
    if (device.owner != std::this_thread::get_id()) return false;
    device.sensors_enabled = enabled;
    return true;
}
bool SDLCALL Rumble(void* opaque, Uint16 low, Uint16 high) {
    auto& device = *static_cast<Device*>(opaque);
    if (device.owner != std::this_thread::get_id()) return false;
    // The explicit virtual keyboard has no physical motor. Digital desktop
    // controllers forward motor requests only where that device has a motor;
    // this profile does not claim physical haptics on keyboard/unsupported pads.
    if (device.input && SDL_GetBooleanProperty(SDL_GetGamepadProperties(device.input),
            SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false)) {
        const auto scale = [](Uint16 value) {
            return static_cast<Uint16>(unsigned(value) * unsigned(std::clamp(Get().settings.rumble_strength, 0, 100)) / 100u);
        };
        low = scale(low);
        high = scale(high);
        return SDL_RumbleGamepad(device.input, low, high, (low || high) ? 0xffffffffu : 0);
    }
    return true;
}
// The device's virtual core-Wii joystick: what WPAD sees of it. A gamepad
// that sits out (SetDesktopPlayers) keeps its controller open without one.
void AttachVirtualDevice(Device& device) {
    const SDL_VirtualJoystickSensorDesc sensor{SDL_SENSOR_ACCEL, 100.0f};
    SDL_VirtualJoystickDesc descriptor;
    SDL_INIT_INTERFACE(&descriptor);
    descriptor.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    descriptor.vendor_id = 0x057e;
    descriptor.product_id = 0x0306;
    descriptor.naxes = SDL_GAMEPAD_AXIS_COUNT;
    descriptor.nbuttons = int(SDL_GAMEPAD_BUTTON_MISC1) + 11;
    descriptor.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    descriptor.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    // Required raw core-Wii report identity at the existing WPAD transport.
    // The native host/settings identify this as desktop emulation, not a
    // discovered physical Nintendo remote or successfully available motion.
    descriptor.name = "Nintendo Wii Remote";
    descriptor.nsensors = 1;
    descriptor.sensors = &sensor;
    descriptor.userdata = &device;
    descriptor.SetSensorsEnabled = Sensors;
    descriptor.Rumble = Rumble;
    device.virtual_id = SDL_AttachVirtualJoystick(&descriptor);
    Require(device.virtual_id != 0, "Create explicit desktop virtual core-Wii device");
    device.virtual_joystick = SDL_OpenJoystick(device.virtual_id);
    if (!device.virtual_joystick) {
        SDL_DetachVirtualJoystick(device.virtual_id);
        device.virtual_id = 0;
        throw std::runtime_error(SDL_GetError());
    }
}
// Detach the virtual driver before its userdata or borrowed actual pad can
// retire. Existing WPAD observes a real SDL detach at its next owner service.
void DetachVirtualDevice(Device& device) {
    if (!device.virtual_id) return;
    if (device.dpd_source.generation)
        mscharged::platform::DetachNativeWpadDpdSource(device.dpd_source);
    device.dpd_source = {};
    if (device.nunchuk_source.generation)
        mscharged::platform::DetachNativeWpadNunchukSource(device.nunchuk_source);
    device.nunchuk_source = {};
    if (device.gyro) {
        std::lock_guard lock(Get().mutex);
        Get().gyro_motion.erase(device.input_id);
    }
    device.gyro = false;
    const auto id = device.virtual_id;
    mscharged::platform::SetNativeWpadFixedChannel(id, -1);
    SDL_CloseJoystick(device.virtual_joystick);
    device.virtual_joystick = nullptr;
    device.virtual_id = 0;
    device.channel = device.joined = -1;
    Require(SDL_DetachVirtualJoystick(id), "Retire desktop virtual core-Wii device");
}
bool AnyButtonHeld(SDL_Gamepad* input, bool triggers) {
    for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button)
        if (SDL_GetGamepadButton(input, SDL_GamepadButton(button))) return true;
    constexpr auto pressed = mscharged::platform::kGamepadTriggerPressed;
    return triggers && (SDL_GetGamepadAxis(input, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > pressed ||
                        SDL_GetGamepadAxis(input, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > pressed);
}
// `plays`: WPAD sees it at once; otherwise it is open without a player, as a
// pad that sits out.
std::unique_ptr<Device> MakeDevice(SDL_Gamepad* input = nullptr, bool plays = true) {
    auto result = std::make_unique<Device>();
    result->owner = std::this_thread::get_id();
    result->input = input;
    if (input) result->input_id = SDL_GetGamepadID(input);
    if (plays) AttachVirtualDevice(*result);
    return result;
}
// The WPAD channel `settings` give the gamepad in `slot`, -1 for none.
int PadChannel(const mscharged::platform::DesktopWpadSettings& settings, std::size_t slot) {
    return mscharged::IsGameCubeSlot(slot) ? settings.gamecube_channels[slot - mscharged::kNumberedGamepads]
                                           : settings.gamepad_channels[slot];
}
void CheckPadChannels(const mscharged::platform::DesktopWpadSettings& settings) {
    for (std::size_t slot = 0; slot < mscharged::kGamepadSlots; ++slot)
        if (const int channel = PadChannel(settings, slot); channel < -1 || channel >= WPAD_MAX_CONTROLLERS)
            throw std::invalid_argument("Gamepad player outside Wii hardware ports");
}
void Retire(std::unique_ptr<Device>& device) {
    if (!device) return;
    DetachVirtualDevice(*device);
    if (device->input) SDL_CloseGamepad(device->input);
    device.reset();
}
// The keyboard & mouse remote and its observation producers.
void AttachKeyboard(State& state) {
    state.keyboard = MakeDevice();
    try {
        if (state.settings.mouse)
            state.keyboard->dpd_source = mscharged::platform::AttachNativeWpadDpdSource(state.keyboard->virtual_id);
        if (state.settings.nunchuk)
            state.keyboard->nunchuk_source =
                mscharged::platform::AttachNativeWpadNunchukSource(state.keyboard->virtual_id);
        if (state.settings.keyboard_channel >= 0)
            mscharged::platform::SetNativeWpadFixedChannel(state.keyboard->virtual_id, state.settings.keyboard_channel);
    } catch (...) {
        Retire(state.keyboard);
        throw;
    }
}
// The controller keyboard & mouse stood in for has joined on their channel.
void EndKeyboardStandIn(State& state, const char* device) {
    // Keyboard & mouse that moved there from their own player go back to it.
    if (state.settings.keyboard_home_channel >= 0) {
        int home = -1;
        {
            std::lock_guard lock(state.mutex);
            auto& settings = state.settings;
            home = std::exchange(settings.keyboard_home_channel, -1);
            SDL_Log("%s connected: it is player %d again; keyboard & mouse are player %d again", device,
                    settings.keyboard_channel + 1, home + 1);
            settings.keyboard_channel = home;
            settings.keyboard_stands_in = false;
            settings.mouse_after_stand_in = -1;
        }
        mscharged::platform::SetNativeWpadFixedChannel(state.keyboard->virtual_id, home);
        return;
    }
    Retire(state.keyboard);
    bool shared = false;
    int mouse_player = -1;
    {
        std::lock_guard lock(state.mutex);
        auto& settings = state.settings;
        settings.keyboard_stands_in = false;
        SDL_Log("%s connected: it is player %d instead of keyboard & mouse", device, settings.keyboard_channel + 1);
        // Keyboard & mouse no longer play; with controls.mouse_pointer the
        // mouse goes on pointing, for the controller now.
        shared = settings.share_mouse_with_remotes;
        settings.keyboard = settings.nunchuk = settings.share_mouse_with_remotes = false;
        settings.mouse = settings.mouse_after_stand_in >= 0 && settings.pointer_projection != nullptr;
        settings.mouse_player_channel = mouse_player = settings.mouse ? settings.mouse_after_stand_in : -1;
        settings.mouse_after_stand_in = -1;
        if (!settings.mouse) ReleaseMouseButtons(state);
    }
    if (shared) mscharged::platform::SetNativeWpadSharedPointer(nullptr);
    if (mouse_player >= 0) SDL_Log("The mouse also points for player %d (controls.mouse_pointer)", mouse_player + 1);
}
bool SDLCALL Watch(void*, SDL_Event* event) {
    auto& state = Get();
    std::lock_guard lock(state.mutex);
    if (!state.ready) return true;
    try {
        if (event->type == SDL_EVENT_WINDOW_FOCUS_GAINED && event->window.windowID == state.window)
            state.focused = true;
        else if ((event->type == SDL_EVENT_WINDOW_FOCUS_LOST || event->type == SDL_EVENT_WINDOW_HIDDEN ||
                  event->type == SDL_EVENT_WINDOW_MINIMIZED) && event->window.windowID == state.window) {
            state.focused = false;
            ClearKeyboard(state);
            ClearMouse(state);
        } else if (event->type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE) {
            // Every gyro and accelerometer reading of a gyro pointer pad.
            const auto motion = state.gyro_motion.find(event->gsensor.which);
            if (motion != state.gyro_motion.end()) {
                if (event->gsensor.sensor == SDL_SENSOR_GYRO)
                    mscharged::platform::AddGyroReading(motion->second, event->gsensor.data,
                                                        event->gsensor.sensor_timestamp);
                else if (event->gsensor.sensor == SDL_SENSOR_ACCEL)
                    mscharged::platform::AddAccelReading(motion->second, event->gsensor.data,
                                                         event->gsensor.sensor_timestamp);
            }
        } else if (event->type == SDL_EVENT_KEYBOARD_REMOVED) {
            // SDL removal does not guarantee a final key-up or focus loss.
            // Retire only this actual input instance, not the virtual remote.
            state.keyboard_keys.erase(event->kdevice.which);
            RebuildKeys(state);
        } else if ((event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) &&
                   event->key.windowID == state.window && unsigned(event->key.scancode) < state.keys.size()) {
            const auto scancode = std::size_t(event->key.scancode);
            if (event->type == SDL_EVENT_KEY_DOWN && state.focused) {
                state.keyboard_keys.try_emplace(event->key.which).first->second.set(scancode);
                state.keys[scancode] = true;
                const auto bound = [&](std::size_t action) {
                    for (const auto input : state.settings.keys[action])
                        if (input != mscharged::platform::kKeyNone && input == event->key.scancode) return true;
                    return false;
                };
                if (!event->key.repeat && bound(mscharged::KeyActionShakeRemote)) ++state.shake_requests[RemoteShake];
                if (!event->key.repeat && bound(mscharged::KeyActionShakeNunchuk)) ++state.shake_requests[NunchukShake];
            } else {
                auto source = state.keyboard_keys.find(event->key.which);
                if (source != state.keyboard_keys.end()) {
                    source->second.reset(scancode);
                    if (source->second.none()) state.keyboard_keys.erase(source);
                }
                state.keys[scancode] = false;
                for (const auto& keys : state.keyboard_keys)
                    state.keys[scancode] = state.keys[scancode] || keys.second[scancode];
            }
        }
        if (state.settings.mouse) {
            if (event->type == SDL_EVENT_MOUSE_REMOVED) {
                state.mouse_button_sources.erase(event->mdevice.which);
                RebuildMouseButtons(state);
                if (state.mouse_known && state.mouse_position_source == event->mdevice.which) {
                    state.mouse_known = state.mouse_inside = false;
                    state.mouse_position_source = 0;
                }
            } else if (event->type == SDL_EVENT_WINDOW_MOUSE_ENTER && event->window.windowID == state.window)
                state.mouse_inside = true;
            else if ((event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE || event->type == SDL_EVENT_WINDOW_DESTROYED) &&
                     event->window.windowID == state.window) {
                ClearMouse(state);
            } else if (event->type == SDL_EVENT_MOUSE_MOTION && event->motion.windowID == state.window &&
                       event->motion.which != SDL_TOUCH_MOUSEID && event->motion.which != SDL_PEN_MOUSEID) {
                state.mouse_x = event->motion.x;
                state.mouse_y = event->motion.y;
                state.mouse_used = Clock::now();
                state.mouse_position_source = event->motion.which;
                state.mouse_known = state.focused;
                state.mouse_inside = state.focused;
            } else if ((event->type == SDL_EVENT_MOUSE_BUTTON_DOWN || event->type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                       event->button.windowID == state.window && event->button.which != SDL_TOUCH_MOUSEID &&
                       event->button.which != SDL_PEN_MOUSEID &&
                       (event->button.button == SDL_BUTTON_LEFT || event->button.button == SDL_BUTTON_RIGHT ||
                        (state.settings.keyboard && mscharged::platform::MouseKeyInput(event->button.button) !=
                                                        mscharged::platform::kKeyNone))) {
                // Mouse buttons press the keyboard actions bound to them (issue
                // #62); left and right click are A and B while none takes them.
                const Uint32 bit = SDL_BUTTON_MASK(event->button.button);
                if (event->button.down && state.focused) {
                    auto& held = state.mouse_button_sources.try_emplace(event->button.which, 0).first->second;
                    const bool pressed = !(held & bit);
                    held |= bit;
                    const auto input = mscharged::platform::MouseKeyInput(event->button.button);
                    const auto bound = [&](std::size_t action) {
                        const auto& keys = state.settings.keys[action];
                        return input != mscharged::platform::kKeyNone && (keys[0] == input || keys[1] == input);
                    };
                    if (pressed && state.settings.keyboard && bound(mscharged::KeyActionShakeRemote))
                        ++state.shake_requests[RemoteShake];
                    if (pressed && state.settings.keyboard && bound(mscharged::KeyActionShakeNunchuk))
                        ++state.shake_requests[NunchukShake];
                } else {
                    auto source = state.mouse_button_sources.find(event->button.which);
                    if (source != state.mouse_button_sources.end()) {
                        source->second &= ~bit;
                        if (!source->second) state.mouse_button_sources.erase(source);
                    }
                }
                RebuildMouseButtons(state);
                state.mouse_used = Clock::now();
                state.mouse_x = event->button.x;
                state.mouse_y = event->button.y;
                state.mouse_position_source = event->button.which;
                state.mouse_known = state.focused;
                state.mouse_inside = state.focused;
            }
        }
    } catch (const std::bad_alloc&) {
        // Metadata allocation failure cannot escape an SDL worker's watcher.
        // The initialized native owner reports the failure before raw delivery.
        state.event_memory_failed = true;
    }
    // Workers latch raw device intent only. No game callbacks/managers run here.
    return true;
}
// Held keys and mouse buttons (SDL_BUTTON_MASK bits) of the keyboard & mouse remote.
struct KeyboardInput {
    const std::array<bool, SDL_SCANCODE_COUNT>& keys;
    Uint32 mouse_buttons;
};
// Whether any key or mouse button of a keyboard action is held.
bool Held(const KeyboardInput& input, const mscharged::platform::KeyBindings& bindings, std::size_t action) {
    for (const auto key : bindings[action]) {
        if (const Uint8 button = mscharged::platform::MouseButtonOf(key)) {
            if (input.mouse_buttons & SDL_BUTTON_MASK(button)) return true;
        } else if (key > mscharged::platform::kKeyNone && key < SDL_SCANCODE_COUNT && input.keys[key])
            return true;
    }
    return false;
}
std::array<bool, 11> KeyboardButtons(const KeyboardInput& keys, const mscharged::platform::KeyBindings& bindings) {
    // WPAD order: A, B, 1, 2, +, -, HOME, up, down, left, right.
    std::array<bool, 11> buttons{};
    for (std::size_t n = 0; n < buttons.size(); ++n) buttons[n] = Held(keys, bindings, mscharged::KeyActionA + n);
    return buttons;
}
mscharged::platform::NativeNunchukObservation KeyboardNunchuk(const KeyboardInput& keys,
                                                              const mscharged::platform::KeyBindings& bindings) {
    // Full deflection of a physical stick after WPAD centre calibration is
    // about 100 counts; diagonals stay on the same circular gate. Original
    // ClampWiiStick and KPAD apply their own dead zones and normalisation.
    const int x = int(Held(keys, bindings, mscharged::KeyActionStickRight)) -
                  int(Held(keys, bindings, mscharged::KeyActionStickLeft));
    const int y = int(Held(keys, bindings, mscharged::KeyActionStickUp)) -
                  int(Held(keys, bindings, mscharged::KeyActionStickDown));
    const int reach = x && y ? 71 : 100;
    mscharged::platform::NativeNunchukObservation result{};
    result.stick_x = static_cast<std::int8_t>(x * reach);
    result.stick_y = static_cast<std::int8_t>(y * reach);
    result.c = Held(keys, bindings, mscharged::KeyActionC);
    result.z = Held(keys, bindings, mscharged::KeyActionZ);
    result.acc_z = mscharged::platform::kNativeNunchukGravity;
    return result;
}
// RECHARGED_TEST_ACCEL_NOISE=<milli-g> (0-500), a test aid for rollback
// network matches: every report moves the Remote's and the Nunchuk's
// accelerometers by up to that much on each axis, at random, as a real Wii
// Remote held in the hand does. The game's inputs then change nearly every
// step (PackDetInput keeps about 0.02 g), and the other machine's predictions
// miss as against a real Remote. A shake (five-sample deltas over 1.33 g on
// the Remote, 2.5 g on the Nunchuk) stays far above it. Unset or 0: still.
float AccelNoiseG() {
    static const float noise = [] {
        const char* text = std::getenv("RECHARGED_TEST_ACCEL_NOISE");
        return text && *text ? float(std::clamp(std::atoi(text), 0, 500)) / 1000.0f : 0.0f;
    }();
    return noise;
}
// One axis's noise (in g) for this report.
float NextNoise(Device& device) {
    const float noise = AccelNoiseG();
    if (noise <= 0.0f) return 0.0f;
    return std::uniform_real_distribution<float>(-noise, noise)(device.noise);
}
// Flick acceleration (in g) for this report of a shake on the device.
float NextShake(Device& device, Shake shake) {
    if (!device.shaking[shake]) return 0.0f;
    const int report = device.shake_reports[shake]++;
    if (report < ShakeHalfReports) return ShakeG;
    if (report < 2 * ShakeHalfReports) return -ShakeG;
    device.shaking[shake] = false;
    return 0.0f;
}
void Report(Device& device, const std::array<bool, 11>& buttons, Clock::time_point now,
            const mscharged::platform::NativeDpdObservation* observation = nullptr,
            const mscharged::platform::NativeNunchukObservation* nunchuk = nullptr) {
    if (now < device.next_report) return;
    device.next_report = now + ReportPeriod;
    const float remote_shake_g = NextShake(device, RemoteShake);
    const float nunchuk_shake_g = NextShake(device, NunchukShake);
    if (device.dpd_source.generation) {
        if (!observation) throw std::logic_error("Mouse camera report lacks its raw observation");
        mscharged::platform::SubmitNativeWpadDpdObservation(device.dpd_source, *observation);
    }
    if (device.nunchuk_source.generation) {
        if (!nunchuk) throw std::logic_error("Nunchuk report lacks its raw observation");
        auto reported = *nunchuk;
        constexpr float gravity = mscharged::platform::kNativeNunchukGravity;
        reported.acc_x = static_cast<std::int16_t>(std::lround((nunchuk_shake_g + NextNoise(device)) * gravity));
        reported.acc_y = static_cast<std::int16_t>(reported.acc_y + std::lround(NextNoise(device) * gravity));
        reported.acc_z = static_cast<std::int16_t>(reported.acc_z + std::lround(NextNoise(device) * gravity));
        mscharged::platform::SubmitNativeWpadNunchukObservation(device.nunchuk_source, reported);
    }
    for (int n = 0; n < int(buttons.size()); ++n)
        Require(SDL_SetJoystickVirtualButton(device.virtual_joystick,
            int(SDL_GAMEPAD_BUTTON_MISC1) + n, buttons[n]), "Publish actual desktop buttons");
#if defined(__SWITCH__)
    SDL_UpdateJoysticks();
#else
    mscharged::platform::UpdateVirtualControllers();
#endif
    if (device.sensors_enabled) {
        // Explicit neutral core-Wii gravity in the existing SDL driver's SI
        // coordinate convention. Mouse IR words come from the separately
        // declared raw camera; only a requested shake key adds an X flick
        // (and RECHARGED_TEST_ACCEL_NOISE its noise).
        const float gravity[3]{(remote_shake_g + NextNoise(device)) * kGravityMs2,
                               (1.0f + NextNoise(device)) * kGravityMs2, NextNoise(device) * kGravityMs2};
        Require(SDL_SendJoystickVirtualSensorData(device.virtual_joystick,
            SDL_SENSOR_ACCEL, SDL_GetTicksNS(), gravity, 3), "Publish desktop core-Wii raw report");
    }
}
// Gamepad players: the pad is a Wii Remote with Nunchuk (see desktop_wpad.h).
// Gamepad `index`'s profile; a built-in layout (Default, Classic 1.1) takes
// the controller's own.
void ApplyPadProfile(State& state, Device& pad, int index) {
    pad.profile = state.settings.gamepad_profiles[std::size_t(index)];
    if (pad.profile.follow_controller)
        pad.profile = mscharged::platform::GamepadLayoutProfile(
            mscharged::platform::GamepadFamilyOf(SDL_GetGamepadType(pad.input)), pad.profile.layout);
}
// The calibration of the controller's sticks, with a line for the log.
void ApplyPadCalibration(State& state, Device& pad, int index) {
    pad.sticks = mscharged::FindStickCalibrations(state.settings.stick_calibrations, pad.calibration.id);
    if (pad.sticks[0].Any() || pad.sticks[1].Any())
        SDL_Log("%s: calibrated sticks: left %s; right %s", mscharged::GamepadSlotText(std::size_t(index)).c_str(),
                mscharged::platform::StickCalibrationText(pad.sticks[0]).c_str(),
                mscharged::platform::StickCalibrationText(pad.sticks[1]).c_str());
}
void StartPadGyro(State& state, Device& pad, int index);
void AttachGamepadPlayer(State& state, Device& pad, int index) {
    pad.nunchuk_source = mscharged::platform::AttachNativeWpadNunchukSource(pad.virtual_id);
    if (state.settings.pointer_projection)
        pad.dpd_source = mscharged::platform::AttachNativeWpadDpdSource(pad.virtual_id);
    pad.channel = PadChannel(state.settings, std::size_t(index));
    mscharged::platform::SetNativeWpadFixedChannel(pad.virtual_id, pad.channel);
    StartPadGyro(state, pad, index);
}
// The gyro points (the profile's gyro_pointer) once the pad points.
void StartPadGyro(State& state, Device& pad, int index) {
    if (pad.gyro || !pad.dpd_source.generation || !pad.profile.gyro_pointer) return;
    // The gyro points when the pad has one; its accelerometer, when it has
    // one too, gives the room's vertical. Without a gyro the stick points.
    const char* name = SDL_GetGamepadName(pad.input);
    if (SDL_GamepadHasSensor(pad.input, SDL_SENSOR_GYRO) &&
            SDL_SetGamepadSensorEnabled(pad.input, SDL_SENSOR_GYRO, true)) {
        if (SDL_GamepadHasSensor(pad.input, SDL_SENSOR_ACCEL))
            SDL_SetGamepadSensorEnabled(pad.input, SDL_SENSOR_ACCEL, true);
        {
            std::lock_guard lock(state.mutex);
            state.gyro_motion[pad.input_id] = {};
        }
        pad.gyro = true;
        SDL_Log("%s (%s): the gyro moves the pointer (speed %d%%)", mscharged::GamepadSlotText(std::size_t(index)).c_str(),
                name ? name : "controller", pad.profile.gyro_speed);
    } else
        SDL_Log("%s (%s) has no gyro: its stick moves the pointer", mscharged::GamepadSlotText(std::size_t(index)).c_str(),
                name ? name : "controller");
}
void StopPadGyro(State& state, Device& pad) {
    if (!pad.gyro) return;
    {
        std::lock_guard lock(state.mutex);
        state.gyro_motion.erase(pad.input_id);
    }
    pad.gyro = false;
    SDL_SetGamepadSensorEnabled(pad.input, SDL_SENSOR_GYRO, false);
    SDL_SetGamepadSensorEnabled(pad.input, SDL_SENSOR_ACCEL, false);
}
// The stick of the Nunchuk stick or the pointer (the profile's sticks), as the
// controller's sticks are calibrated, after the profile's dead zones; y down as
// SDL reports it. A real Nunchuk's stick (octagon_stick) leaves its dead zones
// to the game.
mscharged::platform::StickTilt PadStick(const Device& pad, bool nunchuk) {
    const auto sticks = pad.profile.sticks;
    const bool left = sticks == mscharged::GamepadSticks::Shared
        || nunchuk != (sticks == mscharged::GamepadSticks::Swapped);
    const bool octagon = nunchuk && pad.profile.octagon_stick;
    const auto raw = mscharged::platform::GamepadStickRaw(pad.input, !left);
    const auto stick = mscharged::platform::CalibratedStick(pad.sticks[left ? 0 : 1], raw.x, raw.y);
    return mscharged::platform::ApplyStickDeadzones(stick.x, stick.y, octagon ? 0 : pad.profile.inner_deadzone,
                                                    octagon ? 100 : pad.profile.outer_deadzone);
}
bool PadHeld(const Device& pad, std::size_t action) {
    namespace mp = mscharged::platform;
    for (const auto input : pad.profile.bindings[action]) {
        // A tested pad's buttons only (not its triggers or stick directions).
        if (pad.tested && input >= mp::kGamepadTriggerBase) continue;
        if (mscharged::platform::IsGamepadStickDirection(input)) {
            if (pad.stick_held[std::size_t(input - mscharged::platform::kGamepadStickBase)]) return true;
        } else if (mscharged::platform::GamepadInputHeld(pad.input, input, pad.profile.trigger_press))
            return true;
    }
    return false;
}
// A BUTTONS page's wait for a press (SetDesktopGamepadCapture), once a
// service: what the pad holds now (buttons, triggers past half their travel,
// stick directions past half theirs), a new press of it while it waits, and
// the quiet that lasts until everything is up again.
void ServiceGamepadCapture(State& state, bool focused) {
    namespace mp = mscharged::platform;
    const int slot = state.capture_slot >= 0 ? state.capture_slot : state.quiet_slot;
    if (slot < 0) return;
    const auto& pad = state.pads[std::size_t(slot)];
    if (!pad) {
        state.capture_slot = state.quiet_slot = -1;
        state.capture_held.clear();
        state.capture_known = false;
        return;
    }
    const auto had = [&](mp::GamepadInput input) {
        return std::find(state.capture_held.begin(), state.capture_held.end(), input) != state.capture_held.end();
    };
    std::vector<mp::GamepadInput> held;
    for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button)
        if (SDL_GetGamepadButton(pad->input, SDL_GamepadButton(button))) held.push_back(button);
    for (const auto axis : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER})
        if (SDL_GetGamepadAxis(pad->input, axis) > mp::kGamepadTriggerPressed)
            held.push_back(mp::kGamepadTriggerBase + int(axis));
    for (int direction = 0; direction < mp::GamepadStickDirectionCount; ++direction) {
        const auto input = mp::kGamepadStickBase + direction;
        if (mp::GamepadStickDirectionHeld(pad->input, input, had(input), pad->sticks)) held.push_back(input);
    }
    if (state.capture_slot >= 0) {
        if (focused && state.capture_known)
            for (const auto input : held)
                if (!had(input)) {
                    state.captured = input;
                    state.capture_slot = -1;
                    state.quiet_slot = slot;
                    break;
                }
        state.capture_known = true;
    }
    if (state.capture_slot < 0 && held.empty()) state.quiet_slot = -1;
    state.capture_held = std::move(held);
}
// Stick directions keep their press until the stick falls back (see
// GamepadStickDirectionHeld), so a stick resting near the press point does not
// press again and again. Without focus nothing is pressed.
void UpdateStickDirections(Device& pad, bool focused) {
    for (std::size_t n = 0; n < pad.stick_held.size(); ++n)
        pad.stick_held[n] = focused && mscharged::platform::GamepadStickDirectionHeld(
            pad.input, mscharged::platform::kGamepadStickBase + int(n), pad.stick_held[n], pad.sticks);
}
mscharged::platform::NativeNunchukObservation GamepadNunchuk(Device& pad, bool focused) {
    // The Nunchuk stick (left by default) through the profile's dead zones, in
    // counts the original ClampWiiStick/KPAD turn back into exactly that tilt
    // (see NunchukStickCounts), or a real Nunchuk's counts (octagon_stick).
    // C and Z follow the profile's inputs.
    mscharged::platform::NativeNunchukObservation result{};
    result.acc_z = mscharged::platform::kNativeNunchukGravity;
    if (!focused) return result;
    const auto tilt = pad.tested ? mscharged::platform::StickTilt{} : PadStick(pad, true);
    const auto counts = pad.profile.octagon_stick ? mscharged::platform::OctagonNunchukStickCounts({tilt.x, -tilt.y})
                                                  : mscharged::platform::NunchukStickCounts({tilt.x, -tilt.y});
    result.stick_x = counts[0];
    result.stick_y = counts[1];
    result.z = PadHeld(pad, mscharged::GamepadActionZ);
    result.c = PadHeld(pad, mscharged::GamepadActionC);
    return result;
}
void UpdateGamepadShakes(Device& pad, bool focused) {
    // One flick per press of the shake inputs (right trigger / bumper by default).
    const std::array<bool, ShakeCount> held{
        focused && PadHeld(pad, mscharged::GamepadActionShakeRemote),
        focused && PadHeld(pad, mscharged::GamepadActionShakeNunchuk)};
    for (int shake = 0; shake != ShakeCount; ++shake) {
        if (held[shake] && !pad.shake_held[shake]) {
            pad.shake_reports[shake] = 0;
            pad.shaking[shake] = true;
        } else if (!focused) pad.shaking[shake] = false;
        pad.shake_held[shake] = held[shake];
    }
}
mscharged::platform::NativeDpdObservation GamepadPointer(State& state, Device& pad, bool focused, Clock::time_point now) {
    // The pointer stick (see the profile's sticks) moves across the picture:
    // pushed past the outer dead zone it crosses its width in about 0.8 s (at
    // pointer_speed 100 %). It stays where it was left. Stick and gyro
    // pointers go back to the middle whenever the game turns the pointer
    // camera on (menus, the goalie's Mega Strike defence): in a match the
    // camera is off, and a stick that also moves the Nunchuk stick (shared
    // sticks) has moved the pointer meanwhile.
    const float seconds = pad.last_service == Clock::time_point{} ? 0.0f
        : std::min(0.1f, std::chrono::duration<float>(now - pad.last_service).count());
    pad.last_service = now;
    const int channel = pad.channel >= 0 ? pad.channel : mscharged::platform::GetNativeWpadChannel(pad.virtual_id);
    const bool camera = channel >= 0 && WPADIsDpdEnabled(channel);
    const bool camera_on = camera && !pad.pointer_camera;
    pad.pointer_camera = camera;
    if (pad.gyro) {
        // The gyro turns the pointer like a Wii Remote. It also goes back to
        // the middle on the recentre button. Turns while the window has no
        // focus are dropped.
        const bool recenter = focused && PadHeld(pad, mscharged::GamepadActionRecenterPointer);
        const bool centre = (recenter && !pad.recenter_held) || camera_on;
        mscharged::platform::GyroTurn turn;
        {
            std::lock_guard lock(state.mutex);
            const auto motion = state.gyro_motion.find(pad.input_id);
            if (motion != state.gyro_motion.end()) {
                turn = mscharged::platform::TakeGyroTurn(motion->second, seconds);
                if (centre) mscharged::platform::ClearGyroTurn(motion->second);
            }
        }
        if (centre) pad.pointer_x = pad.pointer_y = 0.5f;
        else if (focused)
            mscharged::platform::MoveGyroPointer(pad.pointer_x, pad.pointer_y, turn, pad.profile.gyro_speed,
                                                 state.picture_aspect);
        pad.recenter_held = recenter;
    } else if (camera_on) pad.pointer_x = pad.pointer_y = 0.5f;
    else if (focused && !pad.tested) {
        const float speed = 1.25f * float(state.settings.pointer_speed) / 100.0f;
        const auto tilt = PadStick(pad, false);
        pad.pointer_x = std::clamp(pad.pointer_x + tilt.x * speed * seconds, 0.0f, 1.0f);
        pad.pointer_y = std::clamp(pad.pointer_y + tilt.y * speed * seconds, 0.0f, 1.0f);
    }
    return mscharged::platform::MakeDesktopDpdObservation(pad.pointer_x, pad.pointer_y, WPADGetSensorBarPosition(),
                                                          focused && state.ready, state.settings.kpad_sensor_height);
}
} // namespace

namespace mscharged::platform {
void InitializeDesktopWpad(SDL_Window* window, DesktopWpadSettings settings) {
    auto& state = Get();
    if (!window || !SDL_GetWindowID(window))
        throw std::invalid_argument("Desktop WPAD transport requires the actual host window");
    if (settings.mouse && !settings.pointer_projection)
        throw std::invalid_argument("Mouse camera requires a successful-Present content projection");
    if (settings.nunchuk && !settings.keyboard)
        throw std::invalid_argument("The desktop Nunchuk requires the keyboard profile");
    if (settings.share_mouse_with_remotes && !settings.mouse)
        throw std::invalid_argument("Sharing the mouse camera requires the mouse profile");
    if (settings.mouse_player_channel < -1 || settings.mouse_player_channel >= WPAD_MAX_CONTROLLERS ||
        (settings.mouse_player_channel >= 0 && (!settings.mouse || settings.keyboard)))
        throw std::invalid_argument("The mouse joins a controller player only without keyboard & mouse playing");
    if (settings.keyboard_channel < -1 || settings.keyboard_channel >= WPAD_MAX_CONTROLLERS)
        throw std::invalid_argument("Keyboard & mouse player outside Wii hardware ports");
    CheckPadChannels(settings);
    {
        std::lock_guard lock(state.mutex);
        if (state.ready) throw std::logic_error("Desktop WPAD transport is already initialized");
        state.owner = std::this_thread::get_id();
        state.window = SDL_GetWindowID(window);
        state.settings = settings;
        state.focused = SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS;
        ClearKeyboard(state);
        ClearMouse(state);
        state.mouse_lend = state.mouse_lent = false;
        state.event_memory_failed = false;
        state.ready = true;
    }
    try {
        if (settings.keyboard || settings.gamepads || settings.mouse) {
            const auto* previous = SDL_GetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
            state.had_background_hint = previous != nullptr;
            state.background_hint = previous ? previous : "";
            Require(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"),
                "Enable explicit desktop raw-report delivery across focus changes");
            state.owns_background_hint = true;
        }
    } catch (...) {
        std::lock_guard lock(state.mutex); state.ready = false; throw;
    }
    if (!SDL_AddEventWatch(Watch, nullptr)) {
        RestoreBackgroundHint();
        std::lock_guard lock(state.mutex);
        state.ready = false;
        throw std::runtime_error(SDL_GetError());
    }
    try {
        if (settings.keyboard || (settings.mouse && settings.mouse_player_channel < 0)) AttachKeyboard(state);
    }
    catch (...) {
        Retire(state.keyboard);
        SDL_RemoveEventWatch(Watch, nullptr);
        RestoreBackgroundHint();
        std::lock_guard lock(state.mutex);
        state.ready = false;
        throw;
    }
}
void ServiceDesktopWpad() {
    RequireOwner();
    auto& state = Get();
#if defined(__SWITCH__)
    SDL_UpdateGamepads();
#else
    UpdateVirtualControllers();
#endif
    for (auto& pad : state.pads) if (pad && !SDL_GamepadConnected(pad->input)) Retire(pad);
    std::erase_if(state.idle_ports, [](const State::IdlePort& port) {
        if (SDL_GamepadConnected(port.input)) return false;
        SDL_CloseGamepad(port.input);
        return true;
    });
    if (state.settings.gamepads) {
        int count = 0;
        SDL_JoystickID* ids = SDL_GetGamepads(&count);
        if (!ids) throw std::runtime_error(SDL_GetError());
        struct IDs { SDL_JoystickID* p; ~IDs() { SDL_free(p); } } owned{ids};
        std::erase_if(state.waiting_pads,
                      [&](SDL_JoystickID id) { return std::find(ids, ids + count, id) == ids + count; });
        if (state.settings.gamepad_players) UpdateGameCubePorts(state.gamecube_ports, ids, count);
        int free_players = -1;
        // The list keeps this id when a pad below takes over from keyboard &
        // mouse (EndKeyboardStandIn) and their remote goes.
        const SDL_JoystickID keyboard = state.keyboard ? state.keyboard->virtual_id : 0;
        for (int n = 0; n < count; ++n) {
            bool known = ids[n] == keyboard;
            for (const auto& pad : state.pads) if (pad)
                known |= ids[n] == pad->input_id || ids[n] == pad->virtual_id;
            if (known) continue;
            // Actual physical Wii/Nunchuk/Classic identities stay on their
            // independent WPAD provider/extension HOLD; never silently remap
            // a physical Wii extension into a button-only desktop controller.
            const auto vendor = SDL_GetGamepadVendorForID(ids[n]), product = SDL_GetGamepadProductForID(ids[n]);
            if (vendor == 0x057e && (product == 0x0306 || product == 0x0330)) continue;
            // An adapter port that may be empty becomes a gamepad once a button
            // is pressed on it; the ports in use then take players in the
            // order they are used, the empty ones none.
            State::IdlePort* port = nullptr;
            if (mscharged::platform::GamepadPortMayBeEmpty(vendor, product)) {
                auto it = std::find_if(state.idle_ports.begin(), state.idle_ports.end(),
                                       [&](const State::IdlePort& idle) { return idle.id == ids[n]; });
                if (it == state.idle_ports.end()) {
                    SDL_Gamepad* input = SDL_OpenGamepad(ids[n]);
                    if (!input) continue;
                    it = state.idle_ports.insert(it, {ids[n], input});
                }
                if (!it->used) {
                    if (!AnyButtonHeld(it->input, false)) continue;
                    it->used = true;
                    const char* name = SDL_GetGamepadName(it->input);
                    SDL_Log("Gamepad %s (%04x:%04x): a button was pressed on this adapter port, it is in use",
                        name ? name : "controller", vendor, product);
                }
                port = &*it;
            }
            // The lineup's gamepads first, in gamepad order; with free
            // gamepads the others take the lowest free player.
            std::unique_ptr<Device>* slot = nullptr;
            int index = 0;
            // A controller in a GameCube adapter has its port's own slot and
            // takes no player by itself: with free gamepads it is open and
            // listed until it is chosen for one (#243).
            const bool adapter = state.settings.gamepad_players && IsGameCubeAdapterPad(vendor, product);
            if (adapter) {
                const int adapter_port = GameCubePortOf(state.gamecube_ports, ids[n]);
                if (adapter_port < 0) continue;
                index = int(GameCubePortSlot(std::size_t(adapter_port)));
                if (state.pads[std::size_t(index)] ||
                    (PadChannel(state.settings, std::size_t(index)) < 0 && !state.settings.free_gamepads))
                    continue;
                slot = &state.pads[std::size_t(index)];
            }
            const auto take = [&](bool lineup) {
                for (index = 0; index < int(kNumberedGamepads); ++index)
                    if (!state.pads[index] && (!state.settings.gamepad_players || !lineup ||
                                               state.settings.gamepad_channels[index] >= 0)) {
                        slot = &state.pads[index];
                        return;
                    }
            };
#if defined(__SWITCH__)
            SDL_Gamepad* input = nullptr;
            const bool used_port = port != nullptr;
            if (used_port) {
                input = port->input;
                state.idle_ports.erase(state.idle_ports.begin() + (port - state.idle_ports.data()));
            } else if (!(input = SDL_OpenGamepad(ids[n]))) continue;
            const int playerIdx = SDL_GetGamepadPlayerIndex(input);
            if (playerIdx >= 0 && playerIdx < int(kNumberedGamepads) &&
                (!state.settings.gamepad_players || state.settings.gamepad_channels[playerIdx] >= 0)) {
                if (state.pads[playerIdx]) {
                    // Horizon OS exposes Handheld/morphing instances on the same player index;
                    // never spill a duplicate instance into Player 2/3.
                    SDL_CloseGamepad(input);
                    continue;
                }
                index = playerIdx;
                slot = &state.pads[index];
            }
            if (!slot) take(true);
            if (!slot && state.settings.gamepad_players && state.settings.free_gamepads) {
                if (free_players < 0) free_players = mscharged::platform::NativeWpadFreePlayers();
                if (free_players > 0) take(false);
                if (slot) --free_players;
            }
            if (!slot) {
                SDL_CloseGamepad(input);
                continue;
            }
#else
            if (!slot) take(true);
            if (!slot && state.settings.gamepad_players && state.settings.free_gamepads) {
                // Only while a player is free: Wii Remotes and keyboard & mouse
                // hold players too, and an adapter may list a pad for every
                // port, empty or not (#223).
                if (free_players < 0) free_players = mscharged::platform::NativeWpadFreePlayers();
                if (free_players > 0) take(false);
                if (slot) {
                    --free_players;
                    std::erase(state.waiting_pads, ids[n]);
                } else if (std::find(state.waiting_pads.begin(), state.waiting_pads.end(), ids[n]) ==
                           state.waiting_pads.end()) {
                    state.waiting_pads.push_back(ids[n]);
                    const char* name = SDL_GetGamepadNameForID(ids[n]);
                    SDL_Log("Gamepad %s (%04x:%04x) connected: every player is taken, it joins when one is free",
                        name ? name : "controller", vendor, product);
                }
            }
            // Every player has its pad: the others stay closed (opening them
            // here would open and close them again at every service).
            if (!slot) continue;
            SDL_Gamepad* input = nullptr;
            const bool used_port = port != nullptr;
            if (used_port) {
                input = port->input;
                state.idle_ports.erase(state.idle_ports.begin() + (port - state.idle_ports.data()));
            } else if (!(input = SDL_OpenGamepad(ids[n]))) continue;
#endif
            const char* name = SDL_GetGamepadName(input);
            const int channel = state.settings.gamepad_players ? PadChannel(state.settings, std::size_t(index)) : -1;
            const bool idle = adapter && channel < 0;
            if (state.settings.keyboard_stands_in && channel >= 0 && channel == state.settings.keyboard_channel)
                EndKeyboardStandIn(state, (std::string("Gamepad ") + (name ? name : "")).c_str());
            if (state.settings.gamepad_players && channel >= 0)
                SDL_Log("%s (%s, %04x:%04x) plays as player %d", GamepadSlotText(std::size_t(index)).c_str(),
                    name ? name : "controller", vendor, product, channel + 1);
            else if (idle)
                SDL_Log("%s (%s, %04x:%04x) connected: in a GameCube adapter, it plays once it is chosen for a player",
                    GamepadSlotText(std::size_t(index)).c_str(), name ? name : "controller", vendor, product);
            else if (state.settings.gamepad_players)
                SDL_Log("Gamepad %s (%04x:%04x) connected: not in the player lineup, it takes the next free player",
                    name ? name : "controller", vendor, product);
            try {
                *slot = MakeDevice(input, !idle);
                (*slot)->quiet = used_port;
                ApplyPadProfile(state, **slot, index);
                (*slot)->calibration = GamepadCalibrationId(input, adapter ? index - int(GameCubePortSlot(0)) : -1);
                ApplyPadCalibration(state, **slot, index);
                if (state.settings.gamepad_players && !idle) AttachGamepadPlayer(state, **slot, index);
            }
            catch (...) {
                if (*slot) Retire(*slot);
                else SDL_CloseGamepad(input);
                throw;
            }
        }
    }
    bool focused, mouse_known, mouse_inside;
    float mouse_x, mouse_y;
    Uint32 mouse_buttons;
    Clock::time_point mouse_used;
    std::array<bool, SDL_SCANCODE_COUNT> keys;
    std::array<unsigned, ShakeCount> shake_requests;
    {
        std::lock_guard lock(state.mutex);
        if (state.event_memory_failed)
            throw std::runtime_error("Desktop input instance metadata allocation failed");
        focused = state.focused;
        keys = state.keys;
        shake_requests = state.shake_requests;
        state.shake_requests = {};
        mouse_known = state.mouse_known;
        mouse_inside = state.mouse_inside;
        mouse_x = state.mouse_x;
        mouse_y = state.mouse_y;
        mouse_buttons = state.mouse_buttons;
        mouse_used = state.mouse_used;
    }
    NativeDpdObservation observation{};
    if (state.settings.mouse) {
        DesktopDpdProjection projection{};
        SDL_Window* window = SDL_GetWindowFromID(state.window);
        const bool available = window && state.settings.pointer_projection(
            state.settings.pointer_projection_context, window, &projection);
        if (available && (!projection.presented_revision || !std::isfinite(projection.left) ||
                          !std::isfinite(projection.top) || !std::isfinite(projection.width) ||
                          !std::isfinite(projection.height) || projection.width <= 0 || projection.height <= 0))
            throw std::invalid_argument("Native mouse projection has no valid presented content domain");
        const bool visible = available && focused && mouse_known && mouse_inside &&
            mouse_x >= projection.left && mouse_x <= projection.left + projection.width &&
            mouse_y >= projection.top && mouse_y <= projection.top + projection.height;
        const float x = visible ? (mouse_x - projection.left) / projection.width : 0;
        const float y = visible ? (mouse_y - projection.top) / projection.height : 0;
        observation = MakeDesktopDpdObservation(x, y, WPADGetSensorBarPosition(), visible,
                                                state.settings.kpad_sensor_height);
        if (state.settings.share_mouse_with_remotes) SetNativeWpadSharedPointer(&observation);
    }
    const auto now = Clock::now();
    // The gyro pointer takes the same angle across and down the presented picture.
    if (state.settings.pointer_projection &&
        std::any_of(state.pads.begin(), state.pads.end(), [](const auto& pad) { return pad && pad->gyro; })) {
        DesktopDpdProjection projection{};
        SDL_Window* window = SDL_GetWindowFromID(state.window);
        if (window && state.settings.pointer_projection(state.settings.pointer_projection_context, window, &projection) &&
            std::isfinite(projection.width) && std::isfinite(projection.height) &&
            projection.width > 0 && projection.height > 0)
            state.picture_aspect = projection.height / projection.width;
    }
    const Uint32 clicks = mouse_buttons & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK);
    if (clicks) state.mouse_pressed = now;
    const bool can_lend = state.keyboard && state.settings.mouse && DesktopKeyboardWpadChannel() > 0;
    const bool lend = can_lend && state.mouse_lend;
    if (lend != state.mouse_lent && (!can_lend || now - state.mouse_pressed >= std::chrono::milliseconds(500))) {
        state.mouse_lent = lend;
        if (!lend) SetNativeWpadMousePlayer(-1, nullptr, false, false);
    }
    const int mouse_player = state.mouse_lent ? 0 : state.settings.mouse_player_channel;
    if (mouse_player >= 0) {
        // The mouse points while it is in use; otherwise the controller does.
        const bool held = focused && clicks;
        const bool active = held || (focused && mouse_used != Clock::time_point{} &&
                                     now - mouse_used < std::chrono::seconds(3));
        SetNativeWpadMousePlayer(mouse_player, active ? &observation : nullptr,
                                 focused && (mouse_buttons & SDL_BUTTON_LMASK),
                                 focused && (mouse_buttons & SDL_BUTTON_RMASK));
    }
    if (state.keyboard) {
        // Lent to player 1, the mouse has no left and right click here and
        // points nowhere.
        if (state.mouse_lent) {
            mouse_buttons &= ~Uint32(SDL_BUTTON_LMASK | SDL_BUTTON_RMASK);
            observation = MakeDesktopDpdObservation(0, 0, WPADGetSensorBarPosition(), false,
                                                    state.settings.kpad_sensor_height);
        }
        const KeyboardInput keyboard_keys{keys, mouse_buttons};
        auto buttons = focused && state.settings.keyboard ? KeyboardButtons(keyboard_keys, state.settings.keys)
                                                          : std::array<bool, 11>{};
        // Left and right click are independent raw Wii A/B signals while no
        // keyboard action takes them; source KPAD and game listeners retain
        // all edge/lock/invalid-pointer decisions.
        if (focused && state.settings.mouse) {
            const auto unbound = [&](Uint8 button) {
                return !state.settings.keyboard ||
                       !mscharged::platform::BindsInput(state.settings.keys,
                                                        mscharged::platform::MouseKeyInput(button));
            };
            if (unbound(SDL_BUTTON_LEFT)) buttons[0] = buttons[0] || (mouse_buttons & SDL_BUTTON_LMASK);
            if (unbound(SDL_BUTTON_RIGHT)) buttons[1] = buttons[1] || (mouse_buttons & SDL_BUTTON_RMASK);
        }
        // An unfocused Nunchuk is released and level, like the buttons above.
        mscharged::platform::NativeNunchukObservation nunchuk{};
        nunchuk.acc_z = mscharged::platform::kNativeNunchukGravity;
        auto& keyboard = *state.keyboard;
        const bool keyboard_input = focused && state.settings.keyboard;
        for (int shake = 0; shake != ShakeCount; ++shake) {
            // E shakes the Remote, Q the Nunchuk (keyboard profile only).
            if (keyboard_input && shake_requests[shake]) {
                keyboard.shake_reports[shake] = 0;
                keyboard.shaking[shake] = true;
            } else if (!keyboard_input) keyboard.shaking[shake] = false;
        }
        if (keyboard_input) nunchuk = KeyboardNunchuk(keyboard_keys, state.settings.keys);
        Report(keyboard, buttons, now, state.settings.mouse ? &observation : nullptr, &nunchuk);
    }
    // A pad that sits out (SetDesktopPlayers) plays no part until it is
    // chosen again or connects again; nor does one in a GameCube adapter
    // until it is chosen.
    // A pad a BUTTONS page waits on reports nothing, as if unfocused.
    ServiceGamepadCapture(state, focused);
    // Also of one that sits out.
    if (state.test_slot >= 0)
        if (const auto& pad = state.pads[std::size_t(state.test_slot)]; pad && state.test_path.size() < kTestPathMost)
            state.test_path.push_back({mscharged::platform::GamepadStickRaw(pad->input, false),
                                       mscharged::platform::GamepadStickRaw(pad->input, true)});
    for (std::size_t slot = 0; slot < state.pads.size(); ++slot) {
        auto& pad = state.pads[slot];
        if (!pad || !pad->virtual_id) continue;
        if (pad->quiet && !AnyButtonHeld(pad->input, true)) pad->quiet = false;
        const bool pad_focused = focused && int(slot) != state.capture_slot && int(slot) != state.quiet_slot &&
                                 !pad->quiet;
        pad->tested = int(slot) == state.test_slot;
        UpdateStickDirections(*pad, pad_focused);
        std::array<bool, 11> buttons{};
        // WPAD order: A, B, 1, 2, +, -, HOME, up, down, left, right.
        if (pad_focused) for (std::size_t n = 0; n < buttons.size(); ++n)
            buttons[n] = PadHeld(*pad, mscharged::GamepadActionA + n);
        // Steam keeps the Guide button on a Steam Deck, the Switch its HOME:
        // there both sticks pressed in together are HOME (steam_deck.h).
        if (pad_focused && mscharged::platform::SticksAreHome()
                && SDL_GetGamepadButton(pad->input, SDL_GAMEPAD_BUTTON_LEFT_STICK)
                && SDL_GetGamepadButton(pad->input, SDL_GAMEPAD_BUTTON_RIGHT_STICK))
            buttons[mscharged::GamepadActionHome - mscharged::GamepadActionA] = true;
        if (!state.settings.gamepad_players) { Report(*pad, buttons, now); continue; }
        if (pad->channel < 0) {
            // A pad outside the lineup: say which player it became.
            const int joined = mscharged::platform::GetNativeWpadChannel(pad->virtual_id);
            if (joined != pad->joined && joined >= 0) {
                const char* name = SDL_GetGamepadName(pad->input);
                SDL_Log("Gamepad %s plays as player %d", name ? name : "controller", joined + 1);
            }
            pad->joined = joined;
        }
        auto nunchuk = GamepadNunchuk(*pad, pad_focused);
        UpdateGamepadShakes(*pad, pad_focused);
        const auto pointer = GamepadPointer(state, *pad, pad_focused, now);
        Report(*pad, buttons, now, pad->dpd_source.generation ? &pointer : nullptr, &nunchuk);
    }
}
int DesktopKeyboardWpadChannel() {
    auto& state = Get();
    if (!state.ready || !state.keyboard) return -1;
    return GetNativeWpadChannel(state.keyboard->virtual_id);
}
void SetDesktopMousePlayer(int channel) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    if (channel < -1 || channel >= WPAD_MAX_CONTROLLERS)
        throw std::invalid_argument("Mouse player outside Wii hardware ports");
    if (!state.settings.pointer_projection) channel = -1;
    const int before = state.settings.mouse_player_channel;
    {
        std::lock_guard lock(state.mutex);
        auto& settings = state.settings;
        settings.mouse_after_stand_in = settings.keyboard_stands_in ? channel : -1;
        // Keyboard & mouse play (or stand in): the mouse is theirs.
        if (state.keyboard) return;
        settings.keyboard = settings.nunchuk = settings.share_mouse_with_remotes = false;
        settings.mouse = channel >= 0;
        settings.mouse_player_channel = channel;
        if (!settings.mouse) ReleaseMouseButtons(state);
    }
    if (before >= 0 && channel != before) mscharged::platform::SetNativeWpadMousePlayer(-1, nullptr, false, false);
}
void LendDesktopMouse(bool lend) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    state.mouse_lend = lend;
}
int DesktopMouseChannel() {
    auto& state = Get();
    if (!state.ready || !state.settings.mouse) return -1;
    if (state.mouse_lent) return 0;
    return state.settings.mouse_player_channel >= 0 ? state.settings.mouse_player_channel
                                                    : DesktopKeyboardWpadChannel();
}
bool DesktopMousePoints() {
    auto& state = Get();
    return state.ready && state.settings.mouse;
}
void SetDesktopRumbleStrength(int percent) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    state.settings.rumble_strength = std::clamp(percent, 0, 100);
}
void SetDesktopPointerSpeed(int percent) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    state.settings.pointer_speed = std::clamp(percent, kMinPointerSpeed, kMaxPointerSpeed);
}
void SetDesktopKeys(const KeyBindings& keys) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    state.settings.keys = keys;
}
void SetDesktopPlayers(const DesktopWpadSettings& players) {
    RequireOwner();
    auto& state = Get();
    if (players.mouse_player_channel < -1 || players.mouse_player_channel >= WPAD_MAX_CONTROLLERS ||
        (players.mouse_player_channel >= 0 && (!players.mouse || players.keyboard)))
        throw std::invalid_argument("The mouse joins a controller player only without keyboard & mouse playing");
    if (players.keyboard_channel < -1 || players.keyboard_channel >= WPAD_MAX_CONTROLLERS)
        throw std::invalid_argument("Keyboard & mouse player outside Wii hardware ports");
    CheckPadChannels(players);
    if ((players.nunchuk && !players.keyboard) || (players.share_mouse_with_remotes && !players.mouse))
        throw std::invalid_argument("The desktop Nunchuk and shared mouse camera need keyboard & mouse");
    // The keyboard remote's camera and Nunchuk come with it: when they change
    // it connects again.
    const bool remake = state.settings.mouse != players.mouse || state.settings.nunchuk != players.nunchuk;
    const bool shared = state.settings.share_mouse_with_remotes;
    const int mouse_player = state.settings.mouse_player_channel;
    {
        std::lock_guard lock(state.mutex);
        auto& settings = state.settings;
        settings.keyboard = players.keyboard;
        settings.mouse = players.mouse;
        settings.nunchuk = players.nunchuk;
        settings.share_mouse_with_remotes = players.share_mouse_with_remotes;
        settings.keyboard_channel = players.keyboard_channel;
        settings.mouse_player_channel = players.mouse_player_channel;
        settings.mouse_after_stand_in = players.mouse_after_stand_in;
        settings.gamepads = settings.gamepads || players.gamepads;
        settings.gamepad_players = players.gamepad_players;
        settings.gamepad_channels = players.gamepad_channels;
        settings.gamecube_channels = players.gamecube_channels;
        settings.keyboard_stands_in = players.keyboard_stands_in;
        settings.keyboard_home_channel = players.keyboard_home_channel;
        settings.free_gamepads = players.free_gamepads;
        if (!settings.mouse) ReleaseMouseButtons(state);
    }
    if (shared && !players.share_mouse_with_remotes) SetNativeWpadSharedPointer(nullptr);
    if (mouse_player >= 0 && players.mouse_player_channel < 0) SetNativeWpadMousePlayer(-1, nullptr, false, false);
    const bool keyboard = players.keyboard || (players.mouse && players.mouse_player_channel < 0);
    if (state.keyboard && (!keyboard || remake)) Retire(state.keyboard);
    if (keyboard && !state.keyboard) AttachKeyboard(state);
    else if (state.keyboard)
        mscharged::platform::SetNativeWpadFixedChannel(state.keyboard->virtual_id, players.keyboard_channel);
    for (int index = 0; index < int(state.pads.size()); ++index) {
        auto& pad = state.pads[std::size_t(index)];
        if (!pad || !players.gamepad_players) continue;
        const char* name = SDL_GetGamepadName(pad->input);
        const int channel = PadChannel(players, std::size_t(index));
        if (channel < 0) {
            // No longer a player: it sits out until it connects again (one in
            // a GameCube adapter until it is chosen again).
            if (pad->virtual_id) {
                DetachVirtualDevice(*pad);
                pad->idle_released = pad->idle_told = false;
                SDL_Log("%s (%s) sits out", GamepadSlotText(std::size_t(index)).c_str(), name ? name : "controller");
            }
        } else if (!pad->virtual_id) {
            AttachVirtualDevice(*pad);
            AttachGamepadPlayer(state, *pad, index);
        } else if (pad->channel != channel) {
            pad->channel = channel;
            mscharged::platform::SetNativeWpadFixedChannel(pad->virtual_id, channel);
        }
    }
}
bool GamepadPortMayBeEmpty(std::uint16_t vendor, std::uint16_t product) {
    return vendor == 0x0079 && (product == 0x1843 || product == 0x1844 || product == 0x1846);
}
std::array<DesktopGamepad, kGamepadSlots> DesktopGamepads() {
    std::array<DesktopGamepad, kGamepadSlots> pads{};
    auto& state = Get();
    if (!state.ready) return pads;
    RequireOwner();
    for (std::size_t n = 0; n < pads.size(); ++n) {
        const auto& pad = state.pads[n];
        if (!pad) continue;
        const char* name = SDL_GetGamepadName(pad->input);
        pads[n].connected = true;
        pads[n].name = name ? name : "";
        pads[n].channel = pad->virtual_id ? GetNativeWpadChannel(pad->virtual_id) : -1;
        pads[n].type = int(SDL_GetGamepadType(pad->input));
        pads[n].gyro = SDL_GamepadHasSensor(pad->input, SDL_SENSOR_GYRO);
        int percent = -1;
        const auto power = SDL_GetGamepadPowerInfo(pad->input, &percent);
        if ((power == SDL_POWERSTATE_ON_BATTERY || power == SDL_POWERSTATE_CHARGING) && percent >= 0)
            pads[n].battery = std::min(percent, 100);
        pads[n].calibration = pad->calibration;
    }
    return pads;
}
std::optional<int> TakeDesktopIdleGameCubePress() {
    auto& state = Get();
    if (!state.ready) return std::nullopt;
    RequireOwner();
    bool focused;
    {
        std::lock_guard lock(state.mutex);
        focused = state.focused;
    }
    for (std::size_t port = 0; port < kGameCubePorts; ++port) {
        auto& pad = state.pads[GameCubePortSlot(port)];
        if (!pad || pad->virtual_id || pad->idle_told) continue;
        // Not a button held since it stopped playing (the press that chose so).
        if (!AnyButtonHeld(pad->input, true)) pad->idle_released = true;
        else if (focused && pad->idle_released) {
            pad->idle_told = true;
            return int(port);
        }
    }
    return std::nullopt;
}
void SetDesktopGamepadTest(int slot) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    state.test_slot = slot >= 0 && slot < int(state.pads.size()) ? slot : -1;
    state.test_path.clear();
}
std::vector<std::array<StickTilt, 2>> TakeDesktopStickPath() {
    auto& state = Get();
    if (!state.ready) return {};
    RequireOwner();
    return std::exchange(state.test_path, {});
}
std::optional<std::array<Sint16, 6>> DesktopGamepadAxes(int slot) {
    auto& state = Get();
    if (!state.ready || slot < 0 || slot >= int(state.pads.size())) return std::nullopt;
    RequireOwner();
    const auto& pad = state.pads[std::size_t(slot)];
    if (!pad) return std::nullopt;
    std::array<Sint16, 6> axes{};
    for (int n = 0; n < 6; ++n) axes[std::size_t(n)] = SDL_GetGamepadAxis(pad->input, SDL_GamepadAxis(n));
    return axes;
}
void SetDesktopStickCalibrations(std::vector<ControllerCalibration> calibrations) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    state.settings.stick_calibrations = std::move(calibrations);
    for (std::size_t index = 0; index < state.pads.size(); ++index)
        if (auto& pad = state.pads[index])
            pad->sticks = FindStickCalibrations(state.settings.stick_calibrations, pad->calibration.id);
}
void SetDesktopGamepadProfiles(const std::array<GamepadProfile, kGamepadSlots>& profiles) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    state.settings.gamepad_profiles = profiles;
    for (std::size_t index = 0; index < state.pads.size(); ++index) {
        auto& pad = state.pads[index];
        if (!pad) continue;
        const bool gyro = pad->profile.gyro_pointer;
        ApplyPadProfile(state, *pad, int(index));
        if (pad->profile.gyro_pointer && !gyro) StartPadGyro(state, *pad, int(index));
        else if (!pad->profile.gyro_pointer) StopPadGyro(state, *pad);
    }
}
void SetDesktopGamepadCapture(int slot) {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    if (slot < -1 || slot >= int(state.pads.size())) throw std::invalid_argument("No such gamepad to wait for");
    // A wait that stops keeps its pad quiet until what it holds is up.
    if (state.capture_slot >= 0) state.quiet_slot = state.capture_slot;
    state.capture_slot = slot >= 0 && state.pads[std::size_t(slot)] ? slot : -1;
    state.captured.reset();
    if (state.capture_slot >= 0) {
        state.quiet_slot = -1;
        state.capture_known = false;
        state.capture_held.clear();
    }
}
int DesktopGamepadCaptureSlot() {
    auto& state = Get();
    return state.ready ? state.capture_slot : -1;
}
std::optional<GamepadInput> TakeDesktopGamepadCapture() {
    auto& state = Get();
    if (!state.ready) return std::nullopt;
    RequireOwner();
    return std::exchange(state.captured, std::nullopt);
}
int DesktopKeyboardStandInChannel() {
    auto& state = Get();
    if (!state.ready || !state.keyboard || !state.settings.keyboard_stands_in) return -1;
    return state.settings.keyboard_channel;
}
bool StartDesktopKeyboardStandIn(int channel, const DesktopWpadSettings& profile, bool move) {
    auto& state = Get();
    if (!state.ready) return false;
    RequireOwner();
    if (channel < 0 || channel >= WPAD_MAX_CONTROLLERS)
        throw std::invalid_argument("Keyboard & mouse player outside Wii hardware ports");
    // Keyboard & mouse play as another player: with `move` they take this
    // player meanwhile, as they are (their keys, mouse and Nunchuk).
    if (state.keyboard) {
        if (!move || state.settings.keyboard_stands_in || !state.settings.keyboard ||
                state.settings.keyboard_channel < 0 || state.settings.keyboard_channel == channel)
            return false;
        {
            std::lock_guard lock(state.mutex);
            auto& settings = state.settings;
            settings.keyboard_home_channel = settings.keyboard_channel;
            settings.keyboard_channel = channel;
            settings.keyboard_stands_in = true;
        }
        SetNativeWpadFixedChannel(state.keyboard->virtual_id, channel);
        return true;
    }
    const int mouse_player = state.settings.mouse_player_channel;
    {
        std::lock_guard lock(state.mutex);
        auto& settings = state.settings;
        settings.keyboard = true;
        settings.mouse = profile.mouse && settings.pointer_projection != nullptr;
        settings.nunchuk = profile.nunchuk;
        settings.share_mouse_with_remotes = settings.mouse && profile.share_mouse_with_remotes;
        settings.keyboard_channel = channel;
        settings.keyboard_stands_in = true;
        // The mouse is keyboard & mouse's meanwhile; afterwards it points
        // again for the controller it pointed for.
        settings.mouse_after_stand_in = mouse_player;
        settings.mouse_player_channel = -1;
        if (!settings.mouse) ReleaseMouseButtons(state);
    }
    if (mouse_player >= 0) SetNativeWpadMousePlayer(-1, nullptr, false, false);
    AttachKeyboard(state);
    return true;
}
void EndDesktopKeyboardStandIn(const char* device) {
    auto& state = Get();
    if (!state.ready || !state.keyboard || !state.settings.keyboard_stands_in) return;
    RequireOwner();
    EndKeyboardStandIn(state, device);
}
void ShutdownDesktopWpad() {
    auto& state = Get();
    if (!state.ready) return;
    RequireOwner();
    {
        std::lock_guard lock(state.mutex);
        state.ready = false;
        ClearKeyboard(state);
        ClearMouse(state);
    }
    SDL_RemoveEventWatch(Watch, nullptr);
    if (state.settings.share_mouse_with_remotes) SetNativeWpadSharedPointer(nullptr);
    if (state.settings.mouse_player_channel >= 0 || state.mouse_lent) SetNativeWpadMousePlayer(-1, nullptr, false, false);
    state.mouse_lend = state.mouse_lent = false;
    Retire(state.keyboard);
    for (auto& pad : state.pads) Retire(pad);
    state.gamecube_ports = {};
    state.waiting_pads.clear();
    for (const auto& port : state.idle_ports) SDL_CloseGamepad(port.input);
    state.idle_ports.clear();
    state.capture_slot = state.quiet_slot = -1;
    state.capture_held.clear();
    state.capture_known = false;
    state.captured.reset();
    state.test_slot = -1;
    RestoreBackgroundHint();
    state.window = 0;
    state.owner = {};
}
} // namespace mscharged::platform
