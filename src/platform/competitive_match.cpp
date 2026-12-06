// Competitive play in the game module: the rules the host received for the
// player's accepted match (charged_configure_competitive), applied to a RANKED
// match against that match's opponent through the hooks of tweak patch 0055
// (mscharged_competitive.h), and the game's WFC login for the host
// (charged_wfc_snapshot), which proves it to the profile service.
//
// A set's game (charged_configure_competitive_start: the launcher's Ready to
// play!, or a set that went while the game runs) also starts itself through
// the hooks of tweak patch 0056: the title is passed, the main menu goes
// online, the online Mii menu takes the player's own Mii, the login (or the
// online menu or its RANKED screen, when the player is already there, tweak
// patch 0109) goes on into the RANKED search, whose Back and errors lead to
// the online menu, the connection check accepts the set's opponent (and nobody
// else), and popups are answered; one that is not harmless ends the set. The
// screens it passes by itself are not drawn and their menu sounds are silent
// (tweak patch 0057): the player sees the frontend's camera, the WFC login's
// Connecting screen and the draft. Once the set is over or failed, the host
// ends it (charged_competitive_end_set) and the game stays in its online
// menus; one whose popup ended it (the connection to the opponent's game was
// lost) leaves them for the main menu (tweak patch 0064). Everything else
// stays the retail online flow.
//
// The game shows its players by their Mii names (10 characters, also what
// the network carries). During a set, its two players' rows on the RANKED
// search and draft screen show their profile names instead
// (charged_configure_display_names, tweak patch 0059), made to fit the row.
// A set is unranked: in place of RANKED's rank and record the rows show the
// players' rank and title on mariostrikers.gg, the community's site for rated
// play (charged_configure_display_standings), or nothing. So do RANKED's rows
// outside a set (charged_configure_ranked_opponent): this player's from the
// search on, the opponent's once the draft has their WFC profile; their names
// stay the Miis'. Nothing sent changes.
//
// A set whose rules have Mirror match lets both players draft one captain
// (tweak patch 0061), and its games dress the away team as the offline tweak
// does: game_tweaks.cpp counts the tweak as on for them.
//
// RANKED outside a set plays by the server's official rules, when the host
// gave them (charged_configure_ranked_rules), through the same hooks. A
// RANKED search takes the rules there are at its start and says them in
// matchmaking (tweak patch 0104), so the server pairs it only with games that
// play by the same ones; its match keeps them. Such a match is no set: its
// points and its report stay RANKED's.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error Competitive play belongs to the isolated original game module
#endif
#include "platform/competitive_rules.h"
#include "platform/login_sync_wait.h"
#include "platform/menu_snapshot.h"
#include "platform/ranked_ticket.h"

#include "Game/FE/FrontendSceneCatalog.h"
#include "Game/FE/feText.h"
#include "Game/FE/fePopupMenu.h"
#include "Game/FE/tlTextInstance.h"
#include "Game/GameInfo.h"
#include "Game/GameSceneManager.h"
#include "Game/NetworkDebug.h"
#include "Game/NetworkDraft.h"
#include "Game/NetworkLobby.h"
#include "Game/NetworkMessages.h"
#include "Game/NetworkPeer.h"
#include "Game/NetworkSession.h"
#include "Game/SH/SHNavigation.h"
#include "NL/nlFont.h"
#include "NL/nlString.h"
#include "NL/platvmath.h"
#include "mscharged_competitive.h"
#include "mscharged_tweaks.h"

#include <RVLFaceLib/RFL_Database.h>
#include <dwc/dwc_login.h>
#include <dwc/dwc_main.h>
#include <dwc/dwc_report.h>

#include <cstdio>
#include <cstring>
#include <iterator>
#include <optional>
#include <utility>

extern "C" void mscharged_tweak_set_end(void);

