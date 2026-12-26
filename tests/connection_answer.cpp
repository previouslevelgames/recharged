// A match needs both players' ACCEPT (issue #249): the texts in the game's
// languages, the counters the host reads, and the answer's message, read from
// a release that sends only the game's own two bytes too. And the match the
// RANKED queue found: for who took it with TAKE IT its good connection is
// accepted unseen, the other player's screen asks them; when it falls through
// there, it leads back to the menus, told once.
#include "Game/NetworkMessages.h"
#include "Game/NetworkMessageSerializer.h"
#include "NL/nlLocalization.h"
#include "mscharged_competitive.h"
#include "platform/connection_answer.h"
#include "platform/connection_ping.h"
#include "platform/draft_rows.h"
#include "platform/queue_match.h"

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>

// What the message's source and header ask of the rest of the game.
nlLocalization* g_pLocalization;
bool IsOnlineRankedMatch() { return true; }
void NetworkMessage::operator delete(void* pointer) { std::free(pointer); }

extern "C" void charged_configure_queue_match(bool on, unsigned opponent, bool asks);
unsigned leaves = 0;
void ChargedCompetitiveLeaveOnline(const char*) { ++leaves; }

// The connection as the transport measured it, and Recharged's draft page.
std::optional<unsigned> roundTrip;
std::optional<unsigned> mscharged::connection_ping::RoundTrip() { return roundTrip; }
bool standsIn = true;
bool mscharged::platform::DraftStandsIn() { return standsIn; }
unsigned dropped = 0;
void mscharged::platform::DropKeptDraftRows() { ++dropped; }

