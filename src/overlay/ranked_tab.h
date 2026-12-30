#pragma once

#include "platform/profile_service.h"
#include "platform/xp_asks.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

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
    // The player waits in the RANKED queue (servers from 1.3.43; Play
    // RANKED joins it): how it stands ("Searching · 2:15"), LEAVE THE QUEUE
    // under it.
    bool queued = false;
    std::string queue_status;
    // Someone wants to play RANKED whom the player could play now ("Someone
    // wants to play RANKED · waiting 1:05"), TAKE IT under it; empty: nobody.
    std::string take;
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
    // The Ranked Rush to show: one to come or running (none otherwise), the
    // seconds to its start or its end, and the player's row of its standings
    // (none before their first result in it).
    struct Rush
    {
        std::string name;
        bool running = false;
        std::int64_t left = 0;
        std::optional<platform::RushRow> me;
        int players = 0;
    };
    std::optional<Rush> rush;
    // The Rushes the LEADERBOARD lists beside RANKED's own (each from its
    // start to a day past its end, or past when its standings were
    // published): the seconds to the end of one running.
    struct BoardRush
    {
        std::int64_t id = 0;
        std::string name, stage; // running, settling or finished
        std::int64_t left = 0;
        bool published = true; // its standings (platform::RankedRush)
    };
    std::vector<BoardRush> board_rushes;
    // The standings of the one it shows (none until they came).
    std::optional<platform::RankedRush> rush_standings;
    // The player's stadium preferences (none: still to come), or a server
    // without them (before 1.3.47).
    std::optional<platform::StadiumPreferences> stadiums;
    bool stadiums_missing = false;
    // The player's XP on mariostrikers.gg, theirs alone, and what their last
    // RANKED match gave (without XP: nothing about it shows).
    platform::XpAsks::Known xp;
};

struct RankedActions
{
    bool play = false; // Play RANKED
    bool stop = false; // the way to RANKED stops
    std::optional<platform::StadiumPreferences> stadiums; // chosen anew, all of them
    bool leave_queue = false; // LEAVE THE QUEUE
    bool take = false; // TAKE IT

    bool Any() const { return play || stop || stadiums || leave_queue || take; }
};

} // namespace mscharged::overlay