namespace
{
// The host's rules (sPending), and the ones of the match set up last (sMatch).
bool sPending = false, sActive = false;
ChargedCompetitiveRules sRules{}, sMatch{};
MschargedCompetitiveSettings sSettings{};
unsigned sSetups = 0;

// A set's game: how far its start went (ChargedSetStage), the player's own
// Mii (its create ID) and the popup that ended it.
int sSetStage = CHARGED_SET_NONE;
RFLCreateID sSetMii{};
int sSetPopup = -1;
// The login's wait for DWC's friend list sync, before the search.
mscharged::platform::LoginSyncWait sLoginSync;
// The set's Mii is not on this computer: the player chooses one, and every
// screen stays visible.
bool sPlayerChoosesMii = false;
// The set started in a running game (not before its main): until the walk
// takes the main menu, the player is somewhere in the menus.
bool sStartedInGame = false;
// The set ended while its game still searched RANKED: the search screen leaves
// the search (tweak patch 0058), and nobody is met until it has.
bool sLeaveSearch = false;
// The RANKED search under way (or made last) is one the walk went into, a
// set's or Play RANKED's, from the login or the online menu: it passed by the
// RANKED screen (one player or two), so the search's Back and its errors go
// back to the online menu instead (tweak patch 0109). Until the online menu
// or such a screen is at rest again. Said in the log once a search.
bool sWalkSearch = false;
bool sWalkSearchSaid = false;
const char* sWalkSearchWho = "";
// The set's popup ended it (its connection to the opponent's game was lost),
// or the player asked for a rematch (charged_competitive_leave_online): back
// in the online menu, the game leaves for the main menu (tweak patch 0064).
// Gone with the game's WFC login. Why, in the log's words.
bool sLeaveOnline = false;
const char* sLeaveWhy = "";
// The walk is the Recharged Game Menu's Play RANKED (charged_start_ranked),
// not a set's: it ends where the retail RANKED search begins, against
// anybody, and a popup it doesn't know is the player's to answer.
bool sRankedWalk = false;
// The walk is Recharged's TOURNAMENT from the main menu (ChargedCompetitive-
// RoomWalk): it ends where the game's online menu begins, after the login,
// with the trophy room on its way (trophy_room.cpp). Its popups as Play
// RANKED's.
bool sRoomWalk = false;
// The player's own Mii on this computer, their profile's
// (charged_configure_own_mii): TOURNAMENT's walk logs in with it.
RFLCreateID sOwnMii{};
bool sHasOwnMii = false;

// The official RANKED rules the host gave (sOfficial, with their matchmaking
// key), the ones the RANKED search under way took at its start (sSearch), and
// the ones the match set up last plays by (sOfficialMatch).
bool sOfficialGiven = false, sSearchOfficial = false, sOfficialActive = false;
ChargedCompetitiveRules sOfficial{}, sSearch{}, sOfficialMatch{};
int sOfficialKey = 0;
// The key the last RANKED search said (RR, 0 the game's own rules); -1
// before the first.
int sSearchKey = -1;

// The player's mariostrikers.gg ELO the host gave (-1: none), which the
// player's entry in a RANKED draft says (tweak patch 0105); the site's ELO
// before a first match for none.
int sOwnElo = -1;
constexpr int kStartingElo = 500;

// The player's latest RANKED ticket the host gave, with the server's key
// (charged_configure_ranked_ticket), which their RANKED draft entry carries;
// none before the first. What the log said of it last: its profile and ELO,
// -1 none, -2 one the key does not check.
bool sOwnTicketGiven = false;
ChargedRankedTicket sOwnTicket{};
long long sOwnTicketSaid = -1;
// The last RANKED draft's tickets did not check: the draft scene leaves it
// (tweak patch 0114).
bool sDraftRefused = false;

// [advanced] log_level = debug: the DWC reports that go to the log: its
// information, errors and warnings, the login, matchmaking (NAT negotiation,
// GT2 connections, QR2 requests, server browser updates), the friend list
// update after the login and the connection test. The game sets the level to
// 0 when its network session starts, so the snapshot sets it again.
constexpr u32 kDwcReport = 0x1 | 0x2 | 0x8 | 0x20 | 0x40 | 0x80 | 0x200 | 0x400 | 0x20000 | 0x40000;
u32 sDwcReport = 0;

bool OnSet() { return sSetStage != CHARGED_SET_NONE; }
// The walk is Play RANKED's or TOURNAMENT's: no set.
bool NoSetWalk() { return sRankedWalk || sRoomWalk; }

// The walk's login begins (its Mii taken, or the player's to choose): the
// login waits for its own friend list sync.
void EnterLogin()
{
    sSetStage = CHARGED_SET_LOGIN;
    sLoginSync.Begin();
}

// The walk goes on into the RANKED search (from the login or the online
// menu): the search's way back is the online menu.
void EnterWalkSearch()
{
    sWalkSearch = true;
    sWalkSearchSaid = false;
    sWalkSearchWho = sRankedWalk ? "Ranked" : "Competitive";
}

// Play RANKED's or TOURNAMENT's walk is done (the search began, the online
// menu came) or stopped: the screens and the title are the player's again.
void EndWalk()
{
    sRankedWalk = false;
    sRoomWalk = false;
    sSetStage = CHARGED_SET_NONE;
    sPlayerChoosesMii = false;
    sStartedInGame = false;
    mscharged_tweak_set_end();
}

// The walk drives the screens unseen: once the main menu went online, or from
// the start in a game the launcher started for the set, until the search.
bool Unseen()
{
    return sSetStage >= CHARGED_SET_BOOT && sSetStage <= CHARGED_SET_LOGIN && !sPlayerChoosesMii
        && (sSetStage >= CHARGED_SET_MII || !sStartedInGame);
}

// A popup is on top: a step must not push past it (Push with popfirst would
// pop the popup).
int TopScene()
{
    GameSceneManager* manager = GameSceneManager::Instance();
    return manager && manager->GetCurrentScene() ? manager->GetSceneType(manager->GetCurrentScene()) : -1;
}

bool PopupOnTop()
{
    GameSceneManager* manager = GameSceneManager::Instance();
    return manager && manager->GetCurrentScene()
        && manager->GetSceneType(manager->GetCurrentScene()) == SCENE_POPUP_MENU;
}

bool IsOpponent(unsigned profile_id)
{
    if (!sPending || !profile_id) return false;
    for (int n = 0; n < sRules.opponent_count && n < int(std::size(sRules.opponents)); ++n)
        if (sRules.opponents[n] == profile_id) return true;
    return false;
}

// An online RANKED match of two machines, not the in-session tournament.
bool RankedOnline()
{
    const GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    return info && info->mIsOnlineMode && info->mOnlineRankedMatch
        && info->mCurrentMode != GameInfoManager::GM_ONLINE_TOURNAMENT;
}

// The other machine of this online match is one of the opponent's WFC
// profiles. Its profile comes from the draft (BeginSortedDraft), which both
// machines have; the lobby's machine info reaches only the host.
bool AgainstOpponent()
{
    const NetworkDraft* draft = NetworkDraft::Instance();
    if (!draft) return false;
    const NetMessageDraft& message = const_cast<NetworkDraft*>(draft)->GetDraftMessage();
    if (message.mMachineCount != 2) return false;
    for (int machine = 0; machine < 2; ++machine)
        if (IsOpponent(message.mEntries[machine].mProfileId)) return true;
    return false;
}

bool Applies() { return sPending && RankedOnline() && AgainstOpponent(); }

// The set's rules have no Defence priority (the home side wins the ball
// contests): the player away drafts first in its games (tweak patch 0084).
// Both the side by the set's turn and the draft host's first drafter go by
// it (tweak patch 0117).
bool SetAwayFirst() { return !((sRules.tweaks >> MSCHARGED_TWEAK_FAIR_BALL_CONTESTS) & 1u); }

// RANKED by the official rules its search took: a RANKED match that is no
// set's.
bool OfficialApplies() { return sSearchOfficial && RankedOnline() && !Applies(); }

// The rules of the RANKED match about to be set up (its draft, its start):
// the set's, the official ones, or none.
const ChargedCompetitiveRules* DraftRules()
{
    if (Applies()) return &sRules;
    if (OfficialApplies()) return &sSearch;
    return nullptr;
}

// The rules the match set up last plays by: its set's, the official ones,
// or none (retail).
const ChargedCompetitiveRules* PlayedRules()
{
    if (sActive) return &sMatch;
    if (sOfficialActive) return &sOfficialMatch;
    return nullptr;
}

// This machine's side in the online match: 0 home, 1 away; -1 while the
// sides are not set (the draft resets them). StartNetworkedGame gives each
// machine's players a side by their network player id (machine * 4 +
// player): this machine's first player's. The main menu's Online sets only
// mIsOnlineMode, so the mode stays -1 after a fresh start until
// InitializeOnlineMatch: no game info to read yet.
short LocalSide()
{
    const GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    if (!info || !info->mIsOnlineMode || !g_pNetworkSession || g_pNetworkSession->mLocalMachineId < 0
        || g_pNetworkSession->mLocalMachineId >= 4 || info->mCurrentMode < 0
        || info->mCurrentMode >= GameInfoManager::GM_NUM_MODES || !info->mGameInfo[info->mCurrentMode])
        return -1;
    const auto player = GetNetworkPlayerId(0, s8(g_pNetworkSession->mLocalMachineId));
    const short side = info->GetPlayingSide((unsigned short)player);
    return side == 0 || side == 1 ? side : -1;
}

// The set's players by their profile names (charged_configure_display_names)
// and their rank and title on mariostrikers.gg, with the title's colour
// (charged_configure_display_standings): this player's (0) and the
// opponent's (1), empty for none. Each new pair gets a new version.
constexpr int kNameUnits = 32;
unsigned short sNames[2][kNameUnits + 1]{};
unsigned short sRanks[2][kNameUnits + 1]{}, sTitles[2][kNameUnits + 1]{};
unsigned sTitleColours[2]{};
unsigned sNamesVersion = 1;
// Outside a set: the standings the host gave are RANKED's
// (charged_configure_ranked_opponent), with the opponent's for this WFC
// profile (0: none yet).
bool sRanked = false;
unsigned sRankedOpponent = 0;

// What a row's text shows of a set's player.
enum class Shown
{
    Name,  // in the name's place
    Rank,  // in RANKED's rank's
    Title, // in RANKED's record's
};

const unsigned short* TextOf(int who, Shown what)
{
    switch (what)
    {
    case Shown::Rank: return sRanks[who];
    case Shown::Title: return sTitles[who];
    default: return sNames[who];
    }
}

void CopyText(unsigned short (&to)[kNameUnits + 1], const unsigned short* from)
{
    int n = 0;
    for (; from && n < kNameUnits && from[n]; ++n) to[n] = from[n];
    to[n] = 0;
}

// A name (or a rank, a title) as a text shows it, made for its font (the
// characters the font has) and its room (cut with an ellipsis where even the
// smallest scale would not fit it). The texts point at these buffers until
// their screen sets them again: a buffer is taken again only for another
// text.
constexpr float kSmallestScale = 0.6f;
constexpr unsigned kMiiDataBytes = 0x4C; // RFLStoreData
struct ShownName
{
    const nlFont* font;
    int who;
    Shown what;
    unsigned version;
    unsigned short text[kNameUnits + 4];
};
// Two players' three texts, in a row's two looks (off, over).
ShownName sShown[24]{};
unsigned sNextShown = 0;


bool SameMii(const unsigned short* name, const unsigned char* mii, const unsigned short* other_name,
             const void* other_mii)
{
    for (int n = 0; n < 11; ++n)
    {
        if (name[n] != other_name[n]) return false;
        if (!name[n]) break;
    }
    return std::memcmp(mii, other_mii, kMiiDataBytes) == 0;
}

// Which of the set's players a row's Mii (`name`, `mii`: its record) is: 0
// this player, 1 the opponent, -1 none (not in a set's RANKED search, or the
// same Mii on both machines). This player's is the Mii it plays with; the
// opponent's comes from the draft (both machines' Miis and WFC profiles).
int SetPlayer(const unsigned short* name, const unsigned char* mii)
{
    if (sSetStage != CHARGED_SET_SEARCH && sSetStage != CHARGED_SET_PLAYING) return -1;
    if (!RankedOnline()) return -1;
    const bool own = SameMii(name, mii, gNetworkMiiNameWide, &gNetworkMiiData);
    bool opponent = false;
    NetworkDraft* draft = NetworkDraft::Instance();
    if (draft && draft->mState != NET_DRAFT_IDLE)
    {
        const NetMessageDraft& message = draft->GetDraftMessage();
        if (message.mMachineCount == 2)
            for (int machine = 0; machine < 2; ++machine)
            {
                const NetworkDraftMachineInfo& entry = message.mEntries[machine];
                if (entry.mMachineIndex != message.mMachineIndex && IsOpponent(entry.mProfileId)
                    && SameMii(name, mii, entry.mName, entry.mMiiData))
                    opponent = true;
            }
    }
    if (own == opponent) return -1;
    const int who = own ? 0 : 1;
    return sNames[who][0] ? who : -1;
}

// The other machine's WFC profile in this RANKED match's draft, 0 none.
unsigned DraftOpponent()
{
    if (!RankedOnline()) return 0;
    NetworkDraft* draft = NetworkDraft::Instance();
    if (!draft || draft->mState == NET_DRAFT_IDLE) return 0;
    const NetMessageDraft& message = draft->GetDraftMessage();
    if (message.mMachineCount != 2) return 0;
    for (int machine = 0; machine < 2; ++machine)
        if (message.mEntries[machine].mMachineIndex != message.mMachineIndex)
            return unsigned(message.mEntries[machine].mProfileId);
    return 0;
}

// Outside a set, which of RANKED's players a row's Mii is, by the standings
// the host gave: 0 this player (from the search on), 1 the opponent (once
// the draft has the WFC profile of theirs, sRankedOpponent), -1 none.
int RankedPlayer(const unsigned short* name, const unsigned char* mii)
{
    if (!sRanked || !RankedOnline()) return -1;
    const bool own = SameMii(name, mii, gNetworkMiiNameWide, &gNetworkMiiData);
    bool opponent = false;
    if (sRankedOpponent && DraftOpponent() == sRankedOpponent)
    {
        const NetMessageDraft& message = NetworkDraft::Instance()->GetDraftMessage();
        for (int machine = 0; machine < 2; ++machine)
        {
            const NetworkDraftMachineInfo& entry = message.mEntries[machine];
            if (entry.mMachineIndex != message.mMachineIndex && unsigned(entry.mProfileId) == sRankedOpponent
                && SameMii(name, mii, entry.mName, entry.mMiiData))
                opponent = true;
        }
    }
    if (own == opponent) return -1;
    return own ? 0 : 1;
}

const nlFont* FontOf(const TLTextInstance* text)
{
    const auto* component = static_cast<const FEText*>(text->m_component);
    if (!component || !component->m_pFeFontResource || !component->m_pFeFontResource->IsValid()) return nullptr;
    return component->m_pFeFontResource->GetFontReference();
}

bool FontHas(const nlFont* font, unsigned short c)
{
    if (c < 0x20 || c == 0x7F) return false;
    if (c < 0x7F) return font->m_GlyphLookup[c - 0x20].IsValid();
    return font->GetExtendedFontChar(c) != '?';
}

// The width of `text` in one row, in the font's units (as the text box
// measures it); 0 for a text longer than 63 units.
unsigned Width(const nlFont* font, const unsigned short* text)
{
    unsigned short chars[64];
    for (unsigned n = 0; text[n]; ++n)
        if (n + 1 >= std::size(chars)) return 0;
    const FontCharString string(text, font, chars);
    return font->GetStringWidth(string, true, 0, false);
}

bool Equal(const unsigned short* a, const unsigned short* b)
{
    for (; *a == *b; ++a, ++b)
        if (!*a) return true;
    return false;
}

// Player `who`'s text `what` for a text of `font` with `room` for it (its
// units).
void MakeText(int who, Shown what, const nlFont* font, float room, unsigned short (&made)[kNameUnits + 4])
{
    // The characters of the font: '{' begins the game's text escapes; what
    // the font lacks (it would draw '?') is left out.
    unsigned length = 0;
    for (const unsigned short* c = TextOf(who, what); *c && length < kNameUnits; ++c)
    {
        const unsigned short ch = *c == '{' ? '(' : *c == '}' ? ')' : *c;
        if (!FontHas(font, ch)) continue;
        if (ch == ' ' && (length == 0 || made[length - 1] == ' ')) continue;
        made[length++] = ch;
    }
    while (length && made[length - 1] == ' ') --length;
    made[length] = 0;
    // Wider than the smallest scale fits: as much as fits, then the ellipsis.
    if (!length || room <= 0.0f || float(Width(font, made)) <= room / kSmallestScale) return;
    const bool ellipsis = FontHas(font, 0x2026);
    unsigned short cut[kNameUnits + 4];
    for (unsigned kept = length - 1; kept > 0; --kept)
    {
        unsigned n = kept;
        while (n && made[n - 1] == ' ') --n;
        if (!n) break;
        std::memcpy(cut, made, n * sizeof *cut);
        if (ellipsis) cut[n++] = 0x2026;
        else
            for (int dot = 0; dot < 3; ++dot) cut[n++] = '.';
        cut[n] = 0;
        if (float(Width(font, cut)) <= room / kSmallestScale)
        {
            std::memcpy(made, cut, (n + 1) * sizeof *cut);
            return;
        }
    }
}

// The buffer showing player `who`'s text `what` made for `font` and `room`,
// or null.
const unsigned short* ShownFor(int who, Shown what, const nlFont* font, float room)
{
    unsigned short made[kNameUnits + 4];
    MakeText(who, what, font, room, made);
    if (!made[0]) return nullptr;
    for (const ShownName& shown : sShown)
        if (shown.version == sNamesVersion && shown.who == who && shown.what == what && shown.font == font
            && Equal(shown.text, made))
            return shown.text;
    ShownName& shown = sShown[sNextShown++ % std::size(sShown)];
    shown = ShownName{font, who, what, sNamesVersion, {}};
    std::memcpy(shown.text, made, sizeof made);
    return shown.text;
}

// The room of a text: its box.
float RoomFor(const TLTextInstance* text) { return text->m_OverloadedAttributes.BoxSize.x; }

// A row's text in the game's colour, or in `rgb` (0xRRGGBB) with its own
// alpha (the screen's fades).
void Tint(TLTextInstance* text, std::optional<unsigned> rgb)
{
    text->m_overloadFlags &= ~0x10ul;
    if (!rgb) return;
    nlColour colour = text->GetColour();
    colour.c[0] = u8(*rgb >> 16);
    colour.c[1] = u8(*rgb >> 8);
    colour.c[2] = u8(*rgb);
    text->SetAssetColour(colour);
}

// A row's text shows player `who`'s text `what`: true when it has one.
bool Show(TLTextInstance* text, int who, Shown what)
{
    if (const nlFont* font = FontOf(text))
        if (const unsigned short* shown = ShownFor(who, what, font, RoomFor(text)))
        {
            text->SetString(shown);
            return true;
        }
    return false;
}
} // namespace

