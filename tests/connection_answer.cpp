// A match needs both players' ACCEPT (issue #249): the texts in the game's
// languages, the counters the host reads, and the answer's message, read from
// a release that sends only the game's own two bytes too.
#include "Game/NetworkMessages.h"
#include "Game/NetworkMessageSerializer.h"
#include "NL/nlLocalization.h"
#include "mscharged_competitive.h"
#include "platform/connection_answer.h"

#include <cstdio>
#include <cstdlib>
#include <string>

// What the message's source and header ask of the rest of the game.
nlLocalization* g_pLocalization;
bool IsOnlineRankedMatch() { return true; }
void NetworkMessage::operator delete(void* pointer) { std::free(pointer); }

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

    std::printf("%u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
