// The match the RANKED queue found, until its kickoff (tweak patches 0150 and
// 0151).
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The match of the RANKED queue belongs to the isolated original game module
#endif
#include "platform/queue_match.h"

#include "platform/connection_check.h"
#include "platform/draft_rows.h"
#include "platform/menu_snapshot.h"

#include "mscharged_competitive.h"

#include <chrono>
#include <cstdio>

static_assert(int(MSCHARGED_QUEUE_DECLINED) == CHARGED_QUEUE_DECLINED
              && int(MSCHARGED_QUEUE_OPPONENT_DECLINED) == CHARGED_QUEUE_OPPONENT_DECLINED
              && int(MSCHARGED_QUEUE_UNANSWERED) == CHARGED_QUEUE_UNANSWERED
              && int(MSCHARGED_QUEUE_OPPONENT_UNANSWERED) == CHARGED_QUEUE_OPPONENT_UNANSWERED
              && int(MSCHARGED_QUEUE_LOST) == CHARGED_QUEUE_LOST);

namespace {
bool sOn;
unsigned sOpponent;
bool sAsks; // the screen asks the player, whatever the connection
bool sOver; // this match fell through already
unsigned sFailures;
int sFailure;

// The connection's check: since the first update of the screen that is up.
using Clock = std::chrono::steady_clock;
using mscharged::queue_match::Connection;
Connection sConnection = Connection::None;
bool sScreen; // the screen's first update came
Clock::time_point sScreenSince;
mscharged::connection_check::Check sCheck;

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

bool FellThrough() { return sOn && sOver; }
unsigned Failures() { return sFailures; }
int Failure() { return sFailure; }

bool AnswersPopup(bool lost)
{
    if (!sOn || (sOver && sFailure == CHARGED_QUEUE_UNANSWERED)) return false;
    if (lost) Over(CHARGED_QUEUE_LOST);
    return true;
}

Connection ConnectionState() { return sOn ? sConnection : Connection::None; }

bool ConnectionUnseen()
{
    return sOn && sConnection != Connection::Asked && mscharged::platform::DraftStandsIn();
}

void ConnectionGone()
{
    sScreen = false;
    // (Accepted, the draft comes next.)
    if (sConnection != Connection::Accepted) sConnection = Connection::None;
}

} // namespace mscharged::queue_match

extern "C" __attribute__((visibility("default"))) void charged_configure_queue_match(bool on, unsigned opponent,
                                                                                     bool asks)
{
    if (on != sOn)
    {
        sOver = sScreen = false;
        sConnection = Connection::None;
    }
    sOn = on;
    sOpponent = on ? opponent : 0;
    sAsks = on && asks;
    // (The search's rows, which stay for the connection's check.)
    if (!on) mscharged::platform::DropKeptDraftRows();
}

extern "C" bool mscharged_competitive_queue_connection_unseen(void)
{
    return mscharged::queue_match::ConnectionUnseen();
}

extern "C" int mscharged_competitive_queue_connection(unsigned int first, unsigned int second)
{
    namespace check = mscharged::connection_check;
    if (!sOn) return MSCHARGED_QUEUE_CONNECTION_ASKS;
    const auto now = Clock::now();
    if (!sScreen)
    {
        sScreen = true;
        sScreenSince = now;
        sCheck = check::Check{};
        sConnection = sAsks ? Connection::Asked : Connection::Checking;
        if (sAsks) std::fprintf(stderr, "Ranked queue: the player didn't take this match, the screen asks them\n");
    }
    if (sConnection != Connection::Checking) return MSCHARGED_QUEUE_CONNECTION_ASKS;
    const bool unseen = mscharged::queue_match::ConnectionUnseen();
    const auto trip = mscharged::connection_ping::RoundTrip();
    const bool opponent = first == sOpponent || second == sOpponent;
    const auto who = !sOpponent ? check::Who::Unknown : opponent ? check::Who::Opponent : check::Who::Other;
    switch (sCheck.Step(trip.has_value(), trip.value_or(0), who,
                        std::chrono::duration<double>(now - sScreenSince).count()))
    {
    case check::Do::Accept:
        sConnection = Connection::Accepted;
        std::fprintf(stderr, "Ranked queue: the connection is good, accepted for the player\n");
        return MSCHARGED_QUEUE_CONNECTION_GOOD;
    case check::Do::Ask:
        sConnection = Connection::Asked;
        if (who == check::Who::Other)
            std::fprintf(stderr, "Ranked queue: another game than the opponent's, the player is asked\n");
        else if (who == check::Who::Unknown)
            std::fprintf(stderr, "Ranked queue: no word on who the opponent is, the player is asked\n");
        else if (!trip)
            std::fprintf(stderr, "Ranked queue: no round trip measured, the player is asked\n");
        else
            std::fprintf(stderr, "Ranked queue: the connection is poor (%u ms), the player is asked\n", *trip);
        return unseen ? MSCHARGED_QUEUE_CONNECTION_POOR : MSCHARGED_QUEUE_CONNECTION_ASKS;
    default:
        // Without Recharged's page in its place the screen shows, and asks:
        // a good round trip still answers it.
        return unseen ? MSCHARGED_QUEUE_CONNECTION_CHECKING : MSCHARGED_QUEUE_CONNECTION_ASKS;
    }
}

extern "C" bool mscharged_competitive_queue_match_over(int why, unsigned int first, unsigned int second)
{
    // Somebody else met on the way: the search goes on for the opponent.
    if (!sOn || (sOpponent && first != sOpponent && second != sOpponent)) return false;
    mscharged::queue_match::Over(why);
    return true;
}