extern "C" __attribute__((visibility("default"))) bool charged_configure_competitive(const ChargedCompetitiveRules* rules,
                                                                                     unsigned size)
{
    if (rules && size != sizeof(ChargedCompetitiveRules)) return false;
    const int turn = sPending ? sRules.first_pick : -1;
    sPending = rules != nullptr;
    sRules = rules ? *rules : ChargedCompetitiveRules{};
    if (!rules) sRules.first_pick = -1;
    if (sRules.first_pick != turn && (sRules.first_pick == 0 || sRules.first_pick == 1))
        std::fprintf(stderr, "Competitive: the set's turn: %s drafts first\n",
                     sRules.first_pick == 1 ? "this player" : "the opponent");
    return true;
}

extern "C" __attribute__((visibility("default"))) bool charged_configure_ranked_rules(const ChargedCompetitiveRules* rules,
                                                                                      unsigned size, int key)
{
    if (rules && (size != sizeof(ChargedCompetitiveRules) || key <= 0)) return false;
    sOfficialGiven = rules != nullptr;
    sOfficial = rules ? *rules : ChargedCompetitiveRules{};
    sOfficialKey = rules ? key : 0;
    return true;
}

extern "C" __attribute__((visibility("default"))) bool charged_configure_ranked_elo(int elo)
{
    sOwnElo = elo >= 0 ? elo : -1;
    return true;
}

extern "C" __attribute__((visibility("default"))) bool charged_configure_ranked_ticket(const ChargedRankedTicket* ticket,
                                                                                       unsigned size)
{
    if (ticket && size != sizeof(ChargedRankedTicket)) return false;
    sOwnTicketGiven = ticket != nullptr;
    sOwnTicket = ticket ? *ticket : ChargedRankedTicket{};
    // A new one comes every 30 seconds in RANKED: the log says what changes.
    const auto fields =
        ticket ? mscharged::platform::CheckRankedTicket(sOwnTicket.ticket, sOwnTicket.key) : std::nullopt;
    const long long said = !ticket ? -1 : !fields ? -2 : (long long)fields->profile << 32 | (unsigned)fields->elo;
    if (said != sOwnTicketSaid)
    {
        sOwnTicketSaid = said;
        if (fields)
            std::fprintf(stderr, "Competitive: the server's RANKED ticket says ELO %d for WFC profile %u\n",
                         fields->elo, fields->profile);
        else
            std::fputs(ticket ? "Competitive: the server's RANKED ticket does not check with its key\n"
                              : "Competitive: no RANKED ticket\n",
                       stderr);
    }
    return true;
}

// Tweak patch 0114 (dwc_main.c): the WFC profile DWC's matchmaking connected
// aid `aid` to, which the Recharged WFC server passed on; 0 for none.
extern "C" int DWCi_GetProfileIDOfAID(u8 aid);
extern "C" int mscharged_competitive_set_draft(const NetMessageDraft* message);

namespace
{
// The WFC profile the game is logged in as, 0 when it is not.
unsigned LoginProfile()
{
    if (!DWCi_CheckLogin()) return 0;
    const DWCAccUserData* user = DWCi_GetUserData();
    return user && user->gs_profile_id > 0 ? unsigned(user->gs_profile_id) : 0;
}
} // namespace

