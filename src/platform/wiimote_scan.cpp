#include "platform/wiimote_hid.h"
#include "platform/console_verbosity.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <cwchar>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace mscharged::platform {
bool IsWiimoteHid(const SDL_hid_device_info* info) {
    return info->vendor_id == 0x057e && (info->product_id == 0x0306 || info->product_id == 0x0330);
}

bool IsDolphinBarHid(const SDL_hid_device_info* info) {
    // A Mayflash DolphinBar in mode 4 lists four Wii Remote interfaces with
    // its own manufacturer and product strings.
    const auto contains = [](const wchar_t* text, const wchar_t* needle) {
        return text && std::wcsstr(text, needle) != nullptr;
    };
    return contains(info->product_string, L"Mayflash") || contains(info->manufacturer_string, L"Mayflash") ||
           contains(info->product_string, L"DolphinBar") || contains(info->manufacturer_string, L"HJZ");
}

bool WiimoteDebug() {
    static const bool environment = [] {
        const char* value = SDL_getenv("RECHARGED_WIIMOTE_DEBUG");
        if (!value) value = SDL_getenv("MSCHARGED_WIIMOTE_DEBUG"); // before the rename (#64)
        return value && *value && *value != '0';
    }();
    return environment || VerboseConsole();
}

bool WriteWiimoteReport(SDL_hid_device* hid, const std::uint8_t* report, std::size_t size) {
    return hid && size && SDL_hid_write(hid, report, size) >= int(size);
}

int WiimoteBatteryPercent(std::uint8_t level) { return std::min(100, level * 100 / 0xc8); }

std::string WiimoteBatteryText(std::uint8_t level, bool low) {
    return "battery " + std::to_string(WiimoteBatteryPercent(level)) + " %" + (low ? " (low)" : "");
}

std::string WiimoteLogTime(std::chrono::system_clock::time_point now) {
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &time);
#else
    localtime_r(&time, &local);
#endif
    char text[16] = "";
    std::strftime(text, sizeof text, "%H:%M:%S", &local);
    return text;
}

std::string WiimoteDurationText(std::chrono::seconds duration) {
    const long long total = std::max<long long>(0, duration.count());
    char text[32];
    if (total < 60) std::snprintf(text, sizeof text, "%lld s", total);
    else if (total < 3600) std::snprintf(text, sizeof text, "%lld min %lld s", total / 60, total % 60);
    else std::snprintf(text, sizeof text, "%lld h %02lld min", total / 3600, total / 60 % 60);
    return text;
}

std::string WiimoteHidId(const SDL_hid_device_info* info, int& adapter_index) {
    if (IsDolphinBarHid(info)) {
        const int slot = info->interface_number >= 0 && info->interface_number < 4 ? info->interface_number
                                                                                   : adapter_index;
        ++adapter_index;
        return WiimoteDolphinBarId(slot);
    }
    std::string serial;
    for (const wchar_t* c = info->serial_number; c && *c; ++c) serial += *c < 0x80 ? char(*c) : '?';
    return BluetoothWiimoteId(serial, info->path ? info->path : "");
}

std::string Narrow(const wchar_t* text) {
    std::string value;
    for (const wchar_t* c = text; c && *c; ++c) value += *c < 0x80 ? char(*c) : '?';
    return value;
}

// The launcher probes every few seconds: say why a remote is missing once.
void LogOnce(const std::string& id, const std::string& message) {
    static std::mutex mutex;
    static std::set<std::string> logged;
    std::lock_guard<std::mutex> lock(mutex);
    if (logged.insert(id + message).second) SDL_Log("Wii Remote %s %s", id.c_str(), message.c_str());
}

struct WiimoteHidProbe::Device {
    std::string path, id;
    SDL_hid_device* hid = nullptr;
    int slot = -1;
    bool plus = false;
    bool answered = false, nunchuk = false;
    int battery = 0;
};

WiimoteHidProbe::~WiimoteHidProbe() { Close(); }

