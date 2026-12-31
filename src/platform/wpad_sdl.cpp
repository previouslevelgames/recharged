#include "platform/wpad_sdl.h"
#if !defined(__SWITCH__)
#include "platform/controller_updates.h"
#endif
#include "platform/desktop_nunchuk.h"
#include "platform/interrupts.h"
#include "platform/wiimote_hid.h"

#include <revolution/wpad/WPAD.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>
#if defined(__linux__)
#include <unistd.h>
#endif

namespace {
constexpr std::array<u16, 11> kRemoteButtons{
    WPAD_BUTTON_A, WPAD_BUTTON_B, WPAD_BUTTON_1, WPAD_BUTTON_2,
    WPAD_BUTTON_PLUS, WPAD_BUTTON_MINUS, WPAD_BUTTON_HOME,
    WPAD_BUTTON_UP, WPAD_BUTTON_DOWN, WPAD_BUTTON_LEFT, WPAD_BUTTON_RIGHT};
constexpr float kGravity = 9.80665f;
constexpr std::size_t kPendingReports = 16;
// Speaker commands in flight per channel; original WPAD's command queue
// refuses more the same way (COMMUNICATION_ERROR).
constexpr std::size_t kSpeakerRequests = 8;
struct SpeakerRequest {
    WPADCallback callback = nullptr;
    u32 command = WPAD_SPEAKER_OFF;
    bool done = false;
    WPADResult result = WPAD_ERR_OK;
};
struct Channel {
    SDL_Gamepad* pad = nullptr;
    SDL_JoystickID id = 0;
    u32 format = WPAD_FMT_CORE_BTN;
    WPADConnectCallback* connect = nullptr;
    WPADExtensionCallback* extension = nullptr;
    WPADSamplingCallback sampling = nullptr;
    u16 buttons = 0;
    // Extension state of a connected remote, kept like the original parser's
    // devType: CORE, INITIALIZING during the extension handshake, FREESTYLE.
    u8 device = WPAD_DEV_CORE;
    // The freestyle report layout extends the core layout.
    std::array<WPADFSStatus, kPendingReports> pending{};
    std::size_t head = 0, count = 0;
    WPADFSStatus current{};
    u32 dpd_command = WPAD_DPD_DISABLE;
    u32 dpd_pending_command = WPAD_DPD_DISABLE;
    bool dpd_pending = false;
    WPADCallback dpd_completion = nullptr;
    WPADResult dpd_result = WPAD_ERR_OK;
    bool announced = false;
    bool pending_disconnect = false;
    // A host card's hold (SetNativeWpadHold): the buttons down at its last
    // report, whether the hold's first report is still to come (buttons
    // already down then are no press), and after it whether the game waits
    // for every button to come up.
    u16 hold_seen = 0;
    bool hold_fresh = false, hold_release = false;
    // The host panel's: this channel's own buttons (no mouse A/B) at its last
    // report, the ones down when the panel opened (hidden from it until
    // released), whether HOME was down at the last report, and the reports
    // left of a button press for the game (PressNativeWpadButton).
    u16 own_seen = 0, panel_hidden = 0;
    // No report since a controller connected on this channel: the buttons it
    // holds then (a Remote's sync button, a controller changing players) are
    // no press for TakeNativeWpadButtonPresses.
    bool press_fresh = true;
    bool home_down = false;
    bool pause_down = false; // WPAD 1, the game's pause
    int press_reports = 0;
    u16 press_button = 0;
    // The pointer and motion of its last report before a hold, which the
    // game keeps seeing while held.
    WPADFSStatus still{};
    bool still_known = false;
    bool disconnected_this_service = false;
    bool motor_running = false;
#if !defined(__SWITCH__)
    bool motor_waits = false; // switched while the search for controllers ran
#endif
    bool rumble_failure_logged = false;
    // Original info.speaker: on once an ON sequence completed, off after OFF.
    bool speaker = false;
    // Commands the Wii Remote HID driver is sending to this channel's speaker,
    // oldest first; their callbacks follow on the service after they went out.
    std::deque<SpeakerRequest> speaker_requests;
    // A Wii Remote whose SDL Wii HID driver reports an attached Nunchuk (device
    // "Nintendo Wii Remote with Nunchuk": left stick, C button, Z trigger axis,
    // ACCEL_L sensor). Its post-parser freestyle words, as the virtual source's.
    bool physical_nunchuk = false;
    mscharged::platform::NativeNunchukObservation nunchuk{};
};
struct DpdProducer {
    mscharged::platform::NativeDpdSource source{};
    mscharged::platform::NativeDpdObservation observation{};
};
struct NunchukProducer {
    mscharged::platform::NativeNunchukSource source{};
    mscharged::platform::NativeNunchukObservation observation{};
};
struct Hardware {
    std::mutex reports;
    std::array<Channel, WPAD_MAX_CONTROLLERS> channels{};
    std::thread::id owner{};
    mscharged::platform::WpadSDLSettings settings{};
    WPADAllocFunc alloc = nullptr;
    WPADFreeFunc free = nullptr;
    bool configured = false, initialized = false, servicing = false;
    bool motor_enabled = false;
    u8 speaker_volume = 0;
    std::uint64_t generation = 0;
    // Camera and Nunchuk sources belong to devices, not players: a device may
    // hold them while it waits for its player (a lineup controller arriving
    // while keyboard & mouse still stand in for it), so there is room for more
    // than four.
    static constexpr std::size_t kSources = 2 * WPAD_MAX_CONTROLLERS;
    std::array<DpdProducer, kSources> dpd_producers{};
    std::thread::id dpd_owner{};
    std::uint64_t dpd_generation = 0;
    std::array<NunchukProducer, kSources> nunchuk_producers{};
    // Remotes SDL lists without the Wii HID driver's buttons and motion sensor
    // (for example only through the kernel driver). Opened once, not per frame.
    std::vector<SDL_JoystickID> rejected_remotes;
    // Physical remotes already named in the log (open failure or unsupported
    // extension), so each problem is reported once rather than every service.
    std::vector<SDL_JoystickID> reported_remotes;
    // Desktop mouse camera lent to remotes without their own camera source.
    // SDL's Wii HID driver reports no IR data, so a physical remote points
    // with the mouse while its buttons, stick and motion stay its own.
    bool shared_pointer = false;
    mscharged::platform::NativeDpdObservation shared_pointer_observation{};
    // The channels the game itself last asked to point (requests without a
    // callback, PlatPadManager's), once it has asked for any. The Korean game
    // asks through its KPAD, whose requests all have one: there the camera
    // tells (GetNativeWpadPointerWanted).
    std::uint32_t pointer_wanted = 0;
    bool pointer_asked = false;
    // The mouse alongside a controller player (SetNativeWpadMousePlayer).
    int mouse_channel = -1;
    bool mouse_pointer = false, mouse_a = false, mouse_b = false;
    mscharged::platform::NativeDpdObservation mouse_observation{};
    // A host card, the host panel or a replay (this computer only watches)
    // holds every player's input: A and B presses since the card last took
    // them (not while the panel holds).
    bool hold = false, card_hold = false, panel_hold = false, watch_hold = false;
    int held_a = 0, held_b = 0;
    // The host panel: HOME taken from the game, the channels that pressed it
    // since the panel last asked, and while it holds each channel's buttons
    // and Nunchuk stick, and the buttons pressed since it last read them.
    bool home_taken = false;
    std::uint32_t home_presses = 0;
    std::uint32_t pause_presses = 0;
    // The channels whose own buttons (no mouse A/B) were pressed since the
    // last TakeNativeWpadButtonPresses.
    std::uint32_t button_presses = 0;
    std::array<u16, WPAD_MAX_CONTROLLERS> panel_down{}, panel_pressed{};
    std::array<std::int8_t, WPAD_MAX_CONTROLLERS> panel_stick_x{}, panel_stick_y{};
    // Player assignment of native providers: joysticks with a fixed channel,
    // and the channels kept free for them.
    std::vector<std::pair<SDL_JoystickID, int>> fixed_channels;
    std::uint32_t reserved_channels = 0;
    std::thread::id nunchuk_owner{};
    std::uint64_t nunchuk_generation = 0;
};
Hardware& State() {
    static Hardware hardware;
    return hardware;
}
void RequireOwner() {
    auto& state = State();
    if (state.initialized && state.owner != std::this_thread::get_id())
        throw std::logic_error("WPAD hardware requires its SDL owner thread");
}
Channel& GetChannel(s32 channel) {
    RequireOwner();
    if (channel < 0 || channel >= WPAD_MAX_CONTROLLERS)
        throw std::out_of_range("WPAD channel outside Wii hardware ports");
    return State().channels[channel];
}
DpdProducer* FindDpdProducer(SDL_JoystickID id) {
    if (!id) return nullptr;
    for (auto& producer : State().dpd_producers)
        if (producer.source.joystick_id == id) return &producer;
    return nullptr;
}
void RequireDpdOwner() {
    RequireOwner();
    if (State().dpd_owner != std::thread::id{} && State().dpd_owner != std::this_thread::get_id())
        throw std::logic_error("DPD observations require their native SDL owner");
}
DpdProducer& RequireDpdProducer(mscharged::platform::NativeDpdSource source) {
    auto* producer = FindDpdProducer(source.joystick_id);
    if (!source.generation || !producer || producer->source.generation != source.generation)
        throw std::invalid_argument("DPD observation source is retired or foreign");
    return *producer;
}
const mscharged::platform::NativeDpdObservation* ChannelPointer(const Channel& channel) {
    if (!channel.id) return nullptr;
    if (const auto* producer = FindDpdProducer(channel.id)) return &producer->observation;
    return State().shared_pointer ? &State().shared_pointer_observation : nullptr;
}
void CopyDpdObservation(Channel& channel, WPADFSStatus& report) {
    const auto* observation = ChannelPointer(channel);
    if (!observation || channel.dpd_command == WPAD_DPD_DISABLE) return;
    for (std::size_t n = 0; n < observation->size(); ++n) {
        const auto& object = (*observation)[n];
        report.obj[n] = {object.x, object.y, object.size, object.trace_id};
    }
}
NunchukProducer* FindNunchukProducer(SDL_JoystickID id) {
    if (!id) return nullptr;
    for (auto& producer : State().nunchuk_producers)
        if (producer.source.joystick_id == id) return &producer;
    return nullptr;
}
void RequireNunchukOwner() {
    RequireOwner();
    if (State().nunchuk_owner != std::thread::id{} && State().nunchuk_owner != std::this_thread::get_id())
        throw std::logic_error("Nunchuk observations require their native SDL owner");
}
NunchukProducer& RequireNunchukProducer(mscharged::platform::NativeNunchukSource source) {
    auto* producer = FindNunchukProducer(source.joystick_id);
    if (!source.generation || !producer || producer->source.generation != source.generation)
        throw std::invalid_argument("Nunchuk observation source is retired or foreign");
    return *producer;
}
bool FreestyleFormat(u32 format) {
    return format >= WPAD_FMT_FS_BTN && format <= WPAD_FMT_FS_BTN_ACC_DPD;
}
void CopyNunchukObservation(const Channel& channel, WPADFSStatus& report) {
    // The remote sends extension bytes only in the freestyle report formats,
    // and the original parser decodes them only once the extension is known.
    if (channel.device != WPAD_DEV_FREESTYLE || !FreestyleFormat(channel.format)) return;
    const auto* producer = FindNunchukProducer(channel.id);
    if (!producer && !channel.physical_nunchuk) return;
    const auto& value = producer ? producer->observation : channel.nunchuk;
    report.fsStickX = value.stick_x;
    report.fsStickY = value.stick_y;
    report.fsAccX = value.acc_x;
    report.fsAccY = value.acc_y;
    report.fsAccZ = value.acc_z;
    if (value.c) report.button |= WPAD_BUTTON_FS_C;
    if (value.z) report.button |= WPAD_BUTTON_FS_Z;
}
void ClearReports(Channel& channel) {
    channel.id = 0;
    channel.buttons = 0;
    channel.device = WPAD_DEV_CORE;
    channel.motor_running = false;
#if !defined(__SWITCH__)
    channel.motor_waits = false;
#endif
    channel.physical_nunchuk = false;
    channel.nunchuk = {};
    channel.head = channel.count = 0;
    channel.dpd_command = WPAD_DPD_DISABLE;
    channel.dpd_pending_command = WPAD_DPD_DISABLE;
    channel.dpd_pending = false;
    channel.dpd_completion = nullptr;
    channel.current = {};
    channel.current.err = WPAD_ERR_NO_CONTROLLER;
    channel.current.dev = WPAD_DEV_NOT_FOUND;
    channel.still_known = channel.home_down = channel.pause_down = false;
    channel.press_fresh = true;
    channel.press_reports = 0;
}
bool RawAccel(float value, bool invert, s16& output) {
    // SDL's pinned Wii HID driver uses a fixed 100 counts/g and zero-point
    // 0x200, emitting (-rawX, rawZ, rawY) in SI units. Reverse that transport;
    // leave original KPAD filtering, clipping, orientation and glitches intact.
    if (!std::isfinite(value)) return false;
    double counts = (invert ? -double(value) : double(value)) * 100.0 / double(kGravity);
    if (counts < -512.5 || counts >= 511.5) return false;
    auto word = std::llround(counts);
    if (word < -512 || word > 511) return false;
    output = static_cast<s16>(word);
    return true;
}
std::int8_t NunchukStick(int value) {
    // SDL's Wii driver posts the calibrated stick as +/-32767 (Y inverted);
    // the WPAD freestyle word counts from the stick centre, ~100 at full tilt.
    const double scaled = std::clamp(value / 32767.0, -1.0, 1.0) * 100.0;
    return static_cast<std::int8_t>(std::lround(scaled));
}
std::int16_t NunchukAccel(float value) {
    // The driver emits (-x, z, y) / 200 counts per g after the 0x200 zero point.
    const double counts = std::isfinite(value) ? double(value) * 200.0 / double(kGravity) : 0.0;
    return static_cast<std::int16_t>(std::lround(std::clamp(counts, -512.0, 511.0)));
}
// For the game's calls at any time: while the search for controllers runs
// (controller_updates.h) SDL would answer only once it is over, and what was
// connected still is, as far as the game knows.
#if defined(__SWITCH__)
#define PadConnected SDL_GamepadConnected
#else
bool PadConnected(SDL_Gamepad* pad) {
    return mscharged::platform::ControllerSearchRuns() || SDL_GamepadConnected(pad);
}
// Motors the game switched while the search ran, switched now as if it asked
// again.
void SwitchWaitingMotors(Hardware& state) {
    for (s32 index = 0; index < WPAD_MAX_CONTROLLERS; ++index) {
        auto& channel = state.channels[index];
        if (!std::exchange(channel.motor_waits, false) || !channel.pad) continue;
        const u32 command = channel.motor_running ? WPAD_MOTOR_RUMBLE : WPAD_MOTOR_STOP;
        channel.motor_running = !channel.motor_running;
        WPADControlMotor(index, command);
    }
}
#endif
bool SDLCALL Watch(void*, SDL_Event* event) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    SDL_JoystickID id = 0;
    if (event->type == SDL_EVENT_JOYSTICK_BUTTON_DOWN || event->type == SDL_EVENT_JOYSTICK_BUTTON_UP)
        id = event->jbutton.which;
    else if (event->type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE)
        id = event->gsensor.which;
    else if (event->type == SDL_EVENT_JOYSTICK_AXIS_MOTION)
        id = event->jaxis.which;
    else return true;
    for (auto& channel : state.channels) {
        if (!channel.id || channel.id != id) continue;
        if (event->type == SDL_EVENT_JOYSTICK_AXIS_MOTION) {
            if (!channel.physical_nunchuk) return true;
            if (event->jaxis.axis == SDL_GAMEPAD_AXIS_LEFTX)
                channel.nunchuk.stick_x = NunchukStick(event->jaxis.value);
            else if (event->jaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)
                channel.nunchuk.stick_y = NunchukStick(-int(event->jaxis.value));
            else if (event->jaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER)
                channel.nunchuk.z = event->jaxis.value > 0;
            return true;
        }
        if (event->type != SDL_EVENT_GAMEPAD_SENSOR_UPDATE) {
            if (channel.physical_nunchuk && event->jbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)
                channel.nunchuk.c = event->jbutton.down;
            int raw_index = int(event->jbutton.button) - int(SDL_GAMEPAD_BUTTON_MISC1);
            if (raw_index >= 0 && raw_index < int(kRemoteButtons.size())) {
                u16 mask = kRemoteButtons[raw_index];
                if (event->jbutton.down) channel.buttons |= mask;
                else channel.buttons &= ~mask;
            }
            return true;
        }
        if (event->gsensor.sensor == SDL_SENSOR_ACCEL_L) {
            if (channel.physical_nunchuk) {
                channel.nunchuk.acc_x = NunchukAccel(-event->gsensor.data[0]);
                channel.nunchuk.acc_y = NunchukAccel(event->gsensor.data[2]);
                channel.nunchuk.acc_z = NunchukAccel(event->gsensor.data[1]);
            }
            return true;
        }
        if (event->gsensor.sensor != SDL_SENSOR_ACCEL) return true;
        WPADFSStatus report{};
        report.dev = channel.device;
        report.err = WPAD_ERR_OK;
        report.button = channel.buttons;
        const int index = int(&channel - state.channels.data());
        CopyDpdObservation(channel, report);
        if (int(&channel - state.channels.data()) == state.mouse_channel) {
            if (state.mouse_a) report.button |= WPAD_BUTTON_A;
            if (state.mouse_b) report.button |= WPAD_BUTTON_B;
            if (state.mouse_pointer && channel.dpd_command != WPAD_DPD_DISABLE)
                for (std::size_t n = 0; n < state.mouse_observation.size(); ++n) {
                    const auto& object = state.mouse_observation[n];
                    report.obj[n] = {object.x, object.y, object.size, object.trace_id};
                }
        }
        CopyNunchukObservation(channel, report);
        // The channel's own buttons, without the mouse's A and B.
        u16 own = channel.buttons | (report.button & (WPAD_BUTTON_FS_C | WPAD_BUTTON_FS_Z));
        // The host panel takes HOME: the game never sees it.
        if (state.home_taken) {
            const bool home = report.button & WPAD_BUTTON_HOME;
            if (home && !channel.home_down) state.home_presses |= 1u << index;
            channel.home_down = home;
            report.button &= ~WPAD_BUTTON_HOME;
            own &= ~WPAD_BUTTON_HOME;
        }
        // The game's pause (its pad button 0x2F: WPAD 1) pressed, also where
        // the game refuses it (network matches): the host's to see. It still
        // reaches the game.
        {
            const bool pause = report.button & WPAD_BUTTON_1;
            if (pause && !channel.pause_down && !state.hold) state.pause_presses |= 1u << index;
            channel.pause_down = pause;
        }
        // A host card asks something or the host panel is open: the presses
        // are theirs, and the game sees nothing until every button is up again
        // afterwards.
        if (state.hold || channel.hold_release) {
            const u16 down = report.button;
            if (state.hold) {
                if (channel.hold_fresh) channel.hold_seen = down;
                channel.hold_fresh = false;
                const u16 pressed = down & ~channel.hold_seen;
                if (!state.panel_hold) {
                    if (pressed & WPAD_BUTTON_A) ++state.held_a;
                    if (pressed & WPAD_BUTTON_B) ++state.held_b;
                } else {
                    // Buttons down when the panel opened count once released.
                    channel.panel_hidden &= own;
                    const u16 shown = own & ~channel.panel_hidden;
                    state.panel_down[index] = shown;
                    state.panel_pressed[index] |= shown & ~channel.own_seen;
                    state.panel_stick_x[index] = report.fsStickX;
                    state.panel_stick_y[index] = report.fsStickY;
                }
                channel.hold_seen = down;
            } else if (!down) channel.hold_release = false;
            if (state.hold || channel.hold_release) {
                report.button = 0;
                report.fsStickX = report.fsStickY = 0;
            }
            // A button of the game's for a moment (the panel's offline pause;
            // never while a replay plays, PressNativeWpadButton).
            if (state.hold && channel.press_reports > 0) {
                report.button = channel.press_button;
                --channel.press_reports;
            }
        }
        if (!channel.press_fresh && (own & ~channel.own_seen)) state.button_presses |= 1u << index;
        channel.press_fresh = false;
        channel.own_seen = own;
        // Retail WPADiExcludeButton removes opposite right/down bits.
        if ((report.button & (WPAD_BUTTON_LEFT | WPAD_BUTTON_RIGHT)) ==
                (WPAD_BUTTON_LEFT | WPAD_BUTTON_RIGHT)) report.button &= ~WPAD_BUTTON_RIGHT;
        if ((report.button & (WPAD_BUTTON_UP | WPAD_BUTTON_DOWN)) ==
                (WPAD_BUTTON_UP | WPAD_BUTTON_DOWN)) report.button &= ~WPAD_BUTTON_DOWN;
        if (!RawAccel(event->gsensor.data[0], true, report.accX) ||
            !RawAccel(event->gsensor.data[2], false, report.accY) ||
            !RawAccel(event->gsensor.data[1], false, report.accZ))
            report.err = WPAD_ERR_CORRUPTED;
        // Held, the player stands still for the game: the pointer and the
        // motion of the last report before the hold (no shake, no pointing),
        // or of its first one, held before it reported.
        if (state.hold && channel.still_known) {
            report.accX = channel.still.accX;
            report.accY = channel.still.accY;
            report.accZ = channel.still.accZ;
            report.fsAccX = channel.still.fsAccX;
            report.fsAccY = channel.still.fsAccY;
            report.fsAccZ = channel.still.fsAccZ;
            std::memcpy(report.obj, channel.still.obj, sizeof report.obj);
            report.err = WPAD_ERR_OK;
        } else if (report.err == WPAD_ERR_OK) {
            channel.still = report;
            channel.still_known = true;
        }
        // A replay plays: this computer's players point nowhere either.
        if (state.watch_hold) std::memset(report.obj, 0, sizeof report.obj);
        if (channel.count == kPendingReports) {
            channel.head = (channel.head + 1) % kPendingReports;
            --channel.count;
        }
        channel.pending[(channel.head + channel.count) % kPendingReports] = report;
        ++channel.count;
        return true;
    }
    return true;
}
bool SupportedRemote(SDL_JoystickID id) {
    if (!State().settings.physical_wii_remotes && !SDL_IsJoystickVirtual(id)) return false;
    // Mapping names may be cached by GUID across devices. Use the actual
    // underlying joystick identity provided by the pinned Wii HID driver.
    // The driver renames a remote whose extension it identified as a Nunchuk.
    const char* name = SDL_GetJoystickNameForID(id);
    const auto vendor = SDL_GetGamepadVendorForID(id), product = SDL_GetGamepadProductForID(id);
    return name && (std::strcmp(name, "Nintendo Wii Remote") == 0 ||
                    std::strcmp(name, "Nintendo Wii Remote with Nunchuk") == 0) && vendor == 0x057e &&
        (product == 0x0306 || product == 0x0330);
}
bool ReportOnce(SDL_JoystickID id) {
    auto& reported = State().reported_remotes;
    if (std::find(reported.begin(), reported.end(), id) != reported.end()) return false;
    reported.push_back(id);
    return true;
}
// A physical Wii Remote that SDL lists but the WPAD layer does not use (an
// extension other than the Nunchuk). Logged once; the game never sees it.
void ReportUnsupportedRemote(SDL_JoystickID id) {
    if (SDL_IsJoystickVirtual(id) || SDL_GetGamepadVendorForID(id) != 0x057e) return;
    const auto product = SDL_GetGamepadProductForID(id);
    if (product != 0x0306 && product != 0x0330) return;
    const char* name = SDL_GetJoystickNameForID(id);
    if (!State().settings.physical_wii_remotes || !ReportOnce(id)) return;
    SDL_Log("Wii Remote ignored: SDL reports \"%s\"; use it with a Nunchuk (or no extension) "
            "and reconnect it", name ? name : "?");
}
#if defined(__linux__)
// SDL's Wii HID driver opens /dev/hidraw read/write; without permission the
// Remote stays invisible (or appears only as the kernel's evdev duplicate).
void ReportInaccessibleRemotes() {
    SDL_hid_device_info* devices = SDL_hid_enumerate(0x057e, 0);
    for (auto* device = devices; device; device = device->next)
        if ((device->product_id == 0x0306 || device->product_id == 0x0330) && device->path &&
                access(device->path, R_OK | W_OK) != 0)
            SDL_Log("Wii Remote at %s: no permission for this user. Install the udev rule from "
                    "docs/SETTINGS.md (Wii Remotes), then reconnect the Remote.", device->path);
    SDL_hid_free_enumeration(devices);
}
#endif
bool DispatchDpdCompletion(Channel& channel, s32 index) {
    struct Completion { Channel* channel; s32 index; } completion{&channel,index};
    return mscharged::platform::DispatchNativeInterrupt([](void* opaque) {
        auto& value = *static_cast<Completion*>(opaque);
        WPADCallback callback;
        WPADResult result;
        {
            std::lock_guard lock(State().reports);
            callback = value.channel->dpd_completion;
            result = value.channel->dpd_result;
            // Original __dpdCb commits currentDpdCommand/info.dpd only after
            // the camera-register operation, including NULL user callbacks.
            if (result == WPAD_ERR_OK)
                value.channel->dpd_command = value.channel->dpd_pending_command;
            value.channel->dpd_pending = false;
            value.channel->dpd_completion = nullptr;
        }
        if (callback) callback(value.index, result);
    }, &completion);
}
bool DispatchExtension(Channel& channel, s32 index, u8 device) {
    struct Change { Channel* channel; s32 index; u8 device; } change{&channel, index, device};
    return mscharged::platform::DispatchNativeInterrupt([](void* opaque) {
        auto& value = *static_cast<Change*>(opaque);
        WPADExtensionCallback* callback;
        {
            // The original parser stores devType before calling extensionCB.
            std::lock_guard lock(State().reports);
            value.channel->device = value.device;
            callback = value.channel->extension;
        }
        if (callback) callback(value.index, value.device);
    }, &change);
}
bool DispatchSpeakerCompletion(Channel& channel, s32 index) {
    struct Completion { Channel* channel; s32 index; } completion{&channel, index};
    return mscharged::platform::DispatchNativeInterrupt([](void* opaque) {
        auto& value = *static_cast<Completion*>(opaque);
        auto request = value.channel->speaker_requests.front();
        value.channel->speaker_requests.pop_front();
        // The status report that ends original ON/OFF sets info.speaker
        // before the callback runs.
        if (request.result == WPAD_ERR_OK && (request.command == WPAD_SPEAKER_ON || request.command == WPAD_SPEAKER_5))
            value.channel->speaker = true;
        if (request.result == WPAD_ERR_OK && request.command == WPAD_SPEAKER_OFF) value.channel->speaker = false;
        if (request.callback) request.callback(value.index, request.result);
    }, &completion);
}
bool DispatchConnect(Channel& channel, s32 index, WPADResult result) {
    struct Call { WPADConnectCallback* callback; s32 channel; WPADResult result; } call{channel.connect, index, result};
    return mscharged::platform::DispatchNativeInterrupt([](void* opaque) {
        auto& value = *static_cast<Call*>(opaque);
        value.callback(value.channel, value.result);
    }, &call);
}
}