// Tweak patch 0114: this player's RANKED draft entry carries their latest
// ticket, zero without one (the other machine then leaves the draft).
extern "C" void mscharged_competitive_draft_ticket(unsigned char* ticket)
{
    if (!ticket) return;
    if (sOwnTicketGiven)
        std::memcpy(ticket, sOwnTicket.ticket, sizeof sOwnTicket.ticket);
    else
    {
        std::memset(ticket, 0, sizeof sOwnTicket.ticket);
        std::fputs("Competitive: the RANKED draft entry goes without a ticket: the server gave none\n", stderr);
    }
}

// Tweak patch 0114: a RANKED draft outside a set sorts its two players by
// the ELO of the server's tickets in their entries, which each machine checks
// with the server's key that came with its own ticket: the signature, that
// this machine's ticket is the WFC profile it is logged in as and the other's
// the profile DWC connected that machine to, and that the two were signed at
// most two minutes apart. 1 when they check (`scores`: each entry's ELO, 500
// for none), 0 when they do not (the draft scene leaves the draft, as one
// whose opponent left), -1 for any other draft.
extern "C" int mscharged_competitive_draft_tickets(const NetMessageDraft* message, int* scores)
{
    sDraftRefused = false;
    if (!message || !scores || !IsOnlineRankedMatch() || message->mMachineCount != 2
        || mscharged_competitive_set_draft(message))
        return -1;
    mscharged::platform::DraftTicketEntry entries[2];
    for (int machine = 0; machine < 2; ++machine)
    {
        const NetworkDraftMachineInfo& entry = message->mEntries[machine];
        const bool own = entry.mMachineIndex == message->mMachineIndex;
        entries[machine].machine = entry.mMachineIndex;
        entries[machine].ticket = entry.mRankedTicket;
        entries[machine].profile =
            own ? LoginProfile() : unsigned(DWCi_GetProfileIDOfAID(u8(entry.mMachineIndex)));
    }
    const mscharged::platform::DraftTickets checked = mscharged::platform::CheckDraftTickets(
        entries, message->mMachineIndex, sOwnTicketGiven ? sOwnTicket.key : nullptr);
    if (checked.refusal)
    {
        std::fprintf(stderr, "Competitive: the RANKED draft does not go on: %s; the game leaves it\n",
                     checked.refusal);
        sDraftRefused = true;
        return 0;
    }
    for (int machine = 0; machine < 2; ++machine)
        scores[machine] = checked.elo[machine] >= 0 ? checked.elo[machine] : kStartingElo;
    const int own = message->mEntries[0].mMachineIndex == message->mMachineIndex ? 0 : 1;
    std::fprintf(stderr, "Competitive: the RANKED draft goes by the server's tickets: this player ELO %d, the opponent %d\n",
                 scores[own], scores[1 - own]);
    return 1;
}

extern "C" bool mscharged_competitive_draft_refused(void)
{
    const bool refused = sDraftRefused;
    sDraftRefused = false;
    return refused;
}

// Tweak patch 0104, on the game's thread as a RANKED search starts: it takes
// the official rules there are now, and its match plays by them. The key it
// says in matchmaking (0: the game's own rules).
extern "C" int mscharged_competitive_ranked_search(void)
{
    sDraftRefused = false;
    sSearchOfficial = sOfficialGiven;
    sSearch = sOfficial;
    if (sSearchOfficial)
        std::fprintf(stderr, "Competitive: the RANKED search plays by the official rules (RR %d)\n", sOfficialKey);
    sSearchKey = sSearchOfficial ? sOfficialKey : 0;
    return sSearchKey;
}

// The rules the last RANKED search said in matchmaking (RR): a RANKED match's
// report says them (online_match_snapshot.cpp). -1 before the first search.
extern "C" int mscharged_competitive_search_rules(void) { return sSearchKey; }

// Tweak patch 0105: the score of this player's entry in a RANKED draft, by
// which the game sorts the teams (the lower drafts first, or the higher by
// 0112): their
// mariostrikers.gg ELO now, 500 (the site's start) without one. The entry goes
// to the other machine, so both sort the same scores.
extern "C" int mscharged_competitive_draft_score(void)
{
    const int score = sOwnElo >= 0 ? sOwnElo : kStartingElo;
    std::fprintf(stderr, "Competitive: the RANKED draft says ELO %d%s\n", score,
                 sOwnElo >= 0 ? "" : " (none on mariostrikers.gg: the site's start)");
    return score;
}

extern "C" __attribute__((visibility("default"))) bool charged_wfc_snapshot(ChargedWfcSnapshot* snapshot, unsigned size)
{
    if (!snapshot || size != sizeof(ChargedWfcSnapshot)) return false;
    if (sDwcReport) DWC_SetReportLevel(sDwcReport);
    ChargedWfcSnapshot s{};
    // GameSpy's ticket buffer (GP_LOGIN_TICKET_LEN) fits the snapshot's.
    static_assert(GP_LOGIN_TICKET_LEN < sizeof s.login_ticket);
    if (DWCi_CheckLogin())
        if (const DWCAccUserData* user = DWCi_GetUserData())
            if (user->gs_profile_id > 0 && DWCi_GetLoginTicket(s.login_ticket))
            {
                s.login_ticket[GP_LOGIN_TICKET_LEN - 1] = '\0';
                s.logged_in = s.login_ticket[0] != '\0';
                s.profile_id = unsigned(user->gs_profile_id);
            }
    if (!s.logged_in)
    {
        std::memset(s.login_ticket, 0, sizeof s.login_ticket);
        sLeaveOnline = false;
    }
    // The search screen is gone (the player left it first): nothing to leave.
    if (sLeaveSearch)
        if (GameSceneManager* manager = GameSceneManager::Instance();
            !manager || !manager->IsOnStack(SCENE_ONLINE_MATCHMAKING_DRAFT))
            sLeaveSearch = false;
    s.competitive = sActive;
    s.set_stage = NoSetWalk() ? CHARGED_SET_NONE : sSetStage;
    s.ranked_stage = sRankedWalk ? sSetStage : CHARGED_SET_NONE;
    s.set_popup = sSetPopup;
    s.set_unseen = Unseen() ? 1 : 0;
    s.competitive_setups = sSetups;
    s.competitive_games = sActive ? sMatch.games : 0;
    s.local_side = LocalSide();
    s.ranked_online = RankedOnline() ? 1 : 0;
    s.ranked_opponent = DraftOpponent();
    *snapshot = s;
    return true;
}

// Host entry, before original main or between frames: this game is a set's
// (`mii`: the player's own Mii's create ID, 8 bytes): it starts itself into
// the set's RANKED search from the title, the main menu or the online menu,
// whichever comes up next.
extern "C" void mscharged_tweak_set_start(void);
extern "C" __attribute__((visibility("default"))) bool charged_configure_competitive_start(const unsigned char* mii,
                                                                                           unsigned size)
{
    if (!mii || size != sizeof sSetMii) return false;
    std::memcpy(&sSetMii, mii, sizeof sSetMii);
    sRankedWalk = false;
    sRoomWalk = false;
    sSetStage = CHARGED_SET_BOOT;
    sSetPopup = -1;
    sPlayerChoosesMii = false;
    sStartedInGame = GameSceneManager::Instance() != nullptr;
    sLeaveSearch = false;
    sLeaveOnline = false;
    mscharged_tweak_set_start();
    return true;
}

// Host entry, between frames: the Recharged Game Menu's Play RANKED. The set's
// walk without a set: the game goes by itself into the retail RANKED search
// for one player, against anybody, with `mii` (null: the player chooses it).
extern "C" __attribute__((visibility("default"))) bool charged_start_ranked(const unsigned char* mii, unsigned size)
{
    if (OnSet() && !sRankedWalk) return false; // a set's game is on its way
    if (mii && size != sizeof sSetMii) return false;
    if (mii) std::memcpy(&sSetMii, mii, sizeof sSetMii);
    else std::memset(&sSetMii, 0, sizeof sSetMii);
    sRankedWalk = true;
    sSetStage = CHARGED_SET_BOOT;
    sSetPopup = -1;
    sPlayerChoosesMii = false;
    sStartedInGame = GameSceneManager::Instance() != nullptr;
    sLeaveSearch = false;
    sLeaveOnline = false;
    mscharged_tweak_set_start();
    return true;
}

extern "C" __attribute__((visibility("default"))) void charged_stop_ranked(void)
{
    if (sRankedWalk) EndWalk();
}

// Host entry, before original main: the player's own Mii on this computer,
// their profile's (its 8-byte create ID), which TOURNAMENT's walk logs in with.
extern "C" __attribute__((visibility("default"))) bool charged_configure_own_mii(const unsigned char* mii, unsigned size)
{
    if (!mii || size != sizeof sOwnMii) return false;
    std::memcpy(&sOwnMii, mii, sizeof sOwnMii);
    sHasOwnMii = true;
    return true;
}

