#pragma once

#include "platform/start_players.h"
#include "platform/wiimote_ids.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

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

// players: controls.player1-4. remote_connected(id): whether that Wii Remote
// answers (true while nobody has checked yet). gamepads: standard gamepads
// connected, which the game numbers gamepad1-4 in that order.
template <typename RemoteConnected>
PlayerLineup PredictLineup(const std::array<std::string, 4>& players, RemoteConnected remote_connected, int gamepads)
{
    const auto plan = platform::PlanStartPlayers(players, remote_connected, gamepads);
    PlayerLineup lineup;
    lineup.missing = plan.waiting;
    lineup.player = plan.channel;
    lineup.keyboard_stands_in = plan.keyboard_stands_in;
    return lineup;
}

// Every controller but keyboard & mouse missing: the longest note there can be.
inline PlayerLineup WorstLineup(const std::array<std::string, 4>& players)
{
    return PredictLineup(players, [](const std::string&) { return false; }, 0);
}

// Who plays as keyboard & mouse: on iOS the touch controls.
inline std::string StandInName()
{
#if defined(MSCHARGED_PLATFORM_IOS)
    return "the touch controls";
#else
    return "keyboard & mouse";
#endif
}

inline std::string ShortDeviceName(const std::string& device)
{
#if defined(MSCHARGED_PLATFORM_IOS)
    if (device == "keyboard") return "touch screen";
#endif
    if (device == "keyboard") return "keyboard & mouse";
    if (device.compare(0, 7, "gamepad") == 0) return "gamepad " + device.substr(7);
    return "Wii Remote";
}

// "a", "a and b", "a, b and c".
inline std::string JoinList(const std::vector<std::string>& items)
{
    std::string text;
    for (std::size_t i = 0; i < items.size(); ++i)
        text += (i == 0 ? "" : i + 1 == items.size() ? " and " : ", ") + items[i];
    return text;
}

// "Player 2's Wii Remote is not connected. It joins as player 2 when it
// connects.", or, while no controller is there, "... It joins when it
// connects; until then keyboard & mouse play as player 1." Empty while every
// controller is there.
inline std::string MissingControllersNote(const std::array<std::string, 4>& players, const PlayerLineup& lineup)
{
    std::vector<std::string> missing, joins;
    for (std::size_t n = 0; n < 4; ++n)
        if (lineup.missing[n])
        {
            missing.push_back("player " + std::to_string(n + 1) + "'s " + ShortDeviceName(players[n]));
            joins.push_back(std::to_string(lineup.player[n] + 1));
        }
    if (missing.empty()) return {};
    const bool one = missing.size() == 1;
    std::string note = JoinList(missing);
    note[0] = 'P';
    note += one ? " is not connected. " : " are not connected. ";
    if (lineup.keyboard_stands_in)
        return note + (one ? "It joins when it connects" : "They join when they connect")
            + "; until then " + StandInName() + " play as player 1.";
    return note + (one ? "It joins as player " : "They join as players ") + JoinList(joins) + " when "
        + (one ? "it connects." : "they connect.");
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
    if (count > 1) brief.missing = std::to_string(count) + " controllers not connected";
    else
    {
        brief.missing = (set > 1 ? "player " + std::to_string(first + 1) + "'s " : std::string())
            + ShortDeviceName(players[first]) + " not connected";
        if (brief.missing[0] >= 'a' && brief.missing[0] <= 'z') brief.missing[0] = char(brief.missing[0] - 'a' + 'A');
    }
#if defined(MSCHARGED_PLATFORM_IOS)
    const char* stand_in = "the touch controls play until then";
#else
    const char* stand_in = "keyboard & mouse plays until then";
#endif
    brief.instead = lineup.keyboard_stands_in ? stand_in
        : count == 1                          ? "joins when it connects"
                                              : "they join when they connect";
    return brief;
}
} // namespace mscharged::launcher