namespace mscharged::platform {
NativeDpdSource AttachNativeWpadDpdSource(std::uint32_t joystick_id) {
    RequireDpdOwner();
    if (!joystick_id || !SDL_GetJoystickFromID(joystick_id) || !SDL_IsJoystickVirtual(joystick_id))
        throw std::invalid_argument("DPD source must own an open explicit SDL virtual device");
    auto& state = State();
    std::lock_guard lock(state.reports);
    if (FindDpdProducer(joystick_id)) throw std::logic_error("DPD source is already attached");
    DpdProducer* slot = nullptr;
    for (auto& producer : state.dpd_producers) if (!producer.source.generation) { slot = &producer; break; }
    if (!slot) throw std::length_error("Native DPD source capacity is exhausted");
    if (state.dpd_generation == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("DPD source incarnation exhausted");
    *slot = {};
    slot->source = {joystick_id, ++state.dpd_generation};
    state.dpd_owner = std::this_thread::get_id();
    return slot->source;
}
void SetNativeWpadMousePlayer(int channel, const NativeDpdObservation* observation, bool a, bool b) {
    RequireOwner();
    if (channel < -1 || channel >= WPAD_MAX_CONTROLLERS)
        throw std::invalid_argument("Mouse player outside Wii hardware ports");
    if (observation)
        for (const auto& object : *observation)
            if (object.size && (object.x < 0 || object.x >= WPAD_MAX_DPD_X ||
                                object.y < 0 || object.y >= WPAD_MAX_DPD_Y))
                throw std::invalid_argument("Mouse pointer observation exceeds its raw sensor domain");
    auto& state = State();
    std::lock_guard lock(state.reports);
    state.mouse_channel = channel;
    state.mouse_pointer = channel >= 0 && observation;
    state.mouse_observation = state.mouse_pointer ? *observation : NativeDpdObservation{};
    state.mouse_a = channel >= 0 && a;
    state.mouse_b = channel >= 0 && b;
}
bool NativeWpadCameraSees(int channel) {
    if (channel < 0 || channel >= WPAD_MAX_CONTROLLERS) return false;
    auto& state = State();
    std::lock_guard lock(state.reports);
    const auto id = state.channels[std::size_t(channel)].id;
    const auto* producer = id ? FindDpdProducer(id) : nullptr;
    return producer && std::any_of(producer->observation.begin(), producer->observation.end(),
                                   [](const auto& object) { return object.size != 0; });
}
void SetNativeWpadSharedPointer(const NativeDpdObservation* observation) {
    RequireOwner();
    if (observation)
        for (const auto& object : *observation)
            if (object.size && (object.x < 0 || object.x >= WPAD_MAX_DPD_X ||
                                object.y < 0 || object.y >= WPAD_MAX_DPD_Y))
                throw std::invalid_argument("Shared pointer observation exceeds its raw sensor domain");
    auto& state = State();
    std::lock_guard lock(state.reports);
    if (observation) {
        state.shared_pointer = true;
        state.shared_pointer_observation = *observation;
        return;
    }
    if (!state.shared_pointer) return;
    state.shared_pointer = false;
    state.shared_pointer_observation = {};
    // Remotes that borrowed the camera lose it like a detached camera source.
    for (auto& channel : state.channels) if (channel.id && !FindDpdProducer(channel.id)) {
        channel.dpd_command = WPAD_DPD_DISABLE;
        for (auto& object : channel.current.obj) object = {};
        for (auto& report : channel.pending) for (auto& object : report.obj) object = {};
    }
}
void SubmitNativeWpadDpdObservation(NativeDpdSource source, const NativeDpdObservation& observation) {
    RequireDpdOwner();
    // These are post-parser WPAD words, not inferred game coordinates. Raw
    // invalid objects use zero size; every observed object fits the real sensor.
    for (const auto& object : observation)
        if (object.size && (object.x < 0 || object.x >= WPAD_MAX_DPD_X ||
                            object.y < 0 || object.y >= WPAD_MAX_DPD_Y))
            throw std::invalid_argument("DPD observation exceeds its raw sensor domain");
    // Query SDL before taking the report mutex. SDL sensor watchers acquire
    // that mutex while latching reports; no source callbacks run here.
    SDL_Joystick* joystick = SDL_GetJoystickFromID(source.joystick_id);
    if (!joystick || !SDL_JoystickConnected(joystick))
        throw std::invalid_argument("DPD source SDL device is no longer live");
    auto& state = State();
    std::lock_guard lock(state.reports);
    RequireDpdProducer(source).observation = observation;
}
void DetachNativeWpadDpdSource(NativeDpdSource source) {
    RequireDpdOwner();
    auto& state = State();
    std::lock_guard lock(state.reports);
    RequireDpdProducer(source) = {};
    for (auto& channel : state.channels) if (channel.id == source.joystick_id) {
        channel.dpd_command = WPAD_DPD_DISABLE;
        channel.dpd_result = WPAD_ERR_INVALID;
        for (auto& object : channel.current.obj) object = {};
        for (auto& report : channel.pending) for (auto& object : report.obj) object = {};
    }
    bool any = false;
    for (const auto& producer : state.dpd_producers) any |= producer.source.generation != 0;
    if (!any) state.dpd_owner = {};
}
NativeNunchukSource AttachNativeWpadNunchukSource(std::uint32_t joystick_id) {
    RequireNunchukOwner();
    if (!joystick_id || !SDL_GetJoystickFromID(joystick_id) || !SDL_IsJoystickVirtual(joystick_id))
        throw std::invalid_argument("Nunchuk source must own an open explicit SDL virtual device");
    auto& state = State();
    std::lock_guard lock(state.reports);
    if (FindNunchukProducer(joystick_id)) throw std::logic_error("Nunchuk source is already attached");
    NunchukProducer* slot = nullptr;
    for (auto& producer : state.nunchuk_producers) if (!producer.source.generation) { slot = &producer; break; }
    if (!slot) throw std::length_error("Native Nunchuk source capacity is exhausted");
    if (state.nunchuk_generation == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Nunchuk source incarnation exhausted");
    *slot = {};
    // A level, untouched Nunchuk until the first observation arrives.
    slot->observation.acc_z = kNativeNunchukGravity;
    slot->source = {joystick_id, ++state.nunchuk_generation};
    state.nunchuk_owner = std::this_thread::get_id();
    return slot->source;
}
void SubmitNativeWpadNunchukObservation(NativeNunchukSource source, const NativeNunchukObservation& observation) {
    RequireNunchukOwner();
    // Post-parser words: 10-bit raw acceleration minus its zero-g point.
    for (const auto value : {observation.acc_x, observation.acc_y, observation.acc_z})
        if (value < -512 || value > 511)
            throw std::invalid_argument("Nunchuk acceleration exceeds its raw sensor domain");
    // Query SDL before taking the report mutex, as for DPD observations.
    SDL_Joystick* joystick = SDL_GetJoystickFromID(source.joystick_id);
    if (!joystick || !SDL_JoystickConnected(joystick))
        throw std::invalid_argument("Nunchuk source SDL device is no longer live");
    auto& state = State();
    std::lock_guard lock(state.reports);
    RequireNunchukProducer(source).observation = observation;
}
void DetachNativeWpadNunchukSource(NativeNunchukSource source) {
    RequireNunchukOwner();
    auto& state = State();
    std::lock_guard lock(state.reports);
    // A still-connected remote reports CORE at its next owner service.
    RequireNunchukProducer(source) = {};
    bool any = false;
    for (const auto& producer : state.nunchuk_producers) any |= producer.source.generation != 0;
    if (!any) state.nunchuk_owner = {};
}
namespace {
// Held while a card, the panel or a replay holds; a channel's buttons reach
// the game again once all are up after the last one let go.
void ApplyHold(Hardware& state) {
    const bool hold = state.card_hold || state.panel_hold || state.watch_hold;
    if (state.hold == hold) return;
    state.hold = hold;
    for (auto& channel : state.channels) {
        channel.hold_fresh = hold;
        channel.hold_release = !hold;
    }
}
}
void SetNativeWpadHold(bool hold) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    if (state.card_hold == hold) return;
    state.card_hold = hold;
    state.held_a = state.held_b = 0;
    ApplyHold(state);
}
void SetNativeWpadPanelHold(bool hold) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    if (state.panel_hold == hold) return;
    state.panel_hold = hold;
    state.panel_down = state.panel_pressed = {};
    state.panel_stick_x = state.panel_stick_y = {};
    for (auto& channel : state.channels) {
        channel.press_reports = 0;
        // What is down as it opens counts once released.
        channel.panel_hidden = channel.own_seen;
    }
    ApplyHold(state);
}
void SetNativeWpadWatchHold(bool hold) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    if (state.watch_hold == hold) return;
    state.watch_hold = hold;
    for (auto& channel : state.channels) channel.press_reports = 0;
    ApplyHold(state);
}
bool NativeWpadHeld() {
    auto& state = State();
    std::lock_guard lock(state.reports);
    return state.hold;
}
void SetNativeWpadHomeTaken(bool taken) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    state.home_taken = taken;
    state.home_presses = state.pause_presses = 0;
}
std::uint32_t TakeNativeWpadHomePresses() {
    auto& state = State();
    std::lock_guard lock(state.reports);
    return std::exchange(state.home_presses, 0u);
}
std::uint32_t TakeNativeWpadPausePresses() {
    auto& state = State();
    std::lock_guard lock(state.reports);
    return std::exchange(state.pause_presses, 0u);
}
std::uint32_t TakeNativeWpadButtonPresses() {
    auto& state = State();
    std::lock_guard lock(state.reports);
    return std::exchange(state.button_presses, 0u);
}
NativeWpadPanelButtons TakeNativeWpadPanelButtons() {
    auto& state = State();
    std::lock_guard lock(state.reports);
    NativeWpadPanelButtons buttons;
    for (std::size_t n = 0; n < WPAD_MAX_CONTROLLERS; ++n) {
        buttons.down[n] = state.panel_down[n];
        buttons.pressed[n] = state.panel_pressed[n];
        buttons.stick_x[n] = state.panel_stick_x[n];
        buttons.stick_y[n] = state.panel_stick_y[n];
        // The channel's own camera: not the mouse's, lent to a remote without
        // one or replacing a controller's (the mouse points as itself).
        const auto* producer = FindDpdProducer(state.channels[n].id);
        if (producer && !(int(n) == state.mouse_channel && state.mouse_pointer)) {
            buttons.camera[n] = producer->observation;
            buttons.cameras |= 1u << n;
        }
    }
    buttons.sensor_bar_position = state.settings.sensor_bar_position;
    state.panel_pressed = {};
    return buttons;
}
int PressNativeWpadButton(int channel, std::uint16_t button) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    if (!state.panel_hold || state.watch_hold || channel < -1 || channel >= WPAD_MAX_CONTROLLERS) return -1;
    if (channel < 0)
        for (int n = 0; n < WPAD_MAX_CONTROLLERS && channel < 0; ++n)
            if (state.channels[n].id) channel = n;
    if (channel < 0 || !state.channels[channel].id) return -1;
    // About 100 ms at the desktop devices' 200 reports a second.
    state.channels[channel].press_reports = 20;
    state.channels[channel].press_button = button;
    return channel;
}
NativeWpadHeldPresses TakeNativeWpadHeldPresses() {
    auto& state = State();
    std::lock_guard lock(state.reports);
    const NativeWpadHeldPresses presses{state.held_a, state.held_b};
    state.held_a = state.held_b = 0;
    return presses;
}
void ConfigureWpadSDL(WpadSDLSettings settings) {
    auto& state = State();
    if (state.initialized) throw std::logic_error("WPAD system preferences must precede initialization");
    if (settings.sensor_bar_position > 1 || settings.dpd_sensitivity < 1 || settings.dpd_sensitivity > 5)
        throw std::invalid_argument("Invalid Wii sensor-bar or DPD sensitivity preference");
    state.settings = settings;
    state.configured = true;
}
int GetNativeWpadChannel(std::uint32_t joystick_id) {
    auto& state = State();
    for (s32 index = 0; index < WPAD_MAX_CONTROLLERS; ++index)
        if (state.channels[index].pad && state.channels[index].id == joystick_id) return int(index);
    return -1;
}

