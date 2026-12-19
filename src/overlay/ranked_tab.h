#pragma once

#include "platform/profile_service.h"

#include <cstdint>
#include <optional>
#include <string>

// The menus' RANKED and LEADERBOARD pages (src/ui/rui_pages.cpp): the game's
// online RANKED, as its online menu has it, from anywhere in its menus. Play RANKED sends the game
// by itself into a RANKED search against anybody (the host's
// charged_start_ranked); beside it the player's own place and the season's
// and today's leaders, as the game's LEADERBOARD menu shows them.
namespace mscharged::overlay
{
struct RankedModel
{
    // Play RANKED starts now; else `blocked` says why (under the button).
    bool can_play = false;
    std::string blocked;
    // The game is on its way to RANKED (Stop stops it), and waits for the
    // player to go back to the main menu or the online menu.
    bool going = false, waiting = false;
    // The server's official rules RANKED plays by (their rule set's name,
    // ticked on Play RANKED, and what they are); empty: the game's own.
    std::string official, official_rules;
    // The leaderboards: none without a player profile, still to come, or
    // none on this server (before 1.2.1).
    bool signed_out = false, loading = false, missing = false;
    std::optional<platform::Leaderboard> boards;
    // The seconds until mariostrikers.gg's season (the boards' ladder) ends;
    // none between two seasons.
    std::optional<std::int64_t> season_left;
};

struct RankedActions
{
    bool play = false; // Play RANKED
    bool stop = false; // the way to RANKED stops

    bool Any() const { return play || stop; }
};

} // namespace mscharged::overlay
