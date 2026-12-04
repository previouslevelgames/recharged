#pragma once

#include <array>
#include <cstddef>
#include <string>

// Who plays as which player when the game starts, from controls.player1-4:
// "keyboard", a Wii Remote id (wiimote_ids.h), "gamepad1"-"gamepad4" or
// "off". The game (hardware_owner.cpp) and the launcher's note use this one
// rule. C++17 and no SDL, so the launcher's tests include it.
//
// The connected controllers (keyboard & mouse always are) close up from
// player 1 in lineup order. The ones that are not connected take the next
// players, in lineup order, and join as that player when they connect. With
// none connected, keyboard & mouse stand in as player 1 until player 1's
// controller joins: the title screen and some menu buttons listen to the
// first controller only, so player 1 is always someone.
namespace mscharged::platform {
struct StartPlayers {
    // WPAD channel (player - 1) of lineup player n's device; -1: off.
    std::array<int, 4> channel{-1, -1, -1, -1};
    // Lineup player n's controller is not connected: it joins on channel[n]
    // when it connects.
    std::array<bool, 4> waiting{};
    // No controller of the lineup is connected: keyboard & mouse play on
    // channel 0 until the one waiting for that channel joins.
    bool keyboard_stands_in = false;
};

// The gamepad number (0-3) of "gamepad1"-"gamepad4", else -1.
inline int LineupGamepad(const std::string& device) {
    return device.size() == 8 && device.compare(0, 7, "gamepad") == 0 && device[7] >= '1' && device[7] <= '4'
        ? device[7] - '1'
        : -1;
}

// remote_connected(id): whether that Wii Remote is connected. gamepads: the
// standard gamepads connected; they are the lineup's gamepads in gamepad
// order (with one connected, the lowest numbered gamepad of the lineup).
template <typename RemoteConnected>
StartPlayers PlanStartPlayers(const std::array<std::string, 4>& lineup, RemoteConnected remote_connected, int gamepads) {
    StartPlayers plan;
    std::array<bool, 4> present{}, playing{};
    std::array<int, 4> pad_player{-1, -1, -1, -1};
    for (std::size_t n = 0; n < 4; ++n) {
        const auto& device = lineup[n];
        if (device.empty() || device == "off") continue;
        playing[n] = true;
        const int pad = LineupGamepad(device);
        if (pad >= 0) pad_player[std::size_t(pad)] = int(n);
        else present[n] = device == "keyboard" || remote_connected(device);
    }
    for (const int n : pad_player)
        if (n >= 0 && gamepads > 0) {
            present[std::size_t(n)] = true;
            --gamepads;
        }
    int next = 0;
    for (std::size_t n = 0; n < 4; ++n)
        if (present[n]) plan.channel[n] = next++;
    plan.keyboard_stands_in = next == 0;
    for (std::size_t n = 0; n < 4; ++n)
        if (playing[n] && !present[n]) {
            plan.waiting[n] = true;
            plan.channel[n] = next++;
        }
    return plan;
}
} // namespace mscharged::platform