bool ChargedCompetitiveRoomWalk()
{
    if (OnSet()) return false;
    // The player's own Mii, else the Mii online last in this game; neither
    // (or not in the Mii database): the player chooses on the Mii list.
    GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    if (sHasOwnMii) sSetMii = sOwnMii;
    else if (info && gNetworkSaveSlotIndex >= 0 && gNetworkSaveSlotIndex < 10)
        std::memcpy(&sSetMii, info->GetSaveSlotIdAddress(gNetworkSaveSlotIndex), sizeof sSetMii);
    else std::memset(&sSetMii, 0, sizeof sSetMii);
    sRoomWalk = true;
    sSetStage = CHARGED_SET_BOOT;
    sSetPopup = -1;
    sPlayerChoosesMii = false;
    sStartedInGame = true; // at the main menu, in the player's hands until the walk presses ONLINE
    sLeaveSearch = false;
    sLeaveOnline = false;
    return true;
}

void ChargedCompetitiveRoomWalkStop()
{
    if (sRoomWalk) EndWalk();
}

void ChargedCompetitiveLeaveOnline(const char* why)
{
    if (OnSet()) return;
    sLeaveOnline = true;
    sLeaveWhy = why;
}

// Host entry, at log level debug: DWC's reports go to the log.
extern "C" __attribute__((visibility("default"))) void charged_configure_dwc_report(bool on)
{
    sDwcReport = on ? kDwcReport : 0;
    DWC_SetReportLevel(sDwcReport);
}

// Host entry, between frames: the set's players' profile names (UTF-16, at
// most 32 units, the characters the game's screens can show): this player's
// and the opponent's; null or empty for a player who keeps the Mii name. Both
// null: none (the set ended).
extern "C" __attribute__((visibility("default"))) void charged_configure_display_names(const unsigned short* own,
                                                                                       const unsigned short* opponent)
{
    CopyText(sNames[0], own);
    CopyText(sNames[1], opponent);
    ++sNamesVersion;
}

// Host entry, between frames: the set's players' rank and title on
// mariostrikers.gg (UTF-16, at most 32 units, as the names) and the title's
// colour there (0xRRGGBB), this player's and the opponent's; null or empty
// for none. The rows of the RANKED search and draft show them in place of
// RANKED's rank and record.
extern "C" __attribute__((visibility("default"))) void charged_configure_display_standings(
    const unsigned short* own_rank, const unsigned short* own_title, unsigned own_title_colour,
    const unsigned short* opponent_rank, const unsigned short* opponent_title, unsigned opponent_title_colour)
{
    CopyText(sRanks[0], own_rank);
    CopyText(sTitles[0], own_title);
    CopyText(sRanks[1], opponent_rank);
    CopyText(sTitles[1], opponent_title);
    sTitleColours[0] = own_title_colour;
    sTitleColours[1] = opponent_title_colour;
    ++sNamesVersion;
}

// Host entry, between frames: `ranked`, the standings above are RANKED's
// outside a set, the opponent's for WFC profile `opponent` (0: none yet);
// else a set's, or none.
extern "C" __attribute__((visibility("default"))) void charged_configure_ranked_opponent(int ranked, unsigned opponent)
{
    sRanked = ranked != 0;
    sRankedOpponent = sRanked ? opponent : 0;
    ++sNamesVersion;
}

// Match stats (match_stats.cpp): the set's players' profile names on the sides
// they play, home first; false outside a set's online match or before its
// sides are set.
extern "C" bool mscharged_competitive_side_names(unsigned short (*names)[kNameUnits + 1])
{
    const short side = LocalSide();
    if (side < 0 || (!sNames[0][0] && !sNames[1][0])) return false;
    for (int who = 0; who < 2; ++who)
    {
        unsigned short* to = names[who == 0 ? side : 1 - side];
        int n = 0;
        for (; n < kNameUnits && sNames[who][n]; ++n) to[n] = sNames[who][n];
        to[n] = 0;
    }
    return true;
}

// The tournament trophy of a set that may end the tournament
// (charged_configure_tournament_trophy): its cup persona, -1 for none, and
// whose win of this game ends the tournament: this player's, the opponent's.
int sTournamentTrophy = -1;
bool sTrophyIfOwnWins = false, sTrophyIfOpponentWins = false;
// The ceremony's texts: its title, and who won (this player, the opponent).
unsigned short sTrophyTitle[128] = {}, sTrophyOwnText[128] = {}, sTrophyOpponentText[128] = {};

void CopyTrophyText(unsigned short (&to)[128], const unsigned short* from)
{
    std::size_t at = 0;
    for (; from && from[at] && at + 1 < std::size(to); ++at) to[at] = from[at];
    to[at] = 0;
}

extern "C" __attribute__((visibility("default"))) void charged_configure_tournament_trophy(
    int persona, bool own_wins, bool opponent_wins, const unsigned short* title, const unsigned short* own_text,
    const unsigned short* opponent_text)
{
    const bool any = persona >= 0 && persona < 10 && (own_wins || opponent_wins);
    sTournamentTrophy = any ? persona : -1;
    sTrophyIfOwnWins = any && own_wins;
    sTrophyIfOpponentWins = any && opponent_wins;
    CopyTrophyText(sTrophyTitle, any ? title : nullptr);
    CopyTrophyText(sTrophyOwnText, any ? own_text : nullptr);
    CopyTrophyText(sTrophyOpponentText, any ? opponent_text : nullptr);
}

// This player's side in the set's game (charged_configure_set_side): 0 home,
// 1 away, -1 the game's own.
int sSetSide = -1;

extern "C" __attribute__((visibility("default"))) void charged_configure_set_side(int side)
{
    sSetSide = side == 0 || side == 1 ? side : -1;
}

// The set's next game goes on from one that broke off
// (charged_configure_set_resume): the teams, goals and clock then.
bool sResumeOn = false;
ChargedSetResume sResume{};
// The match's start from its game start message (every machine alike): the
// goals of home and away, and the clock; none for a game from the start.
bool sGameResumes = false;
int sGameScores[2] = {0, 0};
float sGameSeconds = 0.0f;

extern "C" __attribute__((visibility("default"))) void charged_configure_set_resume(const ChargedSetResume* resume,
                                                                                    unsigned size)
{
    sResumeOn = resume && size == sizeof(ChargedSetResume);
    sResume = sResumeOn ? *resume : ChargedSetResume{};
}

// Tweak patch 0080: this player's team for the draft to take by itself.
extern "C" bool mscharged_competitive_resume_lineup(int* captain, int* sidekicks)
{
    if (!sResumeOn || sSetStage == CHARGED_SET_NONE || NoSetWalk() || !captain || !sidekicks) return false;
    *captain = sResume.own_captain;
    for (int slot = 0; slot < 3; ++slot) sidekicks[slot] = sResume.own_sidekicks[slot];
    return true;
}

// Tweak patch 0080: the draft host's start of the game: this player's goals,
// the opponent's, the clock.
extern "C" bool mscharged_competitive_resume_start(int* own, int* opponent, float* seconds)
{
    if (!sResumeOn || sSetStage == CHARGED_SET_NONE || NoSetWalk() || !own || !opponent || !seconds) return false;
    *own = sResume.own_score;
    *opponent = sResume.opponent_score;
    *seconds = sResume.seconds;
    return true;
}

// Tweak patch 0080: the game start message's start (null: from the start).
extern "C" void mscharged_competitive_game_resume(const int* scores, float seconds)
{
    sGameResumes = scores != nullptr;
    sGameScores[0] = scores ? scores[0] : 0;
    sGameScores[1] = scores ? scores[1] : 0;
    sGameSeconds = scores ? seconds : 0.0f;
    if (scores)
        std::fprintf(stderr, "Competitive: the game goes on from %d-%d at %.0f seconds\n", sGameScores[0],
                     sGameScores[1], double(sGameSeconds));
}

// The recording of the match under way (match_replay.cpp): where its game
// start message started it (false: from the start).
extern "C" bool mscharged_competitive_game_start(int* scores, float* seconds)
{
    if (!sGameResumes || !scores || !seconds) return false;
    scores[0] = sGameScores[0];
    scores[1] = sGameScores[1];
    *seconds = sGameSeconds;
    return true;
}

#if defined(MSCHARGED_TWEAKS)
// Tweak patch 0079: a set's game (not the Game Menu's RANKED) on its way.
// A tournament's side by its bracket (charged_configure_set_side), else a
// set's by its turn (the rules' first_pick): the player with the first pick
// is on the side that drafts first, at home with Defence priority and away
// without it (SetAwayFirst, tweak patch 0084).
extern "C" int mscharged_competitive_set_side(void)
{
    if (sSetStage == CHARGED_SET_NONE || NoSetWalk()) return -1;
    if (sSetSide >= 0) return sSetSide;
    if (!sPending || (sRules.first_pick != 0 && sRules.first_pick != 1)) return -1;
    return (sRules.first_pick == 1) != SetAwayFirst() ? 0 : 1;
}

