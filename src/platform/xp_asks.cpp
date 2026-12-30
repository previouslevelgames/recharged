#include "platform/xp_asks.h"

#include <algorithm>
#include <utility>

namespace mscharged::platform
{
using namespace std::chrono_literals;

namespace
{
// A page asks again after this, also after a failure (the server asks the
// site less often than that).
constexpr auto kEvery = 60s;
// Without XP (switched off for the player, no profile on the site) nothing
// asks for this long, but a RANKED match does.
constexpr auto kNoneFor = 1h;
// A page shows it while it said so within this.
constexpr auto kShownFor = 2s;
// What a match gave: asked for shortly after its end, then often, then less;
// the server gives up on an opponent's report after five minutes.
constexpr auto kMatchFirst = 2s, kMatchSoon = 3s, kMatchLater = 10s;
constexpr int kSoonAsks = 10, kLaterAsks = kSoonAsks + 10, kMatchAsks = kLaterAsks + 8;

// The XP before a match: what `after` has less what it gave. Where it brought a
// new level, how far the one before was is what the game knew (`known`); without
// that, the new level's start.
MarioStrikersXp Before(const MarioStrikersXp& after, const MarioStrikersMatchXp& gained,
                       const std::optional<MarioStrikersXp>& known)
{
    if (gained.LevelUp() && known && known->level == gained.level_before) return *known;
    MarioStrikersXp before = after;
    before.in_level = gained.LevelUp() ? 0 : std::max<std::int64_t>(0, after.in_level - gained.gained);
    return before;
}
} // namespace

bool XpAsks::Shown(Clock::time_point now) const
{
    return shown_ && now - *shown_ <= kShownFor;
}

XpAsks::Known XpAsks::Show(Clock::time_point now)
{
    shown_ = now;
    news_ = false;
    return known_;
}

void XpAsks::Ended(std::int64_t match, Clock::time_point now)
{
    if (match <= 0 || match == known_.match || unasked_) return;
    known_.match = match;
    known_.gained.reset();
    known_.before.reset();
    news_ = before_ = false;
    waiting_ = true;
    asks_ = 0;
    next_match_ = now + kMatchFirst;
}

void XpAsks::Began(bool ranked)
{
    before_ = ranked && !known_.xp;
    if (waiting_ || news_) return;
    known_.gained.reset();
    known_.before.reset();
}

std::optional<XpAsks::Known> XpAsks::TakeNews(Clock::time_point now)
{
    if (!news_ || Shown(now)) return std::nullopt;
    news_ = false;
    return known_;
}

XpAsks::Clock::time_point XpAsks::Due(Clock::time_point now) const
{
    auto due = Clock::time_point::max();
    if (unasked_) return due;
    if (waiting_) due = next_match_;
    if (Shown(now) || before_) due = std::min(due, next_);
    return due;
}

std::optional<std::int64_t> XpAsks::Take(Clock::time_point now)
{
    if (Due(now) > now) return std::nullopt;
    next_ = now + kEvery;
    if (!waiting_) return 0;
    // A page's ask is about the match as well: the XP never shows more than
    // what the match is known to have given.
    next_match_ = now + kEvery;
    ++asks_;
    return known_.match;
}

void XpAsks::Again(Clock::time_point now)
{
    if (asks_ >= kMatchAsks)
    {
        waiting_ = false;
        known_.gained.reset();
        return;
    }
    next_match_ = now + (asks_ < kSoonAsks ? kMatchSoon : asks_ < kLaterAsks ? kMatchLater : kEvery);
}

void XpAsks::Answered(std::int64_t match, const MarioStrikersXpAnswer& answer, Clock::time_point now)
{
    next_ = now + (answer.xp ? std::chrono::seconds(kEvery) : std::chrono::seconds(kNoneFor));
    before_ = false;
    if (waiting_ && match == known_.match)
    {
        // (Also while the server knows of no XP: the match's may be the first.)
        if (answer.match && answer.match->Pending())
        {
            known_.gained = answer.match;
            Again(now);
        }
        else
        {
            waiting_ = false;
            known_.gained.reset();
            if (answer.xp && answer.match)
            {
                known_.gained = answer.match;
                known_.before = Before(*answer.xp, *answer.match, known_.xp);
                news_ = answer.match->gained > 0;
            }
        }
    }
    // While that is to come, the XP stays the one before the match: the site may
    // have counted it already, and a page would show it without a word.
    const bool to_come = waiting_ && match == known_.match;
    if (!to_come || !known_.xp || !answer.xp) known_.xp = answer.xp;
    if (!known_.xp)
    {
        known_.gained.reset();
        known_.before.reset();
    }
}

void XpAsks::Failed(long status, Clock::time_point now)
{
    // A server before 1.3.50 has none: not asked again.
    if (status == 404 || status == 405)
    {
        unasked_ = true;
        waiting_ = news_ = before_ = false;
        known_ = {};
        return;
    }
    if (waiting_) Again(now);
}
} // namespace mscharged::platform
