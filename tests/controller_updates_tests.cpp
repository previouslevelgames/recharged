// SDL's search for controllers beside the game (controller_updates.h): a
// virtual controller whose update takes 200 ms stands for Windows opening every
// HID device after one came or went. The game's thread must go on, the events of
// that time must reach it complete, in order and on its own thread, and once
// the search time is over SDL's updates must run there again.
#include "platform/controller_updates.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using namespace mscharged::platform;
constexpr auto kSlow = 200ms;   // the search
constexpr auto kPrompt = 100ms; // the game's call returned without it
constexpr auto kSearchTime = 600ms;

unsigned checks{};
void Check(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
void CheckSDL(bool value, const char* message) { Check(value, std::string(message) + ": " + SDL_GetError()); }

std::atomic<int> slow_updates{0};
std::atomic<int> updates_elsewhere{0};
std::thread::id owner;
void SDLCALL Update(void*) {
    if (std::this_thread::get_id() != owner) ++updates_elsewhere;
    if (slow_updates > 0) {
        --slow_updates;
        std::this_thread::sleep_for(kSlow);
    }
}

// What the watches and the filter before ours saw.
std::vector<std::string> seen;
bool foreign_thread = false;
unsigned filtered{};
std::string Name(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN: return "joystick " + std::to_string(event.jbutton.button) + " down";
    case SDL_EVENT_JOYSTICK_BUTTON_UP: return "joystick " + std::to_string(event.jbutton.button) + " up";
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: return "gamepad " + std::to_string(event.gbutton.button) + " down";
    case SDL_EVENT_GAMEPAD_BUTTON_UP: return "gamepad " + std::to_string(event.gbutton.button) + " up";
    case SDL_EVENT_USER: return "user";
    default: return {};
    }
}
bool SDLCALL Watch(void*, SDL_Event* event) {
    foreign_thread |= std::this_thread::get_id() != owner;
    if (auto name = Name(*event); !name.empty()) seen.push_back(std::move(name));
    return true;
}
bool SDLCALL Before(void*, SDL_Event*) {
    foreign_thread |= std::this_thread::get_id() != owner;
    ++filtered;
    return true;
}
std::string Seen() {
    std::string text;
    for (const auto& name : seen) text += (text.empty() ? "" : ", ") + name;
    return text;
}

template<class F> std::chrono::milliseconds Took(F&& call) {
    const auto start = Clock::now();
    call();
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
}
// The owner's loop until the search is over.
void Finish() {
    const auto end = Clock::now() + 5s;
    while (!UpdateControllers()) {
        if (Clock::now() >= end) throw std::runtime_error("the search never ended");
        std::this_thread::sleep_for(1ms);
    }
}

