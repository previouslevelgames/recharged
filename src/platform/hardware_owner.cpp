#include "platform/hardware_owner.h"
#if defined(MSCHARGED_HOST_SCREENSHOTS)
#include "platform/screenshot_hotkey.h"
#endif
#include "platform/alarms.h"
#if !defined(__SWITCH__)
#include "platform/controller_updates.h"
#endif
#include "platform/gamecube_adapter.h"
#include "platform/gamecube_ports.h"
#include "platform/hotkey_filter.h"
#include "platform/interrupts.h"
#include "platform/stm_device.h"
#include "platform/ios_device.h"
#include "platform/thread_queues.h"
#include "platform/start_players.h"
#include "platform/wiimote_hid.h"

#include <aurora/hardware.h>
#include <revolution/wpad/WPAD.h>
#include <SDL3/SDL.h>

#include <algorithm>
#if defined(__SWITCH__)
#include <atomic>
#endif
#include <cstdint>
#include <chrono>
#include <limits>
#include <mutex>
#include <string>
#include <stdexcept>
#include <thread>
#include <vector>

namespace mscharged::platform {
namespace {
// The device's name for the log (defined below).
std::string PlayerText(const std::string& device);
}
}

namespace {
struct Owner {
    std::mutex latch;
    std::thread::id thread;
    SDL_WindowID window{};
    mscharged::platform::StmInput stm{};
    std::uint64_t pending_power{};
    bool ready{}, active{}, overflow{}, registered{};
#if defined(__SWITCH__)
    std::atomic<bool> ready_atomic{false};
    std::atomic<bool> pending_latch_work{false};
#endif
    bool desktop_cadence{};
    bool watched{}, close_retained{}, close_armed{}, close_requested{}, close_submitted{};
    SDL_Window* close_window{};
    std::uint32_t close_type{};
    std::uint64_t close_timestamp{};
    std::chrono::steady_clock::time_point next_input{};
#if defined(__SWITCH__)
    std::chrono::steady_clock::time_point next_slow_service{};
#endif
    // The players (controls.player1-4), for the PLAYERS page: who the game
    // started with, keyboard & mouse's settings as it asked for them, each
    // player's device by channel ("": nobody) as last placed, and whether
    // they can change while the game runs (owner thread only).
    mscharged::platform::NativePlayers players{};
    mscharged::platform::DesktopWpadSettings keyboard_profile{};
    std::array<std::string, 4> by_channel{};
    bool live_players{};
    // Since when nobody plays as player 1 (zero: someone does).
    std::chrono::steady_clock::time_point player1_gone{};
    // A match is played (SetNativeMatchRunning): keyboard & mouse that play
    // as another player do not move to player 1 meanwhile.
    bool match_running{};
    // Keyboard & mouse played alone and handed player 1 to the controller that
    // joined first, which has not been used yet: the first other controller
    // pressed takes player 1 instead (start_players.h ControllerForPlayer1).
    // Not once sides are chosen or a match starts.
    bool player1_unused{};
    // Until then a press may still come from a controller's former player.
    std::chrono::steady_clock::time_point players_settled{};
    // SetNativeMouseHand: whether the mouse is player 1's while keyboard &
    // mouse play beside that player, and when player 1's controller last
    // pointed by itself.
    bool mouse_player1 = true;
    std::chrono::steady_clock::time_point player1_pointed{};
};
Owner& State() { static Owner owner; return owner; }

// The drivers' part of a plan of the players (start_players.h): the Wii
// Remotes' channels, the channels kept for the lineup, each player's device by
// channel, and the desktop settings' player fields (keyboard & mouse with
// `profile`'s settings when they play).
struct Placement {
    std::map<std::string, int> remotes;
    std::uint32_t reserved = 0;
    std::array<std::string, 4> by_channel{};
    bool waiting = false;
};
Placement Place(const mscharged::platform::NativePlayers& players, const mscharged::platform::StartPlayers& plan,
                const mscharged::platform::DesktopWpadSettings& profile,
                mscharged::platform::DesktopWpadSettings& desktop) {
    using namespace mscharged::platform;
    Placement placement;
    int keyboard = -1;
    desktop.gamepad_channels.fill(-1);
    desktop.gamecube_channels.fill(-1);
    bool pads = false;
    for (std::size_t n = 0; n < 4; ++n) {
        const auto& device = players.lineup[n];
        const int channel = plan.channel[n];
        if (channel < 0) continue;
        placement.by_channel[std::size_t(channel)] = device;
        placement.reserved |= 1u << channel;
        placement.waiting = placement.waiting || plan.waiting[n];
        const int pad = LineupGamepad(device);
        if (device == "keyboard") keyboard = channel;
        else if (pad >= 0) {
            pads = true;
            if (mscharged::IsGameCubeSlot(std::size_t(pad)))
                desktop.gamecube_channels[std::size_t(pad) - mscharged::kNumberedGamepads] = channel;
            else desktop.gamepad_channels[std::size_t(pad)] = channel;
        } else placement.remotes[device] = channel;
    }
    // Keyboard & mouse hand player 1 to its controller when it connects; with
    // nobody in the lineup they are player 1.
    desktop.keyboard_stands_in = plan.keyboard_stands_in && placement.waiting;
    desktop.keyboard_home_channel = -1;
    if (plan.keyboard_stands_in) {
        keyboard = 0;
        placement.reserved |= 1u;
        if (placement.by_channel[0].empty()) placement.by_channel[0] = "keyboard";
    }
    desktop.keyboard = profile.keyboard;
    desktop.mouse = profile.mouse;
    desktop.nunchuk = profile.nunchuk;
    desktop.share_mouse_with_remotes = profile.share_mouse_with_remotes;
    desktop.keyboard_channel = keyboard;
    desktop.mouse_player_channel = desktop.mouse_after_stand_in = -1;
    // The mouse points beside player 1's controller, also once that ends
    // keyboard & mouse's stand-in.
    const int mouse_player = players.mouse_with_controller ? MousePointerChannel(placement.by_channel) : -1;
    if (keyboard < 0) {
        desktop.keyboard = desktop.mouse = desktop.nunchuk = desktop.share_mouse_with_remotes = false;
        desktop.mouse = mouse_player >= 0;
        desktop.mouse_player_channel = mouse_player;
    } else if (desktop.keyboard_stands_in)
        desktop.mouse_after_stand_in = mouse_player;
    desktop.free_gamepads = players.free_join;
    desktop.gamepad_players = desktop.gamepads = players.free_join || pads;
    return placement;
}

void ClearInputState(Owner& state) {
    std::lock_guard lock(state.latch);
#if defined(__SWITCH__)
    state.ready_atomic.store(false, std::memory_order_release);
    state.pending_latch_work.store(false, std::memory_order_release);
#endif
    state.players = {};
    state.keyboard_profile = {};
    state.by_channel = {};
    state.live_players = false;
    state.player1_gone = {};
    state.match_running = false;
    state.player1_unused = false;
    state.players_settled = {};
    state.mouse_player1 = true;
    state.player1_pointed = {};
    state.pending_power = 0;
    state.window = 0;
    state.stm = {};
    state.thread = {};
    state.overflow = false;
    state.watched = state.close_retained = state.close_armed = false;
    state.close_requested = state.close_submitted = false;
    state.close_window = nullptr;
    state.close_type = 0;
    state.close_timestamp = 0;
}

bool SDLCALL Watch(void*, SDL_Event* event) {
    auto& state = State();
    std::lock_guard lock(state.latch);
    if (!state.ready && !state.close_retained) return true;
    if (event->type != SDL_EVENT_QUIT &&
            !(event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event->window.windowID == state.window))
        return true;
    if (state.close_retained) {
        // One host close intent, even when both this watch and the initial
        // non-consuming queue peek observe the same event. Later Aurora EXIT
        // is ordinary queue consumption, not a second power request.
        if (!state.close_requested) {
            state.close_requested = true;
            state.close_type = event->type;
            state.close_timestamp = event->common.timestamp;
#if defined(__SWITCH__)
            state.pending_latch_work.store(true, std::memory_order_release);
#endif
        }
        return true;
    }
    // SDL workers only latch hardware intent. Neither this watcher nor the
    // native owner decides how the original ResetTask responds to that input.
    if (state.pending_power == std::numeric_limits<std::uint64_t>::max()) state.overflow = true;
    else ++state.pending_power;
#if defined(__SWITCH__)
    state.pending_latch_work.store(true, std::memory_order_release);
#endif
    return true;
}

bool IsWiiDevice(Uint16 vendor, Uint16 product) {
    return vendor == 0x057e && (product == 0x0306 || product == 0x0330);
}

// The controllers SDL lists, for logs of players whose controller does not
// play (issue #168): a joystick without a gamepad mapping is never used.
void LogControllers(int gamepads, int wanted, long long milliseconds) {
    SDL_Log("Controllers at start: %d of %d gamepads for the players after %lld ms", gamepads, wanted, milliseconds);
    int total = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&total)) {
        for (int n = 0; n < total; ++n) {
            const char* name = SDL_GetGamepadNameForID(ids[n]);
            const Uint16 vendor = SDL_GetGamepadVendorForID(ids[n]), product = SDL_GetGamepadProductForID(ids[n]);
#if defined(__SWITCH__)
            const char* type = nullptr; // sdl3on2 has no gamepad types
#else
            const char* type = SDL_GetGamepadStringForType(SDL_GetGamepadTypeForID(ids[n]));
#endif
            const char* what = IsWiiDevice(vendor, product) ? "Wii device (own driver)"
                : mscharged::platform::IsGameCubeAdapterPad(vendor, product)
                    ? "in a GameCube adapter, plays only for the player it is chosen for"
                : mscharged::platform::GamepadPortMayBeEmpty(vendor, product)
                    ? "adapter port, a gamepad once a button is pressed on it"
                    : type ? type : "gamepad";
            SDL_Log("  %s (%04x:%04x): %s", name ? name : "unnamed", vendor, product, what);
        }
        SDL_free(ids);
    }
