#pragma once

#include "bootstrap/gamepad_slots.h"

#include <SDL3/SDL_joystick.h>

#include <array>
#include <cstdint>

// The controllers of a GameCube controller adapter in Wii U mode, by port:
// "gamecube1"-"gamecube4" of controls.player1-4 (gamepad_slots.h). SDL shows
// each controller in the adapter as a gamepad of its own, with its port as
// the player index; another controller that claims that index (an Xbox
// controller on Windows) can take it away later, so the port is noted when
// the controller is added.
namespace mscharged::platform {

// A controller in an adapter in Wii U mode (057E:0337). Adapters in PC mode
// are ordinary gamepads (GamepadPortMayBeEmpty).
bool IsGameCubeAdapterPad(std::uint16_t vendor, std::uint16_t product);

// Notes the port of every adapter controller added from now on. Before SDL's
// joysticks start, so the ones plugged in already are noted too; again after
// SDL_Quit.
void WatchGameCubePorts();

// The adapter controllers by port (0: none).
using GameCubePorts = std::array<SDL_JoystickID, kGameCubePorts>;
// `ports` with the adapter controllers among the gamepads `ids`: the ones
// there keep their port, the ones that left free it, and a new one takes its
// own port, or the first free one when that is taken (a second adapter) or
// not known. With every port taken it has none.
void UpdateGameCubePorts(GameCubePorts& ports, const SDL_JoystickID* ids, int count);
// The port (0-3) of controller `id` in `ports`, or -1.
int GameCubePortOf(const GameCubePorts& ports, SDL_JoystickID id);

} // namespace mscharged::platform
