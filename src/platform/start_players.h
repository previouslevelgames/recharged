#pragma once

#include "bootstrap/gamepad_slots.h"

#include <array>
#include <cstddef>
#include <string>

// Who plays as which player, from controls.player1-4: "keyboard", a Wii
// Remote id (wiimote_ids.h), a gamepad's id (gamepad_slots.h) or "off"; when
// the game starts and when its PLAYERS page changes them. The game
// (hardware_owner.cpp) and the launcher's note use this one rule. C++17 and
// no SDL, so the launcher's tests include it.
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

// The gamepad slot (0-7, gamepad_slots.h) of a lineup's gamepad, else -1.
inline int LineupGamepad(const std::string& device) { return GamepadSlotOf(device); }

// Keyboard & mouse alone (the default lineup): a Wii Remote or gamepad that
// joins then plays as player 1 and keyboard & mouse as player 2, so a Steam
// Deck or a PC played with a controller gets past the title screen. A lineup
// chosen in the game's PLAYERS rows (keyboard & mouse and a controller) stays
// as it is.
inline bool KeyboardAlone(const std::array<std::string, 4>& lineup) {
    if (lineup[0] != "keyboard") return false;
    for (std::size_t n = 1; n < 4; ++n)
        if (!lineup[n].empty() && lineup[n] != "off") return false;
    return true;
}

// Keyboard & mouse alone: which controller takes player 1, keyboard & mouse
// then taking its place and the other controllers keeping theirs
// (ChoosePlayer(players, 0, ...)). First the lowest player that joined; until
// that one is used, the first other controller whose button is pressed. A
// Steam Deck's built-in controls are a gamepad too, often listed before the
// pad in the player's hands. `players` and `waiting` by channel (player - 1),
// as the game has them now; bit n of `channels`: channel n may take player 1.
// The channel, or -1 for none.
inline int ControllerForPlayer1(const std::array<std::string, 4>& players, const std::array<bool, 4>& waiting,
                                unsigned channels) {
    for (std::size_t n = 1; n < 4; ++n) {
        const auto& device = players[n];
        if ((channels >> n & 1u) && !device.empty() && device != "off" && device != "keyboard" && !waiting[n])
            return int(n);
    }
    return -1;
}

// The PLAYERS page: player `player` (0-3) of `lineup` plays with `device`.
// A device that already plays as another player swaps places with this
// player's; "off" takes the player out. The players then close up from
// player 1 in order, as PlanPlayers places them anyway; with nobody left,
// keyboard & mouse are player 1 (as they would stand in).
inline std::array<std::string, 4> ChoosePlayer(std::array<std::string, 4> lineup, int player,
                                               const std::string& device) {
    for (auto& entry : lineup)
        if (entry.empty()) entry = "off";
    if (player >= 0 && player < 4) {
        auto& own = lineup[std::size_t(player)];
        if (device != "off")
            for (auto& other : lineup)
                if (&other != &own && other == device) other = own;
        own = device.empty() ? "off" : device;
    }
    std::array<std::string, 4> players{"off", "off", "off", "off"};
    std::size_t next = 0;
    for (const auto& entry : lineup)
        if (entry != "off") players[next++] = entry;
    if (next == 0) players[0] = "keyboard";
    return players;
}

// controls.mouse_pointer: the WPAD channel of the player the mouse also points
// for, `players` being each channel's device ("" or "off": nobody). Player 1
// on a Wii Remote or gamepad, however many others play (issue #235); -1 while
// keyboard & mouse play: the mouse is theirs, except where only player 1 can
// use it (MouseMovesPlayer1).
inline int MousePointerChannel(const std::array<std::string, 4>& players) {
    for (const auto& device : players)
        if (device == "keyboard") return -1;
    return players[0].empty() || players[0] == "off" ? -1 : 0;
}

// Keyboard & mouse play beside player 1's controller (player 2 in the default
// lineup once a controller joins): whose hand the mouse moves then. Most of the
// game's menus listen to player 1's hand only, and a player who has no side
// points at nothing in a match. Channels are players - 1.
struct MouseHand {
    int keyboard = -1;                  // keyboard & mouse's channel
    bool player1 = false;               // player 1's controller is connected
    bool player1_points = false;        // it points by itself (a stick, or a Remote that sees the sensor bar)
    bool match = false;                 // a match is loaded or played
    bool match_menu = false;            // one of its menus is open
    bool choosing_sides = false;        // a Choose Sides screen is on top
    std::array<int, 4> sides{-1, -1, -1, -1}; // each player's side, there or in the match; -1: none
    unsigned waiting = 0;               // bit n: the screen does not take player n + 1's hand
};
// True: player 1's hand; false: keyboard & mouse's own. `now` is the answer so
// far, kept while a screen comes or goes (no hand counts).
inline bool MouseMovesPlayer1(const MouseHand& hand, bool now) {
    if (!hand.player1 || hand.keyboard <= 0 || hand.keyboard > 3) return false;
    // Each player joins a side with their own hand. A Remote without a sensor
    // bar has none: the mouse joins for player 1 first.
    if (hand.choosing_sides) return hand.sides[0] < 0 && !hand.player1_points;
    if (hand.match) {
        if (hand.sides[std::size_t(hand.keyboard)] < 0) return true;
        if (!hand.match_menu) return false;
    }
    if (!(hand.waiting >> hand.keyboard & 1u)) return false;
    return hand.waiting & 1u ? now : true;
}

// connected(device): whether that controller is connected (keyboard & mouse
// always are). Used when the players change while the game runs.
template <typename Connected>
StartPlayers PlanPlayers(const std::array<std::string, 4>& lineup, Connected connected) {
    StartPlayers plan;
    std::array<bool, 4> present{}, playing{};
    for (std::size_t n = 0; n < 4; ++n) {
        const auto& device = lineup[n];
        if (device.empty() || device == "off") continue;
        playing[n] = true;
        present[n] = device == "keyboard" || connected(device);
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

// At start: connected(id) says whether that Wii Remote or GameCube adapter
// port has its controller; gamepads counts the other gamepads connected,
// which are the lineup's gamepads in gamepad order (with one connected, the
// lowest numbered gamepad of the lineup).
template <typename Connected>
StartPlayers PlanStartPlayers(const std::array<std::string, 4>& lineup, Connected connected, int gamepads) {
    std::array<bool, kNumberedGamepads> pad_connected{};
    for (std::size_t pad = 0; pad < pad_connected.size(); ++pad)
        for (const auto& device : lineup)
            if (LineupGamepad(device) == int(pad) && gamepads > 0) {
                pad_connected[pad] = true;
                --gamepads;
                break;
            }
    return PlanPlayers(lineup, [&](const std::string& device) {
        const int pad = LineupGamepad(device);
        return pad >= 0 && !IsGameCubeSlot(std::size_t(pad)) ? pad_connected[std::size_t(pad)]
                                                             : bool(connected(device));
    });
}
} // namespace mscharged::platform