#if !defined(__SWITCH__) // sdl3on2 lists only gamepads
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&total)) {
        for (int n = 0; n < total; ++n) {
            if (SDL_IsGamepad(ids[n])) continue;
            const char* name = SDL_GetJoystickNameForID(ids[n]);
            SDL_Log("  %s (%04x:%04x): joystick without a gamepad mapping (not used)", name ? name : "unnamed",
                SDL_GetJoystickVendorForID(ids[n]), SDL_GetJoystickProductForID(ids[n]));
        }
        SDL_free(ids);
    }
#endif
}

// The controllers connected now that a start lineup can name beside Wii
// Remotes: how many standard gamepads, and the ports of a GameCube adapter in
// Wii U mode that have a controller.
struct ConnectedPads {
    int gamepads = 0;
    std::array<bool, mscharged::kGameCubePorts> gamecube{};
};
// Waits up to 1.5 s for the gamepads of `lineup`, since some systems announce
// controllers asynchronously. Wii devices are not among them, and an adapter
// port that may be empty is not one until a button is pressed on it.
ConnectedPads FindConnectedPads(const std::array<std::string, 4>& lineup) {
    ConnectedPads wanted, found;
    int count = 0;
    for (const auto& device : lineup) {
        const int slot = mscharged::platform::LineupGamepad(device);
        if (slot < 0) continue;
        ++count;
        if (mscharged::IsGameCubeSlot(std::size_t(slot)))
            wanted.gamecube[std::size_t(slot) - mscharged::kNumberedGamepads] = true;
        else ++wanted.gamepads;
    }
    if (count == 0) return found;
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_WII, "0", SDL_HINT_DEFAULT);
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return found;
    const auto start = std::chrono::steady_clock::now();
    const auto deadline = start + std::chrono::milliseconds(1500);
    mscharged::platform::GameCubePorts ports{};
    int there = 0;
    while (true) {
        found = {};
        int total = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&total)) {
            mscharged::platform::UpdateGameCubePorts(ports, ids, total);
            for (int n = 0; n < total; ++n) {
                const auto vendor = SDL_GetGamepadVendorForID(ids[n]), product = SDL_GetGamepadProductForID(ids[n]);
                found.gamepads += !IsWiiDevice(vendor, product) &&
                    !mscharged::platform::GamepadPortMayBeEmpty(vendor, product) &&
                    !mscharged::platform::IsGameCubeAdapterPad(vendor, product);
            }
            SDL_free(ids);
        }
        there = std::min(found.gamepads, wanted.gamepads);
        for (std::size_t port = 0; port < ports.size(); ++port) {
            found.gamecube[port] = ports[port] != 0;
            there += wanted.gamecube[port] && found.gamecube[port];
        }
        if (there >= count || std::chrono::steady_clock::now() >= deadline) break;
        SDL_PumpEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    LogControllers(there, count,
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    return found;
}