int mscharged_tweak_resume_score(int side)
{
    return sGameResumes && (side == 0 || side == 1) ? sGameScores[side] : -1;
}

float mscharged_tweak_resume_clock(void) { return sGameResumes ? sGameSeconds : 0.0f; }

extern "C" void mscharged_competitive_sides_swapped(int side)
{
    std::fprintf(stderr, "Competitive: the game's sides swapped: this player is %s\n",
                 side == 0 ? "home" : "away");
}

// Tweak patch 0076: the game that ends a tournament ends with its trophy's
// ceremony, for the side whose win does it.
int mscharged_tweak_tournament_trophy(int winner_side)
{
    if (sTournamentTrophy < 0 || (winner_side != 0 && winner_side != 1)) return -1;
    const short side = LocalSide();
    if (side < 0) return -1;
    const bool own = winner_side == side;
    return (own ? sTrophyIfOwnWins : sTrophyIfOpponentWins) ? sTournamentTrophy : -1;
}

int mscharged_tweak_tournament_trophy_template(void) { return sTournamentTrophy; }

bool mscharged_tweak_tournament_trophy_texts(int winner_side, const unsigned short** title,
                                             const unsigned short** description)
{
    if (mscharged_tweak_tournament_trophy(winner_side) < 0 || !title || !description || !sTrophyTitle[0]) return false;
    *title = sTrophyTitle;
    *description = winner_side == LocalSide() ? sTrophyOwnText : sTrophyOpponentText;
    return true;
}
#endif

// Host entry, between frames: the set is over (or failed) and the host has
// done with it; the game is no set's any more, and its popups and menus are
// the player's again.
extern "C" void mscharged_tweak_set_end(void);
extern "C" __attribute__((visibility("default"))) void charged_competitive_end_set(void)
{
    if (sSetStage == CHARGED_SET_SEARCH)
    {
        GameSceneManager* manager = GameSceneManager::Instance();
        sLeaveSearch = manager && manager->IsOnStack(SCENE_ONLINE_MATCHMAKING_DRAFT);
        if (sLeaveSearch) std::fputs("Competitive: the set ended during its search; the game leaves it\n", stderr);
    }
    sLeaveOnline = sSetStage == CHARGED_SET_FAILED && !NoSetWalk();
    sLeaveWhy = "the set lost its connection";
    sSetStage = CHARGED_SET_NONE;
    sSetSide = -1;
    sResumeOn = false;
    sGameResumes = false;
    sSetPopup = -1;
    sPlayerChoosesMii = false;
    sStartedInGame = false;
    charged_configure_display_names(nullptr, nullptr);
    charged_configure_display_standings(nullptr, nullptr, 0, nullptr, nullptr, 0);
    mscharged_tweak_set_end();
}

extern "C" void mscharged_competitive_show_name(void* name, void* rank, void* record, const unsigned short* mii_name,
                                                const unsigned char* mii_data)
{
    auto* text = static_cast<TLTextInstance*>(name);
    // The record's text is in the game's colour unless it shows a title.
    auto* title = static_cast<TLTextInstance*>(record);
    if (title) Tint(title, std::nullopt);
    if (!text || !mii_name || !mii_data) return;
    // Play RANKED's walk is no set.
    int who = NoSetWalk() ? -1 : SetPlayer(mii_name, mii_data);
    const bool set = who >= 0;
    if (!set) who = RankedPlayer(mii_name, mii_data);
    if (who < 0) return;
    // The rows show the players' mariostrikers.gg rank and title (in its
    // colour there) instead of RANKED's rank and record, or nothing; a set's
    // also their profile names.
    if (auto* shown = static_cast<TLTextInstance*>(rank); shown && !Show(shown, who, Shown::Rank))
        shown->SetVisible(false);
    if (title && Show(title, who, Shown::Title)) Tint(title, sTitleColours[who]);
    else if (title) title->SetVisible(false);
    if (set) Show(text, who, Shown::Name);
}

extern "C" bool mscharged_competitive_fit_text(void* text, void* matrix)
{
    auto* instance = static_cast<TLTextInstance*>(text);
    if (!instance || !matrix) return false;
    const nlMatrix4& drawn = *static_cast<const nlMatrix4*>(matrix);
    if (instance->m_OverloadFlags & 0x8) return false;
    const ShownName* shown = nullptr;
    for (const ShownName& name : sShown)
        if (instance->m_wcUserString == name.text) shown = &name;
    if (!shown || !shown->text[0]) return false;
    const nlFont* font = FontOf(instance);
    const float width = float(Width(font, shown->text));
    const float fits = RoomFor(instance);
    if (font != shown->font || fits <= 0.0f || width <= fits) return false;
    // Smaller about the text's origin, which its alignment keeps in the box
    // (left, centre or right): the name's one row then spans its room.
    const float scale = fits / width;
    nlMatrix4 smaller, scaled;
    nlMakeScaleMatrix(smaller, scale, scale, 1.0f);
    nlMultMatrices(scaled, smaller, drawn);
    *static_cast<nlMatrix4*>(matrix) = scaled;
    instance->m_DrawOptions |= 0x1000; // one row, not wrapped at the box
    return true;
}

// The draft's choice of the match's simulation profile (tweak patch 0067):
// a set's game meets in RANKED, but puts no points (the WFC server keeps them
// off the boards), so it plays by the rules of a friend match.
extern "C" int mscharged_competitive_set_draft(const NetMessageDraft* message)
{
    if (!message || message->mMachineCount != 2) return 0;
    for (int machine = 0; machine < 2; ++machine)
        if (IsOpponent(message->mEntries[machine].mProfileId)) return 1;
    return 0;
}

extern "C" bool mscharged_competitive_leave_search(void)
{
    if (!sLeaveSearch) return false;
    sLeaveSearch = false;
    return true;
}

// QR2 (tweak patch 0065): while the walk's game searches RANKED, each change
// of its matchmaking state goes to the master server at once, not 10 seconds
// after the last heartbeat: the search waits for its own listing, and the
// opponent's for its reservation. The master server is Recharged's.
extern "C" int mscharged_competitive_announce_now(void)
{
    return sSetStage == CHARGED_SET_SEARCH ? 1 : 0;
}

// Host entry, between frames: the player asked for a rematch; the game waits
// for its answer in the main menu, not in the online menus (where a set's
// screens were). An accepted one goes on into RANKED from there.
extern "C" __attribute__((visibility("default"))) void charged_competitive_leave_online(void)
{
    if (OnSet()) return;
    sLeaveOnline = true;
    sLeaveWhy = "a rematch was asked";
}

extern "C" bool mscharged_competitive_leave_online(void)
{
    if (!sLeaveOnline || OnSet() || PopupOnTop()) return false;
    sLeaveOnline = false;
    std::fprintf(stderr, "Competitive: %s; the game leaves the online menus\n", sLeaveWhy);
    return true;
}

extern "C" void mscharged_competitive_search_back(void)
{
    // A set's search the player left: the host withdraws the player's Ready
    // to play! at once, and the opponent's game leaves the set.
    if (NoSetWalk() || sSetStage != CHARGED_SET_SEARCH) return;
    sSetStage = CHARGED_SET_LEFT;
    std::fputs("Competitive: the player left the set's search\n", stderr);
}

bool ChargedCompetitiveWalking() { return sSetStage != CHARGED_SET_NONE; }

bool ChargedCompetitiveSearchBackToOnlineMenu()
{
    if (!sWalkSearch) return false;
    if (!sWalkSearchSaid)
        std::fprintf(stderr, "%s: the RANKED search goes back to the online menu, not to the RANKED screen\n",
                     sWalkSearchWho);
    sWalkSearchSaid = true;
    return true;
}

extern "C" bool mscharged_competitive_take_main_menu(void)
{
    // Play RANKED's walk went online with the Mii the player's to choose, and
    // the game is back on the main menu (the Mii list's Back, a popup the
    // player answered): the way to RANKED stopped, and the next ONLINE is
    // Recharged's online menu again, not the game's Mii list. (TOURNAMENT's
    // walk stops there too, with its trophy: trophy_room.cpp.)
    if (sRankedWalk && sPlayerChoosesMii && TopScene() == SCENE_MAIN_MENU)
    {
        std::fputs("Ranked: the game went back to the main menu; the way to RANKED stopped\n", stderr);
        EndWalk();
        return false;
    }
    if (sSetStage != CHARGED_SET_BOOT || PopupOnTop()) return false;
    sSetStage = CHARGED_SET_MII;
    return true;
}

