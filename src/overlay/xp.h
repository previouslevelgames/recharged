#pragma once

#include "platform/profile_service.h"

#include <string>

// The player's XP on mariostrikers.gg in the words of the launcher and the
// game: only ever their own.
namespace mscharged::overlay
{
// How far their level is: "150/350 XP", "MAX" at the highest.
std::string XpCount(const platform::MarioStrikersXp& xp);
// The part of the level that is done, 0 to 1 (all of it at the highest).
float XpFill(const platform::MarioStrikersXp& xp);
// What their next RANKED matches of the day give more: the day's bonus,
// double XP; empty for neither.
std::string XpHint(const platform::MarioStrikersXp& xp);
// What a RANKED match gave: its parts ("Match 30  ·  Goals 100"), that they
// are still to come, or why there are none; empty for nothing to say.
std::string XpOfMatch(const platform::MarioStrikersMatchXp& match);
// `after` as a bar that fills from `before` on shows it, `part` (0 to 1) of
// the way there: level by level.
platform::MarioStrikersXp XpBetween(const platform::MarioStrikersXp& before, const platform::MarioStrikersXp& after,
                                    float part);
} // namespace mscharged::overlay
