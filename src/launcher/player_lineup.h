#pragma once

#include "bootstrap/texts.h"
#include "platform/start_players.h"
#include "platform/wiimote_ids.h"

#include <array>
#include <cstddef>
#include <string>

// Who plays if the game starts now, as the launcher shows it: the game's own
// rule (platform/start_players.h). Controllers that are not connected join
// when they connect, also during the game; the connected ones close up from
// player 1, and while none is there keyboard & mouse play as player 1.
// Independent of SDL/ImGui so it can be unit tested.
namespace mscharged::launcher
{
struct PlayerLineup
{
    std::array<bool, 4> missing{};            // this player's controller is not connected yet
    std::array<int, 4> player{-1, -1, -1, -1}; // the player (0-3) it starts as or joins as, -1 off
    bool keyboard_stands_in = false;          // keyboard & mouse play as player 1 until its controller connects
};

// players: controls.player1-4. connected(id): whether that Wii Remote
// answers (true while nobody has checked yet), or that GameCube adapter port
// has a controller. gamepads: the other gamepads connected, which the game
// numbers gamepad1-4 in that order.
template <typename Connected>
PlayerLineup PredictLineup(const std::array<std::string, 4>& players, Connected connected, int gamepads)
{
    const auto plan = platform::PlanStartPlayers(players, connected, gamepads);
    PlayerLineup lineup;
    lineup.missing = plan.waiting;
    lineup.player = plan.channel;
    lineup.keyboard_stands_in = plan.keyboard_stands_in;
    return lineup;
}

// The controller's name: "GameCube controller (port 1)", "Gamepad 2",
// "Wii Remote".
inline std::string ShortDeviceName(const std::string& device)
{
    const int slot = GamepadSlotOf(device);
    if (slot < 0) return texts::T("settings.controls.remote.wii_remote");
    const std::string number = std::to_string(GamepadSlotNumber(std::size_t(slot)));
    return IsGameCubeSlot(std::size_t(slot)) ? texts::T("menus.controls.gamecube", {{"number", number}})
                                             : texts::T("menus.controls.gamepad", {{"number", number}});
}

// A line for each controller that is not connected ("Player 2's Wii Remote
// is not connected. It joins as player 2 when it connects.") and, while none
// is there, who plays until then. Empty while every controller is there.
inline std::string MissingControllersNote(const std::array<std::string, 4>& players, const PlayerLineup& lineup)
{
    std::string note;
    for (std::size_t n = 0; n < 4; ++n)
        if (lineup.missing[n])
            note += (note.empty() ? "" : "\n")
                + texts::T("launcher.play.controllers.joins_as",
                           {{"player", std::to_string(n + 1)},
                            {"controller", ShortDeviceName(players[n])},
                            {"joins", std::to_string(lineup.player[n] + 1)}});
    if (!note.empty() && lineup.keyboard_stands_in)
        note += std::string("\n") + texts::T("launcher.play.controllers.keyboard_until_then");
    return note;
}

// The same in a few words, for the Play page: what is not connected ("Wii
// Remote not connected"; "Player 2's Wii Remote not connected" when more than
// one player is set; "2 controllers not connected") and what happens
// ("keyboard & mouse plays until then", "joins when it connects"). Empty
// while every controller is there.
struct ControllersBrief
{
    std::string missing;
    std::string instead;
};

inline ControllersBrief MissingControllersBrief(const std::array<std::string, 4>& players, const PlayerLineup& lineup)
{
    std::size_t set = 0, count = 0, first = 0;
    for (std::size_t n = 0; n < 4; ++n)
    {
        set += players[n] != "off";
        if (lineup.missing[n] && count++ == 0) first = n;
    }
    if (count == 0) return {};
    ControllersBrief brief;
    if (count > 1) brief.missing = texts::Count("launcher.play.controllers.missing", (long long)count);
    else if (set > 1)
        brief.missing = texts::T("launcher.play.controllers.players_missing",
                                 {{"player", std::to_string(first + 1)}, {"controller", ShortDeviceName(players[first])}});
    else brief.missing = texts::T("launcher.play.controllers.one_missing", {{"controller", ShortDeviceName(players[first])}});
    brief.instead = lineup.keyboard_stands_in ? texts::T("launcher.play.controllers.keyboard_plays")
                                              : texts::Count("launcher.play.controllers.joins", (long long)count);
    return brief;
}
} // namespace mscharged::launcher