extern "C" int mscharged_competitive_mii_position(const int* official_indices, int count)
{
    if (sSetStage != CHARGED_SET_MII || PopupOnTop()) return -1;
    u16 index = 0;
    if (RFLSearchOfficialData(&sSetMii, &index))
        for (int position = 0; position < count; ++position)
            if (official_indices[position] == index)
            {
                sSetStage = CHARGED_SET_OVERLAY;
                return position;
            }
    // Not on this computer (a game the launcher did not start for the set),
    // or Play RANKED or TOURNAMENT without one: the player chooses the Mii,
    // and the login still goes on into RANKED (or the online menu).
    if (sRankedWalk) std::fputs("Ranked: the player chooses the Mii\n", stderr);
    else if (sRoomWalk) std::fputs("Trophy room: the player chooses the Mii\n", stderr);
    else std::fputs("Competitive: the set's Mii is not in the Mii database; the player chooses one\n", stderr);
    EnterLogin();
    sPlayerChoosesMii = true;
    return -1;
}

extern "C" bool mscharged_competitive_take_use(void)
{
    if (sSetStage != CHARGED_SET_OVERLAY || PopupOnTop()) return false;
    EnterLogin();
    return true;
}

// The set's game waits for DWC's friend list sync after the login before it
// searches (platform/login_sync_wait.h). The Korean game too: it builds the
// other releases' DWC (tweak patch 0069).
extern "C" bool mscharged_competitive_ranked_waits(void)
{
    if (sSetStage != CHARGED_SET_LOGIN || sRoomWalk) return false; // TOURNAMENT's walk searches nothing
    const bool syncing = DWC_GetState() == DWC_STATE_UPDATE_SERVERS;
    if (sLoginSync.Waits(syncing, mscharged::platform::LoginSyncWait::Clock::now())) return true;
    if (syncing)
        std::fprintf(stderr, "%s: DWC still syncs the friend list after %d s; the search starts anyway\n",
                     sRankedWalk ? "Ranked" : "Competitive",
                     int(mscharged::platform::LoginSyncWait::kLimit.count()));
    return false;
}

extern "C" bool mscharged_competitive_take_ranked(void)
{
    if (sSetStage != CHARGED_SET_LOGIN) return false;
    // TOURNAMENT's walk ends where the online menu begins (the login's own
    // way), the ranked walk where the retail search begins.
    if (sRoomWalk)
    {
        std::fputs("Trophy room: logged in; the game goes on into its online menu\n", stderr);
        EndWalk();
        return false;
    }
    EnterWalkSearch();
    if (sRankedWalk) EndWalk();
    else sSetStage = CHARGED_SET_SEARCH;
    return true;
}

// A set (or Play RANKED) that went while the player is in the online menu, or
// on the player count screen of its RANKED MATCH or FRIEND MATCH (tweak patch
// 0109): already logged in, it goes on into the RANKED search with the Mii in
// use. Asked while such a screen is at rest: a search the player starts from
// there keeps the retail way back.
extern "C" bool mscharged_competitive_take_online_menu(void)
{
    sWalkSearch = false;
    if (sSetStage != CHARGED_SET_BOOT || PopupOnTop()) return false;
    if (sRoomWalk)
    {
        EndWalk();
        return false;
    }
    EnterWalkSearch();
    if (sRankedWalk) EndWalk();
    else sSetStage = CHARGED_SET_SEARCH;
    return true;
}

extern "C" int mscharged_competitive_connection(unsigned first, unsigned second)
{
    // A set's search meets nobody but the opponent: not before the host's
    // rules are there, nor after the set ended until the search is left.
    if (sLeaveSearch) return 1;
    if (sSetStage != CHARGED_SET_SEARCH) return -1;
    if (!sPending) return 1;
    return IsOpponent(first) || IsOpponent(second) ? 0 : 1;
}

namespace {
// A set's answer to the game's popup `type`, -1 for the player's own.
int SetPopupAnswer(int type)
{
    // Only while the walk drives the screens: not once the set is over,
    // failed or left, not while the player chooses the Mii, and in a running game not
    // before the walk took the main menu. Never a popup that deletes what the
    // player keeps (the Mii's online profile, a friend).
    if (!OnSet() || sSetStage == CHARGED_SET_OVER || sSetStage == CHARGED_SET_FAILED || sSetStage == CHARGED_SET_LEFT
        || sPlayerChoosesMii
        || (sSetStage == CHARGED_SET_BOOT && sStartedInGame) || type == POPUP_PROFILE_UNLINK_WARNING
        || type == POPUP_NETWORK_DELETE_FRIEND)
        return -1;
    switch (type)
    {
    case POPUP_LOW_BATTERY:
    case POPUP_PROFILE_MII_DELETION_WARNING: // a Mii's first time online
    case POPUP_ONLINE_NO_COPY:               // the online save is new
        return 0;
    default:
        // Play RANKED or TOURNAMENT: the walk stops, and the player answers.
        if (NoSetWalk())
        {
            std::fprintf(stderr, sRankedWalk ? "Ranked: popup %d stops the walk to RANKED\n"
                                             : "Trophy room: popup %d stops the walk to the online menu\n",
                         type);
            EndWalk();
            return -1;
        }
        std::fprintf(stderr, "Competitive: popup %d ended the set\n", type);
        sSetPopup = type;
        sSetStage = CHARGED_SET_FAILED;
        return 0;
    }
}
} // namespace

extern "C" int mscharged_competitive_popup(int type)
{
    const int answer = SetPopupAnswer(type);
    // Else the network popup of a match the player forfeited (Recharged's
    // match menu): answered for them, back to the menus.
    return answer < 0 && ChargedMenuAnswersPopup(type) ? 0 : answer;
}

// The screens a set's game passes by itself (tweak patch 0057): the title and
// the main menu once the set is on its way; once the main menu went online
// also the Mii list, the Mii's card, the navigation bar and the popups over
// the Mii screens. The Connecting screen and the draft stay. While the walk
// is on one of them, the menu sounds are silent.
extern "C" void mscharged_tweak_set_menus_quiet(bool quiet);
extern "C" bool mscharged_tweak_title_pending(void);
extern "C" bool mscharged_competitive_hides_scene(unsigned long scene)
{
    static const unsigned long kTitle = nlStringLowerHash("art/fe/sms2_start.fen");
    static const unsigned long kMainMenu = nlStringLowerHash("art/fe/main_menu_v3.fen");
    static const unsigned long kMiiSelect = nlStringLowerHash("art/fe/online_mii_select.fen");
    static const unsigned long kMiiCard = nlStringLowerHash("art/fe/online_mii_select_overlay.fen");
    static const unsigned long kNavigation = nlStringLowerHash("art/fe/fe_overlay.fen");
    static const unsigned long kPopup = nlStringLowerHash("art/fe/popup_menu.fen");
    const bool walking = sSetStage >= CHARGED_SET_BOOT && sSetStage <= CHARGED_SET_LOGIN && !sPlayerChoosesMii;
    if (!walking)
    {
        mscharged_tweak_set_menus_quiet(false);
        return false;
    }
    const bool online = sSetStage >= CHARGED_SET_MII; // the main menu went online
    const int top = TopScene();
    GameSceneManager* manager = GameSceneManager::Instance();
    const bool overMii = manager
        && (manager->IsOnStack(SCENE_ONLINE_MII_SELECT) || manager->IsOnStack(SCENE_ONLINE_MII_SELECT_OVERLAY));
    // TOURNAMENT's walk: the main menu goes its own way out (its ball, the
    // navigation's doors, behind which the camera cuts to the trophy room's
    // trophy); then the Mii list, its card, their popups and the navigation
    // pass unseen and silent, and the Connecting screen shows over the trophy.
    if (sRoomWalk)
    {
        mscharged_tweak_set_menus_quiet(online && top != SCENE_ONLINE_LOGIN && (top != SCENE_POPUP_MENU || overMii));
        if (!online) return false;
        if (scene == kNavigation)
        {
            const SHNavigation* navigation = GetNavigationScene();
            return !navigation || !navigation->mTransitionPlaying;
        }
        return scene == kMiiSelect || scene == kMiiCard || (scene == kPopup && top == SCENE_POPUP_MENU && overMii);
    }
    mscharged_tweak_set_menus_quiet(top == SCENE_TITLE || top == SCENE_MAIN_MENU
                                    || (online && top != SCENE_ONLINE_LOGIN && (top != SCENE_POPUP_MENU || overMii)));
    // The title only while the set passes it (a title already passed stays
    // the player's).
    if (scene == kTitle) return mscharged_tweak_title_pending();
    if (scene == kMainMenu) return true;
    if (!online) return false;
    return scene == kMiiSelect || scene == kMiiCard || scene == kNavigation
        || (scene == kPopup && top == SCENE_POPUP_MENU && overMii);
}

