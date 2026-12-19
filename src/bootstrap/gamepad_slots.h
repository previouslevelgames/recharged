#pragma once

#include <cstddef>
#include <string>

// The gamepads that can play, by slot, and their ids in controls.player1-4.
// "gamepad1"-"gamepad4" are the gamepads in the order they connect.
// "gamecube1"-"gamecube4" are the controllers in ports 1-4 of a GameCube
// controller adapter in Wii U mode: an adapter often stays plugged in with
// its controllers, so they play only once chosen for a player, whereas other
// gamepads join by themselves (issue #243). C++17 and no SDL: the settings,
// the launcher and the game share it.
namespace mscharged
{
inline constexpr std::size_t kNumberedGamepads = 4;
inline constexpr std::size_t kGameCubePorts = 4;
inline constexpr std::size_t kGamepadSlots = kNumberedGamepads + kGameCubePorts;

constexpr bool IsGameCubeSlot(std::size_t slot) { return slot >= kNumberedGamepads && slot < kGamepadSlots; }
constexpr std::size_t GameCubePortSlot(std::size_t port) { return kNumberedGamepads + port; }
// The number after the id's name: 1-4.
constexpr std::size_t GamepadSlotNumber(std::size_t slot) { return slot % kNumberedGamepads + 1; }

inline std::string GamepadSlotId(std::size_t slot)
{
    return (IsGameCubeSlot(slot) ? "gamecube" : "gamepad") + std::to_string(GamepadSlotNumber(slot));
}

// The slot of a gamepad's id, -1 for anything else.
inline int GamepadSlotOf(const std::string& id)
{
    for (std::size_t slot = 0; slot < kGamepadSlots; ++slot)
        if (id == GamepadSlotId(slot)) return int(slot);
    return -1;
}

// For the log: "Gamepad 2", "GameCube controller 2".
inline std::string GamepadSlotText(std::size_t slot)
{
    return (IsGameCubeSlot(slot) ? "GameCube controller " : "Gamepad ") + std::to_string(GamepadSlotNumber(slot));
}
} // namespace mscharged
