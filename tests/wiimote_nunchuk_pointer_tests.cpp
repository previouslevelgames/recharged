// controls.nunchuk_pointer with a Wii Remote (issue #279): a fake Remote with
// a Nunchuk sends the reports of a real one, held level, on its side, upside
// down or pointing at the floor, and the game's own KPAD says where it points.
// The linker hands the driver's SDL_hid calls to the fake
// (cmake/NativeHardwareOwner.cmake).
#include "platform/wiimote_hid.h"
#include "platform/wpad_sdl.h"
#include <revolution/kpad.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <deque>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace mscharged::platform;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
#if defined(VERSION_R4QP01_REV2)
constexpr bool kSensorHeight = false;
#else
constexpr bool kSensorHeight = true;
#endif

unsigned checks{};
void Check(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

struct Fake {
    std::mutex mutex;
    std::deque<std::vector<std::uint8_t>> replies;
    bool streaming = false, nunchuk = true, bar = false;
    std::array<float, 3> held{0, 0, 1};  // WPAD's axes, in g
    std::array<int, 2> stick{0, 0};      // counts from the centre, y up
    std::array<int, 2> dots{400, 624};   // the sensor bar's, camera pixels
    Clock::time_point next_report{};
} fake;
constexpr int kStickCentre = 0x83;

std::vector<std::uint8_t> Report() {
    std::vector<std::uint8_t> report(22, 0xff);
    report[0] = 0x37;
    int raw[3];
    // 512 at rest, 104 for 1 g (Calibration below).
    for (int axis = 0; axis < 3; ++axis) raw[axis] = 512 + int(std::lround(fake.held[axis] * 104));
    report[1] = std::uint8_t((raw[0] & 3) << 5);
    report[2] = std::uint8_t(((raw[1] >> 1) & 1) << 5 | ((raw[2] >> 1) & 1) << 6);
    for (int axis = 0; axis < 3; ++axis) report[3 + axis] = std::uint8_t(raw[axis] >> 2);
    if (fake.bar) {
        const int y = 384;
        report[6] = std::uint8_t(fake.dots[0]);
        report[7] = report[10] = std::uint8_t(y);
        report[8] = std::uint8_t((y >> 8) << 6 | (fake.dots[0] >> 8) << 4 | (y >> 8) << 2 | fake.dots[1] >> 8);
        report[9] = std::uint8_t(fake.dots[1]);
    }
    report[16] = std::uint8_t(kStickCentre + fake.stick[0]);
    report[17] = std::uint8_t(kStickCentre + fake.stick[1]);
    report[18] = report[19] = 0x80;
    report[20] = 0xb3;
    report[21] = 0x03;
    return report;
}
wchar_t* Wide(const wchar_t* text) {
    const std::size_t size = (std::wcslen(text) + 1) * sizeof(wchar_t);
    auto* copy = static_cast<wchar_t*>(SDL_malloc(size));
    std::memcpy(copy, text, size);
    return copy;
}
} // namespace

