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
// (charged_configure_display_names, tweak patch 0059), made to fit the row;
// RANKED's outside a set show the players' Discord usernames, the opponent's
// once the draft has their WFC profile.
// A set is unranked: in place of RANKED's rank and record the rows show the
// players' rank and title on mariostrikers.gg, the community's site for rated
// play (charged_configure_display_standings), or nothing. So do RANKED's rows
// outside a set (charged_configure_ranked_opponent): this player's from the
// search on, the opponent's once the draft has their WFC profile. Nothing
// sent changes. Both show the players' flags after
// their names, as Recharged's menus do (charged_configure_display_flags, tweak
// patch 0119), and their titles as the site does, over their glow (tweak patch
// 0135).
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
#include "platform/draft_rows.h"
#include "platform/front_end_text.h"
#include "platform/host_metadata.h"
#include "platform/login_sync_wait.h"
#include "platform/menu_snapshot.h"
#include "platform/party_numbers.h"
#include "platform/queue_match.h"
#include "platform/ranked_ticket.h"
#include "platform/row_picture.h"
#include "platform/title_picture.h"

#include "Game/FE/FrontendSceneCatalog.h"
#include "Game/FE/feManager.h"
#include "Game/FE/fePopupMenu.h"
#include "Game/GameInfo.h"
#include "Game/GameSceneManager.h"
#include "Game/MiiManager.h"
#include "Game/NetworkDebug.h"
#include "Game/NetworkDraft.h"
#include "Game/NetworkLobby.h"
#include "Game/NetworkMessages.h"
#include "Game/NetworkPeer.h"
#include "Game/NetworkSession.h"
#include "Game/OnlineMatchmaking.h"
#include "Game/SH/SHNavigation.h"
#include "Game/SH/SHOnlineMatchmakingDraft.h"
#include "Game/SH/SHOnlinePlayerCount.h"
#include "NL/gl/glDraw2.h"
#include "NL/gl/glMatrix.h"
#include "NL/gl/glMemory.h"
#include "NL/gl/glState.h"
#include "NL/gl/glTexture.h"
#include "NL/gl/glTextureManager.h"
#include "NL/glx/glxTexture.h"
#include "NL/nlMemory.h"
#include "NL/nlString.h"
#include "NL/platvmath.h"
#include "mscharged_competitive.h"
#include "mscharged_replay.h"
#include "mscharged_tweaks.h"
#include "overlay/flags.h"

#include <RVLFaceLib/RFL_Database.h>
#include <dwc/dwc_login.h>
#include <dwc/dwc_main.h>
#include <dwc/dwc_report.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <new>
#include <optional>
#include <utility>

extern "C" void mscharged_tweak_set_end(void);

namespace
{
using mscharged::platform::DrawRowTexture;
using mscharged::platform::FontHas;
using mscharged::platform::FontOf;
using mscharged::platform::TextWidth;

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
// RANKED searches left because the official rules changed during them
// (mscharged_competitive_rules_changed).
unsigned sRulesLeft = 0;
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
// The party's local player 2: their WPAD channel, -1 for none
// (charged_configure_competitive_guest).
int sGuestPad = -1;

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

// The draft `message` is a set's between two parties on three or four
// machines (tweak patch 0131; below).
bool TeamDraft(const NetMessageDraft& message);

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
    // Tweak patch 0131: a set of two parties, each machine one of its players.
    if (TeamDraft(message)) return true;
    if (message.mMachineCount != 2) return false;
    for (int machine = 0; machine < 2; ++machine)
        if (IsOpponent(message.mEntries[machine].mProfileId)) return true;
    return false;
}

bool Applies() { return sPending && RankedOnline() && AgainstOpponent(); }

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
unsigned sTitleColours[2]{}, sTitleGlows[2]{kChargedNoTitleGlow, kChargedNoTitleGlow};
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
    bool opponent = false, partner = false;
    NetworkDraft* draft = NetworkDraft::Instance();
    if (draft && draft->mState != NET_DRAFT_IDLE)
    {
        const NetMessageDraft& message = draft->GetDraftMessage();
        for (int machine = 0; machine < message.mMachineCount && machine < 4; ++machine)
        {
            const NetworkDraftMachineInfo& entry = message.mEntries[machine];
            if (entry.mMachineIndex == message.mMachineIndex || !SameMii(name, mii, entry.mName, entry.mMiiData))
                continue;
            (IsOpponent(entry.mProfileId) ? opponent : partner) = true;
        }
    }
    // A party's other players go by their Mii's name.
    if (partner || own == opponent) return -1;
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

// The stadium the host gave for the RANKED match whose draft goes on
// (charged_configure_ranked_stadium): against this WFC profile (0: none given).
unsigned sStadiumOpponent = 0;
int sStadium = 0;

