#pragma once

#include "bootstrap/texts.h"
#include "launcher/live_games.h"

#include <string>

// A live game's lines, the same on the launcher's Live page and the game's
// WATCH LIVE.
namespace mscharged::launcher
{
// A tournament set's round as the game's tournament pages name it
// (runtime::RoundName).
inline std::string LiveRoundName(const LiveGame& game)
{
    using texts::T;
    const bool single = game.format != "double";
    const std::string number = std::to_string(game.round);
    const bool last = game.round == game.last_round;
    if (game.side == "ash")
        return last ? std::string(T("menus.tournament.server.ash_final"))
                    : T("menus.tournament.server.ash_round", {{"round", number}});
    if (game.side == "grand_final") return T("menus.tournament.server.grand_final");
    if (game.side == "grand_final_reset") return T("menus.tournament.server.grand_final_reset");
    if (game.side == "losers")
        return last ? std::string(T("menus.tournament.server.losers_final"))
                    : T("menus.tournament.server.losers_round", {{"round", number}});
    if (last) return single ? T("menus.tournament.server.final") : T("menus.tournament.server.winners_final");
    return single ? T("menus.tournament.server.round", {{"round", number}})
                  : T("menus.tournament.server.winners_round", {{"round", number}});
}

// What a game is: RANKED, a friendly or its tournament and round, and the series.
inline std::string LiveKind(const LiveGame& game)
{
    const std::string best_of = texts::T("settings.live.best_of", {{"count", std::to_string(game.best_of)}});
    if (!game.tournament)
        return std::string(texts::T(game.friendly ? "settings.live.friendly" : "settings.live.ranked"))
            + "  \xC2\xB7  " + best_of;
    std::string kind = game.tournament_name.empty() ? std::string(texts::T("settings.live.tournament"))
                                                    : game.tournament_name;
    if (game.round > 0) kind += "  \xC2\xB7  " + LiveRoundName(game);
    return kind + "  \xC2\xB7  " + best_of;
}

// How many watch a game, and its seats.
inline std::string LiveWatching(const LiveGame& game)
{
    if (game.full) return texts::T("settings.live.full");
    if (game.seats)
        return texts::T("settings.live.watching_seats",
                        {{"count", std::to_string(game.watching)}, {"seats", std::to_string(*game.seats)}});
    return texts::Count("settings.live.watching", int(game.watching));
}

// The score: of the game being played, or of the series between two games;
// and the line under it.
inline std::string LiveScore(const LiveGame& game)
{
    return game.playing ? std::to_string(game.goals_home) + "  \xE2\x80\x93  " + std::to_string(game.goals_away)
                        : std::to_string(game.won_home) + "  \xE2\x80\x93  " + std::to_string(game.won_away);
}

inline std::string LiveSeries(const LiveGame& game)
{
    if (game.coming) return texts::T("settings.live.coming");
    if (!game.playing) return texts::T("settings.live.between_games");
    if (game.best_of <= 1) return texts::T("settings.live.one_game");
    return texts::T("settings.live.game_series", {{"number", std::to_string(game.game)},
                                                  {"home", std::to_string(game.won_home)},
                                                  {"away", std::to_string(game.won_away)}});
}
} // namespace mscharged::launcher
