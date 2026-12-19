#include "platform/gamecube_ports.h"

#include "platform/gamecube_adapter.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <map>
#include <mutex>

#if defined(__SWITCH__)
// The console lists its own controllers, whatever they are plugged into.
namespace mscharged::platform {
bool IsGameCubeAdapterPad(std::uint16_t, std::uint16_t) { return false; }
void WatchGameCubePorts() {}
void UpdateGameCubePorts(GameCubePorts&, const SDL_JoystickID*, int) {}
#else
namespace mscharged::platform {
namespace {
struct Noted {
    std::mutex mutex;
    std::map<SDL_JoystickID, int> ports;
};
Noted& Notes() { static Noted notes; return notes; }

int PlayerIndexPort(SDL_JoystickID id) {
    const int index = SDL_GetJoystickPlayerIndexForID(id);
    return index >= 0 && index < int(kGameCubePorts) ? index : -1;
}

// SDL calls it on the thread that adds the controller.
bool SDLCALL Watch(void*, SDL_Event* event) {
    if (event->type != SDL_EVENT_JOYSTICK_ADDED && event->type != SDL_EVENT_JOYSTICK_REMOVED) return true;
    const auto id = event->jdevice.which;
    // Asked before the lock: SDL's own lock is held here.
    const bool added = event->type == SDL_EVENT_JOYSTICK_ADDED &&
        IsGameCubeAdapterPad(SDL_GetJoystickVendorForID(id), SDL_GetJoystickProductForID(id));
    const int port = added ? PlayerIndexPort(id) : -1;
    auto& notes = Notes();
    std::lock_guard lock(notes.mutex);
    if (port >= 0) notes.ports[id] = port;
    else notes.ports.erase(id);
    return true;
}

int NotedPort(SDL_JoystickID id) {
    {
        auto& notes = Notes();
        std::lock_guard lock(notes.mutex);
        const auto found = notes.ports.find(id);
        if (found != notes.ports.end()) return found->second;
    }
    return PlayerIndexPort(id);
}
} // namespace

bool IsGameCubeAdapterPad(std::uint16_t vendor, std::uint16_t product) {
    return vendor == kGameCubeAdapterVendor && product == kGameCubeAdapterProduct;
}

void WatchGameCubePorts() {
    SDL_RemoveEventWatch(Watch, nullptr);
    if (!SDL_AddEventWatch(Watch, nullptr))
        SDL_Log("GameCube adapter ports are not noted as controllers are added: %s", SDL_GetError());
}

void UpdateGameCubePorts(GameCubePorts& ports, const SDL_JoystickID* ids, int count) {
    for (auto& port : ports)
        if (port && std::find(ids, ids + count, port) == ids + count) port = 0;
    // Each to its own port first, then the others to the free ones.
    for (const bool own : {true, false})
        for (int n = 0; n < count; ++n) {
            if (GameCubePortOf(ports, ids[n]) >= 0) continue;
            if (!IsGameCubeAdapterPad(SDL_GetJoystickVendorForID(ids[n]), SDL_GetJoystickProductForID(ids[n])))
                continue;
            const int port = NotedPort(ids[n]);
            if (port >= 0 && !ports[std::size_t(port)]) ports[std::size_t(port)] = ids[n];
            else if (!own)
                if (const auto free = std::find(ports.begin(), ports.end(), SDL_JoystickID(0)); free != ports.end())
                    *free = ids[n];
        }
}
#endif

int GameCubePortOf(const GameCubePorts& ports, SDL_JoystickID id) {
    const auto found = id ? std::find(ports.begin(), ports.end(), id) : ports.end();
    return found == ports.end() ? -1 : int(found - ports.begin());
}

} // namespace mscharged::platform