// The other machine's WFC profile while this machine hosts a RANKED draft
// outside a set whose stadium is left to chance, 0 none. The draft's end
// takes the stadium (SendGameStartToEveryone).
unsigned StadiumDraft()
{
    const unsigned opponent = DraftOpponent();
    if (!opponent || Applies()) return 0;
    const int state = NetworkDraft::Instance()->mState;
    if (state < NET_DRAFT_CAPTAINS || state > NET_DRAFT_FINAL_COUNTDOWN) return 0;
    NetworkMachineRoster* roster = g_pNetworkSessionBase ? g_pNetworkSessionBase->GetMachineRoster() : nullptr;
    if (!roster || roster->GetLocalMachineIndex() != 0) return 0;
    const ChargedCompetitiveRules* rules = DraftRules();
    return rules && rules->stadium >= 0 ? 0 : opponent;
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

// Which player a row's Mii is, of a set or outside one (Play RANKED's walk is
// no set): 0 this player, 1 the opponent, -1 none the host gave.
int RowPlayer(const unsigned short* name, const unsigned char* mii)
{
    const int who = NoSetWalk() ? -1 : SetPlayer(name, mii);
    return who >= 0 ? who : RankedPlayer(name, mii);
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
    if (!length || room <= 0.0f || float(TextWidth(font, made)) <= room / kSmallestScale) return;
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
        if (float(TextWidth(font, cut)) <= room / kSmallestScale)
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

// The players' flags after their names (charged_configure_display_flags):
// this player's (0) and the opponent's (1), RGBA as the host gave them.
constexpr int kFlagWidth = int(kChargedDisplayFlagWidth), kFlagHeight = int(kChargedDisplayFlagHeight);
unsigned char sFlags[2][kFlagWidth * kFlagHeight * 4]{};
bool sHasFlag[2]{};
unsigned sFlagsVersion = 1;

// Their textures, made in the front end's resource pool with the Mii icons'
// (MiiManager) and gone with them: two for each player, one shown while the
// other is written. A flag sits in a light border, as in Recharged's menus:
// kFlagEdge texels about it, the outer one clear (the border's soft edge).
constexpr int kFlagEdge = 2;
constexpr int kFlagTextureWidth = kFlagWidth + 2 * kFlagEdge, kFlagTextureHeight = kFlagHeight + 2 * kFlagEdge;
static_assert(kFlagTextureWidth % 4 == 0 && kFlagTextureHeight % 4 == 0, "RGB5A3 tiles are 4 x 4 texels");
constexpr unsigned kFlagTextureBytes = kFlagTextureWidth * kFlagTextureHeight * 2;
struct FlagTexture
{
    unsigned long id;
    PlatTexture* texture;
    unsigned char* texels;
};
FlagTexture sFlagTextures[2][2]{};
bool sFlagTexturesMade = false;
unsigned sFlagTextureVersion[2]{}; // the flag each player's shown texture has
int sFlagTextureShown[2]{};

// The rows' texts that show one of the players (mscharged_competitive_show
// _name), their names and their titles: the text, the string it was given, and
// whose it is. A row keeps its texts while its screen lasts: two looks (off,
// over) of at most four rows.
struct RowText
{
    const TLTextInstance* text;
    const unsigned short* string;
    int who;
};
struct RowTexts
{
    RowText entries[8];

    void Note(const TLTextInstance* text, int who)
    {
        RowText* free = nullptr;
        for (RowText& entry : entries)
        {
            if (entry.text == text)
            {
                entry = who < 0 ? RowText{} : RowText{text, text->m_wcUserString, who};
                return;
            }
            if (!entry.text && !free) free = &entry;
        }
        if (who < 0) return;
        // More texts than rows can have: the oldest goes.
        if (!free)
        {
            std::memmove(&entries[0], &entries[1], sizeof entries - sizeof entries[0]);
            free = &entries[std::size(entries) - 1];
        }
        *free = RowText{text, text->m_wcUserString, who};
    }

    // Whose `text` is, showing what it was given, -1 nobody's.
    int Of(const TLTextInstance* text) const
    {
        if (text->m_OverloadFlags & 0x8) return -1;
        for (const RowText& entry : entries)
            if (entry.text == text) return entry.string == text->m_wcUserString ? entry.who : -1;
        return -1;
    }
};
RowTexts sNameTexts{}, sTitleTexts{};

// The flag player `who`'s name has after it in RANKED: -1 none.
int FlagOf(const TLTextInstance* text)
{
    if (!sFlagTexturesMade || !RankedOnline()) return -1;
    const int who = sNameTexts.Of(text);
    return who >= 0 && sHasFlag[who] ? who : -1;
}

// The flag's size after a name of `font`, in its units, 4:3: as Recharged's
// menus size theirs (kFlagHeightPerNameSize), by the font's size, its line
// height (Height, ascent to descent: what an ImGui font's size is). A glyph's
// RenderAscent is no measure of the capitals: it is the whole font's ascent
// (room for accents) and its outline, about 1.4 times their height.
struct FlagSize
{
    float height, width, gap;
};
FlagSize FlagSizeFor(const nlFont* font)
{
    float size = float(font->m_Metrics.Height);
    if (size <= 0.0f) size = float(font->m_Metrics.Ascent);
    const float height = size * mscharged::overlay::kFlagHeightPerNameSize;
    return {height, height * 4.0f / 3.0f, size * mscharged::overlay::kFlagGapPerNameSize};
}

// The room a name's flag takes after it, in its font's units; 0 none.
float FlagRoom(const TLTextInstance* text)
{
    if (FlagOf(text) < 0) return 0.0f;
    const nlFont* font = FontOf(text);
    if (!font) return 0.0f;
    const FlagSize size = FlagSizeFor(font);
    return size.gap + size.width;
}

// A texel of RGB5A3 (big-endian, as GX reads it).
unsigned short Rgb5a3(const unsigned char* rgba)
{
    if (rgba[3] >= 0xE0) return 0x8000 | (rgba[0] >> 3) << 10 | (rgba[1] >> 3) << 5 | rgba[2] >> 3;
    return (rgba[3] >> 5) << 12 | (rgba[0] >> 4) << 8 | (rgba[1] >> 4) << 4 | rgba[2] >> 4;
}

// Player `who`'s flag in its border into `texels`, in GX's 4 x 4 tiles.
void WriteFlag(int who, unsigned char* texels)
{
    static constexpr unsigned char kClear[4]{0, 0, 0, 0}, kBorder[4]{240, 240, 240, 150};
    unsigned char* out = texels;
    for (int tileY = 0; tileY < kFlagTextureHeight; tileY += 4)
        for (int tileX = 0; tileX < kFlagTextureWidth; tileX += 4)
            for (int y = tileY; y < tileY + 4; ++y)
                for (int x = tileX; x < tileX + 4; ++x)
                {
                    const int fx = x - kFlagEdge, fy = y - kFlagEdge;
                    const bool inside = fx >= 0 && fx < kFlagWidth && fy >= 0 && fy < kFlagHeight;
                    // The border: the ring next to the flag, without its
                    // corners (rounded).
                    const bool ringX = x == kFlagEdge - 1 || x == kFlagTextureWidth - kFlagEdge;
                    const bool ringY = y == kFlagEdge - 1 || y == kFlagTextureHeight - kFlagEdge;
                    const bool onX = x >= kFlagEdge - 1 && x <= kFlagTextureWidth - kFlagEdge;
                    const bool onY = y >= kFlagEdge - 1 && y <= kFlagTextureHeight - kFlagEdge;
                    const bool border = !inside && onX && onY && !(ringX && ringY);
                    const unsigned char* rgba =
                        inside ? &sFlags[who][(fy * kFlagWidth + fx) * 4] : border ? kBorder : kClear;
                    const unsigned short texel = Rgb5a3(rgba);
                    *out++ = u8(texel >> 8);
                    *out++ = u8(texel);
                }
}

// The texture showing player `who`'s flag now (written anew when the host
// gave another).
unsigned long FlagTextureOf(int who)
{
    if (sFlagTextureVersion[who] != sFlagsVersion)
    {
        const int next = 1 - sFlagTextureShown[who];
        FlagTexture& flag = sFlagTextures[who][next];
        WriteFlag(who, flag.texels);
        flag.texture->Prepare();
        sFlagTextureShown[who] = next;
        sFlagTextureVersion[who] = sFlagsVersion;
    }
    return sFlagTextures[who][sFlagTextureShown[who]].id;
}

// The players' titles as mariostrikers.gg shows them (tweak patch 0135): a
// picture of each, two textures for each player as for the flags, made with
// them. Its texels are the host's memory, from its first picture on: room for
// the longest title, as the renderer may still read them when the next one
// is made.
constexpr int kTitleTextureWidth = 1024, kTitleTextureHeight = 128;
constexpr std::size_t kTitleTextureBytes = std::size_t(kTitleTextureWidth) * kTitleTextureHeight * 4;
struct TitleTexture
{
    unsigned long id;
    PlatTexture* texture;
    unsigned char* texels; // aligned as GX wants them, in `memory`
    void* memory;
};
TitleTexture sTitleTextures[2][2]{};
int sTitleTextureShown[2]{};
// What each player's shown picture was made of (0: none yet), and where it is
// drawn from the title's first letter.
std::uint64_t sTitleMade[2]{};
mscharged::platform::TitlePlace sTitlePlace[2]{};
// The title FERender draws now: whose (-1: no title), its font, and its
// letters so far with their pages and where the first one is.
struct TitleDrawn
{
    int who = -1;
    const nlFont* font = nullptr;
    unsigned letters = 0, pages = 0;
    float x = 0.0f, y = 0.0f;
    mscharged::platform::TitleLetter letter[kNameUnits + 4];
    mscharged::platform::FontPage page[16];
} sTitleDrawn;

// The picture of sTitleDrawn's letters in the player's title's look: its
// texture, or 0 without memory for it.
unsigned long TitleTextureNow()
{
    const TitleDrawn& drawn = sTitleDrawn;
    const int who = drawn.who;
    // FNV-1a over what it is made of.
    std::uint64_t made = 0xCBF29CE484222325u;
    const auto add = [&](std::uint64_t value) { made = (made ^ value) * 0x100000001B3u; };
    for (unsigned n = 0; n < drawn.letters; ++n)
    {
        const auto& letter = drawn.letter[n];
        add(reinterpret_cast<std::uintptr_t>(letter.page->texels));
        for (const int value : {letter.u, letter.v, letter.width, letter.height, letter.x, letter.y})
            add(std::uint64_t(unsigned(value)));
    }
    add(sTitleColours[who]);
    add(sTitleGlows[who]);
    if (made == sTitleMade[who]) return sTitleTextures[who][sTitleTextureShown[who]].id;

    const float size = float(drawn.font->m_Metrics.Height);
    const auto place = mscharged::platform::PlaceTitle(drawn.letter, drawn.letters, size);
    if (place.width <= 0 || place.width > kTitleTextureWidth || place.height > kTitleTextureHeight) return 0;
    const int next = 1 - sTitleTextureShown[who];
    TitleTexture& title = sTitleTextures[who][next];
    if (!title.memory)
    {
        constexpr std::size_t kAlign = 32;
        title.memory = ChargedNativeMetadataAllocate(kTitleTextureBytes + kAlign);
        if (!title.memory) return 0;
        title.texels = reinterpret_cast<unsigned char*>(
            (reinterpret_cast<std::uintptr_t>(title.memory) + kAlign - 1) & ~(kAlign - 1));
    }
    std::optional<std::uint32_t> glow;
    if (sTitleGlows[who] != kChargedNoTitleGlow) glow = sTitleGlows[who];
    try
    {
        mscharged::platform::DrawTitle(drawn.letter, drawn.letters, size, sTitleColours[who], glow, place,
                                       title.texels);
    }
    catch (const std::bad_alloc&)
    {
        return 0;
    }
    title.texture->CreateWithMemory(place.width, place.height, GXTex_RGBA8, 1, title.texels);
    title.texture->Prepare();
    sTitleTextureShown[who] = next;
    sTitlePlace[who] = place;
    sTitleMade[who] = made;
    return title.id;
}

// The last text FERender drew smaller (mscharged_competitive_fit_text), and
// how much.
const TLTextInstance* sFitText = nullptr;
float sFitScale = 1.0f;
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
    // A draft that is over (or another one) forgets a stadium not used.
    const unsigned stadium_for = StadiumDraft();
    if (sStadiumOpponent != stadium_for) sStadiumOpponent = 0;
    s.ranked_stadium_for = sStadiumOpponent ? 0 : stadium_for;
    s.ranked_rules_left = sRulesLeft;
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

// Host entry, between frames: the player's party has a local player 2 (who
// held + on a second controller), on WPAD channel `pad`; -1 for none.
extern "C" __attribute__((visibility("default"))) void charged_configure_competitive_guest(int pad)
{
    sGuestPad = pad >= 0 && pad < 4 ? pad : -1;
}

// The walk's RANKED search starts here (tweak patches 0056, 0109), as the
// player count screen's ONE PLAYER would; a set's with the party's local
// player 2 as its TWO PLAYERS and the guest's controller screen would: the
// guest on their controller, the player on the one the menus follow (the
// lowest other one if that is the guest's). RANKED then meets only Wiis with
// two players (NetworkLobby's match flags; a set of two against one drops
// that, see mscharged_competitive_match_flags), each machine one team. Play
// RANKED stays one against one (the host offers it only without P2).
namespace
{
int TeamGames();
bool Coop();
}

extern "C" void mscharged_competitive_initialize_online_match(void)
{
    const int guest = NoSetWalk() ? -1 : sGuestPad;
    InitializeOnlineMatch(guest >= 0, false, true);
    // Tweak patch 0131: a set of two parties on three or four computers
    // searches until all of its games are there.
    if (!NoSetWalk() && TeamGames())
    {
        gOnlineMaxMatchmakingEntries = TeamGames();
        std::fprintf(stderr, "Competitive: the set's search waits for its %d games\n", TeamGames());
    }
    if (guest < 0) return;
    int player = int(gFEControllerIndex);
    if (player == guest || player < 0 || player > 3) player = guest == 0 ? 1 : 0;
    gOnlineLocalControllerIndices[0] = player;
    gOnlineLocalControllerIndices[1] = guest;
    FrontEnd::SetControllerState();
    std::fprintf(stderr, "Competitive: two players on this Wii, controllers %d and %d\n", player + 1, guest + 1);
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

// Host entry, between frames: the set's players' profile names, or outside a
// set RANKED's (UTF-16, at most 32 units, the characters the game's screens
// can show): this player's and the opponent's; null or empty for a player who
// keeps the Mii name. Both null: none (the set or RANKED ended).
extern "C" __attribute__((visibility("default"))) void charged_configure_display_names(const unsigned short* own,
                                                                                       const unsigned short* opponent)
{
    CopyText(sNames[0], own);
    CopyText(sNames[1], opponent);
    ++sNamesVersion;
}

// A set's sides by their players' profile names (charged_configure_display_teams):
// this player's side (0) and the other (1), each its leader and its second
// player; empty for none. Only the replays' stats read them.
namespace
{
unsigned short sTeams[2][2][kNameUnits + 1]{};
bool sTeamsGiven = false;
} // namespace

// Host entry, between frames: a set's sides by their players' profile names
// (UTF-16, as the names): this player's side's leader and second player (a
// party's partner), then the other side's; null or empty for none (a side of
// one, a local player 2, the CPU of a co-op set). All null: none (the set
// ended).
extern "C" __attribute__((visibility("default"))) void charged_configure_display_teams(
    const unsigned short* own_leader, const unsigned short* own_partner, const unsigned short* other_leader,
    const unsigned short* other_partner)
{
    CopyText(sTeams[0][0], own_leader);
    CopyText(sTeams[0][1], own_partner);
    CopyText(sTeams[1][0], other_leader);
    CopyText(sTeams[1][1], other_partner);
    sTeamsGiven = own_leader || own_partner || other_leader || other_partner;
}

// Host entry, between frames: the set's players' rank and title on
// mariostrikers.gg (UTF-16, at most 32 units, as the names) and the title's
// colour and glow there (0xRRGGBB, kChargedNoTitleGlow for no glow), this
// player's and the opponent's; null or empty for none. The rows of the RANKED
// search and draft show them in place of RANKED's rank and record.
extern "C" __attribute__((visibility("default"))) void charged_configure_display_standings(
    const unsigned short* own_rank, const unsigned short* own_title, unsigned own_title_colour, unsigned own_title_glow,
    const unsigned short* opponent_rank, const unsigned short* opponent_title, unsigned opponent_title_colour,
    unsigned opponent_title_glow)
{
    CopyText(sRanks[0], own_rank);
    CopyText(sTitles[0], own_title);
    CopyText(sRanks[1], opponent_rank);
    CopyText(sTitles[1], opponent_title);
    sTitleColours[0] = own_title_colour;
    sTitleColours[1] = opponent_title_colour;
    sTitleGlows[0] = own_title_glow;
    sTitleGlows[1] = opponent_title_glow;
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

// Host entry, between frames: the stadium of the RANKED match against
// `opponent` whose draft this machine hosts, as the server drew it by both
// players' preferences.
extern "C" __attribute__((visibility("default"))) bool charged_configure_ranked_stadium(unsigned opponent, int stadium)
{
    if (!opponent || opponent != StadiumDraft() || stadium < 0 || stadium > STAD_TUTORIAL_FIELD) return false;
    sStadiumOpponent = opponent;
    sStadium = stadium;
    return true;
}

// Host entry, between frames: the players' flags whose standings were given
// (this player's and the opponent's), RGBA of `width` x `height`
// (kChargedDisplayFlagWidth x kChargedDisplayFlagHeight); null for none. The
// RANKED rows show them after the players' names.
extern "C" __attribute__((visibility("default"))) void charged_configure_display_flags(const unsigned char* own_rgba,
                                                                                       const unsigned char* opponent_rgba,
                                                                                       unsigned width, unsigned height)
{
    const bool fits = width == kChargedDisplayFlagWidth && height == kChargedDisplayFlagHeight;
    const unsigned char* given[2]{own_rgba, opponent_rgba};
    for (int who = 0; who < 2; ++who)
    {
        sHasFlag[who] = fits && given[who];
        if (sHasFlag[who]) std::memcpy(sFlags[who], given[who], sizeof sFlags[who]);
    }
    ++sFlagsVersion;
}

// Aurora (GXExtra.cpp): forgets the EFB copy made to `dest`, whose texture
// then is the memory there again.
extern "C" void GXDestroyCopyTex(void* dest);

namespace {
// The players' Discord pictures (charged_configure_display_pictures): this
// player's and the opponent's as the Mii icons' texture (RGB5A3), whether
// there is one, and a version for each change.
alignas(32) unsigned char sPictures[2][mscharged::platform::kRowPictureTextureBytes];
bool sHasPicture[2]{};
unsigned sPictureVersion[2]{};
// The rows of the RANKED search and draft fill MiiManager's icons 0 to 3,
// every frame: the picture each of them holds (who, version) and when it was
// asked last. An icon not asked for a while may hold another screen's Mii.
struct IconPicture
{
    int who = -1;
    unsigned version = 0;
    std::chrono::steady_clock::time_point asked{};
};
IconPicture sIcons[4];
constexpr auto kIconForgotten = std::chrono::milliseconds(250);
} // namespace

// Host entry, between frames: the Discord pictures of the set's or RANKED's
// players for its rows (tweak patch 0127), this player's and the opponent's,
// each 128 x 128 RGBA (FitRowPicture); null: none, the Mii stays.
extern "C" __attribute__((visibility("default"))) void charged_configure_display_pictures(const unsigned char* own,
                                                                                         const unsigned char* opponent)
{
    const unsigned char* given[2] = {own, opponent};
    for (int who = 0; who < 2; ++who)
    {
        sHasPicture[who] = given[who] != nullptr;
        if (given[who]) mscharged::platform::EncodeRowPicture(given[who], sPictures[who]);
        ++sPictureVersion[who];
    }
}

// Tweak patch 0127, as a row of the RANKED search or draft makes its Mii's
// icon `slot`: a set's or RANKED's player with a Discord picture has it there
// instead.
extern "C" bool mscharged_competitive_row_picture(const unsigned short* mii_name, const unsigned char* mii_data,
                                                  int slot)
{
    if (slot < 0 || slot >= int(std::size(sIcons)) || !mii_name || !mii_data) return false;
    IconPicture& icon = sIcons[slot];
    const auto now = std::chrono::steady_clock::now();
    if (now - icon.asked > kIconForgotten) icon.who = -1;
    icon.asked = now;
    GameSceneManager* manager = GameSceneManager::Instance();
    // (MiiManager::Instance() has no definition in the module.)
    MiiManager* miis = MiiManager::s_pInstance;
    int who = -1;
    if (manager && miis && manager->IsOnStack(SCENE_ONLINE_MATCHMAKING_DRAFT))
        who = RowPlayer(mii_name, mii_data);
    if (who < 0 || !sHasPicture[who])
    {
        // The game makes the Mii's icon there.
        icon.who = -1;
        return false;
    }
    if (icon.who == who && icon.version == sPictureVersion[who]) return true;
    // The texture's memory gets the picture, and Aurora draws it from there
    // instead of the Mii's EFB copy; the texture object made anew is loaded
    // again.
    void* buffer = miis->mIconBuffers[slot];
    std::memcpy(buffer, sPictures[who], sizeof(sPictures[who]));
    GXDestroyCopyTex(buffer);
    miis->mIconTextures[slot]->Prepare();
    icon.who = who;
    icon.version = sPictureVersion[who];
    // Said once for each picture given, not each time an icon is made again.
    static unsigned said[2] = {~0u, ~0u};
    if (said[who] != sPictureVersion[who])
    {
        said[who] = sPictureVersion[who];
        std::fprintf(stderr, "Competitive: a RANKED row shows %s Discord picture\n",
                     who == 0 ? "this player's" : "the opponent's");
    }
    return true;
}

// Match stats (match_stats.cpp): the set's players' profile names on the sides
// they play, home first; false outside a set's online match (RANKED's names
// are for its rows alone) or before its sides are set.
extern "C" bool mscharged_competitive_side_names(unsigned short (*names)[kNameUnits + 1])
{
    const short side = LocalSide();
    if (sRanked || side < 0 || (!sNames[0][0] && !sNames[1][0])) return false;
    for (int who = 0; who < 2; ++who)
    {
        unsigned short* to = names[who == 0 ? side : 1 - side];
        int n = 0;
        for (; n < kNameUnits && sNames[who][n]; ++n) to[n] = sNames[who][n];
        to[n] = 0;
    }
    return true;
}

// Match stats (match_stats.cpp): a set's sides by their players' profile
// names on the sides they play, home first, each its leader and its second
// player (empty: none); false outside a set's online match or before its
// sides are set.
extern "C" bool mscharged_competitive_side_teams(unsigned short (*leaders)[kNameUnits + 1],
                                                 unsigned short (*partners)[kNameUnits + 1])
{
    if (!sTeamsGiven || sRanked) return false;
    const short side = LocalSide();
    if (side < 0) return false;
    for (int team = 0; team < 2; ++team)
    {
        const int to = team == 0 ? side : 1 - side;
        CopyText(leaders[to], sTeams[team][0]);
        CopyText(partners[to], sTeams[team][1]);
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
// plays away, as the home side wins ball contests (tweak patch 0084).
extern "C" int mscharged_competitive_set_side(void)
{
    if (sSetStage == CHARGED_SET_NONE || NoSetWalk()) return -1;
    if (sSetSide >= 0) return sSetSide;
    // A co-op set: the players at home, the CPU away.
    if (Coop()) return 0;
    if (!sPending || (sRules.first_pick != 0 && sRules.first_pick != 1)) return -1;
    return sRules.first_pick;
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
    charged_configure_display_standings(nullptr, nullptr, 0, kChargedNoTitleGlow, nullptr, nullptr, 0, kChargedNoTitleGlow);
    charged_configure_display_flags(nullptr, nullptr, kChargedDisplayFlagWidth, kChargedDisplayFlagHeight);
    charged_configure_display_pictures(nullptr, nullptr);
    mscharged_tweak_set_end();
}

int mscharged::platform::DraftPlayer(const unsigned short* mii_name, const unsigned char* mii_data)
{
    return RowPlayer(mii_name, mii_data);
}

extern "C" void mscharged_competitive_show_name(void* name, void* rank, void* record, const unsigned short* mii_name,
                                                const unsigned char* mii_data)
{
    auto* text = static_cast<TLTextInstance*>(name);
    // The record's text is in the game's colour unless it shows a title.
    auto* title = static_cast<TLTextInstance*>(record);
    if (title)
    {
        Tint(title, std::nullopt);
        sTitleTexts.Note(title, -1);
    }
    if (!text) return;
    if (!mii_name || !mii_data)
    {
        sNameTexts.Note(text, -1);
        return;
    }
    const int who = RowPlayer(mii_name, mii_data);
    if (who < 0)
    {
        sNameTexts.Note(text, -1);
        return;
    }
    // The rows show the players' mariostrikers.gg rank and title (in its
    // colour there) instead of RANKED's rank and record, or nothing, and the
    // names the host gave (a set's profile names, RANKED's Discord usernames).
    if (auto* shown = static_cast<TLTextInstance*>(rank); shown && !Show(shown, who, Shown::Rank))
        shown->SetVisible(false);
    if (title && Show(title, who, Shown::Title))
    {
        Tint(title, sTitleColours[who]);
        sTitleTexts.Note(title, who);
    }
    else if (title) title->SetVisible(false);
    if (sNames[who][0]) Show(text, who, Shown::Name);
    // Its flag after the name it shows now.
    sNameTexts.Note(text, who);
}

extern "C" bool mscharged_competitive_fit_text(void* text, void* matrix)
{
    auto* instance = static_cast<TLTextInstance*>(text);
    sFitText = nullptr;
    if (!instance || !matrix) return false;
    const nlMatrix4& drawn = *static_cast<const nlMatrix4*>(matrix);
    if (instance->m_OverloadFlags & 0x8) return false;
    const ShownName* shown = nullptr;
    for (const ShownName& name : sShown)
        if (instance->m_wcUserString == name.text) shown = &name;
    // A name with its flag after it leaves the flag its room.
    const float flag = FlagRoom(instance);
    const unsigned short* string = instance->m_wcUserString;
    if ((!shown && flag <= 0.0f) || !string || !string[0]) return false;
    const nlFont* font = FontOf(instance);
    if (!font || (shown && font != shown->font)) return false;
    const float width = float(TextWidth(font, string));
    const float fits = RoomFor(instance) - flag;
    if (fits <= 0.0f || width <= fits) return false;
    // Smaller about the text's origin, which its alignment keeps in the box
    // (left, centre or right): the name's one row then spans its room.
    const float scale = fits / width;
    nlMatrix4 smaller, scaled;
    nlMakeScaleMatrix(smaller, scale, scale, 1.0f);
    nlMultMatrices(scaled, smaller, drawn);
    *static_cast<nlMatrix4*>(matrix) = scaled;
    instance->m_DrawOptions |= 0x1000; // one row, not wrapped at the box
    sFitText = instance;
    sFitScale = scale;
    return true;
}

// Tweak patch 0119: FERender drew `text` (with `matrix`, in `colour`, into
// `view`); a RANKED row's player's name gets their flag after it.
extern "C" void mscharged_competitive_name_flag(void* text, const void* matrix, const void* colour, void* view)
{
    const auto* instance = static_cast<const TLTextInstance*>(text);
    const float scale = instance == sFitText ? sFitScale : 1.0f;
    sFitText = nullptr;
    if (!instance || !matrix || !colour || !view) return;
    const int who = FlagOf(instance);
    const nlTextBox::StringDrawInfo& drawn = instance->m_DrawInfo;
    const unsigned short* string = instance->GetString();
    const nlFont* font = FontOf(instance);
    if (who < 0 || !font || drawn.pFont != font || drawn.RowCount != 1 || !string || !string[0] || scale <= 0.0f)
        return;
    // Where TLTextInstance::Render put the name's row (FlipY: y up): its box's
    // corner by the alignment, the row's start in it, and its baseline below
    // the row's top by the font's ascent.
    const unsigned long options = drawn.DrawOptions;
    const nlVector2& box = instance->m_OverloadedAttributes.BoxSize;
    const float boxX = (options & 0xF) == nlTextBox::AlignCenter ? -box.x / 2.0f
                     : (options & 0xF) == nlTextBox::AlignRight  ? -box.x
                                                                   : 0.0f;
    const float boxY = (options & 0xF0) == nlTextBox::VAlignCenter ? box.y / 2.0f
                     : (options & 0xF0) == nlTextBox::VAlignBottom ? box.y
                                                                    : 0.0f;
    const float leading = (options & nlTextBox::UseFullHeight) ? float(font->m_Metrics.InternalLeading) : 0.0f;
    const float baseline = boxY - float(drawn.YOffset) - float(font->m_Metrics.Ascent) - leading;
    const float end = boxX + float(drawn.Rows[0].XOffset) + float(TextWidth(font, string));
    // The flag (its size unchanged by a name drawn smaller), with its border,
    // in the middle of the name's line (ascent to descent), as in the menus.
    const FlagSize size = FlagSizeFor(font);
    const float texel = size.height / float(kFlagHeight) / scale;
    const float left = end + size.gap / scale - float(kFlagEdge) * texel;
    const float middle = baseline + float(font->m_Metrics.Ascent) - float(font->m_Metrics.Height) / 2.0f;
    const float top = middle + float(kFlagTextureHeight) * texel / 2.0f;
    const float right = left + float(kFlagTextureWidth) * texel;
    const float bottom = top - float(kFlagTextureHeight) * texel;
    DrawRowTexture(FlagTextureOf(who), left, top, right, bottom, matrix, static_cast<const nlColour*>(colour)->c[3],
                   view);
}

// Tweak patch 0135: FERender draws `text` next. A player's title is made a
// picture of its letters, which the font hands over instead of drawing them.
extern "C" void mscharged_competitive_title_begin(const void* text)
{
    const auto* instance = static_cast<const TLTextInstance*>(text);
    sTitleDrawn.who = instance && sFlagTexturesMade && RankedOnline() ? sTitleTexts.Of(instance) : -1;
    if (sTitleDrawn.who < 0) return;
    sTitleDrawn.font = FontOf(instance);
    sTitleDrawn.letters = sTitleDrawn.pages = 0;
    if (!sTitleDrawn.font) sTitleDrawn.who = -1;
}

extern "C" bool mscharged_competitive_title_letters(unsigned long texture, bool outline, const void* quads, int count)
{
    TitleDrawn& drawn = sTitleDrawn;
    if (drawn.who < 0 || !quads || count <= 0) return false;
    // A font's separate outline goes when its letters went.
    if (outline) return drawn.letters != 0;
    // All of the game's fonts are such textures; the game draws the letters of
    // another itself.
    const PlatTexture* page = glx_GetTex(texture);
    if (!page || page->m_Format != GXTex_CI8 || !page->m_SwizzledData || !page->m_PaletteData
        || page->m_nPaletteEntries <= 0 || drawn.pages == std::size(drawn.page)
        || drawn.letters + unsigned(count) > std::size(drawn.letter))
        return false;
    auto& from = drawn.page[drawn.pages];
    from = {static_cast<const std::uint8_t*>(page->m_SwizzledData),
            reinterpret_cast<const std::uint8_t*>(page->m_PaletteData), page->m_Width, page->m_Height,
            page->m_nPaletteEntries};
    const auto whole = [](float value) { return int(std::lround(value)); };
    // A quad's corners: top left, bottom left, bottom right, top right, a
    // texel of its page to each unit, y up.
    const glPoly2* quad = static_cast<const glPoly2*>(quads);
    if (!drawn.letters)
    {
        drawn.x = quad[0].m_pos[0].x;
        drawn.y = quad[0].m_pos[0].y;
    }
    for (int n = 0; n < count; ++n)
    {
        auto& letter = drawn.letter[drawn.letters + unsigned(n)];
        letter.page = &from;
        letter.u = whole(quad[n].m_uv[0].x * float(from.width));
        letter.v = whole(quad[n].m_uv[0].y * float(from.height));
        letter.width = whole(quad[n].m_pos[2].x - quad[n].m_pos[0].x);
        letter.height = whole(quad[n].m_pos[0].y - quad[n].m_pos[2].y);
        letter.x = whole(quad[n].m_pos[0].x - drawn.x);
        letter.y = whole(drawn.y - quad[n].m_pos[0].y);
    }
    ++drawn.pages;
    drawn.letters += unsigned(count);
    return true;
}

extern "C" void mscharged_competitive_title_end(const void* matrix, const void* colour, void* view)
{
    const int who = sTitleDrawn.who;
    if (who >= 0 && sTitleDrawn.letters && matrix && colour && view)
        if (const unsigned long texture = TitleTextureNow())
        {
            const auto& place = sTitlePlace[who];
            const float left = sTitleDrawn.x + float(place.left), top = sTitleDrawn.y - float(place.top);
            DrawRowTexture(texture, left, top, left + float(place.width), top - float(place.height), matrix,
                           static_cast<const nlColour*>(colour)->c[3], view);
        }
    sTitleDrawn.who = -1;
}

// Tweak patch 0119: the front end's MiiManager made its Mii icons' textures
// (in the resource pool of the front end): the flags' and titles' go with
// them.
extern "C" void mscharged_competitive_make_flag_textures(void)
{
    if (sFlagTexturesMade) return;
    GLResourcePool* pool = glGetCurrentResourcePool();
    // Never the game's last texture entries (the front end's own need them):
    // no flags then, and plain titles.
    constexpr unsigned kTexturesLeft = 64;
    if (!pool || !gTextureManager || !gTextureManager->mFreeIndices
        || gTextureManager->mFreeIndices->mCount < kTexturesLeft + 8 + 2 * CHARGED_DRAFT_PICTURES)
    {
        std::fputs("Competitive: no room for the flags' textures; RANKED's rows show no flags or title glows\n",
                   stderr);
        return;
    }
    for (int who = 0; who < 2; ++who)
        for (int n = 0; n < 2; ++n)
        {
            char name[24];
            std::snprintf(name, sizeof name, "recharged flag %d", who * 2 + n);
            FlagTexture& flag = sFlagTextures[who][n];
            flag.id = glGetTexture(name);
            flag.texture = glx_CreatePlatTexture(pool);
            glRegisterTexture(flag.id, flag.texture, pool);
            flag.texels = static_cast<unsigned char*>(nlMalloc(kFlagTextureBytes, 32, false));
            std::memset(flag.texels, 0, kFlagTextureBytes);
            flag.texture->CreateWithMemory(kFlagTextureWidth, kFlagTextureHeight, GXTex_RGB5A3, 1, flag.texels);
            flag.texture->Prepare();
            // A title's gets its picture when there is one.
            std::snprintf(name, sizeof name, "recharged title %d", who * 2 + n);
            TitleTexture& title = sTitleTextures[who][n];
            title = {glGetTexture(name), glx_CreatePlatTexture(pool), nullptr, nullptr};
            glRegisterTexture(title.id, title.texture, pool);
        }
    mscharged::platform::MakeDraftTextures(pool);
    sFlagTextureVersion[0] = sFlagTextureVersion[1] = 0;
    sTitleMade[0] = sTitleMade[1] = 0;
    sFlagTexturesMade = true;
}

// And it goes (the front end unloads): so do they, and the rows' texts.
extern "C" void mscharged_competitive_drop_flag_textures(void)
{
    if (!sFlagTexturesMade) return;
    for (auto& textures : sFlagTextures)
        for (FlagTexture& flag : textures)
        {
            nlFree(flag.texels);
            flag = FlagTexture{};
        }
    for (auto& textures : sTitleTextures)
        for (TitleTexture& title : textures)
        {
            ChargedNativeMetadataRelease(title.memory);
            title = TitleTexture{};
        }
    mscharged::platform::DropDraftTextures();
    sNameTexts = sTitleTexts = RowTexts{};
    sTitleDrawn.who = -1;
    sFlagTexturesMade = false;
}

// A set of two parties (2v2) on three or four computers (tweak patch 0131):
// a team of two at each of two computers, or one with a local player 2 at a
// third. It meets in RANKED as a set of one against one does, with one game a
// computer, and drafts as friends' 2v2: each party's players on its side
// (the draft host decides it), its leader drafting.
namespace
{
bool Listed(const unsigned* list, int count, unsigned profile)
{
    for (int n = 0; n < count && n < 8; ++n)
        if (list[n] == profile) return true;
    return false;
}

// A co-op set against the CPU (tweak patch 0132): the party's two players,
// each at their own computer, on one team; the other team is the CPU's.
bool Coop() { return sPending && sRules.coop; }

// The set's games (3 or 4; a co-op set's 2); 0 without such a set.
int TeamGames()
{
    if (Coop()) return 2;
    return sPending && sRules.team_games >= 3 && sRules.team_games <= 4 ? sRules.team_games : 0;
}

// A set of two players against one on two computers: one has a local player 2.
bool Uneven() { return sPending && sRules.uneven && !TeamGames(); }

// The set's party WFC profile `profile` plays for: 0 this player's (the
// player and their partner; in a co-op set the opponent is the partner), 1
// the opponent's, -1 neither (or no such set).
int PartyOf(unsigned profile)
{
    if (!profile || !TeamGames()) return -1;
    if (profile == LoginProfile() || Listed(sRules.partners, sRules.partner_count, profile)) return 0;
    if (Coop()) return IsOpponent(profile) ? 0 : -1;
    if (IsOpponent(profile) || Listed(sRules.opponent_partners, sRules.opponent_partner_count, profile)) return 1;
    return -1;
}

// `profile` leads its party: this player when they lead, else their partner;
// the opponent (the server names the other party's leader). In a co-op set
// this player or the other one, whoever leads.
bool Leads(unsigned profile)
{
    if (!profile || !TeamGames()) return false;
    if (Coop()) return sRules.leader ? profile == LoginProfile() : IsOpponent(profile);
    if (IsOpponent(profile)) return true;
    return sRules.leader ? profile == LoginProfile() : Listed(sRules.partners, sRules.partner_count, profile);
}

// Every machine of `message` one of the set's players, one for each of its
// games, both parties there (a co-op set's one party).
bool TeamDraft(const NetMessageDraft& message)
{
    const int games = TeamGames();
    if (!games || message.mMachineCount != games) return false;
    bool parties[2] = {false, false};
    for (int machine = 0; machine < games; ++machine)
    {
        const int party = PartyOf(unsigned(message.mEntries[machine].mProfileId));
        if (party < 0) return false;
        parties[party] = true;
    }
    return parties[0] && (parties[1] || Coop());
}

// The connection check (0 accept, 1 reject): the host has every machine's
// profile (the lobby's machine info), any other machine the host's and
// machine 1's (the check's message, `first` and `second`).
int TeamConnection(unsigned first, unsigned second)
{
    NetworkMachineRoster* roster = g_pNetworkSession ? g_pNetworkSession->GetMachineRoster() : nullptr;
    const int games = TeamGames();
    if (!roster || roster->GetMachineCount() != games)
    {
        std::fprintf(stderr, "Competitive: the set's search met %d games, not its %d; rejected\n",
                     roster ? roster->GetMachineCount() : 0, games);
        return 1;
    }
    if (roster->GetLocalMachineIndex() != 0)
    {
        const bool members = PartyOf(first) >= 0 && PartyOf(second) >= 0;
        if (!members) std::fputs("Competitive: the set's search met a game that is not the set's; rejected\n", stderr);
        return members ? 0 : 1;
    }
    NetworkLobby* lobby = g_pNetworkSession->GetOnlineLobby();
    bool parties[2] = {false, false};
    for (int machine = 0; machine < games; ++machine)
    {
        const NetworkDraftMachineInfo* info = lobby ? lobby->GetMachineInfo(machine) : nullptr;
        const int party = info ? PartyOf(unsigned(info->mProfileId)) : -1;
        if (party < 0)
        {
            std::fprintf(stderr, "Competitive: the set's search met a game that is not the set's (machine %d); "
                                 "rejected\n",
                         machine);
            return 1;
        }
        parties[party] = true;
    }
    if (!parties[0] || (!parties[1] && !Coop()))
    {
        std::fputs("Competitive: the set's search met only one party; rejected\n", stderr);
        return 1;
    }
    std::fprintf(stderr, "Competitive: the set's %d games met\n", games);
    return 0;
}
} // namespace

extern "C" bool mscharged_competitive_team_draft(const NetMessageDraft* message)
{
    return message && RankedOnline() && TeamDraft(*message);
}

int mscharged::platform::DraftMember(unsigned profile, const unsigned short* mii_name, const unsigned char* mii_data)
{
    if (const int who = RowPlayer(mii_name, mii_data); who >= 0) return who;
    // A party's other players: by their WFC profile, as the set's parties.
    if (!RankedOnline() || Coop()) return -1;
    switch (PartyOf(profile))
    {
    case 0: return profile == LoginProfile() ? 0 : 2;
    case 1: return IsOpponent(profile) ? 1 : 3;
    default: return -1;
    }
}

bool mscharged::platform::DraftNumbers()
{
    return Applies();
}

bool ChargedCompetitiveTeamDraft()
{
    NetworkDraft* draft = NetworkDraft::Instance();
    return draft && draft->mState != NET_DRAFT_IDLE && mscharged_competitive_team_draft(&draft->GetDraftMessage());
}

// The draft host's: each machine's players on their party's side. The party
// with the set's first pick is side 0, the draft's first team (the game start
// puts it away, a co-op set's at home).
extern "C" void mscharged_competitive_team_sides(NetMessageDraft* message)
{
    if (!mscharged_competitive_team_draft(message)) return;
    // A co-op set's players are the team that drafts first, at home.
    const int own = Coop() || sRules.first_pick != 0 ? 0 : 1;
    for (int machine = 0; machine < message->mMachineCount && machine < 4; ++machine)
    {
        const NetworkDraftMachineInfo& entry = message->mEntries[machine];
        const s8 side = s8(PartyOf(unsigned(entry.mProfileId)) == 0 ? own : 1 - own);
        message->mPlayerSides.mData[machine][0] = side;
        message->mPlayerSides.mData[machine][1] = entry.mGuestEnabled ? side : s8(-1);
    }
    if (Coop()) std::fputs("Competitive: the co-op set's draft: the players' team first, then the CPU's\n", stderr);
    else
        std::fprintf(stderr, "Competitive: the set's team draft: this party drafts %s\n", own == 0 ? "first" : "second");
}

// Every machine's: each side's leader drafts (the game's own choice where a
// side has none).
extern "C" void mscharged_competitive_team_drafters(const NetMessageDraft* message, int* machines, bool* guests)
{
    if (!machines || !guests || !mscharged_competitive_team_draft(message)) return;
    for (int side = 0; side < 2; ++side)
        for (int machine = 0; machine < message->mMachineCount && machine < 4; ++machine)
            if (message->mPlayerSides.mData[machine][0] == side
                && Leads(unsigned(message->mEntries[machine].mProfileId)))
            {
                machines[side] = machine;
                guests[side] = false;
                break;
            }
    // A co-op set: the CPU's team has no machine; the leader drafts it too,
    // after their own team (tweak patch 0132).
    if (Coop())
    {
        machines[1] = machines[0];
        guests[1] = false;
    }
}

// The draft host's game start: each machine's players by its draft entry
// (RANKED gives every machine the host's count), and the sides: the party that
// drafted first plays away, as in every set (tweak patch 0084), so every
// machine swaps them. Two against one on two machines drafts as any set of
// two, and has only its players counted.
extern "C" void mscharged_competitive_team_game_start(NetMessageGameStart* message)
{
    NetworkDraft* draft = NetworkDraft::Instance();
    if (!message || !draft || draft->mTeamCount != 2) return;
    const NetMessageDraft& sent = draft->GetDraftMessage();
    const bool team = mscharged_competitive_team_draft(&sent);
    if (!team && !(Uneven() && RankedOnline() && mscharged_competitive_set_draft(&sent))) return;
    for (int machine = 0; machine < 4; ++machine)
        message->mMachinePlayerCounts[machine] =
            machine < sent.mMachineCount ? (sent.mEntries[machine].mGuestEnabled ? 2 : 1) : 0;
    if (!team)
    {
        std::fprintf(stderr, "Competitive: two against one: %d and %d players\n",
                     int(message->mMachinePlayerCounts[0]), int(message->mMachinePlayerCounts[1]));
        return;
    }
    // A co-op set's players stay at home.
    message->mSwapSides = Coop() ? 0 : 1;
    message->mResume = 0;
    message->mStartScores[0] = message->mStartScores[1] = 0;
    message->mStartSeconds = 0;
}

// Tweak patch 0133: the numbers of a set's players when a party plays in it
// (0 to 3 for P1 to P4), by machine and channel; -1: the game's own number.
// This machine's party is P1 and P2, the other party P3 and P4, each leader
// before their partner, so a party's players see the same numbers. The
// game's own count gives the other machines' players the numbers this
// machine's pads leave free, by their channel there, which starts at 0 on
// every machine: with three or four machines several players got the same
// number. A set of one against one keeps the game's numbers.
namespace
{
int sPlayerNumbers[4][2] = {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}};

void NumberPlayers(const NetMessageGameStart* message)
{
    for (auto& machine : sPlayerNumbers) machine[0] = machine[1] = -1;
    NetworkDraft* draft = NetworkDraft::Instance();
    if (!message || !draft || !Applies()) return;
    const NetMessageDraft& sides = draft->GetDraftMessage();
    const int machines = message->mMachineCount;
    if (machines < 2 || machines > 4 || sides.mMachineCount != machines) return;
    // A set of two parties on three or four machines, or a co-op set: the
    // parties by the set's WFC profiles. On two machines each is a party.
    const bool team = TeamDraft(sides);
    if (machines > 2 && !team) return;
    int numbers[4][2] = {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}};
    bool party = team;
    for (int machine = 0; machine < machines; ++machine)
    {
        const int players = message->mMachinePlayerCounts[machine];
        if (players < 1 || players > 2) return;
        const unsigned profile = unsigned(sides.mEntries[machine].mProfileId);
        const int own = team ? PartyOf(profile) : machine == message->mMachineIndex ? 0 : 1;
        if (own < 0) return;
        const int first = own == 0 ? 0 : 2;
        // A machine with a local player 2 is their leader's.
        numbers[machine][0] = players == 2 || !team || Leads(profile) ? first : first + 1;
        if (players == 2)
        {
            numbers[machine][1] = first + 1;
            party = true;
        }
    }
    if (!party) return;
    unsigned used = 0;
    for (int machine = 0; machine < machines; ++machine)
        for (const int number : numbers[machine])
        {
            if (number < 0) continue;
            if (used & 1u << number)
            {
                std::fputs("Competitive: two of the set's players would share a number; the game's own numbers\n",
                           stderr);
                return;
            }
            used |= 1u << number;
        }
    std::memcpy(sPlayerNumbers, numbers, sizeof numbers);
    char text[96] = "";
    int length = 0;
    for (int machine = 0; machine < machines && length < int(sizeof text); ++machine)
    {
        length += std::snprintf(text + length, sizeof text - length, "%scomputer %d", machine ? ", " : "", machine);
        for (const int number : numbers[machine])
            if (number >= 0 && length < int(sizeof text))
                length += std::snprintf(text + length, sizeof text - length, " P%d", number + 1);
    }
    std::fprintf(stderr, "Competitive: the set's player numbers: %s\n", text);
}
} // namespace

extern "C" int mscharged_competitive_player_number(int machine, int channel)
{
    // A replay: the numbers it was recorded with.
    if (mscharged_tweak_replay_playing()) return ChargedReplayPlayerNumber(machine, channel);
    if (machine < 0 || machine > 3 || channel < 0 || channel > 1 || !RankedOnline()) return -1;
    return sPlayerNumbers[machine][channel];
}

bool ChargedPartyLeaders(unsigned& leaders)
{
    leaders = 0;
    if (!RankedOnline()) return false;
    bool numbered = false;
    for (int machine = 0; machine < 4; ++machine)
    {
        const int first = sPlayerNumbers[machine][0];
        if (first < 0) continue;
        numbered = true;
        // A party's first number is even (P1 or P3).
        if (first % 2 == 0) leaders |= 1u << machine;
    }
    return numbered;
}

// Every machine's, as the game starts: the swap the draft host decided (the
// draft's teams, their players' sides and the lineups trade places).
extern "C" void mscharged_competitive_team_game_started(NetMessageGameStart* message)
{
    NumberPlayers(message);
    NetworkDraft* draft = NetworkDraft::Instance();
    if (!message || !draft || message->mTournamentGame != 0 || draft->mTeamCount != 2) return;
    NetMessageDraft& sides = draft->GetDraftMessage();
    if (!mscharged_competitive_team_draft(&sides)) return;
    if (message->mSwapSides)
    {
        std::swap(draft->mTeams[0], draft->mTeams[1]);
        for (int machine = 0; machine < sides.mMachineCount && machine < 4; ++machine)
            for (s8& side : sides.mPlayerSides.mData[machine])
                if (side == 0 || side == 1) side = s8(1 - side);
        for (int character = 0; character < 4; ++character)
            std::swap(message->mHomeCharacters[character], message->mAwayCharacters[character]);
    }
    int own = -1;
    for (int machine = 0; machine < sides.mMachineCount && machine < 4; ++machine)
        if (PartyOf(unsigned(sides.mEntries[machine].mProfileId)) == 0) own = sides.mPlayerSides.mData[machine][0];
    if (Coop())
        std::fprintf(stderr, "Competitive: the co-op set's game starts: the players %s, the CPU %s at skill %d\n",
                     own == 0 ? "home" : own == 1 ? "away" : "unknown", own == 1 ? "home" : "away", sRules.skill);
    else
        std::fprintf(stderr, "Competitive: the set's game of %d computers starts: this party %s\n",
                     int(sides.mMachineCount), own == 0 ? "home" : own == 1 ? "away" : "unknown");
}

// Tweak patch 0132: a co-op set's draft (`message`): the leader drafts the
// players' team, then the CPU's (each captain, then its sidekicks).
extern "C" bool mscharged_competitive_coop_draft(const NetMessageDraft* message)
{
    return Coop() && mscharged_competitive_team_draft(message);
}

// Tweak patch 0132: a co-op set's match about to load or playing: the CPU
// team's side, the one without this machine's players (both machines' are on
// one side), and the set's skill for it (eSkillLevel); -1 in any other match,
// which gives both teams the human level. The skill tweaks load before the
// match's setup (mscharged_competitive_begin), so this goes by the set's
// draft, as DraftRules does.
extern "C" int mscharged_competitive_cpu_side(int* skill)
{
    if (!Applies() || !sRules.coop || sRules.skill < 0 || sRules.skill > 5) return -1;
    const short side = LocalSide();
    if (side != 0 && side != 1) return -1;
    if (skill) *skill = sRules.skill;
    return 1 - side;
}

// The search's match flags: such a set's games, and those of two against one,
// meet whatever each one's player count (the game's flag 2, two players on
// this Wii); the server steers each to the others.
extern "C" unsigned mscharged_competitive_match_flags(unsigned flags)
{
    return OnSet() && !NoSetWalk() && (TeamGames() || Uneven()) ? flags & ~2u : flags;
}

// The draft's choice of the match's simulation profile (tweak patch 0067):
// a set's game meets in RANKED, but puts no points (the WFC server keeps them
// off the boards), so it plays by the rules of a friend match.
extern "C" int mscharged_competitive_set_draft(const NetMessageDraft* message)
{
    if (message && TeamDraft(*message)) return 1;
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

// Tweak patch 0141, the RANKED search screen while its search can be
// cancelled: the official rules changed since the search began (a Ranked
// Rush began or ended), and nobody was met yet. The search leaves as its BACK
// does, the player searches again by the new ones (the host says so): a
// search keeps its rules, and the server pairs it only with searches by the
// same, so it would meet nobody who searches now, and its match would not be
// the Rush's. A set's search plays by the set's rules.
extern "C" bool mscharged_competitive_rules_changed(void)
{
    if (sSetStage == CHARGED_SET_SEARCH || !RankedOnline() || DraftOpponent()) return false;
    const int now = sOfficialGiven ? sOfficialKey : 0;
    if (sSearchKey < 0 || sSearchKey == now) return false;
    std::fprintf(stderr, "Competitive: the official RANKED rules changed during the search (RR %d to %d); the game "
                         "leaves it\n",
                 sSearchKey, now);
    ++sRulesLeft;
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

namespace
{
// The position of the Mii `id` on the game's Mii list, -1 when it isn't
// there (not in the Mii database).
int MiiListPosition(const RFLCreateID& id, const int* official_indices, int count)
{
    u16 index = 0;
    if (!RFLSearchOfficialData(&id, &index)) return -1;
    for (int position = 0; position < count; ++position)
        if (official_indices[position] == index) return position;
    return -1;
}

// For a walk whose Mii isn't on this computer: the Mii that went online last
// in this game (its online save slot used last), else the first of the game's
// list (one with an online slot, a favourite first). -1: no Mii at all.
int StandInMiiPosition(const int* official_indices, int count, bool& online_last)
{
    online_last = false;
    if (count <= 0) return -1;
    GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    int best = -1;
    std::int64_t bestTime = 0;
    for (int slot = 0; info && slot < 10; ++slot)
    {
        RFLCreateID id;
        std::memcpy(&id, info->GetSaveSlotIdAddress(slot), sizeof id);
        std::int64_t used = 0;
        std::memcpy(&used, info->GetSaveSlotLastUsedTime(slot), sizeof used);
        const int position = MiiListPosition(id, official_indices, count);
        if (position >= 0 && (best < 0 || used > bestTime))
        {
            best = position;
            bestTime = used;
        }
    }
    online_last = best >= 0;
    return best >= 0 ? best : 0;
}
} // namespace

extern "C" int mscharged_competitive_mii_position(const int* official_indices, int count)
{
    if (sSetStage != CHARGED_SET_MII || PopupOnTop()) return -1;
    int position = MiiListPosition(sSetMii, official_indices, count);
    if (position < 0)
    {
        // Not on this computer (a game the launcher did not start for the
        // set, the profile's Mii on another computer), or Play RANKED or
        // TOURNAMENT without one: another Mii of this game goes online, as
        // the player's. The game's Mii list never shows (issue #219).
        bool online_last = false;
        position = StandInMiiPosition(official_indices, count, online_last);
        const char* who = sRankedWalk ? "Ranked" : sRoomWalk ? "Trophy room" : "Competitive";
        if (position >= 0)
            std::fprintf(stderr, "%s: the player's own Mii is not on this computer; %s goes online\n", who,
                         online_last ? "the Mii online last in this game" : "the first Mii of the game's list");
        else
        {
            // No Mii at all (the main menu's ONLINE says so first): the list
            // is the player's, and the login still goes on into RANKED (or
            // the online menu).
            std::fprintf(stderr, "%s: no Mii on this computer; the player chooses one\n", who);
            EnterLogin();
            sPlayerChoosesMii = true;
            return -1;
        }
    }
    sSetStage = CHARGED_SET_OVERLAY;
    return position;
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
    if (TeamGames()) return TeamConnection(first, second);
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
    // The RANKED queue's match that fell through: Recharged asks the player.
    // (The connection screen says why once its popup is gone, tweak patch
    // 0150; the search and the teams' screens only have the popup.)
    if (answer < 0 && (type == POPUP_NETWORK_CONNECTION_LOST || type == POPUP_NETWORK_CONNECTION_REJECTED))
    {
        GameSceneManager* scenes = GameSceneManager::Instance();
        const bool said = scenes && scenes->IsOnStack(SCENE_ONLINE_CONNECTION_QUALITY);
        if (mscharged::queue_match::AnswersPopup(type == POPUP_NETWORK_CONNECTION_LOST && !said)) return 0;
    }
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

// A partner in a set of two parties (2v2): the server takes one WFC match
// report a side, so their leader's game reports the series for both
// (online_match_snapshot.cpp).
extern "C" bool mscharged_competitive_team_partner(void) { return TeamGames() && !sRules.leader; }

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

// A RANKED match: the home side wins ball contests, so the higher ELO (tweak
// patch 0105) drafts first and plays away, as the player with a set's first
// pick does, and the lower ELO plays at home. Each machine orders its draft
// and swaps the sides at the game start by it, whatever the draft host says
// (tweak patch 0112). A set's game has its own order and side instead.
extern "C" bool mscharged_competitive_ranked_away_first(void) { return RankedOnline(); }

// The side the match will give the RANKED draft's team `team` (0 home, 1 away),
// for the draft screen's HOME and AWAY (tweak patch 0118, issue #216).
// StartNetworkedGame puts the draft's first team at home unless the sides
// swap: a set's game swaps them so that this player plays on the set's side
// (tweak patch 0079), RANKED swaps them on each machine by itself (0112). -1
// outside a draft of two RANKED teams (the game's online tournament has its
// own sides), and for a set's player whose draft is not against the set's
// opponent: the draft host's game start decides that one.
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
    // Two parties: the one that drafts first plays away; a co-op set's
    // players stay at home (mscharged_competitive_team_game_start).
    if (mscharged_competitive_team_draft(&draft->GetDraftMessage())) return Coop() ? team : 1 - team;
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
    // The one the host gave is for this match alone.
    const unsigned opponent = sStadiumOpponent;
    sStadiumOpponent = 0;
    const ChargedCompetitiveRules* rules = DraftRules();
    if (rules && rules->stadium >= 0 && rules->stadium <= STAD_TUTORIAL_FIELD) return rules->stadium;
    if (opponent && !Applies() && DraftOpponent() == opponent) return sStadium;
    // The game's own pick is one of the first sixteen: one in seventeen goes to
    // the Classroom instead (issue #262), so each comes up as often. Only the
    // host picks; its start names the stadium to the others.
    return OSGetTime() % (STAD_TUTORIAL_FIELD + 1) == 0 ? STAD_TUTORIAL_FIELD : stadium;
}
