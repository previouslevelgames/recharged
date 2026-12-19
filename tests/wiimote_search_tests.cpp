// The Wii Remote driver's slow part beside the game (wiimote_hid.cpp, Search):
// a fake Wii Remote whose HID calls take as long as on a bad Windows day. It
// connects, drops out and comes back while the game's input service runs; no
// service may wait for it. The linker hands the driver's SDL_hid calls to the
// fake (cmake/NativeHardwareOwner.cmake); SDL's own drivers never see it.
//
// With --sdl-search SDL's controller updates run on their own thread as on
// Windows (controller_updates.h), slow after each change as well.
#include "platform/controller_updates.h"
#include "platform/desktop_wpad.h"
#include "platform/hardware_owner.h"
#include "platform/stm_device.h"
#include "platform/wiimote_hid.h"
#include "platform/wpad_sdl.h"
#include <aurora/aurora.h>
#include <dolphin/os.h>
#include <revolution/wpad/WPAD.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <deque>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace aurora { extern AuroraConfig g_config; }
void AuroraOSShutdown();

namespace {
using namespace mscharged;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr auto kEnumerate = 150ms, kOpen = 150ms, kClose = 150ms, kDeadWrite = 250ms, kSlowUpdate = 150ms;
// Less than any of them, enough for a busy test machine.
constexpr auto kLongestService = 100ms;

unsigned checks{};
void Check(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

// One link of the fake remote: a reconnected one gets a new handle.
struct Link {
    std::mutex mutex;
    std::deque<std::vector<std::uint8_t>> replies;
    bool alive = true, streaming = false, closed = false;
    Clock::time_point next_report{};
};
struct Fake {
    std::atomic<bool> listed{false}, refuse{false};
    std::atomic<std::uint32_t> changes{1};
    std::atomic<std::uint16_t> buttons{0}; // report bytes 1 (low) and 2 (high)
    std::atomic<int> enumerations{0}, opens{0}, opened{0}, closed{0}, misuse{0}, on_owner{0};
    std::mutex mutex;
    std::set<Link*> links;
    Link* current = nullptr;
} fake;
std::thread::id owner;
std::atomic<bool> running{false}; // the game runs: nothing slow on its thread
std::atomic<int> slow_updates{0};

void Slow(std::chrono::milliseconds time) {
    if (running && std::this_thread::get_id() == owner) ++fake.on_owner;
    std::this_thread::sleep_for(time);
}
Link* Find(SDL_hid_device* device) {
    std::lock_guard lock(fake.mutex);
    auto* link = reinterpret_cast<Link*>(device);
    if (!fake.links.count(link) || link->closed) {
        ++fake.misuse;
        return nullptr;
    }
    return link;
}
wchar_t* Wide(const wchar_t* text) {
    const std::size_t size = (std::wcslen(text) + 1) * sizeof(wchar_t);
    auto* copy = static_cast<wchar_t*>(SDL_malloc(size));
    std::memcpy(copy, text, size);
    return copy;
}
constexpr const char* kPath = "fake-wii-remote";
} // namespace

extern "C" {
std::uint32_t __wrap_SDL_hid_device_change_count() { return fake.changes; }
SDL_hid_device_info* __wrap_SDL_hid_enumerate(unsigned short vendor, unsigned short product) {
    Slow(kEnumerate);
    ++fake.enumerations;
    if (vendor != 0x057e || (product && product != 0x0306) || !fake.listed) return nullptr;
    auto* info = static_cast<SDL_hid_device_info*>(SDL_calloc(1, sizeof(SDL_hid_device_info)));
    info->path = SDL_strdup(kPath);
    info->vendor_id = 0x057e;
    info->product_id = 0x0306;
    info->serial_number = Wide(L"001122334455");
    info->manufacturer_string = Wide(L"Nintendo");
    info->product_string = Wide(L"Nintendo RVL-CNT-01");
    info->interface_number = -1;
    return info;
}
void __wrap_SDL_hid_free_enumeration(SDL_hid_device_info* info) {
    if (!info) return;
    SDL_free(info->path);
    SDL_free(info->serial_number);
    SDL_free(info->manufacturer_string);
    SDL_free(info->product_string);
    SDL_free(info);
}
SDL_hid_device* __wrap_SDL_hid_open_path(const char* path) {
    Slow(kOpen);
    ++fake.opens;
    if (std::strcmp(path, kPath) || !fake.listed || fake.refuse) {
        SDL_SetError("the fake remote does not open");
        return nullptr;
    }
    auto* link = new Link;
    std::lock_guard lock(fake.mutex);
    fake.links.insert(link);
    fake.current = link;
    ++fake.opened;
    return reinterpret_cast<SDL_hid_device*>(link);
}
int __wrap_SDL_hid_close(SDL_hid_device* device) {
    Slow(kClose);
    if (auto* link = Find(device)) {
        std::lock_guard lock(fake.mutex);
        link->closed = true;
        ++fake.closed;
    }
    return 0;
}
int __wrap_SDL_hid_set_nonblocking(SDL_hid_device* device, int) { return Find(device) ? 0 : -1; }
int __wrap_SDL_hid_read_timeout(SDL_hid_device* device, unsigned char* data, size_t length, int) {
    auto* link = Find(device);
    if (!link) return -1;
    std::lock_guard lock(link->mutex);
    if (!link->alive) {
        SDL_SetError("the fake remote is gone");
        return -1;
    }
    std::vector<std::uint8_t> report;
    const auto now = Clock::now();
    if (!link->replies.empty()) {
        report = std::move(link->replies.front());
        link->replies.pop_front();
    } else if (link->streaming && now >= link->next_report) {
        link->next_report = now + 5ms;
        report.assign(22, 0xff);
        report[0] = 0x37;
        report[1] = std::uint8_t(fake.buttons & 0xff);
        report[2] = std::uint8_t(fake.buttons >> 8);
        report[3] = report[4] = 0x80;
        report[5] = 0x9a;
    } else return 0;
    const auto size = std::min(length, report.size());
    std::memcpy(data, report.data(), size);
    return int(size);
}
int __wrap_SDL_hid_write(SDL_hid_device* device, const unsigned char* data, size_t length) {
    auto* link = Find(device);
    if (!link) return -1;
    std::unique_lock lock(link->mutex);
    if (!link->alive) {
        lock.unlock();
        Slow(kDeadWrite); // Windows gives up on a lost Bluetooth link late
        SDL_SetError("the fake remote is gone");
        return -1;
    }
    switch (data[0]) {
    case 0x12: link->streaming = true; break;
    case 0x15: link->replies.push_back({0x20, 0, 0, 0x10, 0, 0, 0xb0}); break;
    case 0x16: link->replies.push_back({0x22, 0, 0, 0x16, 0}); break;
    case 0x17: {
        const int size = std::min(int(data[6]), 16);
        std::vector<std::uint8_t> reply{0x21, 0, 0, std::uint8_t((size - 1) << 4), data[4], data[5]};
        const std::uint8_t calibration[16]{0x80, 0x80, 0x80, 0, 0x9a, 0x9a, 0x9a, 0};
        reply.insert(reply.end(), calibration, calibration + size);
        link->replies.push_back(std::move(reply));
        break;
    }
    default: break;
    }
    return int(length);
}
} // extern "C"

namespace {
unsigned connected{}, disconnected{};
void Connect(s32, WPADResult result) { ++(result == WPAD_ERR_OK ? connected : disconnected); }
void Extension(s32, s32) {}
void Sample(s32) {}
WPADStatus Read() {
    WPADFSStatus report{};
    WPADRead(0, reinterpret_cast<WPADStatus*>(&report));
    WPADStatus core{};
    std::memcpy(&core, &report, sizeof core);
    return core;
}

// A controller of the PC whose update is slow after a device change, as SDL's
// search is on Windows.
void SDLCALL Update(void*) {
    if (slow_updates > 0) {
        --slow_updates;
        Slow(kSlowUpdate);
    }
}
bool sdl_search = false;
void Change() {
    ++fake.changes;
    if (sdl_search) slow_updates = 2;
}
void Drop() {
    std::lock_guard lock(fake.mutex);
    if (!fake.current) return;
    std::lock_guard link(fake.current->mutex);
    fake.current->alive = false;
}

std::chrono::milliseconds longest{};
void Service() {
    const auto start = Clock::now();
    (void)OSGetTime();
    platform::ServiceNativeHardwareInput();
    longest = std::max(longest, std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start));
}
template<class F> void Until(F done, const std::string& what, std::chrono::milliseconds limit = 6s) {
    longest = {};
    const auto end = Clock::now() + limit;
    while (!done()) {
        Service();
        if (Clock::now() >= end) throw std::runtime_error("timeout: " + what);
        std::this_thread::sleep_for(2ms);
    }
    Check(longest < kLongestService, what + ": the game stood still for " + std::to_string(longest.count()) + " ms");
}
template<class F> void For(std::chrono::milliseconds time, F, const std::string& what) {
    const auto end = Clock::now() + time;
    Until([&] { return Clock::now() >= end; }, what, time + 6s);
}
bool AllClosed() { return fake.opened == fake.closed; }

void Start(SDL_Window* window) {
    running = false;
    if (sdl_search) platform::StartControllerUpdates({true, 2500ms, 2000us});
    platform::InitializeNativeHardwareInput(window, {0, 3}, platform::GetNativeSTMInput(), {false, false});
    WPADInit();
    for (int n = 0; n < 4; ++n) {
        WPADSetConnectCallback(n, Connect);
        WPADSetExtensionCallback(n, Extension);
        WPADSetSamplingCallback(n, Sample);
    }
    running = true;
}
void Stop() {
    running = false;
    platform::ShutdownNativeHardwareInput();
}

void Run() {
    owner = std::this_thread::get_id();
    Check(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"), "Cannot allow background events");
    Check(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "Cannot start SDL");
    SDL_Window* window = SDL_CreateWindow("Wii Remote search", 640, 448, SDL_WINDOW_HIDDEN);
    Check(window, "Cannot create the window");
    SDL_VirtualJoystickDesc description;
    SDL_INIT_INTERFACE(&description);
    description.type = SDL_JOYSTICK_TYPE_THROTTLE; // nobody plays with it
    description.naxes = 1;
    description.name = "Slow controller";
    description.Update = Update;
    const SDL_JoystickID slow = SDL_AttachVirtualJoystick(&description);
    SDL_Joystick* joystick = slow ? SDL_OpenJoystick(slow) : nullptr;
    Check(joystick, "Cannot open the slow controller");
    aurora::g_config.mem1Size = MEM1_DEFAULT_SIZE;
    aurora::g_config.mem2Size = 64u * 1024u * 1024u;
    OSInit();
    platform::InitializeNativeSTMDevice();

    Start(window);
    For(200ms, 0, "no remote");
    Check(!connected && fake.enumerations > 0, "a remote that is not there connected");

    // It connects while the game runs.
    fake.listed = true;
    Change();
    Until([] { return connected == 1 && Read().err == WPAD_ERR_OK; }, "connecting");
    Check(fake.opened == 1, "the remote was opened " + std::to_string(fake.opened) + " times");
    fake.buttons = 0x0800; // A
    Until([] { return (Read().button & WPAD_BUTTON_A) != 0; }, "pressing A");
    // Another device comes: the players' input goes on.
    Change();
    fake.buttons = 0;
    Until([] { return (Read().button & WPAD_BUTTON_A) == 0; }, "releasing A during a search");
    For(600ms, 0, "a device that has nothing to do with it");
    Check(!disconnected && fake.opened == 1, "another device disturbed the remote");
    // A rumble in the middle of a search.
    Change();
    Service();
    WPADControlMotor(0, WPAD_MOTOR_RUMBLE);
    For(300ms, 0, "rumble during a search");
    WPADControlMotor(0, WPAD_MOTOR_STOP);

    // It drops out: its writes fail late, its close takes its time.
    WPADControlMotor(0, WPAD_MOTOR_RUMBLE);
    Drop();
    Until([] { return disconnected == 1; }, "dropping out");
    Until(AllClosed, "closing the lost remote");
    fake.listed = false;
    Change();
    For(800ms, 0, "after the dropout");
    WPADControlMotor(0, WPAD_MOTOR_STOP);

    // And comes back.
    fake.listed = true;
    Change();
    Until([] { return connected == 2 && Read().err == WPAD_ERR_OK; }, "coming back");

    // Its link breaks and is there again before the system tells: the same
    // path opens again without a change (the retry every 2 s).
    Drop();
    Until([] { return disconnected == 2; }, "a short dropout");
    Until([] { return connected == 3 && Read().err == WPAD_ERR_OK; }, "opening the same remote again");

    // Only the list says that it is gone.
    fake.listed = false;
    Change();
    Until([] { return disconnected == 3; }, "leaving the list");
    Until(AllClosed, "closing the remote that left the list");

    // Another program has it: tried again until it opens.
    fake.refuse = true;
    fake.listed = true;
    const int opens = fake.opens;
    Change();
    Until([&] { return fake.opens >= opens + 2; }, "a remote that does not open");
    Check(connected == 3, "a remote that did not open connected");
    fake.refuse = false;
    Until([] { return connected == 4 && Read().err == WPAD_ERR_OK; }, "opening it at last");

    // Changes one after the other, in the middle of searches.
    for (int n = 0; n < 12; ++n) {
        fake.listed = n % 2 != 0;
        Change();
        For(60ms, 0, "many changes");
    }
    Until([] { return connected - disconnected == 1 && Read().err == WPAD_ERR_OK; }, "after many changes");

    // The game closes in the middle of a search, with the remote connected ...
    Change();
    Service();
    Stop();
    Check(AllClosed(), "the driver left a remote open");
    // ... and starts again with the remote on: player 1 from the start.
    connected = disconnected = 0;
    Start(window);
    Until([] { return connected == 1 && Read().err == WPAD_ERR_OK; }, "a second start");
    Drop();
    Until([] { return disconnected == 1; }, "dropping out before the end");
    Stop();
    Check(AllClosed(), "the driver left a lost remote open");

    Check(!fake.on_owner, std::to_string(fake.on_owner) + " slow calls on the game's thread");
    Check(!fake.misuse, "a closed remote was used");
    platform::ShutdownNativeSTMDevice();
    SDL_CloseJoystick(joystick);
    SDL_DetachVirtualJoystick(slow);
    SDL_DestroyWindow(window);
    SDL_Quit();
    AuroraOSShutdown();
    for (auto* link : fake.links) delete link;
}
} // namespace

int main(int argc, char** argv) {
    sdl_search = argc > 1 && !std::strcmp(argv[1], "--sdl-search");
    try {
        Run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Wii Remote search: %s (connects %u, disconnects %u, opened %d, closed %d)\n", error.what(),
                     connected, disconnected, int(fake.opened), int(fake.closed));
        std::fflush(stderr);
        std::_Exit(1);
    }
    std::printf("Wii Remotes coming and going beside the game%s: %u checks, %d lists, %d opened\n",
                sdl_search ? ", with SDL's search" : "", checks, int(fake.enumerations), int(fake.opened));
    return 0;
}
