// A match needs both players' ACCEPT (issue #249, tweak patch 0137). The game
// asks both players about the connection before an online match and starts it
// after 30 seconds without an answer, so that a player who was away from a
// RANKED search was drafted into a match they didn't play. Here no answer is a
// no: who didn't give one leaves the search, the other searches on.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The answer to a connection belongs to the isolated original game module
#endif
#include "platform/connection_answer.h"

#include "platform/queue_match.h"

#include "NL/nlLocalization.h"
#include "mscharged_competitive.h"

#include <cstdio>

namespace {
static_assert(sizeof(char16_t) == sizeof(unsigned short), "The game's text is UTF-16");

// In the game's languages, in letters its discs' own texts use (the European
// discs' French popups have no accents). {p} begins a new line.
struct Texts
{
    const char16_t* countdown; // the screen's: {0} for the seconds
    const char16_t* left;      // the popup's
};
constexpr Texts kEnglish{u"{0} SECONDS LEFT TO ACCEPT", u"YOU DIDN'T ACCEPT IN TIME, SO THE SEARCH HAS STOPPED."};
constexpr Texts kFrench{u"{0} SECONDES POUR ACCEPTER",
                        u"VOUS N'AVEZ PAS ACCEPTE A TEMPS. LA RECHERCHE EST ARRETEE."};
constexpr Texts kGerman{u"NOCH {0} SEK. ZUM ANNEHMEN",
                        u"DU HAST NICHT RECHTZEITIG ANGENOMMEN. DIE SUCHE WURDE BEENDET."};
constexpr Texts kSpanish{u"{0} SEGUNDOS PARA ACEPTAR",
                         u"NO HAS ACEPTADO A TIEMPO Y LA BÚSQUEDA SE HA DETENIDO."};
constexpr Texts kNASpanish{u"{0} SEGUNDOS PARA ACEPTAR", u"NO ACEPTASTE A TIEMPO Y LA BÚSQUEDA SE DETUVO."};
constexpr Texts kItalian{u"{0} SECONDI PER ACCETTARE",
                         u"NON HAI ACCETTATO IN TEMPO: LA RICERCA È STATA INTERROTTA."};
constexpr Texts kJapanese{u"返答まであと{0}秒",
                          u"時間切れのため、{p}対戦相手さがしを終了しました。"};
#if defined(VERSION_R4QK01)
constexpr Texts kKorean{u"응답까지 {0}초 남았습니다.",
                        u"시간 내에 응답하지 않아{p}상대 찾기를 종료했습니다."};
#endif

const Texts& GameTexts()
{
    if (!g_pLocalization) return kEnglish;
    switch (g_pLocalization->m_CurrentLanguage)
    {
    case nlLocalization::LangFrench:
    case nlLocalization::LangNAFrench:
        return kFrench;
    case nlLocalization::LangGerman:
        return kGerman;
    case nlLocalization::LangSpanish:
        return kSpanish;
    case nlLocalization::LangNASpanish:
        return kNASpanish;
    case nlLocalization::LangItalian:
        return kItalian;
    case nlLocalization::LangJapanese:
        return kJapanese;
#if defined(VERSION_R4QK01)
    case nlLocalization::LangKorean:
        return kKorean;
#endif
    default:
        return kEnglish;
    }
}

bool sOpen;
bool sLeft; // the popup is to say that the search is over
unsigned sQuestions;
unsigned sSearchesOn;
} // namespace

namespace mscharged::connection_answer {
unsigned Questions() { return sQuestions; }
unsigned SearchesOn() { return sSearchesOn; }
} // namespace mscharged::connection_answer

extern "C" {
const unsigned short* mscharged_competitive_accept_countdown(void)
{
    return reinterpret_cast<const unsigned short*>(GameTexts().countdown);
}

void mscharged_competitive_question(bool open)
{
    if (open && !sOpen) ++sQuestions;
    sOpen = open;
}

int mscharged_competitive_answer_grace(void)
{
    // The RANKED queue's match, accepted for this player at once: a game that
    // asks the other one comes to it later (connection_check.h, its screen's
    // opening), and says itself when their time is up.
    return mscharged::queue_match::ConnectionState() == mscharged::queue_match::Connection::Accepted ? 20 : 5;
}

void mscharged_competitive_unanswered(bool own)
{
    // The RANKED queue's match: its host asks the player who was there.
    const bool queue = mscharged::queue_match::On();
    if (own)
        sLeft = true;
    else if (!queue)
        ++sSearchesOn;
    std::fputs(own     ? "Online: not accepted in time, the search is over\n"
               : queue ? "Online: the other player didn't accept in time\n"
                       : "Online: the other player didn't accept in time, the search goes on\n", stderr);
}

const unsigned short* mscharged_competitive_take_unanswered_message(void)
{
    const bool left = sLeft;
    sLeft = false;
    return left ? reinterpret_cast<const unsigned short*>(GameTexts().left) : nullptr;
}
}