void SetNativeWpadFixedChannel(std::uint32_t joystick_id, int channel) {
    RequireOwner();
    if (channel < -1 || channel >= WPAD_MAX_CONTROLLERS)
        throw std::out_of_range("WPAD channel outside Wii hardware ports");
    auto& fixed = State().fixed_channels;
    std::erase_if(fixed, [&](const auto& entry) { return entry.first == joystick_id; });
    if (channel >= 0) fixed.emplace_back(joystick_id, channel);
}
void SetNativeWpadReservedChannels(std::uint32_t mask) {
    RequireOwner();
    State().reserved_channels = mask & ((1u << WPAD_MAX_CONTROLLERS) - 1);
}
int NativeWpadFreePlayers() {
    RequireOwner();
    auto& state = State();
    // Channels a joystick without a fixed one cannot take: played on, kept
    // for the lineup, or the fixed channel of a joystick waiting for it.
    std::uint32_t taken = state.reserved_channels;
    for (s32 index = 0; index < WPAD_MAX_CONTROLLERS; ++index)
        if (state.channels[index].pad) taken |= 1u << index;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) throw std::runtime_error(SDL_GetError());
    struct IDs { SDL_JoystickID* data; ~IDs() { SDL_free(data); } } owned_ids{ids};
    int waiting = 0;
    for (int n = 0; n < count; ++n) {
        bool assigned = false;
        for (const auto& channel : state.channels) assigned |= channel.id == ids[n];
        if (assigned || !SupportedRemote(ids[n]) ||
            std::find(state.rejected_remotes.begin(), state.rejected_remotes.end(), ids[n]) !=
                state.rejected_remotes.end()) continue;
        int fixed = -1;
        for (const auto& [joystick, channel] : state.fixed_channels)
            if (joystick == ids[n]) fixed = channel;
        if (fixed >= 0) taken |= 1u << fixed;
        else ++waiting;
    }
    int free = 0;
    for (s32 index = 0; index < WPAD_MAX_CONTROLLERS; ++index) free += !(taken & (1u << index));
    return std::max(free - waiting, 0);
}