void WiimoteHidProbe::Close() {
    for (auto* device : devices_) {
        if (device->hid) SDL_hid_close(device->hid);
        delete device;
    }
    devices_.clear();
    if (initialized_) SDL_hid_exit();
    initialized_ = false;
    active_ = false;
}

WiimoteHidListing ListWiimoteHid() {
    WiimoteHidListing listing;
    SDL_hid_device_info* list = SDL_hid_enumerate(0x057e, 0);
    int adapter_index = 0;
    for (auto* info = list; info; info = info->next) {
        if (WiimoteDebug() && info->path) {
            char line[512];
            SDL_snprintf(line, sizeof line,
                         "HID %04x:%04x interface %d usage %04x:%04x product \"%s\" manufacturer \"%s\" serial \"%s\"",
                         info->vendor_id, info->product_id, info->interface_number, info->usage_page, info->usage,
                         Narrow(info->product_string).c_str(), Narrow(info->manufacturer_string).c_str(),
                         Narrow(info->serial_number).c_str());
            LogOnce(info->path, std::string("probe sees ") + line + " at " + info->path);
        }
        if (!IsWiimoteHid(info) || !info->path) continue;
        const bool adapter = IsDolphinBarHid(info);
        auto id = WiimoteHidId(info, adapter_index);
        if (adapter) {
            listing.dolphinbar = true;
            ++listing.adapter_slots;
        }
        const int slot = WiimoteDolphinBarSlot(id);
        listing.devices.push_back({info->path, std::move(id), slot, info->product_id == 0x0330, adapter});
    }
    SDL_hid_free_enumeration(list);
    listing.dolphinbar_other_mode = !listing.dolphinbar && DolphinBarInOtherMode();
    return listing;
}

void WiimoteHidProbe::Start(int timeout_ms) {
    Close();
    if (SDL_hid_init() != 0) { result_ = {}; return; }
    initialized_ = true;
    Request(ListWiimoteHid(), timeout_ms);
}

void WiimoteHidProbe::Ask(const WiimoteHidListing& listing, int timeout_ms) {
    Close();
    Request(listing, timeout_ms);
}

void WiimoteHidProbe::Request(const WiimoteHidListing& listing, int timeout_ms) {
    WiimoteHidStatus status{};
    status.dolphinbar = listing.dolphinbar;
    status.dolphinbar_other_mode = listing.dolphinbar_other_mode;
    status.adapter_slots = listing.adapter_slots;
    for (const auto& listed : listing.devices) {
        const auto& id = listed.id;
        auto* hid = SDL_hid_open_path(listed.path.c_str());
        if (!hid) {
            LogOnce(id, std::string("could not be opened: ") + SDL_GetError());
            ++status.no_permission;
            continue;
        }
        SDL_hid_set_nonblocking(hid, 1);
        // Status request; an empty DolphinBar slot rejects the write.
        const unsigned char request[2]{0x15, 0x00};
        if (WiimoteDebug()) {
            // The raw count: Windows pads each write to the longest output report.
            const int written = SDL_hid_write(hid, request, sizeof(request));
            LogOnce(id, "status request: write returned " + std::to_string(written)
                            + (written < 0 ? std::string(" (") + SDL_GetError() + ")" : std::string()));
            if (written < int(sizeof(request))) {
                if (!listed.adapter) LogOnce(id, std::string("did not take a status request: ") + SDL_GetError());
                SDL_hid_close(hid);
                continue;
            }
        } else if (!WriteWiimoteReport(hid, request, sizeof(request))) {
            if (!listed.adapter) LogOnce(id, std::string("did not take a status request: ") + SDL_GetError());
            SDL_hid_close(hid);
            continue;
        }
        devices_.push_back(new Device{listed.path, id, hid, listed.slot, listed.plus});
    }
    result_ = status;
    deadline_ns_ = SDL_GetTicksNS() + std::uint64_t(timeout_ms) * 1000000u;
    active_ = true;
}