void Run() {
    owner = std::this_thread::get_id();
    CheckSDL(SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"), "Cannot allow background events");
    CheckSDL(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "Cannot start SDL");
    SDL_VirtualJoystickDesc description;
    SDL_INIT_INTERFACE(&description);
    description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    description.naxes = SDL_GAMEPAD_AXIS_COUNT;
    description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    description.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    description.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    description.name = "Slow controller";
    description.Update = Update;
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&description);
    CheckSDL(id != 0, "Cannot attach the slow controller");
    SDL_Gamepad* pad = SDL_OpenGamepad(id);
    CheckSDL(pad, "Cannot open the slow controller");
    SDL_Joystick* joystick = SDL_GetGamepadJoystick(pad);
    const auto press = [&](SDL_GamepadButton button, bool down) {
        CheckSDL(SDL_SetJoystickVirtualButton(joystick, button, down), "Cannot press a button");
    };
    SDL_SetEventFilter(Before, nullptr);
    CheckSDL(SDL_AddEventWatch(Watch, nullptr), "Cannot watch the events");

    // Without the module everything is as SDL has it.
    Check(UpdateControllers() && !ControllerSearchRuns(), "the module works without being started");
    StartControllerUpdates({false, kSearchTime, 2000us});
    Check(!slow_updates && UpdateControllers() && !ControllerSearchRuns(), "a switched off module started");
    StopControllerUpdates();

    const ControllerUpdateSettings settings{true, kSearchTime, 2000us};
    StartControllerUpdates(settings);
    // SDL looks again after the start: these updates run on the search thread.
    for (int n = 0; n < 5; ++n) Finish();
    Check(updates_elsewhere > 0, "no update ran on the search thread");

    // A slow search: the game goes on.
    seen.clear();
    filtered = 0;
    press(SDL_GAMEPAD_BUTTON_SOUTH, true);
    slow_updates = 1;
    bool done = true;
    auto took = Took([&] { done = UpdateControllers(); });
    Check(!done, "the owner waited for the search");
    Check(took < kPrompt, "handing over the search took " + std::to_string(took.count()) + " ms");
    Check(ControllerSearchRuns(), "the running search is not reported");
    took = Took([&] { done = UpdateControllers(); UpdateVirtualControllers(); });
    Check(!done && took < kPrompt, "a service during the search took " + std::to_string(took.count()) + " ms");
    // The owner's own events pass at once; the controller's wait.
    SDL_Event user{};
    user.type = SDL_EVENT_USER;
    took = Took([&] { SDL_PumpEvents(); CheckSDL(SDL_PushEvent(&user), "Cannot push an event"); });
    Check(took < kPrompt, "an event during the search took " + std::to_string(took.count()) + " ms");
    Check(Seen() == "user", "events during the search: " + Seen());
    Finish();
    Check(!ControllerSearchRuns(), "the finished search still counts as running");
    Check(Seen() == "user, joystick 0 down, gamepad 0 down" || Seen() == "user, gamepad 0 down, joystick 0 down",
          "events after the search: " + Seen());
    Check(SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH), "the pressed button is up after the search");
    Check(filtered > 0, "the filter before the module's saw nothing");

    // SDL may look again: a driver's own update is left to the next one.
    seen.clear();
    press(SDL_GAMEPAD_BUTTON_SOUTH, false);
    Check(!UpdateVirtualControllers() && seen.empty(), "a driver's update during the search time: " + Seen());
    Finish();
    Check(seen.size() == 2, "the next update did not take the driver's along: " + Seen());

    // After the search time SDL's updates run on the owner's thread again.
    for (const auto end = Clock::now() + kSearchTime + 100ms; Clock::now() < end;) {
        Finish();
        std::this_thread::sleep_for(5ms);
    }
    updates_elsewhere = 0;
    seen.clear();
    press(SDL_GAMEPAD_BUTTON_EAST, true);
    Check(UpdateControllers() && seen.size() == 2, "an ordinary update did not deliver at once: " + Seen());
    press(SDL_GAMEPAD_BUTTON_EAST, false);
    Check(UpdateVirtualControllers() && seen.size() == 4, "an ordinary virtual update did not deliver at once: " + Seen());
    Check(!updates_elsewhere, "an ordinary update ran on the search thread");
    StopControllerUpdates();

    // Stopped in the middle of a search: waits for it and hands its events out.
    for (int round = 0; round < 3; ++round) {
        StartControllerUpdates(settings);
        Finish();
        seen.clear();
        press(SDL_GAMEPAD_BUTTON_NORTH, true);
        slow_updates = 1;
        Check(!UpdateControllers(), "the second run waited for the search");
        StopControllerUpdates();
        Check(!ControllerSearchRuns() && seen.size() == 2, "stopping lost the search's events: " + Seen());
        // From here SDL_PumpEvents updates the controllers as before.
        press(SDL_GAMEPAD_BUTTON_NORTH, false);
        SDL_PumpEvents();
        Check(seen.size() == 4, "SDL does not update the controllers by itself again: " + Seen());
    }
    SDL_EventFilter filter = nullptr;
    void* userdata = nullptr;
    Check(SDL_GetEventFilter(&filter, &userdata) && filter == Before, "the filter before the module's is gone");
    Check(!foreign_thread, "an event reached a watch or a filter on another thread");

    SDL_CloseGamepad(pad);
    SDL_DetachVirtualJoystick(id);
    SDL_Quit();
}
} // namespace

int main() {
    try {
        Run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Controller updates: %s\n", error.what());
        return 1;
    }
    std::printf("Controller searches beside the game: %u checks\n", checks);
    return 0;
}
