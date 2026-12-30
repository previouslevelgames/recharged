// RetroAchievements: reads the values its achievements look at from the
// game's own objects, each with its place in the memory of the USA disc's
// revision 1 (achievement_values.h). Read only: the game is unchanged.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The achievement values belong to the isolated original game module
#endif
#include "platform/achievement_values.h"

#include "Game/AI/AvoidableObject.h"
#include "Game/DB/GameProgress.h"
#include "Game/Game.h"
#include "Game/GameInfo.h"
#include "Game/NetworkSession.h"
#include "Game/Team.h"

namespace
{
// The team that defends the Mega Strike is private in the game's class; an
// explicit instantiation may still name it.
int DefendingTeam(const cGame& game);
template <int cGame::*Member>
struct Reach
{
    friend int DefendingTeam(const cGame& game) { return game.*Member; }
};
template struct Reach<&cGame::m_nMegastrikeDefendingTeam>;
// Where the USA disc's revision 1 keeps them.
enum : unsigned
{
    kAvoidableObjects = 0x806E0BA8, // the list's first object
    kGameInfoManager = 0x80C60680,
    kDominationMatch = 0x80C67858,  // GameInfoManager's BasicGameInfo of Domination
    kCupManager = 0x80C76DC8,
    kStrikerChallenge = 0x80C80818,
    kGame = 0x80CFA258,             // the match's cGame
    // The achievements read the goals 0x1C4 and 0xD2C behind the list's first
    // object, where the match's allocations put them there. This stand-in has
    // that object at the end of the console's memory, which nothing else uses.
    kFirstObject = 0x81780000,
};

class Values
{
public:
    explicit Values(ChargedAchievementValues& values) : values_(values) {}
    void Add(unsigned address, unsigned value, unsigned size)
    {
        if (values_.count < ChargedAchievementValues::kMost) values_.values[values_.count++] = {address, value, size};
    }
    void Word(unsigned address, int value) { Add(address, unsigned(value), 4); }
    void Half(unsigned address, int value) { Add(address, unsigned(value) & 0xFFFF, 2); }
    void Byte(unsigned address, int value) { Add(address, unsigned(value) & 0xFF, 1); }

private:
    ChargedAchievementValues& values_;
};

void AddGameInfo(Values& values, const GameInfoManager& info)
{
    values.Word(kGameInfoManager + 0x94, info.mCurrentDifficulty[0]);
    values.Word(kGameInfoManager + 0x98, info.mCurrentDifficulty[1]);
    const GameplaySettings& options = info.mUserInfo.mGameplayOptions;
    values.Word(kGameInfoManager + 0xC0, options.SkillLevel);
    values.Word(kGameInfoManager + 0xC4, options.GameLimitType);
    values.Word(kGameInfoManager + 0xC8, options.GameTime);
    values.Word(kGameInfoManager + 0xCC, options.GoalLimit);
    values.Word(kGameInfoManager + 0xD0, options.NumGames);
    const CheatSettings& cheats = info.mUserInfo.mCheatOptions;
    values.Word(kGameInfoManager + 0xDC, cheats.mCustomPowerups);
    values.Word(kGameInfoManager + 0xE0, cheats.mEnvironmentCheat);
    values.Word(kGameInfoManager + 0xE4, cheats.mPlayerCheat);
    values.Word(kGameInfoManager + 0x11C, info.mCurrentMode);
    for (int captain = 0; captain < 12; ++captain)
        for (int slot = 0; slot < 3; ++slot)
            values.Word(kGameInfoManager + 0x298 + captain * 12 + slot * 4, info.mSidekickChoices[captain].mValues[slot]);
    if (const BasicGameInfo* match = info.mGameInfo[GameInfoManager::GM_FRIENDLY]) {
        values.Word(kDominationMatch, match->mTeamIndex[0]);
        values.Word(kDominationMatch + 4, match->mTeamIndex[1]);
        for (int pad = 0; pad < 4; ++pad) values.Half(kDominationMatch + 0x104 + pad * 2, match->mPadSides[pad]);
    }
}

// A cup's own record at `address`, and `player`'s in it at `standing`.
void AddCup(Values& values, unsigned address, BaseCup& cup, unsigned standing, int player)
{
    values.Word(address, cup.mUserSelectedTeam);
    values.Word(address + 0x10, cup.mRoundType);
    values.Half(address + 0x14, cup.mRoundNumber);
    values.Half(address + 0x16, cup.mGameNumber);
    if (!standing) return;
    const TeamStats& team = *cup.GetTeamStats(player);
    values.Word(standing, team.mTeamIndex);
    values.Half(standing + 0x10, team.mNumWins);
    values.Half(standing + 0x12, team.mNumLosses);
    values.Half(standing + 0x16, team.mNumPoints);
}

void AddCups(Values& values, CupManager& cups)
{
    AddCup(values, kCupManager + 0x4, cups.mFireCupSeries, kCupManager + 0x13A0, 2);
    AddCup(values, kCupManager + 0x14F0, cups.mCrystalCupSeries, kCupManager + 0x401C, 3);
    AddCup(values, kCupManager + 0x41DC, cups.mStrikerCupSeries, 0, 0);
    for (int cup = 0; cup < 4; ++cup) values.Word(kCupManager + 0x8684 + cup * 4, cups.mFinalOpponentTeams[cup]);
    values.Word(kCupManager + 0x8694, cups.mPreviousGameTeams[0]);
    values.Word(kCupManager + 0x8698, cups.mPreviousGameTeams[1]);
    values.Byte(kCupManager + 0x869D, cups.mForceHighestSkillLevel);
    // Nine flags in the upper bits of a halfword there.
    values.Half(kCupManager + 0x86AC, int(cups.mCupRecord.mUnlockFlags) << 7);
    values.Word(kCupManager + 0x8A1C, cups.mCurrentMode);
}

// The match's goals: a team's last ones once it is gone, as the console's
// memory keeps them while the list still has an object.
void AddGoals(Values& values)
{
    static int goals[2];
    const bool match = gAvoidableObjects.m_pStart != nullptr;
    values.Word(kAvoidableObjects, match ? int(kFirstObject) : 0);
    for (int side = 0; side < 2; ++side) {
        if (g_pTeams[side]) goals[side] = g_pTeams[side]->GetScore();
        else if (!match) goals[side] = 0;
        values.Word(kFirstObject + (side == 0 ? 0x1C4 : 0xD2C), goals[side]);
    }
}
}

