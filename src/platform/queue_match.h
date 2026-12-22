#pragma once

// The match the RANKED queue found, from the way to RANKED up to its kickoff
// (tweak patches 0145 and 0146). Nobody is asked before the games go there: the
// game accepts the queue's offer for the player, and the connection's screen in
// RANKED asks them. Who took the match with TAKE IT said yes with that, so for
// them the screen asks only on a poor connection. When it falls through after
// both games accepted the offer, nobody is left on the search: the game goes
// back to the main menu by itself, and the host, told why
// (charged_netplay_snapshot), asks the player whether they stay in the queue.

// Why it fell through, as this game saw it (the hook's enum
// MschargedQueueMatchEnd has the same numbers).
enum ChargedQueueFailure
{
    CHARGED_QUEUE_NO_FAILURE = 0,
    CHARGED_QUEUE_DECLINED = 1,            // this player turned the connection down
    CHARGED_QUEUE_OPPONENT_DECLINED = 2,   // the opponent did
    CHARGED_QUEUE_UNANSWERED = 3,          // this player didn't answer there in time
    CHARGED_QUEUE_OPPONENT_UNANSWERED = 4, // the opponent didn't
    CHARGED_QUEUE_LOST = 5,                // the connection was lost, or an online error came
};

#ifdef __cplusplus
extern "C" {
#endif
// Host entry, between frames: the game is on its way to RANKED for the queue's
// offer (`on`), or no longer: its match began, or it fell through and the game
// is back. `opponent`: the WFC profile of the opponent's game, 0 until known.
// `asks`: the player didn't take the match with TAKE IT, so the connection's
// screen asks them whatever the connection.
typedef void (*ChargedConfigureQueueMatchFunction)(bool on, unsigned opponent, bool asks);
#ifdef __cplusplus
}

namespace mscharged::queue_match {

// The game is on its way to the queue's match.
bool On();
// It fell through; the first word on a match counts. Outside one: nothing.
void Over(int why);
// It did: the game is only on its way out of RANKED.
bool FellThrough();
// How often one fell through since the game's start, and why the last did.
unsigned Failures();
int Failure();
// The game's popup says that the connection was lost or turned down: the host
// asks the player with its own question, so the popup answers itself. `lost`:
// no screen says why after it, the connection was lost. Not outside the
// queue's match, nor for the player who didn't answer in time: their popup
// waits for them.
bool AnswersPopup(bool lost);

// Its connection (tweak patch 0146, connection_check.h), from the time the two
// games are connected up to the draft.
enum class Connection
{
    None,     // not connected yet
    Checking, // good or poor? The game's screen for it stays undrawn
    Accepted, // good: accepted for the player
    Asked,    // poor, or the player didn't take the match: the game's screen asks them
};
Connection ConnectionState();
// The game's screen for the connection runs undrawn, or stays so until the
// draft: Recharged's DOMINATION DRAFT shows in its place.
bool ConnectionUnseen();
// The screen is gone.
void ConnectionGone();

} // namespace mscharged::queue_match
#endif