extern "C" void mscharged_competitive_back_from_game(void)
{
    if (sSetStage == CHARGED_SET_SEARCH || sSetStage == CHARGED_SET_PLAYING) sSetStage = CHARGED_SET_OVER;
}

extern "C" const MschargedCompetitiveSettings* mscharged_competitive_begin(void)
{
    sActive = Applies();
    sOfficialActive = !sActive && OfficialApplies();
    if (sActive && sSetStage == CHARGED_SET_SEARCH) sSetStage = CHARGED_SET_PLAYING;
    if (sActive)
    {
        sMatch = sRules;
        ++sSetups;
    }
    else if (sOfficialActive)
        sOfficialMatch = sSearch;
    const ChargedCompetitiveRules* rules = PlayedRules();
    if (!rules) return nullptr;
    sSettings = {rules->skill, rules->limit, rules->time, rules->goals, rules->games};
    return &sSettings;
}

// The loading screen (tweak patch 0116) is made before the match's setup
// above, while the game's settings still say RANKED's own series (a best of
// 3): it asks here for the series the setup will give the match, the same
// rules mscharged_competitive_begin takes, without taking them.
extern "C" int mscharged_competitive_series_games(int games)
{
    const ChargedCompetitiveRules* rules = DraftRules();
    return rules ? rules->games : games;
}

// A replay of a set's match (match_replay.cpp) plays by the set's tweaks it
// recorded, whatever set (or none) this game is in.
static bool sReplaying = false;
static unsigned sReplayTweaks = 0;

extern "C" void mscharged_competitive_replay(bool replaying, unsigned int tweaks)
{
    sReplaying = replaying;
    sReplayTweaks = tweaks;
}

// The set's tweaks the match under way plays by, for its recording; 0 outside
// a set's match.
extern "C" unsigned int mscharged_competitive_match_tweaks(void)
{
    const ChargedCompetitiveRules* rules = PlayedRules();
    return rules ? rules->tweaks : 0;
}

// Tweak patch 0082: this online match plays a set's rules (from its start
// through the screens after it).
extern "C" bool mscharged_competitive_set_game(void) { return sActive && RankedOnline(); }

// Tweak patch 0104: this online match plays by the server's rules, a set's
// or the official RANKED ones: they say its tweaks, not the players.
extern "C" bool mscharged_competitive_ruled_game(void) { return PlayedRules() && RankedOnline(); }

extern "C" bool mscharged_competitive_tweak(int tweak)
{
    if (tweak < 0 || tweak >= 32) return false;
    if (sReplaying) return (sReplayTweaks >> tweak) & 1u;
    const ChargedCompetitiveRules* rules = PlayedRules();
    return rules && ((rules->tweaks >> tweak) & 1u);
}

// The set's rules have Mirror match and this RANKED match's draft is against
// the set's opponent (outside a set: the official rules have it): the captain
// the other player picked stays available. The host's rules (the search's),
// as the match is not set up yet.
extern "C" bool mscharged_competitive_draft_mirror(void)
{
    const ChargedCompetitiveRules* rules = DraftRules();
    return rules && ((rules->tweaks >> MSCHARGED_TWEAK_MIRROR_MATCH) & 1u);
}

// The set's rules (or the official ones) have no Defence priority (the home
// side wins the ball contests): in this RANKED draft the player away drafts
// first (tweak patch 0084). The rules as above, by the draft the game has; a
// set's draft host asks mscharged_competitive_set_away_first instead.
extern "C" bool mscharged_competitive_draft_away_first(void)
{
    const ChargedCompetitiveRules* rules = DraftRules();
    return rules && !((rules->tweaks >> MSCHARGED_TWEAK_FAIR_BALL_CONTESTS) & 1u);
}

// The draft host sends `message`, a set's draft (tweak patch 0117), whose
// rules have no Defence priority: the player away drafts first (0084). The
// host decides before any machine has the draft, so the draft the game has
// is still the one before (none in a game's first draft), and DraftRules
// would read the official RANKED rules (or none) in place of the set's. This
// reads the set's own, as mscharged_competitive_set_side does.
extern "C" bool mscharged_competitive_set_away_first(const NetMessageDraft* message)
{
    return mscharged_competitive_set_draft(message) && SetAwayFirst();
}

// A RANKED match outside a set by official rules without Defence priority:
// the higher ELO (tweak patch 0105) drafts first and plays away, as the
// player with a set's first pick does, and the lower ELO plays at home. Each
// machine orders its draft and swaps the sides at the game start by it,
// whatever the draft host says (tweak patch 0112).
extern "C" bool mscharged_competitive_ranked_away_first(void)
{
    return OfficialApplies() && mscharged_competitive_draft_away_first();
}

// The side the match will give the RANKED draft's team `team` (0 home, 1 away),
// for the draft screen's HOME and AWAY (tweak patch 0118, issue #216).
// StartNetworkedGame puts the draft's first team at home unless the sides
// swap: a set's game swaps them so that this player plays on the set's side
// (tweak patch 0079), RANKED by official rules without Defence priority swaps
// them by each machine's own rules (0112). -1 outside a draft of two RANKED
// teams (the game's online tournament has its own sides), and for a set's
// player whose draft is not against the set's opponent: the draft host's
// game start decides that one.
extern "C" int mscharged_competitive_draft_team_side(int team)
{
    NetworkDraft* draft = NetworkDraft::Instance();
    const GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    if ((team != 0 && team != 1) || !draft || !info || !g_pNetworkSession || !info->mIsOnlineMode
        || !info->mOnlineRankedMatch || g_pNetworkSession->mCupMode || draft->mTeamCount != 2)
        return -1;
    // Before the game start: StartNetworkedGame then puts the teams in the
    // sides' order.
    if (draft->mState < NET_DRAFT_CAPTAINS || draft->mState > NET_DRAFT_FINAL_COUNTDOWN) return -1;
    const int own = draft->mMyTeamIndex;
    if (own != 0 && own != 1) return -1;
    bool swap = false;
    const int wanted = mscharged_competitive_set_side();
    if (wanted >= 0)
    {
        if (!mscharged_competitive_set_draft(&draft->GetDraftMessage())) return -1;
        // Unswapped, this machine's team plays on the side of its place in
        // the draft (the first at home).
        swap = wanted != own;
    }
    else
        swap = mscharged_competitive_ranked_away_first();
    return swap ? 1 - team : team;
}

// Mirror match for the tweak's hooks (game_tweaks.cpp): from the set's draft
// (both teams may then have one captain) through the screens after its
// match, which keeps the rules it started with. Only in RANKED: once the
// game leaves online play, Mirror match is the player's own setting again.
// A replay of such a match (a file or one watched live) plays offline, by
// the rules it recorded: it loads its teams as the players' games did, the
// away team in the away kit.
extern "C" bool mscharged_competitive_mirror_match(void)
{
    if (sReplaying) return (sReplayTweaks >> MSCHARGED_TWEAK_MIRROR_MATCH) & 1u;
    if (!RankedOnline()) return false;
    const ChargedCompetitiveRules* rules = PlayedRules();
    return mscharged_competitive_draft_mirror() || (rules && ((rules->tweaks >> MSCHARGED_TWEAK_MIRROR_MATCH) & 1u));
}

// The side whose team wears the away kit in a mirror match (tweak patch
// 0062). Offline, one screen shows both teams: the away team's. In a set's
// mirror match each player sees their own team in its usual kit (the
// players' choice, 2026-11-02): from the match's start the opponent's side.
// In the draft, whose screens show this player's team on side 0, side 1.
// A replay has no team of its own: as offline, the away team's.
extern "C" int mscharged_competitive_mirror_dressed_side(void)
{
    if (sReplaying || !mscharged_competitive_mirror_match()) return 1;
    const NetworkDraft* draft = NetworkDraft::Instance();
    if (draft && draft->mState >= NET_DRAFT_CAPTAINS && draft->mState <= NET_DRAFT_FINAL_COUNTDOWN) return 1;
    const short side = LocalSide();
    return side == 0 || side == 1 ? 1 - side : 1;
}

extern "C" bool mscharged_competitive_cheats(int* stadium, int* player, int* powerup)
{
    const ChargedCompetitiveRules* rules = PlayedRules();
    if (!rules) return false;
    if (stadium) *stadium = rules->stadium_cheat;
    if (player) *player = rules->player_cheat;
    if (powerup) *powerup = rules->powerup_cheat;
    return true;
}

extern "C" int mscharged_competitive_stadium(int stadium)
{
    const ChargedCompetitiveRules* rules = DraftRules();
    return rules && rules->stadium >= 0 && rules->stadium <= STAD_SAND_TOMB ? rules->stadium : stadium;
}