bool GetNativeWpadCameraEnabled(std::uint32_t joystick_id) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    for (const auto& channel : state.channels)
        if (channel.pad && channel.id == joystick_id) return channel.dpd_command != WPAD_DPD_DISABLE;
    return false;
}

bool GetNativeWpadPointerWanted(std::uint32_t joystick_id) {
    auto& state = State();
    std::lock_guard lock(state.reports);
    for (std::size_t index = 0; index < state.channels.size(); ++index) {
        const auto& channel = state.channels[index];
        if (channel.pad && channel.id == joystick_id)
            return state.pointer_asked ? (state.pointer_wanted >> index) & 1
                                       : channel.dpd_command != WPAD_DPD_DISABLE;
    }
    return false;
}

void ServiceWpadSDL() {
    auto& state = State();
    RequireOwner();
    if (!state.initialized || state.servicing) return;
    if (!NativeInterruptsEnabled()) return;
    struct ServiceGuard {
        bool& active;
        explicit ServiceGuard(bool& flag) : active(flag) { active = true; }
        ~ServiceGuard() { active = false; }
    } guard(state.servicing);
    const auto generation = state.generation;
#if defined(__SWITCH__)
    SDL_UpdateGamepads();
#else
    UpdateVirtualControllers();
#endif
    for (s32 index = 0; index < WPAD_MAX_CONTROLLERS; ++index) {
        auto& channel = state.channels[index];
        channel.disconnected_this_service = false;
        // A device whose player changed while it plays (its fixed channel, or
        // the reserved channels for a device without one) leaves its channel
        // and connects again where it belongs below, as a Wii Remote that
        // reconnects as another player.
        bool moved = false;
        if (channel.pad && SDL_GamepadConnected(channel.pad)) {
            int fixed = -1;
            for (const auto& [joystick, wanted] : state.fixed_channels)
                if (joystick == channel.id) fixed = wanted;
            moved = fixed >= 0 ? fixed != index : (state.reserved_channels & (1u << index)) != 0;
        }
        if (channel.pad && (moved || !SDL_GamepadConnected(channel.pad))) {
            // Original WPAD completes pending commands with NO_CONTROLLER
            // before clearing its control block and calling connectCB.
            if (channel.dpd_pending) {
                { std::lock_guard lock(state.reports); channel.dpd_result = WPAD_ERR_NO_CONTROLLER; }
                if (!DispatchDpdCompletion(channel, index)) return;
                if (!state.initialized || state.generation != generation) return;
            }
            for (auto& request : channel.speaker_requests)
                if (!request.done) { request.done = true; request.result = WPAD_ERR_NO_CONTROLLER; }
            while (!channel.speaker_requests.empty()) {
                if (!DispatchSpeakerCompletion(channel, index)) return;
                if (!state.initialized || state.generation != generation) return;
            }
            channel.speaker = false;
            if (!SDL_IsJoystickVirtual(SDL_GetGamepadID(channel.pad)))
                SDL_Log("Wii Remote disconnected from WPAD channel %d", int(index));
            SDL_CloseGamepad(channel.pad);
            channel.pad = nullptr;
            {
                std::lock_guard lock(state.reports);
                ClearReports(channel);
            }
            channel.disconnected_this_service = true;
            channel.pending_disconnect = channel.announced;
            if (!state.initialized || state.generation != generation) return;
        }
        if (channel.pending_disconnect) {
            if (channel.connect && !DispatchConnect(channel, index, WPAD_ERR_NO_CONTROLLER)) return;
            channel.announced = false;
            channel.pending_disconnect = false;
            channel.disconnected_this_service = true;
            if (!state.initialized || state.generation != generation) return;
        }
    }
#if !defined(__SWITCH__)
    SwitchWaitingMotors(state);
#endif
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) throw std::runtime_error(SDL_GetError());
    struct IDs { SDL_JoystickID* data; ~IDs() { SDL_free(data); } } owned_ids{ids};
    for (int n = 0; n < count; ++n) {
        bool assigned = false;
        for (const auto& channel : state.channels) assigned |= channel.id == ids[n];
        if (assigned) continue;
        if (!SupportedRemote(ids[n])) { ReportUnsupportedRemote(ids[n]); continue; }
        if (std::find(state.rejected_remotes.begin(), state.rejected_remotes.end(), ids[n]) !=
                state.rejected_remotes.end()) continue;
        // A fixed player connects only to its own channel and waits while that
        // channel is busy or still retiring a device. Others take the lowest
        // free channel outside the reserved ones; when that channel is still
        // retiring a device in this service, wait for the next service instead
        // of moving the new device to a later player port.
        Channel* slot = nullptr;
        int fixed = -1;
        for (const auto& [joystick, channel] : state.fixed_channels)
            if (joystick == ids[n]) fixed = channel;
        if (fixed >= 0) {
            auto& channel = state.channels[fixed];
            if (channel.pad || channel.disconnected_this_service || channel.pending_disconnect) continue;
            slot = &channel;
        } else {
            for (s32 index = 0; index < WPAD_MAX_CONTROLLERS; ++index)
                if (!state.channels[index].pad && !(state.reserved_channels & (1u << index))) {
                    slot = &state.channels[index];
                    break;
                }
            if (!slot) continue;
            if (slot->disconnected_this_service || slot->pending_disconnect) break;
        }
        SDL_Gamepad* pad = SDL_OpenGamepad(ids[n]);
        if (!pad) {
            if (!SDL_IsJoystickVirtual(ids[n]) && ReportOnce(ids[n]))
                SDL_Log("Wii Remote could not be opened: %s (turn it off and on again)", SDL_GetError());
            continue;
        }
        SDL_Joystick* joystick = SDL_GetGamepadJoystick(pad);
        if (SDL_GetNumJoystickButtons(joystick) < int(SDL_GAMEPAD_BUTTON_MISC1) + int(kRemoteButtons.size()) ||
                !SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL)) {
            SDL_CloseGamepad(pad);
            state.rejected_remotes.push_back(ids[n]);
            SDL_Log("Wii Remote ignored: SDL lists it without the Wii HID driver's buttons and "
                    "motion sensor. On Linux this usually means no /dev/hidraw permission; see "
                    "docs/SETTINGS.md (Wii Remotes)");
            continue;
        }
        u16 initial_buttons = 0;
        for (int button = 0; button < int(kRemoteButtons.size()); ++button)
            if (SDL_GetJoystickButton(joystick, int(SDL_GAMEPAD_BUTTON_MISC1) + button)) initial_buttons |= kRemoteButtons[button];
        {
            std::lock_guard lock(state.reports);
            ClearReports(*slot);
            slot->id = ids[n];
            slot->buttons = initial_buttons;
            slot->current.dev = WPAD_DEV_CORE;
            slot->current.err = WPAD_ERR_COMMUNICATION_ERROR;
        }
        const bool nunchuk = SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL_L);
        if (!SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true) ||
                (nunchuk && !SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL_L, true))) {
            {
                std::lock_guard lock(state.reports);
                ClearReports(*slot);
            }
            SDL_CloseGamepad(pad);
            continue;
        }
        if (nunchuk) {
            // Current Nunchuk state; later SDL events keep it up to date. A level,
            // untouched Nunchuk reads +1 g on Z until its first motion sample.
            std::lock_guard lock(state.reports);
            slot->physical_nunchuk = true;
            slot->nunchuk = {};
            slot->nunchuk.acc_z = mscharged::platform::kNativeNunchukGravity;
            slot->nunchuk.c = SDL_GetJoystickButton(joystick, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
            slot->nunchuk.z = SDL_GetJoystickAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 0;
            slot->nunchuk.stick_x = NunchukStick(SDL_GetJoystickAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX));
            slot->nunchuk.stick_y = NunchukStick(-int(SDL_GetJoystickAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY)));
        }
        slot->pad = pad;
        slot->rumble_failure_logged = false;
        if (!SDL_IsJoystickVirtual(SDL_GetGamepadID(pad))) {
            // Retail WPAD lights the LED of the channel the Remote occupies.
            SDL_SetGamepadPlayerIndex(pad, int(slot - state.channels.data()));
            SDL_Log("Wii Remote connected on WPAD channel %d%s", int(slot - state.channels.data()),
                slot->physical_nunchuk ? " with Nunchuk" : "");
        }
    }
    for (s32 index = 0; index < WPAD_MAX_CONTROLLERS; ++index) {
        auto& channel = state.channels[index];
        if (!channel.pad) continue;
        // A virtual camera register write completes on the servicing SDL owner,
        // under the same actual interrupt exclusion as sampling/connect events.
        if (channel.dpd_pending) {
            if (!DispatchDpdCompletion(channel, index)) return;
            if (!state.initialized || state.generation != generation) return;
        }
        while (!channel.speaker_requests.empty() && channel.speaker_requests.front().done) {
            if (!DispatchSpeakerCompletion(channel, index)) return;
            if (!state.initialized || state.generation != generation) return;
        }
        if (!channel.announced && channel.connect) {
            if (!DispatchConnect(channel, index, WPAD_ERR_OK)) return;
            if (!state.initialized || state.generation != generation) return;
            channel.announced = true;
        }
        // A status report with an attached extension starts the original
        // handshake (INITIALIZING); its configuration read then identifies the
        // Nunchuk (FREESTYLE), and removal reports CORE. One step per service
        // keeps the console's asynchronous handshake observable.
        u8 device = channel.device;
        {
            std::lock_guard lock(state.reports);
            const bool attached = FindNunchukProducer(channel.id) != nullptr || channel.physical_nunchuk;
            if (attached && channel.device == WPAD_DEV_CORE) device = WPAD_DEV_INITIALIZING;
            else if (attached && channel.device == WPAD_DEV_INITIALIZING) device = WPAD_DEV_FREESTYLE;
            else if (!attached && channel.device != WPAD_DEV_CORE) device = WPAD_DEV_CORE;
        }
        if (device != channel.device) {
            if (!DispatchExtension(channel, index, device)) return;
            if (!state.initialized || state.generation != generation) return;
        }
        while (channel.sampling) {
            {
                std::lock_guard lock(state.reports);
                if (!channel.count) break;
            }
            struct Sample { Channel* state; WPADSamplingCallback callback; s32 channel; } sample{&channel, channel.sampling, index};
            if (!DispatchNativeInterrupt([](void* opaque) {
                auto& value = *static_cast<Sample*>(opaque);
                {
                    std::lock_guard lock(State().reports);
                    value.state->current = value.state->pending[value.state->head];
                    value.state->head = (value.state->head + 1) % kPendingReports;
                    --value.state->count;
                }
                value.callback(value.channel);
            }, &sample)) return;
            if (!state.initialized || state.generation != generation) return;
        }
        if (!channel.sampling) {
            std::lock_guard lock(state.reports);
            if (channel.count) {
                channel.current = channel.pending[(channel.head + channel.count - 1) % kPendingReports];
                channel.head = channel.count = 0;
            }
        }
    }
}
void CompleteNativeWpadSpeaker(std::uint32_t joystick_id, bool ok) {
    RequireOwner();
    for (auto& channel : State().channels) {
        if (!channel.pad || channel.id != joystick_id) continue;
        for (auto& request : channel.speaker_requests)
            if (!request.done) {
                request.done = true;
                request.result = ok ? WPAD_ERR_OK : WPAD_ERR_COMMUNICATION_ERROR;
                return;
            }
    }
}
std::size_t WpadSDLConnectedChannels() {
    RequireOwner();
    std::size_t count = 0;
    for (auto& channel : State().channels) count += channel.pad != nullptr;
    return count;
}
bool WpadSDLChannelEmpty(int channel) {
    RequireOwner();
    auto& state = State();
    return state.initialized && channel >= 0 && channel < int(state.channels.size())
        && state.channels[std::size_t(channel)].pad == nullptr;
}
}

