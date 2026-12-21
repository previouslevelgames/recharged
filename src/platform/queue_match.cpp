// The match the RANKED queue found, until its kickoff (tweak patch 0145).
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The RANKED queue's match belongs to the isolated original game module
#endif
#include "platform/queue_match.h"

#include "platform/menu_snapshot.h"

#include "mscharged_competitive.h"

#include <cstdio>

static_assert(int(MSCHARGED_QUEUE_DECLINED) == CHARGED_QUEUE_DECLINED
              && int(MSCHARGED_QUEUE_OPPONENT_DECLINED) == CHARGED_QUEUE_OPPONENT_DECLINED
              && int(MSCHARGED_QUEUE_UNANSWERED) == CHARGED_QUEUE_UNANSWERED
              && int(MSCHARGED_QUEUE_OPPONENT_UNANSWERED) == CHARGED_QUEUE_OPPONENT_UNANSWERED
              && int(MSCHARGED_QUEUE_LOST) == CHARGED_QUEUE_LOST);

namespace {
bool sOn;
unsigned sOpponent;
bool sOver; // this match fell through already
unsigned sFailures;
int sFailure;

const char* Words(int why)
{
    switch (why)
    {
    case CHARGED_QUEUE_DECLINED: return "this player turned the connection down";
    case CHARGED_QUEUE_OPPONENT_DECLINED: return "the opponent turned the connection down";
    case CHARGED_QUEUE_UNANSWERED: return "this player didn't answer in time";
    case CHARGED_QUEUE_OPPONENT_UNANSWERED: return "the opponent didn't answer in time";
    default: return "no connection";
    }
}
} // namespace

namespace mscharged::queue_match {

bool On() { return sOn; }

void Over(int why)
{
    if (!sOn || sOver) return;
    sOver = true;
    sFailure = why;
    ++sFailures;
    std::fprintf(stderr, "Ranked queue: the match fell through: %s\n", Words(why));
    // Back in the online menu, the game goes on to the main menu.
    ChargedCompetitiveLeaveOnline("the RANKED queue's match fell through");
}

unsigned Failures() { return sFailures; }
int Failure() { return sFailure; }

bool AnswersPopup(bool lost)
{
    if (!sOn || (sOver && sFailure == CHARGED_QUEUE_UNANSWERED)) return false;
    if (lost) Over(CHARGED_QUEUE_LOST);
    return true;
}

} // namespace mscharged::queue_match

extern "C" __attribute__((visibility("default"))) void charged_configure_queue_match(bool on, unsigned opponent)
{
    if (on != sOn) sOver = false;
    sOn = on;
    sOpponent = on ? opponent : 0;
}

extern "C" bool mscharged_competitive_queue_match_over(int why, unsigned int first, unsigned int second)
{
    // Somebody else met on the way: the search goes on for the opponent.
    if (!sOn || (sOpponent && first != sOpponent && second != sOpponent)) return false;
    mscharged::queue_match::Over(why);
    return true;
}