bool WiimoteHidProbe::Poll() {
    if (!active_) return true;
    bool pending = false;
    for (auto* device : devices_) {
        unsigned char buffer[32];
        int size;
        while ((size = SDL_hid_read_timeout(device->hid, buffer, sizeof(buffer), 0)) > 0) {
            if (WiimoteDebug() && !device->answered) {
                char first[8];
                SDL_snprintf(first, sizeof first, "%02x", buffer[0]);
                LogOnce(device->id, std::string("first report ") + first + ", " + std::to_string(size) + " bytes");
            }
            if (buffer[0] == 0x20 && size >= 7) {
                device->answered = true;
                device->nunchuk = (buffer[3] & 0x02) != 0;
                device->battery = WiimoteBatteryPercent(buffer[6]);
            }
        }
        pending |= !device->answered;
    }
    if (pending && SDL_GetTicksNS() < deadline_ns_) return false;
    for (auto* device : devices_)
        if (!device->answered && device->slot < 0)
            LogOnce(device->id, "did not answer its status request");
    auto status = result_;
    for (auto* device : devices_) {
        if (device->answered)
            status.remotes.push_back({device->path, device->id, device->slot, device->plus, -1, device->nunchuk, false,
                                      device->battery});
        else
            status.silent.push_back(device->id);
    }
    SortWiimoteRemotes(status.remotes);
    Close();
    result_ = status;
    return true;
}

void SortWiimoteRemotes(std::vector<WiimoteHidRemote>& remotes) {
    std::stable_sort(remotes.begin(), remotes.end(), [](const auto& a, const auto& b) {
        const int sa = a.slot < 0 ? 100 : a.slot, sb = b.slot < 0 ? 100 : b.slot;
        return sa != sb ? sa < sb : a.id < b.id;
    });
}

bool DolphinBarInOtherMode() {
    bool found = false;
    SDL_hid_device_info* list = SDL_hid_enumerate(0x0079, 0x1803);
    for (auto* info = list; info; info = info->next) found |= IsDolphinBarHid(info);
    SDL_hid_free_enumeration(list);
    return found;
}

WiimoteHidStatus ScanWiimoteHid(int timeout_ms) {
    WiimoteHidProbe probe;
    probe.Start(timeout_ms);
    while (!probe.Poll()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return probe.Result();
}

struct WiimoteHidProbeThread::State {
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::thread thread;
    WiimoteHidListing ask; // the probe's devices
    std::optional<WiimoteHidStatus> result;
    int timeout_ms = 0;
    bool requested = false, running = false, stop = false;
    // The owner's thread only.
    bool hid = false; // holds an SDL_hid_init reference
    bool listed = false;
    std::uint32_t changes = 0; // SDL_hid_device_change_count() at the listing
    WiimoteHidListing listing;
};

namespace {
// On the probe thread, which neither lists nor counts SDL's HID users (the
// owner's thread does). Nothing when stopped: a stop waits for the devices to
// close, not for the remotes' answers.
std::optional<WiimoteHidStatus> ProbeOnce(WiimoteHidProbeThread::State& state, const WiimoteHidListing& listing,
                                          int timeout_ms) {
    WiimoteHidProbe probe;
    probe.Ask(listing, timeout_ms);
    while (!probe.Poll()) {
        std::unique_lock<std::mutex> lock(state.mutex);
        if (state.wake.wait_for(lock, std::chrono::milliseconds(5), [&] { return state.stop; })) return std::nullopt;
    }
    return probe.Result();
}

void RunProbes(WiimoteHidProbeThread::State& state) {
    std::unique_lock<std::mutex> lock(state.mutex);
    for (;;) {
        state.wake.wait(lock, [&] { return state.stop || state.requested; });
        if (state.stop) return;
        state.requested = false;
        const auto listing = std::move(state.ask);
        const int timeout_ms = state.timeout_ms;
        lock.unlock();
        auto result = ProbeOnce(state, listing, timeout_ms);
        lock.lock();
        if (result) state.result = std::move(result);
        state.running = false;
    }
}
} // namespace

WiimoteHidProbeThread::WiimoteHidProbeThread() : state_(std::make_unique<State>()) {
    state_->hid = SDL_hid_init() == 0;
}

WiimoteHidProbeThread::~WiimoteHidProbeThread() {
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->stop = true;
    }
    state_->wake.notify_all();
    if (state_->thread.joinable()) state_->thread.join();
    if (state_->hid) SDL_hid_exit();
}

