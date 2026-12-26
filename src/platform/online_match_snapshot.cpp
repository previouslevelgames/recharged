// The WFC server's match reports: each online series this machine plays, as
// it saw it. Tweak patch 0037 calls mscharged_tweak_online_game_result where
// the game settles a game's result (NetworkStatsManager::
// CalculateAndReportGameResult: a normal end, a sync error or a lost
// connection), tweak patch 0045 mscharged_tweak_online_error where it shows
// an online error code (GetOnlineErrorPopup); charged_online_match_snapshot
// hands both to the host, which reports them (src/platform/online_reports.h).
// ChargedOnlineDossierGame names the series and game a desync dossier
// belongs to (src/platform/desync_dossier.h).
// All run on the thread of the game's tasks. Read only: the game is unchanged.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE) || !defined(MSCHARGED_TWEAKS)
#error The online match snapshot belongs to the isolated original game module built with MSCHARGED_TWEAKS
#endif
#include "mscharged_online_reports.h"
#include "platform/desync_dossier.h"
#include "platform/online_match_snapshot.h"
#include "platform/queue_match.h"

#include "Game/Game.h"
#include "Game/GameInfo.h"
#include "Game/NetTournManager.h"
#include "Game/NetworkDebug.h"
#include "Game/NetworkDraft.h"
#include "Game/NetworkSession.h"
#include "Game/NetworkStatsManager.h"
#include "Game/NetworkSync.h"
#include "Game/Sys/clock.h"
#include "Game/Team.h"
#include <dwc/dwc_account.h>

#include <cstring>

extern "C" bool mscharged_competitive_set_game(void); // competitive_match.cpp
extern "C" bool mscharged_competitive_team_partner(void);
extern "C" int mscharged_competitive_search_rules(void);

