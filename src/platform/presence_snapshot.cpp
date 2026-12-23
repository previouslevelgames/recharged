// The Discord status (issue #71): reads what the game is doing from its own
// objects for the host, after a game frame. Read only: the game is unchanged.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The presence snapshot belongs to the isolated original game module
#endif
#include "platform/presence_snapshot.h"

#include "Game/DB/GameProgress.h"
#include "Game/FE/feDPD.h"
#include "Game/FE/feManager.h"
#include "Game/FE/tlComponentInstance.h"
#include "Game/FE/tlSlide.h"
#include "Game/Game.h"
#include "Game/GameInfo.h"
#include "Game/GameSceneManager.h"
#include "Game/NetworkDebug.h"
#include "Game/NetworkPeer.h"
#include "Game/NetworkSession.h"
#include "Game/OverlayManager.h"
#include "Game/SH/SHChooseSides.h"
#include "Game/SH/SHOnlineMatchmakingDraft.h"
#include "Game/Sys/clock.h"
#include "Game/Team.h"
#include "NL/nlTask.h"

#include <algorithm>
#include <cstring>

extern "C" bool mscharged_competitive_set_game(void); // competitive_match.cpp

namespace
{
// The Choose Sides screen on top of `scenes`' stack, or null.
const SHChooseSides2* ChooseSidesOn(const BaseGameSceneManager* scenes)
{
    if (!scenes) return nullptr;
    const unsigned long depth = scenes->mCurrentStackDepth;
    if (depth == 0 || depth > BaseGameSceneManager::MAX_SCENE_DEPTH) return nullptr;
    switch (scenes->m_sceneStack[depth - 1]) {
    case SCENE_CHOOSE_SIDES_DOMINATION:
    case SCENE_CHOOSE_SIDES_STRIKER_CUP:
    case SCENE_CHOOSE_SIDES_TOURNAMENT:
    case SCENE_PAUSE_CHOOSE_SIDES:
        return static_cast<const SHChooseSides2*>(scenes->mBaseSceneHandlerStack[depth - 1]);
    default: return nullptr;
    }
}

// The side the player on this computer's controller `pad` plays. A match
// against another machine numbers the players by machine (GetNetworkPlayerId).
int PadSide(const GameInfoManager* info, int pad)
{
    if (!g_pNetworkSessionBase || g_pNetworkSessionBase->GetSessionMode() == NET_MODE_LOCAL)
        return info->GetPlayingSide((unsigned short)pad);
    const int machine = g_pNetworkSessionBase->GetLocalMachineId();
    if (machine < 0 || machine > 3) return -1;
    for (int player = 0; player < 2; ++player)
        if (gOnlineLocalControllerIndices[player] == pad)
            return info->GetPlayingSide((unsigned short)GetNetworkPlayerId((s8)player, (s8)machine));
    return -1;
}
}

extern "C" __attribute__((visibility("default"))) bool charged_presence_snapshot(ChargedPresenceSnapshot* snapshot,
                                                                                 unsigned size)
{
    if (!snapshot || size != sizeof(ChargedPresenceSnapshot)) return false;
    ChargedPresenceSnapshot s{};
    for (int& scene : s.scenes) scene = SCENE_INVALID;
    s.mode = -1;
    s.game_state = GS_NONE;
    s.teams[0] = s.teams[1] = TEAM_INVALID;
    s.stadium = STAD_INVALID;
    for (int& side : s.pad_sides) side = -1;

    if (const GameSceneManager* scenes = nlSingleton<GameSceneManager>::Instance())
    {
        const unsigned long depth = scenes->mCurrentStackDepth;
        if (depth <= BaseGameSceneManager::MAX_SCENE_DEPTH)
            for (unsigned long n = 0; n < depth && s.scene_count < 8; ++n)
                s.scenes[s.scene_count++] = scenes->m_sceneStack[depth - 1 - n];
    }

    if (const GameInfoManager* info = nlSingleton<GameInfoManager>::Instance())
    {
        if (info->mCurrentMode >= 0 && info->mCurrentMode < GameInfoManager::GM_NUM_MODES)
        {
            s.mode = info->mCurrentMode;
            if (const BasicGameInfo* game = info->mGameInfo[info->mCurrentMode])
            {
                s.teams[0] = game->mTeamIndex[0];
                s.teams[1] = game->mTeamIndex[1];
                s.stadium = game->mStadiumIndex;
                for (const short side : game->mPadSides)
                    if (side == 0 || side == 1) s.human_sides |= 1 << side;
                for (int pad = 0; pad < 4; ++pad) s.pad_sides[pad] = PadSide(info, pad);
            }
        }
        s.online = info->mIsOnlineMode;
        // A Recharged set's games meet in RANKED but are unranked, as their
        // reports say (online_match_snapshot.cpp).
        s.ranked = info->mIsOnlineMode && info->mOnlineRankedMatch && !mscharged_competitive_set_game();
        // Strikers 101: its lessons (the Striker Challenges below Mario's).
        s.strikers101 = info->mIsInStrikers101Mode != 0
            || (info->IsInChallengeMode() && g_pStrikerChallenge
                && g_pStrikerChallenge->mCurrentChallenge < STRIKER_CHALLENGE_MARIO);
#if defined(MSCHARGED_TWEAKS)
        // As the in-game menus tell a training match (menu_snapshot.cpp).
        s.training = g_bTrainingMatch && info->IsInFriendlyMode() && !info->IsOnline();
#endif
    }

    const SHChooseSides2* choosing = ChooseSidesOn(g_pOverlayManager);
    if (!choosing && !g_pGame) choosing = ChooseSidesOn(nlSingleton<GameSceneManager>::Instance());
    if (choosing) {
        s.choosing_sides = 1;
        std::copy(choosing->mPlayingSides, choosing->mPlayingSides + 4, s.pad_sides);
    }
    for (int pad = 0; pad < 4; ++pad)
        if (TLComponentInstance* hand = GetPointerInstance(pad))
            if (const TLSlide* slide = hand->GetActiveSlide(); slide && std::strcmp(slide->m_szName, "waiting") == 0)
                s.hands_waiting |= 1u << pad;

    if (const nlTaskManager* tasks = nlTaskManager::m_pInstance) s.task_state = tasks->mCurrentState;

    if (cGame* game = g_pGame)
    {
        s.in_match = 1;
        s.match_menu = FrontEnd::m_bInPauseMenuState;
        s.game_state = game->m_eGameState;
        s.game_duration = game->m_fGameDuration;
        if (game->m_pGameClock) s.game_time = game->m_pGameClock->m_fTimer;
        for (int side = 0; side < 2; ++side)
            if (g_pTeams[side]) s.scores[side] = g_pTeams[side]->GetScore();
    }
    *snapshot = s;
    return true;
}