void Service() {
    auto& state = State();
#if defined(__SWITCH__)
    // Fast lock-free exit for worker threads, disabled IRQs, or recursive calls.
    // state.thread is immutable while ready_atomic is true, and state.active is
    // only read/written by the owner thread.
    if (!state.ready_atomic.load(std::memory_order_acquire) ||
        !mscharged::platform::NativeInterruptsEnabled()) return;
    if (state.thread != std::this_thread::get_id() || state.active) return;
    state.active = true;
    struct Finish { Owner& state; ~Finish() { state.active = false; } } finish{state};
#else
    {
        std::lock_guard lock(state.latch);
        // SDK clocks are also called by workers and source critical sections.
        // Such calls must keep ordinary clock behavior and retain pending IRQs.
        if (!state.ready || state.thread != std::this_thread::get_id() || state.active ||
                !mscharged::platform::NativeInterruptsEnabled()) return;
        state.active = true;
    }
    struct Finish { Owner& state; ~Finish() { std::lock_guard lock(state.latch); state.active = false; } } finish{state};
#endif
    mscharged::platform::NativeInterruptRead exclusion;
    if (!exclusion) return;
    mscharged::platform::ServiceNativeAlarms();
    const auto now = std::chrono::steady_clock::now();
    // Desktop devices and real remotes are serviced every 5 ms, so each
    // report reaches the game in its own service, 200 a second.
    if ((!state.desktop_cadence && !mscharged::platform::WiimoteHidHasDevices()) || now >= state.next_input) {
        state.next_input = now + std::chrono::milliseconds(5);
        SDL_PumpEvents();
#if !defined(__SWITCH__)
        // While SDL looks for controllers beside the game (after a device came
        // or went) they are left alone; the players keep their input.
        if (mscharged::platform::UpdateControllers()) {
#endif
        mscharged::platform::ServiceWiimoteHid();
        // Keyboard & mouse hand player 1 to the lineup's Wii Remote that
        // joins on it (a gamepad takes it over in ServiceDesktopWpad).
        if (const int channel = mscharged::platform::DesktopKeyboardStandInChannel();
                channel >= 0 && mscharged::platform::WiimoteHidPlayerArrived(channel))
            mscharged::platform::EndDesktopKeyboardStandIn("Wii Remote");
        mscharged::platform::ServiceDesktopWpad();
        mscharged::platform::ServiceWpadSDL();
        // Player 1's controller left (or a dropout): after 3 s keyboard &
        // mouse stand in as player 1 until a controller of player 1 joins,
        // as at start, so that player 1 is always someone (the title screen
        // and some menu buttons listen to player 1 only).
        if (!state.live_players || !mscharged::platform::WpadSDLChannelEmpty(0))
            state.player1_gone = {};
        else if (state.player1_gone == std::chrono::steady_clock::time_point{})
            state.player1_gone = now;
        else if (now - state.player1_gone >= std::chrono::seconds(3)) {
            // Keyboard & mouse that play as another player move to player 1,
            // and back when player 1's controller connects; not in a match,
            // where they would take over player 1's side (they keep theirs,
            // and move once it is over).
            state.player1_gone = {};
            state.player1_unused = false;
            const int before = mscharged::platform::DesktopKeyboardWpadChannel();
            if (mscharged::platform::StartDesktopKeyboardStandIn(0, state.keyboard_profile, !state.match_running)) {
                if (before > 0)
                    SDL_Log("Player 1's controller left: keyboard & mouse (player %d) play as player 1 until a "
                            "controller of player 1 connects", before + 1);
                else
                    SDL_Log("Player 1's controller left: keyboard & mouse play as player 1 until a controller of "
                            "player 1 connects");
            }
        }
        // Keyboard & mouse alone (the default lineup): a controller that
        // joined freely becomes player 1, keyboard & mouse take its place and
        // the other controllers keep theirs (start_players.h); until it is
        // used, the first other controller pressed takes player 1 instead. For
        // this run, and not in a match, where it would swap the sides.
        if (state.live_players && !state.match_running) {
            const bool alone = mscharged::platform::KeyboardAlone(state.players.lineup)
                               && mscharged::platform::WpadSDLConnectedChannels() > 1;
            if (alone || state.player1_unused) {
                // Presses right after a change may still come from a
                // controller's former player; those before a hand-over choose
                // nothing.
                const std::uint32_t presses = mscharged::platform::TakeNativeWpadButtonPresses();
                const bool settled = now >= state.players_settled;
                if (settled && (presses & 1u)) state.player1_unused = false;
                const unsigned channels = alone ? 0xEu : state.player1_unused && settled ? presses & 0xEu : 0u;
                if (channels) {
                    const auto players = mscharged::platform::GetNativePlayers();
                    const int channel =
                        mscharged::platform::ControllerForPlayer1(players.players, players.waiting, channels);
                    const auto device = channel > 0 ? players.players[std::size_t(channel)] : std::string();
                    const auto before = channel > 0 ? players.players[0] : std::string();
                    if (channel > 0 && mscharged::platform::SetNativePlayers(
                                           mscharged::platform::ChoosePlayer(players.players, 0, device))) {
                        state.player1_unused = alone;
                        if (alone)
                            SDL_Log("Keyboard & mouse played alone: %s plays as player 1, keyboard & mouse as "
                                    "player %d", mscharged::platform::PlayerText(device).c_str(), channel + 1);
                        else
                            SDL_Log("Used first: %s plays as player 1, %s as player %d",
                                mscharged::platform::PlayerText(device).c_str(),
                                mscharged::platform::PlayerText(before).c_str(), channel + 1);
                    }
                }
            }
        }
#if !defined(__SWITCH__)
        }
#endif
    }
#if defined(__SWITCH__)
    if (state.pending_latch_work.load(std::memory_order_acquire)) {
#else
    {
#endif
        std::lock_guard lock(state.latch);
        if (state.overflow) throw std::overflow_error("Native hardware power input capacity exhausted");
        // An occupied STM hardware queue or original one-shot registration
        // retains this intent. Original OSStateTM controls re-registration.
        if (state.pending_power && mscharged::platform::SubmitNativeSTMPower(state.stm)) --state.pending_power;
        if (state.close_retained && state.close_armed && state.close_requested && !state.close_submitted) {
            if (SDL_GetWindowFromID(state.window) != state.close_window)
                throw std::logic_error("Retained close lost its exact live host window");
            if (!mscharged::platform::IsNativeSTMPowerRemovalConfigured(state.stm))
                throw std::logic_error("Retained close lost its exact configured STM owner");
            if (mscharged::platform::SubmitNativeSTMPower(state.stm)) state.close_submitted = true;
        }
#if defined(__SWITCH__)
        state.pending_latch_work.store(
            state.overflow || state.pending_power != 0 ||
            (state.close_retained && state.close_armed && state.close_requested && !state.close_submitted),
            std::memory_order_release);
#endif
    }
#if defined(__SWITCH__)
    if (now >= state.next_slow_service) {
        state.next_slow_service = now + std::chrono::microseconds(500);
        mscharged::platform::ServiceNativeSTMDevice();
        mscharged::platform::ServiceNativeIOSRequests();
    }
#else
    mscharged::platform::ServiceNativeSTMDevice();
    mscharged::platform::ServiceNativeIOSRequests();
#endif
}
}

