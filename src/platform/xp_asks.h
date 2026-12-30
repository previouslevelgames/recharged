#pragma once

#include "platform/profile_service.h"

#include <chrono>
#include <cstdint>
#include <optional>

namespace mscharged::platform
{
// When the game asks its server for the player's XP, and what it knows of it
// (CompetitiveHost asks, under its own lock; nothing here waits). It is asked
// for while a page shows it, once as a RANKED match begins and after it until
// the server knows what it gave: both games' reports and mariostrikers.gg's
// answer take seconds, minutes at worst.
class XpAsks
{
public:
    using Clock = std::chrono::steady_clock;

    // What there is to show.
    struct Known
    {
        std::optional<MarioStrikersXp> xp; // none: nothing about XP
        // The last RANKED match (its number on the server, 0 none): what it
        // gave, and the XP before it; or that this is still to come, `xp`
        // being the one before it until then.
        std::int64_t match = 0;
        std::optional<MarioStrikersMatchXp> gained;
        std::optional<MarioStrikersXp> before;

        bool operator==(const Known&) const = default;
    };

    // A page with the player's XP shows it (each frame): what there is. The
    // match's result counts as seen.
    Known Show(Clock::time_point now);
    // The RANKED match `match` is over.
    void Ended(std::int64_t match, Clock::time_point now);
    // Another match begins: what the last one gave is gone, once it was seen.
    // A RANKED one: the XP before it is asked for, where no page did.
    void Began(bool ranked);
    // What a match gave that no page showed yet, once, for a card: only a
    // match that gave XP.
    std::optional<Known> TakeNews(Clock::time_point now);

    // When the next ask is due (max: none is).
    Clock::time_point Due(Clock::time_point now) const;
    // The ask that is due: the match it is about, 0 for none. Its answer or
    // failure (an HTTP status, 0 for no answer) follows.
    std::optional<std::int64_t> Take(Clock::time_point now);
    void Answered(std::int64_t match, const MarioStrikersXpAnswer& answer, Clock::time_point now);
    void Failed(long status, Clock::time_point now);

private:
    // The match's next ask, or none any more: too many went.
    void Again(Clock::time_point now);
    bool Shown(Clock::time_point now) const;

    std::optional<Clock::time_point> shown_; // the last Show
    Clock::time_point next_{};               // a page's next ask, not before
    bool unasked_ = false;                   // a server without XP
    bool before_ = false;                    // a RANKED match began, its XP before is not known
    Known known_;
    bool waiting_ = false; // for what known_.match gave
    int asks_ = 0;         // about it
    Clock::time_point next_match_{};
    bool news_ = false; // what it gave was not shown yet
};
} // namespace mscharged::platform