extern "C" {
void WPADRegisterAllocator(WPADAllocFunc allocate, WPADFreeFunc release) {
    RequireOwner();
    State().alloc = allocate;
    State().free = release;
}
void WPADInit() {
    auto& state = State();
    RequireOwner();
    if (state.initialized) return;
    if (!state.configured) throw std::logic_error("WPAD host system preferences are missing");
    // Physical remotes (Bluetooth or a DolphinBar in mode 4) are served by the
    // native HID driver (platform/wiimote_hid) as virtual core-Wii devices, with
    // their IR camera. SDL's own Wii HID driver must not open the same devices;
    // it also lists a DolphinBar's empty slots as remotes.
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_WII, "0", SDL_HINT_DEFAULT);
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
#if defined(__linux__)
    if (state.settings.physical_wii_remotes) ReportInaccessibleRemotes();
#endif
    state.owner = std::this_thread::get_id();
    if (!SDL_AddEventWatch(Watch, nullptr)) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        throw std::runtime_error(SDL_GetError());
    }
    for (auto& channel : state.channels) ClearReports(channel);
    state.rejected_remotes.clear();
    state.reported_remotes.clear();
    state.motor_enabled = state.settings.motor_enabled;
    state.speaker_volume = state.settings.speaker_volume > WPAD_MAX_SPEAKER_VOLUME
        ? WPAD_MAX_SPEAKER_VOLUME : state.settings.speaker_volume;
    ++state.generation;
    state.initialized = true;
}
void WPADShutdown() {
    RequireOwner();
    auto& state = State();
    if (!state.initialized) return;
    SDL_RemoveEventWatch(Watch, nullptr);
    for (auto& channel : state.channels) {
        if (channel.pad) {
            SDL_RumbleGamepad(channel.pad, 0, 0, 0);
            SDL_CloseGamepad(channel.pad);
        }
        channel = Channel{};
        ClearReports(channel);
    }
    state.pointer_asked = false;
    state.pointer_wanted = 0;
    state.initialized = false;
    ++state.generation;
    state.alloc = nullptr;
    state.free = nullptr;
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}
WPADLibStatus WPADGetStatus() {
    RequireOwner();
    return State().initialized && (SDL_WasInit(SDL_INIT_GAMEPAD) & SDL_INIT_GAMEPAD) == SDL_INIT_GAMEPAD
        ? WPAD_LIB_STATUS_3 : WPAD_LIB_STATUS_0;
}
WPADResult WPADProbe(WPADChannel index, WPADDeviceType* type) {
    auto& channel = GetChannel(index);
    if (type) *type = channel.pad ? static_cast<WPADDeviceType>(channel.device) : WPAD_DEV_NOT_FOUND;
    return channel.pad ? WPAD_ERR_OK : WPAD_ERR_NO_CONTROLLER;
}
// Wii Remotes of the native HID driver have their speaker (when the speaker
// setting is on); other SDL devices (gamepads, keyboard & mouse) have none.
BOOL WPADIsSpeakerEnabled(s32 index) {
    return GetChannel(index).speaker ? TRUE : FALSE;
}
u8 WPADGetSpeakerVolume() {
    RequireOwner();
    std::lock_guard lock(State().reports);
    return State().speaker_volume;
}
void WPADSetSpeakerVolume(u8 volume) {
    RequireOwner();
    std::lock_guard lock(State().reports);
    State().speaker_volume = volume > WPAD_MAX_SPEAKER_VOLUME
        ? WPAD_MAX_SPEAKER_VOLUME : volume;
}
WPADResult WPADControlSpeaker(WPADChannel index, u32 command, WPADCallback callback) {
    auto& channel = GetChannel(index);
    WPADResult result = WPAD_ERR_NO_CONTROLLER;
    using mscharged::platform::WiimoteSpeakerCommand;
    const bool known = command <= WPAD_SPEAKER_5;
    if (channel.pad && PadConnected(channel.pad) && known &&
            mscharged::platform::WiimoteHidHasSpeaker(channel.id)) {
        // Original WPAD: OFF for a speaker that is off succeeds at once; the
        // other commands queue their reports and call back once they went out.
        if (command == WPAD_SPEAKER_OFF && !channel.speaker) result = WPAD_ERR_OK;
        else if (channel.speaker_requests.size() >= kSpeakerRequests) result = WPAD_ERR_COMMUNICATION_ERROR;
        else {
            const WiimoteSpeakerCommand commands[]{WiimoteSpeakerCommand::Off, WiimoteSpeakerCommand::On,
                WiimoteSpeakerCommand::Mute, WiimoteSpeakerCommand::Unmute, WiimoteSpeakerCommand::Play,
                WiimoteSpeakerCommand::On};
            u8 volume;
            {
                std::lock_guard lock(State().reports);
                volume = State().speaker_volume;
            }
            // Listed first: the driver may send (and complete) it at once.
            channel.speaker_requests.push_back({callback, command});
            if (mscharged::platform::WiimoteHidControlSpeaker(channel.id, commands[command], volume))
                return WPAD_ERR_OK;
            channel.speaker_requests.pop_back();
            result = WPAD_ERR_COMMUNICATION_ERROR;
        }
    } else if (channel.pad && PadConnected(channel.pad)) {
        // Original WPAD returns its current status for an unknown command and
        // immediately succeeds when OFF is requested for an already off
        // speaker. Neither branch submits a physical operation.
        switch (command) {
        case WPAD_SPEAKER_OFF: result = WPAD_ERR_OK; break;
        case WPAD_SPEAKER_ON:
        case WPAD_SPEAKER_MUTE:
        case WPAD_SPEAKER_UNMUTE:
        case WPAD_SPEAKER_PLAY:
        case WPAD_SPEAKER_5:
            result = WPAD_ERR_COMMUNICATION_ERROR;
            break;
        default: result = WPAD_ERR_OK; break;
        }
    }
    // Source _end delivers these failed/no-op completions immediately in the
    // caller's restored interrupt state. No successful HID operation, speaker
    // enable bit, stream slot or IRQ completion is fabricated.
    if (callback) callback(index, result);
    return result;
}
BOOL WPADCanSendStreamData(s32 index) {
    auto& channel = GetChannel(index);
    return channel.pad && PadConnected(channel.pad) &&
        mscharged::platform::WiimoteHidCanStreamSpeaker(channel.id) ? TRUE : FALSE;
}
s32 WPADSendStreamData(s32 index, void* data, u16 length) {
    auto& channel = GetChannel(index);
    if (!channel.pad || !PadConnected(channel.pad)) return WPAD_ERR_NO_CONTROLLER;
    // Busy (the previous frame still goes out) like original IsBusyStream.
    return mscharged::platform::WiimoteHidStreamSpeaker(channel.id, data, length)
        ? WPAD_ERR_OK : WPAD_ERR_COMMUNICATION_ERROR;
}
s32 WPADGetInfoAsync(s32 index, WPADInfo*, WPADCallback callback) {
    auto& channel = GetChannel(index);
    // The supported SDL devices have no complete Wii status report. In
    // particular, a desktop keyboard has no battery, LED, protocol or firmware
    // report; SDL's coarse power percentage cannot reconstruct the original
    // HID battery thresholds. Leave the caller's info untouched on failure.
    const WPADResult result = channel.pad && PadConnected(channel.pad)
        ? WPAD_ERR_COMMUNICATION_ERROR : WPAD_ERR_NO_CONTROLLER;
    // Original WPADGetInfoAsync invokes failed-request callbacks immediately
    // after restoring the caller's interrupt state. No hardware operation or
    // successful completion is queued for unavailable status information.
    if (callback) callback(index, result);
    return result;
}
WPADResult WPADGetInfo(WPADChannel index, WPADInfo* output) {
    // Every qualified request above completes synchronously with an error.
    // The original sync wrapper returns that same failed-request result.
    return static_cast<WPADResult>(WPADGetInfoAsync(index, output, nullptr));
}
WPADConnectCallback* WPADSetConnectCallback(s32 index, WPADConnectCallback* callback) {
    auto& channel = GetChannel(index); auto old = channel.connect; channel.connect = callback; return old;
}
WPADExtensionCallback* WPADSetExtensionCallback(s32 index, WPADExtensionCallback* callback) {
    auto& channel = GetChannel(index); auto old = channel.extension; channel.extension = callback; return old;
}
WPADSamplingCallback WPADSetSamplingCallback(s32 index, WPADSamplingCallback callback) {
    auto& channel = GetChannel(index); auto old = channel.sampling; channel.sampling = callback; return old;
}
u32 WPADGetDataFormat(s32 index) { return GetChannel(index).format; }
s32 WPADSetDataFormat(s32 index, u32 format) {
    auto& channel = GetChannel(index);
    if (!channel.pad) return WPAD_ERR_NO_CONTROLLER;
    // Core and freestyle report layouts are transported; no native device
    // supplies classic or extended reports.
    if (format > WPAD_FMT_FS_BTN_ACC_DPD) return WPAD_ERR_INVALID;
    std::lock_guard lock(State().reports);
    channel.format = format;
    return WPAD_ERR_OK;
}
void WPADRead(s32 index, WPADStatus* output) {
    auto& channel = GetChannel(index);
    if (!output) throw std::invalid_argument("WPADRead requires a report buffer");
    // Retail WPADRead sizes a successful copy by the selected report format,
    // copies only the core layout for communication/corrupted reports, and
    // clears the selected layout on other errors before storing the error byte.
    const std::size_t size = FreestyleFormat(channel.format) ? sizeof(WPADFSStatus) : sizeof(WPADStatus);
    if (channel.current.err == WPAD_ERR_OK) std::memcpy(output, &channel.current, size);
    else if (channel.current.err == WPAD_ERR_COMMUNICATION_ERROR || channel.current.err == WPAD_ERR_CORRUPTED)
        std::memcpy(output, &channel.current, sizeof(WPADStatus));
    else {
        std::memset(output, 0, size);
        output->err = channel.current.err;
    }
}
void WPADGetAccGravityUnit(s32 index, u32 type, WPADAccGravityUnit* output) {
    auto& channel = GetChannel(index);
    if (!output) return;
    // Exact nominal unit used by the SDL Wii HID encoder and the inverse above.
    // Absent core/extension calibration remains zero, so original KPAD chooses
    // its own retail fallback. Physical EEPROM calibration remains unqualified.
    if (type == WPAD_ACC_GRAVITY_UNIT_CORE)
        *output = channel.pad ? WPADAccGravityUnit{100, 100, 100} : WPADAccGravityUnit{0, 0, 0};
    else if (type == WPAD_ACC_GRAVITY_UNIT_FS)
        // Extension calibration exists only after the handshake identified
        // the virtual Nunchuk; its nominal unit matches the submitted counts.
        *output = channel.pad && channel.device == WPAD_DEV_FREESTYLE
            ? WPADAccGravityUnit{mscharged::platform::kNativeNunchukGravity, mscharged::platform::kNativeNunchukGravity,
                                 mscharged::platform::kNativeNunchukGravity}
            : WPADAccGravityUnit{0, 0, 0};
}
u8 WPADGetSensorBarPosition() { RequireOwner(); return State().settings.sensor_bar_position; }
u8 WPADGetDpdSensitivity() { RequireOwner(); return State().settings.dpd_sensitivity; }
BOOL WPADIsDpdEnabled(s32 index) {
    auto& channel = GetChannel(index);
    std::lock_guard lock(State().reports);
    return ChannelPointer(channel) && channel.dpd_command != WPAD_DPD_DISABLE;
}
s32 WPADControlDpd(s32 index, u32 command, WPADCallback callback) {
    auto& channel = GetChannel(index);
    WPADResult result;
    {
        auto& state = State();
        std::lock_guard lock(state.reports);
        if (!callback) {
            const std::uint32_t bit = 1u << index;
            state.pointer_asked = true;
            if (command != WPAD_DPD_DISABLE) state.pointer_wanted |= bit;
            else state.pointer_wanted &= ~bit;
        }
        if (channel.pad && ChannelPointer(channel)) {
            if (command != WPAD_DPD_DISABLE && command != WPAD_DPD_BASIC && command != WPAD_DPD_STANDARD)
                result = WPAD_ERR_INVALID;
            // Preserve original WPADControlDpd's disabled/repeated-pending
            // branches. They submit no new hardware command and invoke the
            // caller callback immediately, retaining its mask/context.
            else if ((command == WPAD_DPD_DISABLE && channel.dpd_command == WPAD_DPD_DISABLE) ||
                     (command != WPAD_DPD_DISABLE && command == channel.dpd_pending_command))
                result = WPAD_ERR_OK;
            else if (channel.dpd_pending)
                result = WPAD_ERR_COMMUNICATION_ERROR;
            else {
                // One actual native camera-register slot, independently of
                // the optional callback. The owner commits it through IRQ
                // delivery before it becomes the enabled camera state.
                channel.dpd_pending_command = command;
                channel.dpd_pending = true;
                channel.dpd_result = WPAD_ERR_OK;
                channel.dpd_completion = callback;
                return WPAD_ERR_OK;
            }
        } else {
            result = !channel.pad ? WPAD_ERR_NO_CONTROLLER :
                command == WPAD_DPD_DISABLE ? WPAD_ERR_OK : WPAD_ERR_INVALID;
        }
    }
    if (callback) callback(index, result);
    return result;
}
void WPADControlMotor(s32 index, u32 command) {
    auto& channel = GetChannel(index);
    if (!channel.pad) return;
    if (command != WPAD_MOTOR_STOP && command != WPAD_MOTOR_RUMBLE)
        throw std::invalid_argument("Unknown Wii motor command");
    // Preserve original WPAD's disabled/repeated-command branches. Retail records
    // the request and has no failure path: a Remote without an actuator, or one
    // SDL has just dropped, stays silent instead of failing the source call.
    if (!State().motor_enabled && (command != WPAD_MOTOR_STOP || !channel.motor_running)) return;
    if ((command == WPAD_MOTOR_STOP) == !channel.motor_running) return;
    channel.motor_running = command == WPAD_MOTOR_RUMBLE;
#if !defined(__SWITCH__)
    // SDL would answer only once its search for controllers is over: the next
    // service switches the motor (SwitchWaitingMotors).
    channel.motor_waits = mscharged::platform::ControllerSearchRuns();
    if (channel.motor_waits) return;
#endif
    if (!SDL_GamepadConnected(channel.pad) ||
            !SDL_GetBooleanProperty(SDL_GetGamepadProperties(channel.pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false))
        return;
    const Uint16 intensity = channel.motor_running ? 65535 : 0;
    if (!SDL_RumbleGamepad(channel.pad, intensity, intensity, channel.motor_running ? 0xffffffffu : 0) &&
            !channel.rumble_failure_logged) {
        channel.rumble_failure_logged = true;
        SDL_Log("Wii Remote rumble on WPAD channel %d failed: %s", int(index), SDL_GetError());
    }
}
void WPADEnableMotor(BOOL enabled) {
    RequireOwner();
    std::lock_guard lock(State().reports);
    State().motor_enabled = enabled != FALSE;
}
BOOL WPADIsMotorEnabled() {
    RequireOwner();
    std::lock_guard lock(State().reports);
    return State().motor_enabled ? TRUE : FALSE;
}

// The newer WPAD of the Korean release: KPAD's own calls. This WPAD has no
// Balance Board, train, guitar or drum controller, so those calls answer as
// the Korean WPAD.c does without one (its weak WBC dummies included).
void WPADSetCallbackByKPAD(BOOL) {}
u8 WPADGetDpdFormat(s32 index) {
    auto& channel = GetChannel(index);
    std::lock_guard lock(State().reports);
    return ChannelPointer(channel) ? u8(channel.dpd_command) : u8(WPAD_DPD_DISABLE);
}
s32 WPADControlBLC(s32 index, s32, WPADCallback callback) {
    const WPADResult result = GetChannel(index).pad ? WPAD_ERR_COMMUNICATION_ERROR : WPAD_ERR_NO_CONTROLLER;
    if (callback) callback(index, result);
    return result;
}
BOOL WPADIsEnabledVSM() { return FALSE; }
BOOL WPADIsEnabledTRN() { return FALSE; }
BOOL WPADIsEnabledGTR() { return FALSE; }
BOOL WPADIsEnabledDRM() { return FALSE; }
s32 WBCSetupCalibration() { return WPAD_ERR_OK; }
s32 WBCGetCalibrationStatus() { return 0; }
s32 WBCGetBatteryLevel(u8) { return 0; }
s32 WBCRead(void*, f64*, int) { return WPAD_ERR_NO_CONTROLLER; }
s32 WBCSetZEROPoint(f64*, int) { return WPAD_ERR_NO_CONTROLLER; }
s32 WBCGetTGCWeight(f64, f64*, void*) { return WPAD_ERR_NO_CONTROLLER; }
}

namespace mscharged::platform {
void SetNativeWpadMotorEnabled(bool enabled) { WPADEnableMotor(enabled ? TRUE : FALSE); }
void SetNativeWpadSpeakerVolume(std::uint8_t volume) { WPADSetSpeakerVolume(volume); }
} // namespace mscharged::platform
