// Recharged's HUD (tweak patch 0152, hud_snapshot.h): the match's scoreboard
// hands itself over after each update and this keeps what it shows for the
// host; FERender asks before drawing a scene and leaves the scoreboard to the
// host. Read only: the game is unchanged.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE) || !defined(MSCHARGED_TWEAKS)
#error The HUD snapshot belongs to the isolated original game module with tweaks
#endif

#include "platform/hud_snapshot.h"

#include "Game/AI/Powerups.h"
#include "Game/DB/CharacterInfo.h"
#include "Game/DB/GameProgress.h"
#include "Game/DB/StatsTracker.h"
#include "Game/FE/feAsyncImage.h"
#include "Game/FE/fePresentation.h"
#include "Game/FE/feTextureResource.h"
#include "Game/FE/tlComponentInstance.h"
#include "Game/FE/tlImageInstance.h"
#include "Game/FE/tlSlide.h"
#include "Game/Game.h"
#include "Game/GameInfo.h"
#include "Game/OverlayHandlerHUD.h"
#include "Game/Render/NumberDisplay.h"
#include "Game/Team.h"
#include "NL/nlString.h"
#include "mscharged_tweaks.h"

namespace
{
bool sHostDraws = false;
ChargedHudSnapshot sHud{};

unsigned TextureOf(const TLImageInstance* image)
{
    return image && image->m_pTextureResource ? unsigned(image->m_pTextureResource->GetTextureHandle()) : 0u;
}

// A cup's games are single ones but its last round, the championship against
// the cup's boss: the first to win two of three (CupManager::SetRoundResult).
// The cup's settings say a best of 3 all along, which the game never reads,
// and StatsTracker counts no cup game as won: the championship's earlier
// games are the cup's own, whose sides swap from one to the next.
void ReadCupSeries(ChargedHudSnapshot& s)
{
    CupManager* cup = CupManager::s_pInstance;
    if (!cup || !cup->mCurrentCup || cup->GetCurrentRoundType() != CUP_ROUND_FINALS) {
        s.games = 1;
        s.wins[0] = s.wins[1] = 0;
        return;
    }
    const int round = cup->GetCurrentRoundNumber();
    if (round < 0) return; // decided with this game: as it was
    s.games = 3;
    s.wins[0] = s.wins[1] = 0;
    for (int game = 0; game < round; ++game) {
        const BasicGameInfo* played = cup->mCurrentCup->GetGameInfo(CUP_ROUND_FINALS, game, 0);
        const int winner = played->GetWinningSide();
        if (winner < 0) continue;
        for (int side = 0; side < 2; ++side)
            if (played->GetTeam(winner) == s.teams[side]) ++s.wins[side];
    }
}
} // namespace

extern "C" bool mscharged_tweak_hud_stood_in(void)
{
    return sHostDraws && mscharged_tweak_enabled(MSCHARGED_TWEAK_OVERRIDE_RETAIL_MENUS);
}

extern "C" bool mscharged_tweak_hud_scene_drawn(unsigned long scene)
{
    static const unsigned long kScoreboard = nlStringLowerHash("art/fe/hud_2.fen");
    if (scene != kScoreboard || !mscharged_tweak_hud_stood_in()) return false;
    ++sHud.drawn;
    return true;
}

extern "C" void mscharged_tweak_hud_gone(void)
{
    const unsigned drawn = sHud.drawn;
    sHud = {};
    sHud.drawn = drawn;
}