namespace
{
ChargedOnlineMatchSnapshot sSeries{}; // the series under way, or the last one
unsigned sSeriesCount = 0;
// The last series is closed: it ended, and the game that ended it may still
// be on screen. No series begins until that game is gone (the menus).
bool sSeriesClosed = false;
ChargedOnlineError sError{}; // the last error code shown

bool UnderWay() { return sSeries.series && !sSeries.ended; }

// The game this machine plays has begun (its kickoff or later).
bool Begun()
{
    return g_pGame && g_pGame->m_eGameState != GS_NONE && g_pGame->m_eGameState != GS_PRE_GAME;
}

// A Mii name (UTF-16, at most 11 units) as UTF-8.
void Utf8(const u16* name, char* out, std::size_t size)
{
    std::size_t n = 0;
    for (int i = 0; i < 11 && name[i]; ++i)
    {
        unsigned c = name[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < 11 && name[i + 1] >= 0xDC00 && name[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (name[++i] - 0xDC00);
        else if (c >= 0xD800 && c < 0xE000)
            c = 0xFFFD;
        char bytes[4];
        std::size_t length = 0;
        if (c < 0x80)
            bytes[length++] = char(c);
        else if (c < 0x800)
        {
            bytes[length++] = char(0xC0 | c >> 6);
            bytes[length++] = char(0x80 | (c & 0x3F));
        }
        else if (c < 0x10000)
        {
            bytes[length++] = char(0xE0 | c >> 12);
            bytes[length++] = char(0x80 | (c >> 6 & 0x3F));
            bytes[length++] = char(0x80 | (c & 0x3F));
        }
        else
        {
            bytes[length++] = char(0xF0 | c >> 18);
            bytes[length++] = char(0x80 | (c >> 12 & 0x3F));
            bytes[length++] = char(0x80 | (c >> 6 & 0x3F));
            bytes[length++] = char(0x80 | (c & 0x3F));
        }
        if (n + length >= size) break;
        std::memcpy(out + n, bytes, length);
        n += length;
    }
    out[n] = 0;
}

bool Online()
{
    const GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    return info && info->IsOnline() && g_pNetworkSessionBase
        && g_pNetworkSessionBase->GetSessionMode() == NET_MODE_ONLINE;
}

// The WFC profile of the Mii online: its DWCAccUserData in the save slot it
// plays from. 0 before its first login, or with no Mii chosen.
unsigned ProfileId()
{
    GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    if (!info || gNetworkSaveSlotIndex < 0 || gNetworkSaveSlotIndex >= 10) return 0;
    const auto* user = reinterpret_cast<const DWCAccUserData*>(info->GetSaveSlot(gNetworkSaveSlotIndex));
    return user->gs_profile_id > 0 ? unsigned(user->gs_profile_id) : 0;
}

// The drafted teams of home and away, as the game reports them
// (CalculateAndReportGameResult): by tournament seat in an online tournament.
NetworkDraftTeam* DraftTeam(int side)
{
    NetworkDraft* draft = NetworkDraft::Instance();
    if (!draft) return nullptr;
    NetTournManager* tournament = NetTournManager::Instance();
    if (tournament && tournament->mState != NET_TOURN_INACTIVE)
        return draft->FindDraftTeamByPeerIndex(tournament->MachineIdxToTournamentIdx(side));
    return draft->GetDraftTeam(side);
}

// A new series: who plays it, with which lineups, over how many games.
void Begin()
{
    sSeries = ChargedOnlineMatchSnapshot{};
    sSeries.series = ++sSeriesCount;
    sSeriesClosed = false;
    GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    // A partner in a set of two parties reports nothing (no profile: no
    // events, recordings or dossiers); their leader's game reports the series.
    sSeries.profile_id = mscharged_competitive_team_partner() ? 0 : ProfileId();
    // A Recharged set's games meet in RANKED but are unranked: they put no
    // points on its boards (tweak patch 0082).
    sSeries.ranked = IsOnlineRankedMatch() && !mscharged_competitive_set_game() ? 1 : 0;
    sSeries.rules = sSeries.ranked ? mscharged_competitive_search_rules() : -1;
    sSeries.best_of = info && info->GetCurrentSettings() ? info->GetCurrentSettings()->NumGames : 0;
    sSeries.side = GetLocalNetworkPlayingSide() == 1 ? 1 : 0;
    for (int side = 0; side < 2; ++side)
    {
        sSeries.captains[side] = TEAM_INVALID;
        for (int& sidekick : sSeries.sidekicks[side]) sidekick = -1;
        if (const NetworkDraftTeam* team = DraftTeam(side))
        {
            Utf8(team->mPlayers[0].mName, sSeries.mii[side], sizeof sSeries.mii[side]);
            sSeries.captains[side] = team->mCaptain;
            for (int slot = 0; slot < 3; ++slot) sSeries.sidekicks[side][slot] = team->mSidekicks[slot];
        }
    }
}
} // namespace

void mscharged_tweak_online_game_result(int result, int homeScore, int awayScore, int reported)
{
    // LAN games have no WFC server to report to.
    if (!Online()) return;
    ChargedOnlineGame game{};
    const bool played = !reported && Begun();
    if (played)
    {
        // A result for a game that had no series yet (the host had not looked
        // since its kickoff) begins one.
        if (!UnderWay()) Begin();
        game.scores[0] = homeScore;
        game.scores[1] = awayScore;
        game.captains[0] = game.captains[1] = TEAM_INVALID;
        game.stadium = STAD_INVALID;
        if (const GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
            info && info->mCurrentMode >= 0 && info->mCurrentMode < GameInfoManager::GM_NUM_MODES)
            if (const BasicGameInfo* current = info->mGameInfo[info->mCurrentMode])
            {
                game.captains[0] = current->mTeamIndex[0];
                game.captains[1] = current->mTeamIndex[1];
                game.stadium = current->mStadiumIndex;
                // What its results screen shows (the game's StatsTracker
                // counts this game's into the sides of the game it plays).
                for (int side = 0; side < 2; ++side)
                {
                    const PlayerStats& stats = current->mSides[side].mPlayerTotalStats;
                    game.stats[side] = {stats.mNumShotsOnGoal,      stats.mNumSTSAttempts,
                                        stats.mNumHitsMade,         stats.mNumSteals,
                                        stats.mNumMegaStrikeAttempts, stats.mNumMegaStrikeGoals,
                                        int(stats.mBallPossessionTime)};
                }
                game.stats_known = 1;
            }
        game.ending = result;
        if (g_pGame->m_pGameClock) game.seconds = g_pGame->m_pGameClock->m_fTimer;
        // Out of sync: the check that failed has its frame already (each
        // NetworkSyncState::On*Mismatch sets it before the sync error that
        // brings this result); the state is reset for each game.
        if (result == 2 && gNetworkSyncState)
            ChargedOnlineSyncCheck(game, gNetworkSyncState->mFrameMismatchFrame,
                                   gNetworkSyncState->mChecksumMismatchFrame,
                                   gNetworkSyncState->mRandomSeedMismatchFrame);
    }
    const bool underWay = UnderWay();
    ChargedOnlineSeriesResult(sSeries, result, reported != 0, played ? &game : nullptr);
    if (underWay && !UnderWay()) sSeriesClosed = true;
}

void mscharged_tweak_online_error(int code)
{
    ++sError.shown;
    sError.code = code;
    sError.phase = g_pNetworkSession ? int(g_pNetworkSession->mSessionState) : -1;
    sError.profile_id = ProfileId();
    // The way to the RANKED queue's match ends here: its opponent hears it at
    // once. (The popup with the code stays the player's.)
    mscharged::queue_match::Over(CHARGED_QUEUE_LOST);
}

bool ChargedOnlineRecordingGame(unsigned& series, int& game, unsigned& profile_id)
{
    // As a result does: a game the host has not looked at since its kickoff
    // begins its series.
    if (!Online()) return false;
    if (!UnderWay() && !sSeriesClosed && Begun()) Begin();
    if (!UnderWay() || !sSeries.profile_id) return false;
    series = sSeries.series;
    game = sSeries.games + 1;
    profile_id = sSeries.profile_id;
    return true;
}

bool ChargedOnlineDossierGame(DesyncDossierHeader& header)
{
    unsigned series = 0, profile = 0;
    int game = 0;
    if (!ChargedOnlineRecordingGame(series, game, profile)) return false;
    header.series = series;
    header.game = unsigned(game);
    header.profile_id = profile;
    header.side = unsigned(sSeries.side);
    return true;
}

bool ChargedOnlineSideMiiNames(char (&names)[2][48])
{
    if (!Online()) return false;
    bool any = false;
    for (int side = 0; side < 2; ++side)
    {
        names[side][0] = 0;
        if (const NetworkDraftTeam* team = DraftTeam(side))
        {
            Utf8(team->mPlayers[0].mName, names[side], sizeof names[side]);
            any |= names[side][0] != 0;
        }
    }
    return any;
}

void ChargedOnlineSeriesForfeit()
{
    if (!UnderWay()) return;
    sSeries.ended = 2;
    sSeries.stopped_by = kChargedOnlineForfeit;
    // The forfeited game stays on screen until the connection closes: it
    // begins no new series.
    sSeriesClosed = true;
}

extern "C" __attribute__((visibility("default"))) bool charged_online_match_snapshot(
    ChargedOnlineMatchSnapshot* snapshot, unsigned size)
{
    if (!snapshot || size != sizeof(ChargedOnlineMatchSnapshot)) return false;
    // A series begins with the kickoff of its first online game (the
    // screens after the last one's end are no new game); leaving the online
    // session before it is decided stops it.
    const bool online = Online();
    if (!g_pGame || g_pGame->m_eGameState == GS_NONE || g_pGame->m_eGameState == GS_PRE_GAME
        || g_pGame->m_eGameState == GS_UNLOADING)
        sSeriesClosed = false;
    if (!UnderWay() && !sSeriesClosed && online && g_pGame
        && (g_pGame->m_eGameState == GS_KICKOFF || g_pGame->m_eGameState == GS_GAMEPLAY))
        Begin();
    else if (UnderWay() && !online)
    {
        sSeries.ended = 2;
        sSeries.stopped_by = 0; // with no result
        sSeriesClosed = true;
    }
    *snapshot = sSeries;
    snapshot->error = sError;
    snapshot->playing = 0;
    snapshot->playing_scores[0] = snapshot->playing_scores[1] = 0;
    if (UnderWay() && online && g_pGame && g_pTeams[0] && g_pTeams[1])
        switch (g_pGame->m_eGameState)
        {
        case GS_KICKOFF:
        case GS_POST_GOAL:
        case GS_GAMEPLAY:
        case GS_OVERTIME:
            snapshot->playing = sSeries.games + 1;
            snapshot->playing_scores[0] = g_pTeams[0]->GetScore();
            snapshot->playing_scores[1] = g_pTeams[1]->GetScore();
            break;
        default: break;
        }
    return true;
}
