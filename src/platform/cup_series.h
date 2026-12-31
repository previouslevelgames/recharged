#pragma once

#include "Game/DB/GameProgress.h"
#include "Game/GameInfo.h"

namespace mscharged::platform
{
// A cup's games are single ones but its last round, the championship against
// the cup's boss: the first to win two of three (CupManager::SetRoundResult).
// The cup's settings say a best of 3 all along, which the game never reads,
// and StatsTracker counts no cup game as won: the championship's earlier
// games are the cup's own, whose sides swap from one to the next.
struct CupSeries
{
    int game = 0;     // the championship's game, from 1; 0 for a single game
    int wins[2] = {}; // the games each side won in it before this one
};

// The cup's match now (in GM_CUP); false once its result decided the cup.
inline bool ReadCupSeries(CupSeries& series)
{
    series = {};
    CupManager* cup = CupManager::s_pInstance;
    if (!cup || !cup->mCurrentCup || cup->GetCurrentRoundType() != CUP_ROUND_FINALS) return true;
    const int round = cup->GetCurrentRoundNumber();
    if (round < 0) return false;
    series.game = round + 1;
    for (int game = 0; game < round; ++game) {
        const BasicGameInfo* played = cup->mCurrentCup->GetGameInfo(CUP_ROUND_FINALS, game, 0);
        const int winner = played->GetWinningSide();
        if (winner < 0) continue;
        for (int side = 0; side < 2; ++side)
            if (played->GetTeam(winner) == GameInfoManager::Instance()->GetTeam(side)) ++series.wins[side];
    }
    return true;
}
} // namespace mscharged::platform
