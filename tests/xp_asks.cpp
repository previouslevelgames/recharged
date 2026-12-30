// When the game asks for the player's XP and what it knows of it
// (src/platform/xp_asks.h), by a clock of its own.
#include "platform/xp_asks.h"

#include <cstdio>

using namespace mscharged::platform;
using namespace std::chrono_literals;

namespace
{
int checks = 0, failures = 0;
#define CHECK(condition)                                                                                      \
    do                                                                                                        \
    {                                                                                                         \
        ++checks;                                                                                             \
        if (!(condition))                                                                                     \
        {                                                                                                     \
            ++failures;                                                                                       \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
        }                                                                                                     \
    } while (0)

using Clock = XpAsks::Clock;
constexpr auto kNever = Clock::time_point::max();
const Clock::time_point kStart = Clock::time_point{} + 100h;

MarioStrikersXp Level(std::int64_t level, std::int64_t in_level)
{
    return {level, in_level, 350, false, 0};
}

MarioStrikersMatchXp Status(const char* status)
{
    MarioStrikersMatchXp match;
    match.status = status;
    return match;
}

MarioStrikersMatchXp Awarded(std::int64_t gained, std::int64_t before, std::int64_t after)
{
    auto match = Status("awarded");
    match.gained = gained;
    match.level_before = before;
    match.level_after = after;
    return match;
}

// A page asks at once, then once a minute, and nobody asks without one.
void Pages()
{
    XpAsks asks;
    auto now = kStart;
    CHECK(asks.Due(now) == kNever && !asks.Take(now));
    CHECK((asks.Show(now) == XpAsks::Known{}));
    CHECK(asks.Due(now) <= now && asks.Take(now) == 0);
    // Under way: not again.
    CHECK(!asks.Take(now + 1s));
    asks.Answered(0, {Level(14, 150), {}}, now += 1s);
    CHECK(asks.Show(now).xp == Level(14, 150) && !asks.Show(now).gained);
    CHECK(asks.Due(now) == now + 60s);
    // Closed meanwhile: no ask, and none is due.
    CHECK(asks.Due(now += 60s) == kNever && !asks.Take(now));
    asks.Show(now);
    CHECK(asks.Take(now) == 0);
    // A failure keeps what there is, until the next one.
    asks.Failed(503, now);
    CHECK(asks.Show(now).xp == Level(14, 150) && asks.Due(now) == now + 60s);
    // Its answer is newer than what there was.
    now += 60s;
    asks.Show(now);
    CHECK(asks.Take(now) == 0);
    asks.Answered(0, {Level(14, 200), {}}, now);
    CHECK(asks.Show(now).xp == Level(14, 200));
}

// Without XP nothing is shown, and nothing asks for an hour; a RANKED match
// does.
void NoXp()
{
    XpAsks asks;
    auto now = kStart;
    asks.Show(now);
    CHECK(asks.Take(now) == 0);
    asks.Answered(0, {}, now);
    CHECK((asks.Show(now) == XpAsks::Known{}));
    now += 59min;
    asks.Show(now);
    CHECK(!asks.Take(now));
    asks.Ended(7, now);
    CHECK(asks.Due(now) == now + 2s);
    now += 2s;
    CHECK(asks.Take(now) == 7);
    // The server knows of none yet, but it may come with the match.
    asks.Answered(7, {std::nullopt, Status("pending")}, now);
    CHECK(!asks.Show(now).xp && !asks.Show(now).gained && asks.Due(now) == now + 3s);
    now += 3s;
    CHECK(asks.Take(now) == 7);
    asks.Answered(7, {Level(2, 80), Awarded(180, 1, 2)}, now);
    CHECK(asks.Show(now).xp == Level(2, 80) && asks.Show(now).gained == Awarded(180, 1, 2));
    // Switched off for the player again.
    now += 60s;
    asks.Show(now);
    CHECK(asks.Take(now) == 0);
    asks.Answered(0, {}, now);
    CHECK(!asks.Show(now).xp && !asks.Show(now).gained && !asks.Show(now).before);
    // A match that gives none here.
    asks.Ended(8, now);
    now += 2s;
    CHECK(asks.Take(now) == 8);
    asks.Answered(8, {}, now);
    CHECK(asks.Due(now) == now + 1h && !asks.TakeNews(now + 1min));
}

// What a match gave: still to come, then there, with the XP before it.
void Match()
{
    XpAsks asks;
    auto now = kStart;
    asks.Show(now);
    asks.Take(now);
    asks.Answered(0, {Level(14, 150), {}}, now);
    // Nothing is asked during it; its end asks without any page.
    now += 10min;
    asks.Began(true);
    CHECK(asks.Due(now) == kNever);
    asks.Ended(812, now);
    asks.Ended(812, now + 1s); // told again
    CHECK(asks.Due(now) == now + 2s && !asks.Take(now + 1s));
    now += 2s;
    CHECK(asks.Take(now) == 812 && !asks.Take(now + 1s));
    asks.Answered(812, {Level(14, 150), Status("pending")}, now);
    CHECK(!asks.TakeNews(now));
    // A page that opens meanwhile asks at its own time, about the match too.
    now += 1s;
    CHECK(asks.Show(now).gained == Status("pending") && asks.Show(now).match == 812);
    CHECK(!asks.Take(now));
    now += 2s;
    CHECK(asks.Take(now) == 812);
    // The site counted it already, but not what it was: a page shows neither.
    asks.Answered(812, {Level(15, 40), Status("pending")}, now);
    CHECK(asks.Show(now).xp == Level(14, 150) && asks.Show(now).gained == Status("pending"));
    now += 3s;
    CHECK(asks.Take(now) == 812);
    // No answer: again as well.
    asks.Failed(0, now);
    CHECK(asks.Show(now).gained == Status("pending"));
    now += 3s;
    CHECK(asks.Take(now) == 812);
    asks.Answered(812, {Level(15, 40), Awarded(240, 14, 15)}, now);
    const auto known = asks.Show(now);
    CHECK(known.xp == Level(15, 40) && known.gained == Awarded(240, 14, 15) && known.before == Level(14, 150)
          && known.match == 812);
    // Shown on the page: no card. The page then asks each minute.
    CHECK(!asks.TakeNews(now + 1min));
    CHECK(asks.Due(now) == now + 60s);
    now += 60s;
    asks.Show(now);
    CHECK(asks.Take(now) == 0);
    asks.Answered(0, {Level(15, 40), {}}, now);
    CHECK(asks.Show(now).gained == Awarded(240, 14, 15));
    // Until the next match, whatever it is.
    asks.Began(false);
    CHECK(!asks.Show(now).gained && !asks.Show(now).before && asks.Show(now).xp == Level(15, 40));
}

// A RANKED match the player went to without a page that shows the XP: asked
// for as it begins, so that the bar fills from there after it.
void BeforeMatch()
{
    XpAsks asks;
    auto now = kStart;
    asks.Began(false); // another one: nothing
    CHECK(asks.Due(now) == kNever);
    asks.Began(true);
    CHECK(asks.Due(now) <= now && asks.Take(now) == 0 && !asks.Take(now + 1s));
    // No answer: again a minute later.
    asks.Failed(503, now);
    CHECK(asks.Due(now) == now + 60s);
    now += 60s;
    CHECK(asks.Take(now) == 0);
    asks.Answered(0, {Level(14, 300), {}}, now);
    CHECK(asks.Due(now) == kNever);
    asks.Ended(6, now += 3min);
    CHECK(asks.Take(now += 2s) == 6);
    asks.Answered(6, {Level(15, 40), Awarded(90, 14, 15)}, now);
    CHECK(asks.TakeNews(now)->before == Level(14, 300));
    // Known from here on: the next one asks nothing as it begins.
    asks.Began(true);
    CHECK(asks.Due(now) == kNever);

    // Over before its answer: the match's own asks go on.
    XpAsks late;
    late.Began(true);
    late.Ended(7, now);
    CHECK(late.Due(now) == now + 2s);

    // The site has none for this player: not asked again for an hour, and an
    // older server never.
    XpAsks none;
    none.Began(true);
    CHECK(none.Take(now) == 0);
    none.Answered(0, {}, now);
    none.Began(true);
    CHECK(none.Due(now) == now + 1h);
    XpAsks older;
    older.Began(true);
    CHECK(older.Take(now) == 0);
    older.Failed(404, now);
    older.Began(true);
    CHECK(older.Due(now) == kNever);
}

// No page showed what a match gave: a card tells it, once.
void News()
{
    XpAsks asks;
    auto now = kStart;
    asks.Ended(5, now);
    now += 2s;
    CHECK(asks.Take(now) == 5);
    asks.Answered(5, {Level(3, 200), Awarded(130, 3, 3)}, now);
    // A match begins before it was told: it stays.
    asks.Began(false);
    const auto news = asks.TakeNews(now);
    CHECK(news && news->gained == Awarded(130, 3, 3) && news->xp == Level(3, 200) && news->match == 5);
    // The game knew none before it: worked out.
    CHECK(news && news->before == Level(3, 70));
    CHECK(!asks.TakeNews(now));
    // Told: gone with the next match.
    asks.Began(false);
    CHECK(!asks.Show(now).gained);
    now += 1h;

    // A level went by, from an unknown place in it: the new one's start.
    asks.Ended(6, now);
    now += 2s;
    asks.Take(now);
    asks.Answered(6, {Level(9, 10), Awarded(700, 6, 9)}, now);
    CHECK(asks.TakeNews(now)->before == Level(9, 0));

    // A match that gave nothing is no news, but a page says why.
    asks.Ended(7, now);
    now += 2s;
    asks.Take(now);
    auto none = Status("none");
    none.reason = "forfeit";
    none.level_before = none.level_after = 9;
    asks.Answered(7, {Level(9, 10), none}, now);
    CHECK(!asks.TakeNews(now) && asks.Show(now).gained == none);

    // Nor one the site doesn't rate.
    asks.Ended(8, now);
    now += 2s;
    CHECK(asks.Take(now) == 8);
    asks.Answered(8, {Level(9, 10), {}}, now);
    CHECK(!asks.Show(now).gained && asks.Due(now) == now + 60s);

    // The next match's end replaces what is still to come.
    asks.Ended(9, now);
    now += 2s;
    asks.Take(now);
    asks.Answered(9, {Level(9, 10), Status("pending")}, now);
    asks.Ended(10, now);
    CHECK(!asks.Show(now).gained);
    // An answer about the one before says nothing about this one, but it is
    // the XP before it.
    asks.Answered(9, {Level(9, 40), Awarded(30, 9, 9)}, now);
    CHECK(!asks.Show(now).gained && asks.Show(now).xp == Level(9, 40));
    now += 2s;
    CHECK(asks.Take(now) == 10);
    // On the same level that is what the match gave less, whatever was known.
    asks.Answered(10, {Level(9, 200), Awarded(60, 9, 9)}, now);
    CHECK(asks.Show(now).before == Level(9, 140));
}

// An opponent's report that never comes: asked less and less, then no more.
void NeverThere()
{
    XpAsks asks;
    auto now = kStart;
    asks.Ended(3, now);
    int count = 0, said = 0;
    std::optional<MarioStrikersXp> shown;
    while (asks.Due(now) != kNever)
    {
        now = asks.Due(now);
        CHECK(asks.Take(now) == 3);
        ++count;
        asks.Answered(3, {Level(1, count), Status("pending")}, now);
        // (Not Show: that asks for a page.)
        XpAsks page = asks;
        said += page.Show(now).gained.has_value();
        shown = page.Show(now).xp;
        if (count > 100) break;
    }
    // A page says that it is to come all that time, then shows what there is.
    CHECK(count == 28 && said == 27 && shown == Level(1, 28));
    CHECK(now - kStart > 9min && now - kStart < 12min);
    CHECK(!asks.Show(now).gained && !asks.TakeNews(now + 1min));
}

// A server without XP (before 1.3.50): never asked again.
void OldServer()
{
    XpAsks asks;
    auto now = kStart;
    asks.Show(now);
    CHECK(asks.Take(now) == 0);
    asks.Failed(404, now);
    now += 2h;
    CHECK((asks.Show(now) == XpAsks::Known{}));
    asks.Ended(4, now);
    CHECK(asks.Due(now) == kNever && !asks.Take(now + 1h));
}
} // namespace

int main()
{
    Pages();
    NoXp();
    Match();
    BeforeMatch();
    News();
    NeverThere();
    OldServer();
    std::printf("xp asks: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
