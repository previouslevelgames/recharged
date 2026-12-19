#pragma once

// Not on the Nintendo Switch: the console's controllers need no search, and its
// build keeps updating them as it always did.
#if !defined(__SWITCH__)

#include <chrono>

namespace mscharged::platform {
// SDL looks for controllers inside SDL_UpdateJoysticks. On Windows it does so
// for two seconds after any USB or Bluetooth device came or went, up to four
// times, and each search opens every HID device of the system: 50 to 150 ms in
// which the game stood still (a Wii Remote that dropped out of an online match
// held both players' games). During those seconds SDL's update runs on a
// thread of its own, the search thread; the game waits for it only as long as
// an ordinary update takes, and while a search goes on the players keep the
// input of the moment it began.
//
// SDL's events of that time are held back and handed out on the owner's thread
// once the search is over, so every event watch still runs there, and nobody
// meets a controller SDL has only half added.
//
// All of it belongs to the input owner's thread (hardware_owner.cpp).
struct ControllerUpdateSettings {
#if defined(_WIN32)
    bool search_thread = true;
#else
    bool search_thread = false; // the search takes a few milliseconds there
#endif
    // How long after a device change SDL still looks (its last look comes 2 s
    // after it).
    std::chrono::milliseconds search_time{2500};
    // What an update may take before the game goes on without it.
    std::chrono::microseconds patience{2000};
};
void StartControllerUpdates(const ControllerUpdateSettings& settings = {});
// Waits for a search that still runs.
void StopControllerUpdates();

// Once per input service, after SDL_PumpEvents. False: the search still runs.
// SDL's calls about controllers would wait for it, so they are left alone
// until this returns true.
bool UpdateControllers();
// The search runs beside the game now (UpdateControllers returned false).
bool ControllerSearchRuns();
// SDL_UpdateJoysticks for the drivers' own virtual devices. False: SDL may look
// for controllers now, so the next UpdateControllers delivers them instead.
bool UpdateVirtualControllers();
} // namespace mscharged::platform

#endif