extern "C" {
std::uint32_t __wrap_SDL_hid_device_change_count() { return 1; }
SDL_hid_device_info* __wrap_SDL_hid_enumerate(unsigned short vendor, unsigned short product) {
    if (vendor != 0x057e || (product && product != 0x0306)) return nullptr;
    auto* info = static_cast<SDL_hid_device_info*>(SDL_calloc(1, sizeof(SDL_hid_device_info)));
    info->path = SDL_strdup("fake-wii-remote");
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
SDL_hid_device* __wrap_SDL_hid_open_path(const char*) { return reinterpret_cast<SDL_hid_device*>(&fake); }
int __wrap_SDL_hid_close(SDL_hid_device*) { return 0; }
int __wrap_SDL_hid_set_nonblocking(SDL_hid_device*, int) { return 0; }
int __wrap_SDL_hid_read_timeout(SDL_hid_device*, unsigned char* data, size_t length, int) {
    std::lock_guard lock(fake.mutex);
    std::vector<std::uint8_t> report;
    if (!fake.replies.empty()) {
        report = std::move(fake.replies.front());
        fake.replies.pop_front();
    } else if (fake.streaming && Clock::now() >= fake.next_report) {
        fake.next_report = Clock::now() + 5ms;
        report = Report();
    } else return 0;
    const auto size = std::min(length, report.size());
    std::memcpy(data, report.data(), size);
    return int(size);
}
int __wrap_SDL_hid_write(SDL_hid_device*, const unsigned char* data, size_t length) {
    std::lock_guard lock(fake.mutex);
    switch (data[0]) {
    case 0x12: fake.streaming = true; break;
    case 0x15: fake.replies.push_back({0x20, 0, 0, std::uint8_t(fake.nunchuk ? 0x12 : 0x10), 0, 0, 0xb0}); break;
    case 0x16: fake.replies.push_back({0x22, 0, 0, 0x16, 0}); break;
    case 0x17: {
        const int size = std::min(int(data[6]), 16);
        std::vector<std::uint8_t> reply{0x21, 0, 0, std::uint8_t((size - 1) << 4), data[4], data[5]};
        // The Remote's calibration, the extension's name or the Nunchuk's
        // calibration, by address.
        const std::uint8_t core[16]{0x80, 0x80, 0x80, 0, 0x9a, 0x9a, 0x9a, 0};
        const std::uint8_t name[16]{0, 0, 0xa4, 0x20, 0, 0};
        const std::uint8_t stick[16]{0x80, 0x80, 0x80, 0, 0xb3, 0xb3, 0xb3, 0, 0xe0, 0x20, kStickCentre, 0xe0, 0x20, kStickCentre};
        const auto* from = data[2] != 0xa4 ? core : data[4] == 0xfa ? name : stick;
        reply.insert(reply.end(), from, from + size);
        fake.replies.push_back(std::move(reply));
        break;
    }
    default: break;
    }
    return int(length);
}
} // extern "C"

namespace {
KPADStatus last{};
std::vector<std::array<float, 3>> motion; // what the game reads
void Service() {
    ServiceWiimoteHid();
    ServiceWpadSDL();
    KPADStatus sample{};
    if (KPADRead(0, &sample, 1) > 0) {
        last = sample;
        motion.push_back({sample.acc.x, sample.acc.y, sample.acc.z});
    }
}
std::string Now() {
    return " (valid " + std::to_string(int(last.dpd_valid_fg)) + ", pointer " + std::to_string(last.pos.x) + " "
        + std::to_string(last.pos.y) + ", motion " + std::to_string(last.acc.x) + " " + std::to_string(last.acc.y) + " "
        + std::to_string(last.acc.z) + ")";
}
void Until(const std::function<bool()>& done, const std::string& what, std::chrono::milliseconds limit = 3s) {
    const auto end = Clock::now() + limit;
    while (!done()) {
        Service();
        if (Clock::now() > end)
            throw std::runtime_error(what + Now());
        std::this_thread::sleep_for(2ms);
    }
    ++checks;
}
void For(std::chrono::milliseconds time) {
    const auto end = Clock::now() + time;
    while (Clock::now() < end) {
        Service();
        std::this_thread::sleep_for(2ms);
    }
}
template<class F> void Set(F change) {
    std::lock_guard lock(fake.mutex);
    change();
}
// As the game's PlatPadManager asks for the pointer. The Korean one asks its
// KPAD; the others' KPAD switches the camera on again by itself.
void Camera(bool on) {
#if defined(VERSION_R4QK01)
    if (on) KPADEnableDPD(0);
    else KPADDisableDPD(0);
    Until([&] { return bool(WPADIsDpdEnabled(0)) == on; }, "the camera did not switch");
#else
    const auto end = Clock::now() + 1s;
    while (WPADControlDpd(0, on ? WPAD_DPD_BASIC : WPAD_DPD_DISABLE, nullptr) != WPAD_ERR_OK) {
        Check(Clock::now() < end, "the camera did not switch");
        Service();
    }
    For(100ms);
    Check(WPADIsDpdEnabled(0), "KPAD leaves the camera off");
#endif
}
bool At(float x, float y) {
    return last.dpd_valid_fg == 2 && std::abs(last.pos.x - x) < 0.02f && std::abs(last.pos.y - y) < 0.02f;
}
// KPAD's axes of a Remote held so.
bool Reads(const std::array<float, 3>& held) {
    return std::abs(last.acc.x + held[0]) < 0.03f && std::abs(last.acc.y + held[2]) < 0.03f
        && std::abs(last.acc.z - held[1]) < 0.03f;
}

void Run() {
    Check(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"), "cannot allow background events");
    Check(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "cannot start SDL");
    ConfigureWpadSDL({0, 3});
    WiimoteHidSettings settings;
    settings.kpad_sensor_height = kSensorHeight;
    InitializeWiimoteHid(settings);
    KPADInit();
    // The game's own parameters.
    KPADSetPosParam(0, .02f, .95f);
    KPADSetHoriParam(0, 0, 1);
    KPADSetDistParam(0, 0, 1);
    KPADSetAccParam(0, 0, 1);
    Until([] { return last.wpad_err == WPAD_ERR_OK && last.dev_type == WPAD_DEV_FREESTYLE; }, "the Remote did not connect");

    // Off: only the sensor bar points, the stick does not.
    Camera(true);
    Set([] { fake.stick = {100, 0}; });
    For(300ms);
    Check(last.dpd_valid_fg == 0, "something points without a sensor bar" + Now());
    Check(last.ex_status.fs.stick.x > 0.99f, "the stick does not reach the game");
    Set([] { fake.bar = true; });
    Until([] { return last.dpd_valid_fg == 2; }, "the sensor bar does not point");
    For(200ms);
    const float bar = last.pos.x;
    Set([] { fake.stick = {-100, 100}; });
    For(200ms);
    Check(std::abs(last.pos.x - bar) < 0.02f, "the stick pointed while it was off");
    Set([] { fake.stick = {0, 0}; });

    // Switched on: the stick points, the bar does not any more.
    SetWiimoteHidNunchukPointer(true);
    Until([] { return At(0, 0); }, "the pointer does not start in the middle");
    Set([] { fake.dots = {200, 424}; });
    For(200ms);
    Check(At(0, 0), "the sensor bar still points");
    Set([] { fake.stick = {100, 0}; });
    Until([] { return At(1, 0); }, "the stick does not point to the right");
    Check(last.ex_status.fs.stick.x > 0.99f, "the pointing stick does not reach the game");
    Set([] { fake.stick = {0, 100}; });
    Until([] { return At(1, -1); }, "the stick does not point up");
    Set([] { fake.stick = {0, 0}; });
    For(200ms);
    Check(At(1, -1), "the pointer does not stay where it was left");
    // Faster at once.
    SetWiimoteHidPointerSpeed(300);
    Set([] { fake.stick = {-100, 0}; });
    auto start = Clock::now();
    Until([] { return At(-1, -1); }, "the stick does not point to the left");
    Check(Clock::now() - start < 700ms, "300 % is not faster");
    SetWiimoteHidPointerSpeed(100);
    // Recharged's own pages hold the players: the pointer stays.
    Set([] { fake.stick = {0, 0}; });
    For(50ms);
    SetNativeWpadPanelHold(true);
    Set([] { fake.stick = {100, -100}; });
    For(300ms);
    Set([] { fake.stick = {0, 0}; });
    For(50ms);
    SetNativeWpadPanelHold(false);
    For(100ms);
    Check(At(-1, -1), "the pointer moved under Recharged's pages");

    // However the Remote is held, each time the game asks for the pointer.
    const std::pair<const char*, std::array<float, 3>> ways[]{
        {"on its side", {1, 0, 0}}, {"on its other side", {-0.94f, 0, 0.34f}}, {"upside down", {0, 0, -1}},
        {"pointing at the floor", {0, -0.98f, 0.17f}}, {"pointing at the ceiling", {0, 0.98f, 0.17f}},
        {"on its back, its nose low", {0.1f, -0.34f, -0.93f}},
        {"level", {0, 0, 1}}};
    for (const auto& [name, held] : ways) {
        Camera(false);
        const auto way = held;
        Set([&] { fake.held = way; fake.stick = {80, 0}; }); // the player runs
        Until([&] { return Reads(way); }, std::string(name) + ": the real motion does not reach the game");
        For(700ms);
        Check(Reads(way), std::string(name) + ": the game does not see the real motion in play" + Now());
        motion.clear();
        Set([] { fake.stick = {0, 0}; });
        For(20ms);
        Camera(true);
        start = Clock::now();
        Until([] { return At(0, 0); }, std::string(name) + ": no pointer");
        const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
        std::printf("%s: points after %d ms\n", name, int(took.count()));
        Check(took < 1200ms, std::string(name) + ": the pointer comes too late");
        Set([] { fake.stick = {0, -100}; });
        Until([] { return At(0, 1); }, std::string(name) + ": the stick does not point down");
        Set([] { fake.stick = {0, 0}; });
        Camera(false);
        Until([&] { return Reads(way); }, std::string(name) + ": the real motion does not come back");
        // The match's shake detection: 1.33 g within 80 ms.
        float most = 0;
        for (std::size_t n = 0; n < motion.size(); ++n)
            for (std::size_t before = 1; before <= 16 && before <= n; ++before)
                most = std::max(most, std::hypot(motion[n][0] - motion[n - before][0], motion[n][1] - motion[n - before][1],
                                                 motion[n][2] - motion[n - before][2]));
        Check(most < 1.0f, std::string(name) + ": looks like a shake (" + std::to_string(most) + " g)");
    }

    // Without its Nunchuk the Remote points at the bar again, and with it the
    // stick does; switched off, the bar.
    Camera(true);
    Until([] { return At(0, 0); }, "no pointer before the Nunchuk leaves");
    Set([] { fake.nunchuk = false; fake.replies.push_back({0x20, 0, 0, 0x10, 0, 0, 0xb0}); });
    Until([] { return last.dpd_valid_fg == 2 && last.pos.x > 0.1f; }, "the bar does not point without a Nunchuk");
    Set([] { fake.nunchuk = true; fake.replies.push_back({0x20, 0, 0, 0x12, 0, 0, 0xb0}); });
    Until([] { return At(0, 0); }, "the stick does not point after the Nunchuk came back");
    SetWiimoteHidNunchukPointer(false);
    Until([] { return last.dpd_valid_fg == 2 && last.pos.x > 0.1f; }, "the bar does not point after switching off");

    ShutdownWiimoteHid();
    ServiceWpadSDL();
    WPADShutdown();
    SDL_Quit();
}
} // namespace

int main() {
    try {
        Run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Nunchuk pointer with a Wii Remote: %s\n", error.what());
        std::fflush(stderr);
        std::_Exit(1);
    }
    std::printf("Nunchuk pointer with a Wii Remote: %u checks, %zu samples at the end\n", checks, motion.size());
    return 0;
}