namespace mscharged::platform {
void RetainNativeHardwareWindowClose(SDL_Window* window) {
    const auto id = window ? SDL_GetWindowID(window) : 0;
    if (!id || SDL_GetWindowFromID(id) != window)
        throw std::invalid_argument("Close retention requires its actual live host window");
    if (!NativeInterruptWaitAllowed() || !NativeInterruptsEnabled())
        throw std::logic_error("Close retention requires an ordinary host owner");
    auto& state = State();
    {
        std::lock_guard lock(state.latch);
        if (state.ready || state.watched || state.close_retained)
            throw std::logic_error("Close retention must precede native input initialization");
        state.thread = std::this_thread::get_id();
        state.window = id;
        state.close_window = window;
        state.close_retained = true;
    }
    if (!SDL_AddEventWatch(Watch, nullptr)) {
        std::lock_guard lock(state.latch);
        state.close_retained = false;
        state.close_window = nullptr;
        state.window = 0;
        state.thread = {};
        throw std::runtime_error(SDL_GetError());
    }
    { std::lock_guard lock(state.latch); state.watched = true; }
    // AddEventWatch does not replay earlier queue entries. Peek only these
    // genuine event kinds after installing the watch; overlaps coalesce.
    // Nothing is removed, filtered, rewritten or re-posted.
    auto peek = [&](std::uint32_t type) {
        const int count = SDL_PeepEvents(nullptr, 0, SDL_PEEKEVENT, type, type);
        if (count < 0) throw std::runtime_error(SDL_GetError());
        if (!count) return;
        std::vector<SDL_Event> events(static_cast<std::size_t>(count));
        const int found = SDL_PeepEvents(events.data(), count, SDL_PEEKEVENT, type, type);
        if (found < 0) throw std::runtime_error(SDL_GetError());
        for (int i = 0; i != found; ++i) Watch(nullptr, &events[static_cast<std::size_t>(i)]);
    };
    // On failure the actual installed watcher/intent stays owned, rather than
    // silently dropping a close; explicit native retirement can remove it.
    peek(SDL_EVENT_QUIT);
    peek(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
}

void ArmNativeHardwareWindowClose() {
    if (!NativeInterruptWaitAllowed() || !NativeInterruptsEnabled())
        throw std::logic_error("Close arm requires an ordinary owning-thread boundary");
    auto& state = State();
    std::lock_guard lock(state.latch);
    if (!state.ready || !state.close_retained || state.active ||
            state.thread != std::this_thread::get_id() ||
            SDL_GetWindowFromID(state.window) != state.close_window)
        throw std::logic_error("Close arm requires its inactive live native window/input owner");
    if (!IsNativeSTMPowerRemovalConfigured(state.stm))
        throw std::logic_error("Close arm requires the matching installed STM power-removal policy");
    state.close_armed = true;
#if defined(__SWITCH__)
    if (state.close_requested && !state.close_submitted)
        state.pending_latch_work.store(true, std::memory_order_release);
#endif
}

NativeHardwareWindowCloseStatus GetNativeHardwareWindowCloseStatus() {
    auto& state = State();
    std::lock_guard lock(state.latch);
    return {state.close_retained,state.close_armed,state.close_requested,state.close_submitted,
        state.close_retained ? state.window : 0,state.close_type,state.close_timestamp,
        state.close_retained ? state.stm.generation : 0};
}

void InitializeNativeHardwareInput(SDL_Window* window, WpadSDLSettings settings,
    StmInput borrowed_stm, DesktopWpadSettings desktop, NativePlayers players) {
    if (!window || SDL_GetWindowID(window) == 0)
        throw std::invalid_argument("Native hardware requires the actual host window");
    if (!borrowed_stm.generation || GetNativeSTMInput().generation != borrowed_stm.generation)
        throw std::logic_error("Native input requires the exact initialized STM device incarnation");
    auto& state = State();
    {
        std::lock_guard lock(state.latch);
        if (state.ready) throw std::logic_error("Native hardware input already initialized");
        if (state.close_retained && (state.thread != std::this_thread::get_id() ||
                state.close_window != window || SDL_GetWindowFromID(state.window) != window))
            throw std::logic_error("Native input cannot replace its retained close window lifetime");
    }
    ConfigureWpadSDL(settings);
    // Real Wii Remotes that are already on take their players before the
    // keyboard device appears, so probe them first; until the players close
    // up, each Remote of the lineup waits for its own player.
    WiimoteHidSettings hid{settings.dpd_sensitivity};
    hid.speaker = settings.remote_speaker;
    hid.speaker_reg01 = settings.remote_speaker_reg01;
    hid.bluetooth_search = settings.bluetooth_search;
    hid.bind_rumble = settings.motor_enabled;
    hid.nunchuk_pointer = settings.nunchuk_pointer;
    hid.pointer_speed = desktop.pointer_speed;
    hid.kpad_sensor_height = desktop.kpad_sensor_height;
    hid.fixed_players = players.fixed;
    hid.free_join = players.free_join;
    if (players.fixed)
        for (int n = 0; n < 4; ++n)
            if (IsWiimoteId(players.lineup[std::size_t(n)])) hid.channels[players.lineup[std::size_t(n)]] = n;
    // With free joining the driver runs even without a Remote in the lineup,
    // so one switched on later still plays.
    const bool remotes_play = !players.fixed || players.free_join || !hid.channels.empty();
    if (settings.physical_wii_remotes && remotes_play) InitializeWiimoteHid(hid);
    // A GameCube adapter in Wii U mode plays only when SDL can open it through
    // libusb: the log says whether it can (gamecube_adapter.h).
    if (const auto adapters = mscharged::platform::DescribeGameCubeAdapters(
                mscharged::platform::ProbeGameCubeAdapters());
            !adapters.empty())
        SDL_Log("%s", adapters.c_str());
    if (players.fixed) {
        // Controllers that are not connected keep the next players and join
        // when they connect (start_players.h); while none is there keyboard &
        // mouse stand in as player 1, so the game can always be controlled.
        const auto status = GetWiimoteHidStatus();
        // Waits up to 1.5 s for them: some systems announce gamepads late (#168).
        const auto pads = FindConnectedPads(players.lineup);
        const auto plan = PlanStartPlayers(players.lineup, [&](const std::string& id) {
            if (const int slot = LineupGamepad(id); slot >= 0)
                return pads.gamecube[std::size_t(slot) - kNumberedGamepads];
            return std::any_of(status.remotes.begin(), status.remotes.end(),
                               [&id](const WiimoteHidRemote& remote) { return remote.id == id; });
        }, pads.gamepads);
        for (int n = 0; n < 4; ++n) {
            if (!plan.waiting[std::size_t(n)]) continue;
            const auto& device = players.lineup[std::size_t(n)];
            const int channel = plan.channel[std::size_t(n)];
            const int slot = WiimoteDolphinBarSlot(device);
            if (const int pad = LineupGamepad(device); pad >= 0)
                SDL_Log("Player %d's %s is not connected: it joins as player %d when it connects", n + 1,
                    IsGameCubeSlot(std::size_t(pad)) ? PlayerText(device).c_str() : "gamepad", channel + 1);
            else if (slot >= 0)
                SDL_Log("Player %d's Wii Remote in DolphinBar slot %d is not connected: it joins as player %d when it "
                        "connects", n + 1, slot + 1, channel + 1);
            else
                SDL_Log("Player %d's Wii Remote %s is not connected over Bluetooth: it joins as player %d when it "
                        "connects", n + 1, WiimoteBluetoothAddress(device).c_str(), channel + 1);
        }
        // Keyboard & mouse's settings as the game asked for them, also when
        // they start or stop playing later (SetNativePlayers).
        const auto profile = desktop;
        const auto placement = Place(players, plan, profile, desktop);
        if (plan.keyboard_stands_in)
            SDL_Log(placement.waiting ? "No controller of the lineup is connected: keyboard & mouse play as player 1 "
                                        "until player 1's controller connects"
                                      : "No controller is connected: keyboard & mouse is player 1");
        if (players.free_join)
            SDL_Log("Controllers outside the lineup take the next free player when they connect; those in a GameCube "
                    "adapter (Wii U mode) play once they are chosen for a player");
        SetWiimoteHidChannels(placement.remotes);
        state.players = players;
        state.keyboard_profile = profile;
        state.by_channel = placement.by_channel;
        state.live_players = players.free_join;
        SetNativeWpadReservedChannels(placement.reserved);
    }
    try { InitializeDesktopWpad(window, desktop); }
    catch (...) { ShutdownWiimoteHid(); throw; }
    try { InitializeNativeAlarms(); }
    catch (...) { ShutdownDesktopWpad(); ShutdownWiimoteHid(); throw; }
    try {
        // Original waits may deschedule this owner. Continue only real native
        // interrupt delivery there, without desktop scanout or game updates.
        const auto prior = SetNativeThreadWaitService(aurora_service_hardware_interrupts);
        if (prior) {
            SetNativeThreadWaitService(prior);
            throw std::logic_error("Native owner wait service already has a borrower");
        }
    } catch (...) {
        ShutdownNativeAlarms();
        ShutdownDesktopWpad();
        ShutdownWiimoteHid();
        throw;
    }
    {
        std::lock_guard lock(state.latch);
        state.thread = std::this_thread::get_id();
        state.window = SDL_GetWindowID(window);
        state.stm = borrowed_stm;
#if defined(__SWITCH__)
        state.ready_atomic.store(false, std::memory_order_release);
        state.pending_latch_work.store(false, std::memory_order_release);
#endif
        state.pending_power = 0;
        state.active = state.overflow = state.registered = false;
        state.desktop_cadence = desktop.keyboard || desktop.gamepads || desktop.mouse;
        state.next_input = {};
#if defined(__SWITCH__)
        state.next_slow_service = {};
#endif
        state.ready = true;
#if defined(__SWITCH__)
        state.ready_atomic.store(true, std::memory_order_release);
#endif
    }
    bool watched;
    { std::lock_guard lock(state.latch); watched = state.watched; }
    if (!watched && !SDL_AddEventWatch(Watch, nullptr)) {
        { std::lock_guard lock(state.latch); state.ready = false; }
        SetNativeThreadWaitService(nullptr);
        ShutdownNativeAlarms();
        ShutdownDesktopWpad();
        ShutdownWiimoteHid();
        throw std::runtime_error(SDL_GetError());
    }
    { std::lock_guard lock(state.latch); state.watched = true; }
#if defined(MSCHARGED_HOST_SCREENSHOTS)
    InitializeScreenshotHotkey(window);
#endif
#if !defined(__SWITCH__)
    StartControllerUpdates();
#endif
    // The hotkeys ([hotkeys]); a hotkey's key never reaches the keyboard player
    // (Alt+Return switches to fullscreen while Return stays A).
    InitializeHotkeys(window);
}

void ServiceNativeHardwareInput() { Service(); }

namespace {
bool OnOwnerThread(const Owner& state) { return state.ready && state.thread == std::this_thread::get_id(); }

std::string PlayerText(const std::string& device) {
    if (device == "keyboard") return "keyboard & mouse";
    if (const int pad = LineupGamepad(device); pad >= 0)
        return (IsGameCubeSlot(std::size_t(pad)) ? "GameCube controller " : "gamepad ")
            + std::to_string(GamepadSlotNumber(std::size_t(pad)));
    if (const int slot = WiimoteDolphinBarSlot(device); slot >= 0)
        return "Wii Remote in DolphinBar slot " + std::to_string(slot + 1);
    return "Wii Remote " + WiimoteBluetoothAddress(device);
}
} // namespace

NativePlayersNow GetNativePlayers() {
    auto& state = State();
    NativePlayersNow now;
    if (!OnOwnerThread(state)) return now;
    now.live = state.live_players;
    const auto status = GetWiimoteHidStatus();
    const auto pads = DesktopGamepads();
    const auto connected = [&](const std::string& device) {
        if (device == "keyboard") return true;
        if (const int pad = LineupGamepad(device); pad >= 0) return pads[std::size_t(pad)].connected;
        return std::any_of(status.remotes.begin(), status.remotes.end(),
                           [&device](const WiimoteHidRemote& remote) { return remote.id == device; });
    };
    for (std::size_t channel = 0; channel < 4; ++channel)
        if (!state.by_channel[channel].empty()) now.players[channel] = state.by_channel[channel];
    // Controllers that joined freely play on a channel the lineup left free.
    for (const auto& remote : status.remotes)
        if (remote.channel >= 0 && remote.channel < 4 && now.players[std::size_t(remote.channel)] == "off")
            now.players[std::size_t(remote.channel)] = remote.id;
    for (std::size_t pad = 0; pad < pads.size(); ++pad)
        if (pads[pad].channel >= 0 && pads[pad].channel < 4 && now.players[std::size_t(pads[pad].channel)] == "off")
            now.players[std::size_t(pads[pad].channel)] = GamepadSlotId(pad);
    for (std::size_t channel = 0; channel < 4; ++channel)
        now.waiting[channel] = now.players[channel] != "off" && !connected(now.players[channel]);
    now.keyboard_stands_in = DesktopKeyboardStandInChannel() >= 0;

    now.devices.push_back({"keyboard", {}, true});
    for (const auto& remote : status.remotes) {
        NativePlayerDevice device{remote.id, {}, true, remote.plus, remote.nunchuk, remote.battery};
        now.devices.push_back(device);
    }
    for (std::size_t pad = 0; pad < pads.size(); ++pad)
        if (pads[pad].connected)
            now.devices.push_back({GamepadSlotId(pad), pads[pad].name, true, false, false, pads[pad].battery});
    for (std::size_t channel = 0; channel < 4; ++channel)
        if (now.waiting[channel]) now.devices.push_back({now.players[channel]});
    return now;
}

bool SetNativeKeys(const KeyBindings& keys) {
    auto& state = State();
    if (!OnOwnerThread(state)) return false;
    state.keyboard_profile.keys = keys;
    SetDesktopKeys(keys);
    return true;
}
bool SetNativeGamepadProfiles(const std::array<GamepadProfile, kGamepadSlots>& profiles) {
    auto& state = State();
    if (!OnOwnerThread(state)) return false;
    state.keyboard_profile.gamepad_profiles = profiles;
    SetDesktopGamepadProfiles(profiles);
    return true;
}
bool SetNativeStickCalibrations(const std::vector<ControllerCalibration>& calibrations) {
    auto& state = State();
    if (!OnOwnerThread(state)) return false;
    state.keyboard_profile.stick_calibrations = calibrations;
    SetDesktopStickCalibrations(calibrations);
    return true;
}
bool SetNativePlayers(const std::array<std::string, 4>& lineup) {
    auto& state = State();
    if (!OnOwnerThread(state) || !state.live_players) return false;
    const auto status = GetWiimoteHidStatus();
    const auto pads = DesktopGamepads();
    const auto plan = PlanPlayers(lineup, [&](const std::string& device) {
        if (const int pad = LineupGamepad(device); pad >= 0) return pads[std::size_t(pad)].connected;
        return std::any_of(status.remotes.begin(), status.remotes.end(),
                           [&device](const WiimoteHidRemote& remote) { return remote.id == device; });
    });
    auto players = state.players;
    players.lineup = lineup;
    auto desktop = state.keyboard_profile;
    const auto placement = Place(players, plan, state.keyboard_profile, desktop);
    // Chosen on the PLAYERS page (or handed over in Service, which sets it again).
    state.player1_unused = false;
    state.players_settled = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    SetNativeWpadReservedChannels(placement.reserved);
    SetWiimoteHidChannels(placement.remotes, true);
    SetDesktopPlayers(desktop);
    state.players = players;
    state.by_channel = placement.by_channel;
    std::string text;
    for (std::size_t channel = 0; channel < 4; ++channel) {
        const auto& device = placement.by_channel[channel];
        if (device.empty()) continue;
        if (!text.empty()) text += ", ";
        text += std::to_string(channel + 1) + " " + PlayerText(device);
        for (std::size_t n = 0; n < 4; ++n)
            if (plan.channel[n] == int(channel) && plan.waiting[n]) text += " (joins when it connects)";
    }
    SDL_Log("Players changed in the game: %s%s", text.c_str(),
        desktop.keyboard_stands_in ? "; keyboard & mouse play as player 1 until player 1's controller connects" : "");
    return true;
}

void SetNativeMatchRunning(bool running) {
    auto& state = State();
    if (!OnOwnerThread(state)) return;
    state.match_running = running;
    if (running) state.player1_unused = false;
}

bool SetNativeMousePointer(bool on) {
    auto& state = State();
    if (!OnOwnerThread(state) || !state.players.fixed) return false;
    state.players.mouse_with_controller = on;
    SetDesktopMousePlayer(on ? MousePointerChannel(state.by_channel) : -1); // as Place
    if (!on) LendDesktopMouse(false);
    SDL_Log("Mouse pointer beside a controller: %s", on ? "on" : "off");
    return true;
}

bool NativeMouseHandOpen() {
    auto& state = State();
    return OnOwnerThread(state) && state.players.fixed && state.players.mouse_with_controller &&
        DesktopKeyboardWpadChannel() > 0;
}

void SetNativeMouseHand(MouseHand hand) {
    auto& state = State();
    if (!OnOwnerThread(state)) return;
    // The mouse may have led player 1 this far: from Choose Sides on the
    // players keep their numbers.
    if (hand.choosing_sides || hand.match) state.player1_unused = false;
    if (!NativeMouseHandOpen()) {
        state.mouse_player1 = true;
        LendDesktopMouse(false);
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (NativeWpadCameraSees(0)) state.player1_pointed = now;
    hand.keyboard = DesktopKeyboardWpadChannel();
    hand.player1 = !WpadSDLChannelEmpty(0);
    // (A Remote turned away for a moment still points by itself.)
    hand.player1_points = state.player1_pointed != std::chrono::steady_clock::time_point{} &&
        now - state.player1_pointed < std::chrono::seconds(3);
    state.mouse_player1 = MouseMovesPlayer1(hand, state.mouse_player1);
    LendDesktopMouse(state.mouse_player1);
}

void InitializeNativeHardwareOwner(SDL_Window* window, WpadSDLSettings settings) {
    { std::lock_guard lock(State().latch);
      if (State().ready) throw std::logic_error("Native hardware owner already initialized"); }
    InitializeNativeSTMDevice();
    try { InitializeNativeHardwareInput(window, settings, GetNativeSTMInput()); }
    catch (...) { ShutdownNativeSTMDevice(); throw; }
    if (!aurora_register_hardware_service(Service)) {
        ShutdownNativeHardwareInput();
        ShutdownNativeSTMDevice();
        throw std::logic_error("SDK hardware service already has an owner");
    }
    std::lock_guard lock(State().latch);
    State().registered = true;
}

void ShutdownNativeHardwareInput() {
    auto& state = State();
    bool early_only = false;
    {
        std::lock_guard lock(state.latch);
        if (!state.ready && !state.close_retained) return;
        if (state.thread != std::this_thread::get_id() || state.active || state.registered)
            throw std::logic_error("Native input retirement requires its inactive, unregistered owner");
        if (!state.ready) {
            // Explicit retirement of the optional pre-input host stage. No
            // source module/device ownership is initialized by retention.
            state.close_retained = false;
            early_only = true;
        }
    }
    if (early_only) {
        SDL_RemoveEventWatch(Watch, nullptr);
        ClearInputState(state);
        return;
    }
    // Source joins/detaches must have ended before device, descriptor, callback
    // image or arena backing retires. Physical joins cannot hold IRQ exclusion.
    DrainNativeThreadLifetimes();
    NativeInterruptGuard exclusion;
    {
        std::lock_guard lock(state.latch);
        if (!state.ready) return;
        if (state.thread != std::this_thread::get_id())
            throw std::logic_error("Native hardware retirement requires its owner");
        if (state.active) throw std::logic_error("Cannot retire an active native hardware callback");
        if (state.registered)
            throw std::logic_error("Retire the exact native SDK owner before borrowed input");
        const auto prior = SetNativeThreadWaitService(nullptr);
        if (prior != aurora_service_hardware_interrupts) {
            SetNativeThreadWaitService(prior);
            throw std::logic_error("Native owner wait service identity changed");
        }
#if defined(__SWITCH__)
        state.ready_atomic.store(false, std::memory_order_release);
#endif
        state.ready = false;
        state.close_retained = false;
    }
    // Remove watchers before releasing the device state they may have borrowed.
    // A previously loaded SDK function pointer sees ready=false and returns.
    SDL_RemoveEventWatch(Watch, nullptr);
#if defined(MSCHARGED_HOST_SCREENSHOTS)
    ShutdownScreenshotHotkey();
#endif
    ShutdownHotkeys();
#if !defined(__SWITCH__)
    StopControllerUpdates();
#endif
    ShutdownNativeAlarms();
    ShutdownWiimoteHid();
    ShutdownDesktopWpad();
    WPADShutdown();
    ClearInputState(state);
}

void ShutdownNativeHardwareOwner() {
    auto& state = State();
    {
        std::lock_guard lock(state.latch);
        if (!state.ready) return;
        if (state.thread != std::this_thread::get_id() || state.active || !state.registered)
            throw std::logic_error("Native hardware retirement requires its inactive SDK owner");
    }
    // Reject unfinished source lifetimes before changing hardware registration.
    DrainNativeThreadLifetimes();
    {
        NativeInterruptGuard exclusion;
        std::lock_guard lock(state.latch);
        if (!state.ready) return;
        if (state.thread != std::this_thread::get_id() || state.active || !state.registered)
            throw std::logic_error("Native hardware retirement requires its inactive SDK owner");
        if (!aurora_unregister_hardware_service(Service))
            throw std::logic_error("Native hardware SDK registration identity changed");
        state.registered = false;
    }
    ShutdownNativeHardwareInput();
    ShutdownNativeSTMDevice();
}

}
