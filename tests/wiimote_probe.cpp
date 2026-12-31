// The launcher's Wii Remote probe beside its window (#273): a fake Wii Remote
// whose HID calls take as long as over Bluetooth on Windows. The thread that
// draws never waits for a remote to open or answer; it lists the devices
// itself, but only when SDL saw HID devices come or go (on macOS listing
// changes the HID manager SDL uses on that thread), and only it counts SDL's
// HID users (SDL counts them without a lock). The linker hands the probe's
// SDL_hid calls to the fake (cmake/WiimoteScan.cmake).
#include "platform/console_verbosity.h"
#include "platform/wiimote_hid.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <deque>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace mscharged::platform;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
// Listing the HID devices, opening a remote and its status request.
constexpr auto kEnumerate = 120ms, kOpen = 60ms, kWrite = 200ms, kClose = 20ms;
// Far less than any of them, enough for a busy test machine.
constexpr auto kQuick = 60ms;

unsigned checks{};
void Check(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

struct Link {
    std::deque<std::vector<std::uint8_t>> replies;
    bool closed = false;
};
struct Fake {
    std::atomic<bool> hid{true}, listed{true}, answers{true};
    std::atomic<std::uint32_t> changes{1};
    std::atomic<int> users{0}, inits{0}, exits{0}, enumerations{0}, wii_lists{0}, opened{0}, closed{0};
    // Calls that must never happen.
    std::atomic<int> counted_off_owner{0}, listed_off_owner{0}, without_users{0}, slow_on_owner{0}, misuse{0};
    std::mutex mutex;
    std::set<Link*> links;
} fake;
std::thread::id owner;
std::atomic<bool> drawing{false}; // the owner's thread draws a window

// Opening, writing, closing: never on the drawing thread.
void Slow(std::chrono::milliseconds time) {
    if (fake.users <= 0) ++fake.without_users;
    if (drawing && std::this_thread::get_id() == owner) ++fake.slow_on_owner;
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
const std::string kId = "remote-001122334455";
} // namespace

extern "C" {
std::uint32_t __wrap_SDL_hid_device_change_count() {
    if (std::this_thread::get_id() != owner) ++fake.listed_off_owner;
    return fake.changes;
}
int __wrap_SDL_hid_init() {
    if (std::this_thread::get_id() != owner) ++fake.counted_off_owner;
    if (!fake.hid) return -1;
    ++fake.inits;
    ++fake.users;
    return 0;
}
int __wrap_SDL_hid_exit() {
    if (std::this_thread::get_id() != owner) ++fake.counted_off_owner;
    ++fake.exits;
    --fake.users;
    return 0;
}
// Listing: on the thread that holds the HID reference only.
SDL_hid_device_info* __wrap_SDL_hid_enumerate(unsigned short vendor, unsigned short product) {
    if (fake.users <= 0) ++fake.without_users;
    if (std::this_thread::get_id() != owner) ++fake.listed_off_owner;
    std::this_thread::sleep_for(kEnumerate);
    ++fake.enumerations;
    if (vendor != 0x057e || product) return nullptr;
    ++fake.wii_lists;
    if (!fake.listed) return nullptr;
    auto* info = static_cast<SDL_hid_device_info*>(SDL_calloc(1, sizeof(SDL_hid_device_info)));
    info->path = SDL_strdup(kPath);
    info->vendor_id = 0x057e;
    info->product_id = 0x0306;
    info->serial_number = Wide(L"00:11:22:33:44:55");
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
    if (std::strcmp(path, kPath)) {
        SDL_SetError("the fake remote does not open");
        return nullptr;
    }
    auto* link = new Link;
    std::lock_guard lock(fake.mutex);
    fake.links.insert(link);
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
    if (fake.users <= 0) ++fake.without_users;
    auto* link = Find(device);
    if (!link) return -1;
    std::lock_guard lock(fake.mutex);
    if (link->replies.empty()) return 0;
    const auto report = std::move(link->replies.front());
    link->replies.pop_front();
    const auto size = std::min(length, report.size());
    std::memcpy(data, report.data(), size);
    return int(size);
}
int __wrap_SDL_hid_write(SDL_hid_device* device, const unsigned char* data, size_t length) {
    Slow(kWrite);
    auto* link = Find(device);
    if (!link) return -1;
    // Status: Nunchuk in (flags bit 1), battery 0x64 = 50 %.
    if (data[0] == 0x15 && fake.answers) {
        std::lock_guard lock(fake.mutex);
        link->replies.push_back({0x20, 0, 0, 0x02, 0, 0, 0x64});
    }
    return int(length);
}
} // extern "C"

namespace {
template <typename Call> Clock::duration Timed(Call&& call) {
    const auto start = Clock::now();
    call();
    return Clock::now() - start;
}
long long Ms(Clock::duration time) { return std::chrono::duration_cast<std::chrono::milliseconds>(time).count(); }

// The launcher's frame loop: asks every 16 ms until the result is there; no
// call may hold up a frame.
WiimoteHidStatus Frames(WiimoteHidProbeThread& probes) {
    const auto until = Clock::now() + 5s;
    for (;;) {
        // Asked first: a probe that no longer runs has left its result.
        bool active = false;
        std::optional<WiimoteHidStatus> status;
        const auto took = Timed([&] {
            active = probes.Active();
            status = probes.Take();
        });
        Check(took < kQuick, "asking about the probe held up a frame for " + std::to_string(Ms(took)) + " ms");
        if (status) return *status;
        Check(active, "the probe stopped without a result");
        Check(Clock::now() < until, "no result after 5 s");
        std::this_thread::sleep_for(16ms);
    }
}

void Run() {
    owner = std::this_thread::get_id();

    // The fake is slow enough: on the calling thread the probe holds it up
    // for the whole listing, opening and status request (the old launcher).
    {
        WiimoteHidProbe probe;
        const auto took = Timed([&] { probe.Start(250); });
        Check(took >= kEnumerate + kOpen + kWrite, "the probe's start took only " + std::to_string(Ms(took)) + " ms");
        while (!probe.Poll()) std::this_thread::sleep_for(5ms);
        Check(probe.Result().remotes.size() == 1, "the probe on the calling thread found no remote");
    }
    Check(fake.users == 0 && fake.opened == fake.closed, "the probe on the calling thread left HID in use");

    // The launcher's console is quiet (its status request goes without the
    // debug lines of the probe above).
    SetVerboseConsole(false);
    {
        WiimoteHidProbeThread probes;
        drawing = true;
        Check(fake.users == 1, "the probe thread holds no SDL_hid_init reference");

        // The first probe lists the devices here (Wii Remotes, then DolphinBars
        // in another mode), then the probe thread asks the remote; a start
        // while it runs starts nothing.
        int lists = fake.wii_lists;
        const auto first = Timed([&] { Check(probes.Start(250), "no probe started"); });
        Check(first < 2 * kEnumerate + kQuick,
              "the first start waited for the remote, " + std::to_string(Ms(first)) + " ms");
        Check(fake.wii_lists - lists == 1, "the first probe did not list the devices");
        Check(probes.Active(), "the started probe is not active");
        Check(probes.Start(250), "a second start while one runs failed");
        auto status = Frames(probes);
        Check(status.remotes.size() == 1 && status.silent.empty(), "the probe did not find the answering remote");
        Check(status.remotes[0].id == kId, "the remote is " + status.remotes[0].id);
        Check(status.remotes[0].nunchuk && status.remotes[0].battery == 50, "the status answer was misread");
        Check(fake.opened == fake.closed, "a device stays open after the result");
        Check(!probes.Active() && !probes.Take(), "a finished probe still runs or has a second result");
        Check(fake.wii_lists - lists == 1 && fake.opened == 2, "a start while a probe ran queued another one");

        // Without a HID change the next probes list nothing, and starting one
        // does not wait for the slow calls.
        lists = fake.wii_lists;
        const auto took = Timed([&] { Check(probes.Start(250), "the second probe did not start"); });
        Check(took < kQuick, "starting a probe held up a frame for " + std::to_string(Ms(took)) + " ms");
        status = Frames(probes);
        Check(status.remotes.size() == 1 && status.remotes[0].id == kId, "the second probe lost the remote");

        // A remote that does not answer is silent after the timeout.
        fake.answers = false;
        Check(probes.Start(250), "the third probe did not start");
        status = Frames(probes);
        Check(status.remotes.empty() && status.silent.size() == 1 && status.silent[0] == kId,
              "the silent remote was not reported as silent");
        fake.answers = true;
        Check(fake.wii_lists == lists, "a probe listed the devices without a HID change");

        // The remote goes away: SDL counts a change, the next probe lists again.
        fake.listed = false;
        ++fake.changes;
        Check(probes.Start(250), "the probe after the remote left did not start");
        Check(fake.wii_lists - lists == 1, "the probe after a HID change did not list the devices");
        status = Frames(probes);
        Check(status.remotes.empty() && status.silent.empty(), "a remote was found with none listed");

        // It comes back. Closing the launcher in the middle of a probe: the
        // destructor waits for the slow calls, then the devices are closed.
        fake.listed = true;
        ++fake.changes;
        Check(probes.Start(250), "the last probe did not start");
        std::this_thread::sleep_for(kOpen / 2);
        drawing = false;
    }
    Check(fake.users == 0, "the probe thread left an SDL_hid_init reference");
    Check(fake.opened == fake.closed, "the probe thread left a device open");

    // Without HID nothing starts and nothing is counted.
    fake.hid = false;
    const int exits = fake.exits;
    {
        WiimoteHidProbeThread probes;
        Check(!probes.Start(250) && !probes.Active() && !probes.Take(), "a probe started without HID");
    }
    Check(fake.users == 0 && fake.exits == exits, "SDL_hid_exit without a reference");

    Check(fake.slow_on_owner == 0, std::to_string(fake.slow_on_owner) + " slow HID calls on the drawing thread");
    Check(fake.counted_off_owner == 0, "SDL_hid_init or SDL_hid_exit on the probe thread");
    Check(fake.listed_off_owner == 0, "the probe thread listed the HID devices");
    Check(fake.without_users == 0, "an HID call without an SDL_hid_init reference");
    Check(fake.misuse == 0, "a call on a closed or unknown device");
}
} // namespace

int main() {
    try {
        Run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Wii Remote probe: %s (opened %d, closed %d, users %d)\n", error.what(), int(fake.opened),
                     int(fake.closed), int(fake.users));
        std::fflush(stderr);
        std::_Exit(1);
    }
    std::printf("Wii Remote probe beside the launcher's window: %u checks, %d lists, %d opened\n", checks,
                int(fake.enumerations), int(fake.opened));
    return 0;
}