extern "C" __attribute__((visibility("default"))) bool charged_achievement_values(ChargedAchievementValues* result,
                                                                                  unsigned size)
{
    if (!result || size != sizeof(ChargedAchievementValues)) return false;
    const GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    CupManager* cups = nlSingleton<CupManager>::Instance();
    if (!info || !cups || !g_pStrikerChallenge) return false;

    result->offline = !info->mIsOnlineMode && info->mCurrentMode != GameInfoManager::GM_ONLINE_TOURNAMENT
        && info->mCurrentMode != GameInfoManager::GM_DEMO
        && (!g_pNetworkSessionBase || g_pNetworkSessionBase->GetSessionMode() == NET_MODE_LOCAL);
#if defined(MSCHARGED_TWEAKS)
    if (g_bTrainingMatch && info->IsInFriendlyMode()) result->offline = 0;
#endif
    result->in_match = g_pGame != nullptr;
    result->count = 0;
    Values values(*result);
    AddGameInfo(values, *info);
    AddCups(values, *cups);
    values.Word(kStrikerChallenge + 0x34, g_pStrikerChallenge->mCurrentChallenge);
    values.Word(kStrikerChallenge + 0x68, int(g_pStrikerChallenge->mUnlocks.mUnlockedChallenges));
    AddGoals(values);
    const cGame* game = g_pGame;
    values.Word(kGame + 0x18, game ? game->m_eGameState : 0);
    values.Word(kGame + 0x28, game ? int(game->m_uMegastrikeNumShots) : 0);
    values.Word(kGame + 0x2C, game ? int(game->m_uMegastrikeCurShot) : 0);
    values.Word(kGame + 0x30, game ? int(game->m_uMegastrikeGoals) : 0);
    values.Word(kGame + 0x34, game ? DefendingTeam(*game) : 0);
    return true;
}