namespace
{
unsigned checks = 0, failures = 0;
void Check(bool value, const char* what)
{
    ++checks;
    if (!value)
    {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

std::u16string Text(const unsigned short* text)
{
    std::u16string out;
    while (text && *text) out += char16_t(*text++);
    return out;
}
} // namespace

int main()
{
    namespace answer = mscharged::connection_answer;

    Check(Text(mscharged_competitive_accept_countdown()) == u"{0} SECONDS LEFT TO ACCEPT",
          "The countdown isn't the time left to accept");
    nlLocalization localization{};
    g_pLocalization = &localization;
    for (int language = 0; language < nlLocalization::LangEnd; ++language)
    {
        localization.m_CurrentLanguage = nlLocalization::nlLanguage(language);
        const std::u16string countdown = Text(mscharged_competitive_accept_countdown());
        Check(countdown.find(u"{0}") != countdown.npos && countdown.find(u'{') == countdown.rfind(u'{'),
              "A countdown without its seconds, or with something else to fill in");
        Check(!mscharged_competitive_take_unanswered_message(), "The popup speaks of a search that goes on");
        mscharged_competitive_unanswered(true);
        Check(!Text(mscharged_competitive_take_unanswered_message()).empty(), "The popup doesn't say the search is over");
        Check(!mscharged_competitive_take_unanswered_message(), "The popup says it twice");
    }
    localization.m_CurrentLanguage = nlLocalization::LangGerman;
    Check(Text(mscharged_competitive_accept_countdown()) == u"NOCH {0} SEK. ZUM ANNEHMEN",
          "The countdown isn't in the game's language");
    g_pLocalization = nullptr;

    // Asked once a question, however often the screen says so.
    Check(answer::Questions() == 0 && answer::SearchesOn() == 0, "Counted before any question");
    mscharged_competitive_question(true);
    mscharged_competitive_question(true);
    Check(answer::Questions() == 1, "One question isn't counted once");
    mscharged_competitive_question(false);
    mscharged_competitive_question(false);
    mscharged_competitive_question(true);
    Check(answer::Questions() == 2, "The next question isn't counted");
    mscharged_competitive_unanswered(false);
    Check(answer::SearchesOn() == 1 && !mscharged_competitive_take_unanswered_message(),
          "The other player's missing answer isn't told as such");

    // The message: the game's two bytes, then why.
    unsigned char bytes[8] = {};
    NetMessageConnectionDecision sent;
    sent.mAccepted = false;
    sent.mMachineIndex = 1;
    sent.mTimedOut = true;
    NetworkMessageSerializer writer(NETWORK_SERIALIZE_WRITE, bytes, sizeof bytes);
    sent.Serialize(&writer);
    Check(writer.GetLength() == 3 && bytes[0] == 0 && bytes[1] == 1 && bytes[2] == 1, "The message's bytes changed");
    NetMessageConnectionDecision received;
    received.mTimedOut = 0;
    NetworkMessageSerializer reader(NETWORK_SERIALIZE_READ, bytes, 3);
    received.Serialize(&reader);
    Check(!received.mAccepted && received.mMachineIndex == 1 && received.mTimedOut == 1, "The message isn't read back");
    received.mTimedOut = 1;
    NetworkMessageSerializer older(NETWORK_SERIALIZE_READ, bytes, 2);
    received.Serialize(&older);
    Check(!received.mAccepted && received.mMachineIndex == 1 && received.mTimedOut == 0 && older.GetLength() == 2,
          "An older release's message is read past its end");

    // The queue's match: outside one the screen keeps its own ways.
    namespace queue = mscharged::queue_match;
    Check(!mscharged_competitive_queue_match_over(MSCHARGED_QUEUE_DECLINED, 11, 22) && !queue::AnswersPopup(true)
              && queue::Failures() == 0 && leaves == 0,
          "A match the queue didn't find is told as the queue's");
    // The opponent's profile isn't known yet: whoever is there is the one.
    charged_configure_queue_match(true, 0, false);
    Check(!queue::FellThrough(), "The queue's match fell through before it began");
    Check(queue::On() && mscharged_competitive_queue_match_over(MSCHARGED_QUEUE_OPPONENT_DECLINED, 11, 22)
              && queue::Failures() == 1 && queue::Failure() == CHARGED_QUEUE_OPPONENT_DECLINED && leaves == 1
              && queue::FellThrough(),
          "The opponent's REJECT doesn't lead back to the menus");
    Check(queue::AnswersPopup(false) && queue::AnswersPopup(true), "A popup waits for the player");
    // The first word counts: the lost connection after it is its result.
    queue::Over(CHARGED_QUEUE_LOST);
    Check(queue::Failures() == 1 && queue::Failure() == CHARGED_QUEUE_OPPONENT_DECLINED && leaves == 1,
          "One match fell through twice");
    charged_configure_queue_match(false, 0, false);
    queue::Over(CHARGED_QUEUE_LOST);
    Check(!queue::On() && queue::Failures() == 1 && !queue::AnswersPopup(true) && !queue::FellThrough(),
          "A match that is over fell through");
    // The next one, against a known opponent.
    charged_configure_queue_match(true, 22, false);
    Check(!mscharged_competitive_queue_match_over(MSCHARGED_QUEUE_DECLINED, 11, 33) && queue::Failures() == 1
              && !queue::FellThrough(),
          "Somebody else on the way ends the queue's match");
    charged_configure_queue_match(true, 22, false);
    const unsigned searches = answer::SearchesOn();
    mscharged_competitive_unanswered(false);
    Check(answer::SearchesOn() == searches, "The queue's match searches on");
    Check(queue::AnswersPopup(true) && queue::Failures() == 2 && queue::Failure() == CHARGED_QUEUE_LOST && leaves == 2,
          "The lost connection's popup doesn't end the queue's match");
    charged_configure_queue_match(false, 0, false);
    // Who didn't answer in time reads the popup themselves.
    charged_configure_queue_match(true, 22, false);
    Check(mscharged_competitive_queue_match_over(MSCHARGED_QUEUE_UNANSWERED, 22, 11) && !queue::AnswersPopup(false)
              && queue::Failures() == 3 && queue::Failure() == CHARGED_QUEUE_UNANSWERED && leaves == 3,
          "The popup that the search is over closes by itself");
    charged_configure_queue_match(false, 0, false);

    // Its connection: another match's screen shows and asks as always.
    using queue::Connection;
    roundTrip = 40;
    Check(!mscharged_competitive_queue_connection_unseen()
              && mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_ASKS
              && queue::ConnectionState() == Connection::None && mscharged_competitive_answer_grace() == 5,
          "A match the queue didn't find is accepted by itself");
    // The queue's stays undrawn until the opponent is known, and is accepted.
    dropped = 0;
    charged_configure_queue_match(true, 0, false);
    Check(dropped == 0 && queue::ConnectionUnseen()
              && mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_CHECKING
              && queue::ConnectionState() == Connection::Checking,
          "The connection isn't checked unseen");
    charged_configure_queue_match(true, 22, false);
    Check(mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_GOOD
              && queue::ConnectionState() == Connection::Accepted && queue::ConnectionUnseen()
              && mscharged_competitive_answer_grace() == 20,
          "A good connection isn't accepted");
    Check(mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_ASKS,
          "A good connection is accepted twice");
    queue::ConnectionGone();
    Check(queue::ConnectionState() == Connection::Accepted && queue::ConnectionUnseen(),
          "The page goes between the connection and the draft");
    charged_configure_queue_match(false, 0, false);
    Check(dropped == 1 && queue::ConnectionState() == Connection::None && !queue::ConnectionUnseen()
              && mscharged_competitive_answer_grace() == 5,
          "The accepted connection outlives its match");
    // Somebody else's game: the player is asked, on the game's screen.
    charged_configure_queue_match(true, 22, false);
    Check(mscharged_competitive_queue_connection(11, 33) == MSCHARGED_QUEUE_CONNECTION_POOR
              && queue::ConnectionState() == Connection::Asked && !queue::ConnectionUnseen()
              && mscharged_competitive_answer_grace() == 5,
          "Another game than the opponent's doesn't ask");
    Check(mscharged_competitive_queue_connection(11, 33) == MSCHARGED_QUEUE_CONNECTION_ASKS,
          "The screen comes up twice");
    // The next screen checks anew.
    queue::ConnectionGone();
    Check(queue::ConnectionState() == Connection::None && queue::ConnectionUnseen()
              && mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_GOOD,
          "The next connection isn't checked");
    charged_configure_queue_match(false, 0, false);
    // Without Recharged's page the screen shows, and asks until the check is done.
    standsIn = false;
    charged_configure_queue_match(true, 0, false);
    Check(!queue::ConnectionUnseen()
              && mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_ASKS,
          "The game's own screen hides without a page in its place");
    charged_configure_queue_match(true, 22, false);
    Check(mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_GOOD,
          "The game's own screen doesn't accept a good connection");
    charged_configure_queue_match(false, 0, false);
    // The player didn't take the match with TAKE IT: the game accepted the
    // queue's offer for them, so the screen asks them, also on a good
    // connection, and asks again after a screen that went.
    standsIn = true;
    roundTrip = 40;
    charged_configure_queue_match(true, 0, true);
    charged_configure_queue_match(true, 22, true);
    Check(mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_ASKS
              && queue::ConnectionState() == Connection::Asked && !queue::ConnectionUnseen()
              && mscharged_competitive_answer_grace() == 5,
          "The player who didn't take the match isn't asked");
    Check(mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_ASKS,
          "The screen stops asking the player who didn't take the match");
    queue::ConnectionGone();
    Check(mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_ASKS
              && queue::ConnectionState() == Connection::Asked,
          "The next screen accepts for the player who didn't take the match");
    charged_configure_queue_match(false, 0, false);
    // The next match, taken with TAKE IT: accepted unseen again.
    charged_configure_queue_match(true, 22, false);
    Check(mscharged_competitive_queue_connection(11, 22) == MSCHARGED_QUEUE_CONNECTION_GOOD
              && queue::ConnectionState() == Connection::Accepted,
          "The asking outlives its match");
    charged_configure_queue_match(false, 0, false);

    std::printf("%u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