bool WiimoteHidProbeThread::Start(int timeout_ms) {
    auto& state = *state_;
    if (!state.hid) return false;
    if (Active()) return true;
    // Listed again only when SDL saw HID devices come or go: listing on
    // Windows opens every HID device.
    const auto changes = SDL_hid_device_change_count();
    if (!state.listed || changes != state.changes) {
        state.listing = ListWiimoteHid();
        state.changes = changes;
        state.listed = true;
    }
    std::lock_guard<std::mutex> lock(state.mutex);
    state.ask = state.listing;
    state.timeout_ms = timeout_ms;
    state.running = state.requested = true;
    if (!state.thread.joinable()) state.thread = std::thread([&state] { RunProbes(state); });
    state.wake.notify_all();
    return true;
}

bool WiimoteHidProbeThread::Active() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->running;
}

std::optional<WiimoteHidStatus> WiimoteHidProbeThread::Take() {
    std::lock_guard<std::mutex> lock(state_->mutex);
    auto result = std::move(state_->result);
    state_->result.reset();
    return result;
}

struct WiimotePlayerLights::State {
    struct Job {
        std::string path;
        int player = -1;
        bool rumble = false;
    };
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    bool stop = false;
    std::thread thread;
    bool hid = false; // holds an SDL_hid_init reference
};

namespace {
// On the writer thread: SDL_hid_init/exit count without a lock, so the owner's
// thread keeps the reference (WiimotePlayerLights).
void ShowPlayer(const WiimotePlayerLights::State::Job& job) {
    if (auto* hid = SDL_hid_open_path(job.path.c_str())) {
        // LED report: player 1-4 is light 1-4. Byte 1 bit 0 is the rumble.
        const auto lights = job.player >= 0 && job.player < 4 ? 0x10u << job.player : 0u;
        const unsigned char show[2]{0x11, static_cast<unsigned char>(lights | (job.rumble ? 1u : 0u))};
        if (WriteWiimoteReport(hid, show, sizeof show) && job.rumble) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const unsigned char still[2]{0x10, 0x00};
            WriteWiimoteReport(hid, still, sizeof still);
        }
        SDL_hid_close(hid);
    }
}
} // namespace

WiimotePlayerLights::WiimotePlayerLights() : state_(std::make_unique<State>()) { state_->hid = SDL_hid_init() == 0; }

WiimotePlayerLights::~WiimotePlayerLights() {
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->stop = true;
        state_->jobs.clear();
    }
    state_->wake.notify_all();
    if (state_->thread.joinable()) state_->thread.join();
    if (state_->hid) SDL_hid_exit();
}

void WiimotePlayerLights::Show(const std::string& path, int player, bool rumble) {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (!state_->hid) return;
    state_->jobs.push_back({path, player, rumble});
    if (!state_->thread.joinable())
        state_->thread = std::thread([state = state_.get()] {
            std::unique_lock<std::mutex> lock(state->mutex);
            for (;;) {
                state->wake.wait(lock, [&] { return state->stop || !state->jobs.empty(); });
                if (state->stop) return;
                const auto job = std::move(state->jobs.front());
                state->jobs.pop_front();
                lock.unlock();
                ShowPlayer(job);
                lock.lock();
            }
        });
    state_->wake.notify_all();
}
} // namespace mscharged::platform
