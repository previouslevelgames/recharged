#include "platform/controller_updates.h"

#if !defined(__SWITCH__)

#include <SDL3/SDL.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#endif

namespace mscharged::platform {
namespace {
using Clock = std::chrono::steady_clock;
// A search that held its thread this long gets a line in the log: the game
// would have stood still for it.
constexpr std::chrono::milliseconds kSlowSearch{20};

struct Updates {
    ControllerUpdateSettings settings;
    bool started = false;
    std::uint32_t changes = 0;      // SDL_hid_device_change_count() last seen
    Clock::time_point search_until{}; // SDL may look for controllers until then
    std::atomic<bool> notice{false}; // Windows told us of a HID device
    bool running = false;            // an update was handed over and not taken back
    std::vector<SDL_Event> held;     // the search thread's while `running`, else the owner's

    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake, done;
    bool requested = false, finished = false, stop = false;
    std::chrono::nanoseconds took{};

    SDL_EventFilter previous_filter = nullptr;
    void* previous_userdata = nullptr;
    bool filtering = false;
#if defined(_WIN32)
    HMODULE cfgmgr = nullptr;
    void* notification = nullptr;
#endif
};
// Never destroyed: the process may end without StopControllerUpdates.
Updates& State() { static auto* updates = new Updates; return *updates; }

thread_local bool t_search_thread = false;

bool SDLCALL Filter(void*, SDL_Event* event) {
    auto& updates = State();
    if (t_search_thread) {
        // Controller events carry no pointers: the copy is the whole event.
        try { updates.held.push_back(*event); } catch (...) {}
        return false;
    }
    return !updates.previous_filter || updates.previous_filter(updates.previous_userdata, event);
}

void Run() {
    t_search_thread = true;
#if defined(_WIN32)
    // DirectInput lists the controllers on this thread.
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
#endif
    auto& updates = State();
    std::unique_lock lock(updates.mutex);
    for (;;) {
        updates.wake.wait(lock, [&] { return updates.stop || updates.requested; });
        if (!updates.requested) break;
        updates.requested = false;
        lock.unlock();
        const auto start = Clock::now();
        SDL_UpdateJoysticks();
        const auto took = Clock::now() - start;
        lock.lock();
        updates.took = took;
        updates.finished = true;
        updates.done.notify_all();
    }
    lock.unlock();
#if defined(_WIN32)
    if (com) CoUninitialize();
#endif
    SDL_CleanupTLS(); // its SDL error text
}

// The search is over: its events reach the watches and the queue in the order
// SDL sent them, under SDL's own lock as if it sent them now.
void Deliver(Updates& updates) {
    std::vector<SDL_Event> events;
    events.swap(updates.held);
    if (!events.empty()) {
        SDL_LockJoysticks();
        for (auto& event : events) SDL_PushEvent(&event);
        SDL_UnlockJoysticks();
        events.clear();
        updates.held = std::move(events); // keeps its memory
    }
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(updates.took);
    if (took >= kSlowSearch)
        SDL_Log("Controllers: a search after a device change took %d ms beside the game", int(took.count()));
}

#if defined(_WIN32)
// Windows tells SDL of new HID devices on a thread of its own, at any time: the
// same notification here, so the search thread takes the update that follows.
// CM_Register_Notification (Windows 8) is not in every SDK's cfgmgr32.h.
struct DeviceFilter { // CM_NOTIFY_FILTER
    DWORD size = sizeof(DeviceFilter), flags = 0;
    DWORD type = 0; // a device interface class
    DWORD reserved = 0;
    union {
        GUID interface_class;
        WCHAR instance[200];
    };
};
static_assert(sizeof(DeviceFilter) == 416);
using NoticeCallback = DWORD(CALLBACK*)(void* notification, void* context, int action, void* data, DWORD size);
using RegisterNotification = DWORD(WINAPI*)(DeviceFilter*, void* context, NoticeCallback, void** notification);
using UnregisterNotification = DWORD(WINAPI*)(void* notification);

DWORD CALLBACK DeviceNotice(void*, void*, int, void*, DWORD) {
    State().notice = true;
    return ERROR_SUCCESS;
}
void WatchDevices(Updates& updates) {
    updates.cfgmgr = LoadLibraryExW(L"cfgmgr32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!updates.cfgmgr) return;
    const auto watch = reinterpret_cast<RegisterNotification>(
        reinterpret_cast<void*>(GetProcAddress(updates.cfgmgr, "CM_Register_Notification")));
    if (!watch) return;
    DeviceFilter filter;
    // GUID_DEVINTERFACE_HID
    filter.interface_class = {0x4d1e55b2, 0xf16f, 0x11cf, {0x88, 0xcb, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}};
    if (watch(&filter, nullptr, DeviceNotice, &updates.notification)) updates.notification = nullptr;
}
void UnwatchDevices(Updates& updates) {
    if (updates.notification) {
        const auto unwatch = reinterpret_cast<UnregisterNotification>(
            reinterpret_cast<void*>(GetProcAddress(updates.cfgmgr, "CM_Unregister_Notification")));
        if (unwatch) unwatch(updates.notification);
        updates.notification = nullptr;
    }
    if (updates.cfgmgr) FreeLibrary(updates.cfgmgr);
    updates.cfgmgr = nullptr;
}
#else
void WatchDevices(Updates&) {}
void UnwatchDevices(Updates&) {}
#endif

// SDL may look for controllers in its next updates.
bool Searching(Updates& updates, Clock::time_point now) {
    return now < updates.search_until || updates.notice;
}
} // namespace

void StartControllerUpdates(const ControllerUpdateSettings& settings) {
    auto& updates = State();
    if (updates.started || !settings.search_thread) return;
    updates.settings = settings;
    updates.notice = false;
    updates.running = updates.requested = updates.finished = updates.stop = false;
    // One left in the chain by the last run is still there (StopControllerUpdates).
    if (!updates.filtering) {
        SDL_GetEventFilter(&updates.previous_filter, &updates.previous_userdata);
        SDL_SetEventFilter(Filter, nullptr);
        updates.filtering = true;
    }
    updates.changes = SDL_hid_device_change_count();
    // The controllers found at start have SDL look again shortly after.
    updates.search_until = Clock::now() + settings.search_time;
    WatchDevices(updates);
    updates.thread = std::thread(Run);
    updates.started = true;
    // From here UpdateControllers updates them, not SDL_PumpEvents.
    SDL_SetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS, "0");
}

void StopControllerUpdates() {
    auto& updates = State();
    if (!updates.started) return;
    UnwatchDevices(updates);
    {
        std::lock_guard lock(updates.mutex);
        updates.stop = true;
    }
    updates.wake.notify_all();
    updates.thread.join();
    if (updates.running) {
        updates.running = false;
        Deliver(updates);
    }
    updates.started = false;
    SDL_EventFilter current = nullptr;
    void* userdata = nullptr;
    // A filter set after ours stays; it calls whatever it replaced.
    if (SDL_GetEventFilter(&current, &userdata) && current == Filter) {
        SDL_SetEventFilter(updates.previous_filter, updates.previous_userdata);
        updates.filtering = false;
    }
    SDL_ResetHint(SDL_HINT_AUTO_UPDATE_JOYSTICKS);
}

bool UpdateControllers() {
    auto& updates = State();
    if (!updates.started) return true; // SDL_PumpEvents did
    auto patience = std::chrono::microseconds::zero();
    if (!updates.running) {
        const auto now = Clock::now();
        const std::uint32_t changes = SDL_hid_device_change_count();
        if (updates.notice.exchange(false) || changes != updates.changes) {
            updates.changes = changes;
            updates.search_until = now + updates.settings.search_time;
        }
        if (!Searching(updates, now)) {
            SDL_UpdateJoysticks();
            return true;
        }
        {
            std::lock_guard lock(updates.mutex);
            updates.requested = true;
            updates.finished = false;
        }
        updates.running = true;
        updates.wake.notify_all();
        patience = updates.settings.patience;
    }
    {
        std::unique_lock lock(updates.mutex);
        if (!updates.done.wait_for(lock, patience, [&] { return updates.finished; })) return false;
    }
    updates.running = false;
    Deliver(updates);
    return true;
}

bool ControllerSearchRuns() { return State().running; }

bool UpdateVirtualControllers() {
    auto& updates = State();
    if (updates.started && (updates.running || Searching(updates, Clock::now()))) return false;
    SDL_UpdateJoysticks();
    return true;
}
} // namespace mscharged::platform

#endif