extern "C" void mscharged_tweak_hud_updated(const void* instance)
{
    const HUDOverlay* hud = static_cast<const HUDOverlay*>(instance);
    if (!hud || !g_pGame || !g_pTeams[0] || !g_pTeams[1]) return;
    GameInfoManager* info = nlSingleton<GameInfoManager>::Instance();
    ChargedHudSnapshot& s = sHud;
    s.present = 1;
    static const unsigned long kSlideIn = nlStringLowerHash("Slide1");
    s.slid_in = hud->mPresentation && hud->mPresentation->m_currentSlide
        && hud->mPresentation->m_currentSlide->m_hash == kSlideIn;
    for (int side = 0; side < 2; ++side) {
        s.teams[side] = info->GetTeam(side);
        s.scores[side] = gpNumberDisplay ? (side == 0 ? gpNumberDisplay->mLeftScore : gpNumberDisplay->mRightScore)
                                         : g_pTeams[side]->m_nScore;
    }
    const GameplaySettings* settings = info->GetCurrentSettings();
    s.limit = settings ? int(settings->GameLimitType) : 0;
    StatsTracker* tracker = nlSingleton<StatsTracker>::Instance();
    if (info->IsInCupMode()) {
        ReadCupSeries(s);
    } else {
        // (The title screen's demo is a single game, whatever the settings say.)
        s.games = settings && !info->IsInDemoMode() ? int(settings->NumGames) : 1;
        s.wins[0] = tracker->GetNumGamesWon(0);
        s.wins[1] = tracker->GetNumGamesWon(1);
    }
    s.goal_limit = settings ? settings->GoalLimit : 0;
    s.training = g_bTrainingMatch && info->IsInFriendlyMode() && !info->IsOnline();
    s.clock_hidden = info->mIsInStrikers101Mode != 0;
    s.remaining = g_pGame->GetGameDuration() - g_pGame->GetGameTime();
    s.overtime = tracker->IsOvertime();
    s.match_point = s.limit == GAME_LIMIT_GOALS && g_pGame->MatchPoint(0) && g_pGame->MatchPoint(1);
    const HUDPowerUpDisplay& items = hud->mPowerUpDisplay;
    for (int team = 0; team < 2; ++team) {
        for (int slot = 0; slot < 2; ++slot) {
            const PowerUpTeamType held = g_pTeams[team]->GetPowerUpByIndex(slot);
            ChargedHudItem& item = s.items[team][slot];
            item.texture = held.eType == POWER_UP_NONE ? 0u : TextureOf(items.m_pImagePowerUps[0][team][slot]);
            item.count = item.texture ? held.nnumOfPowerups : 0;
            item.fresh = item.texture && items.mNumFlareCycles[team][slot] != -1;
        }
        // The tank as the game's meter has it: its fill's width of the full one.
        const HUDCaptainMeter& meter = hud->mCaptainMeter;
        s.meter[team] = -1.0f;
        if (meter.mMeterShown[team] && meter.m_pMeterFill[team] && meter.mMeterFullScale[team] > 0.0f) {
            const float fraction = meter.m_pMeterFill[team]->GetScale().f.x / meter.mMeterFullScale[team];
            s.meter[team] = fraction < 0.0f ? 0.0f : fraction > 1.0f ? 1.0f : fraction;
        }
        const AsyncImage* head = hud->mAsyncImage[team];
        s.heads[team] = head && head->mLoadState == LS_IDLE ? TextureOf(head->mImageInstance) : 0u;
        s.heads_mirrored[team] = head && head->mImageInstance && head->mImageInstance->GetScale().f.x < 0.0f;
        const int captain = s.teams[team], opponent = s.teams[1 - team];
        s.away_kit[team] = captain >= 0 && opponent >= 0
            && (CaptainsNeedAlternateColour(captain, opponent) || CaptainsWearAwayKit(team, captain, opponent));
        s.made_away_colour[team] = s.away_kit[team]
            ? mscharged_tweak_away_kit_colour(GetCharacterInfo(GetCharacterIndexFromCaptain(captain)).mName)
            : 0u;
    }
}

extern "C" __attribute__((visibility("default"))) bool charged_hud_snapshot(ChargedHudSnapshot* snapshot,
                                                                            unsigned size)
{
    if (!snapshot || size != sizeof(ChargedHudSnapshot)) return false;
    *snapshot = sHud;
    return true;
}

extern "C" __attribute__((visibility("default"))) void charged_configure_hud(bool on)
{
    sHostDraws = on;
}
