// The trophy room (see trophy_room.h). The game's cut online tournament
// (NetTournManager) entered it from the online menu with its fe_presentation
// function TransitionOnlineMenuToTournament: the cup trophies hidden (native
// 7), a cut (no time) to the camera trophycentreofgold in its loop (23, 35),
// the tournament's trophy loaded on the stadium's marker 4 (13, 51).
// TransitionOnlineTournamentToMenu undid it: the trophy destroyed (3), the cup
// trophies shown (36), a cut back to fechoosecaptains, the online menu's (23).
// Neither pushes a scene, so the online menu stays on top. The trophy room
// does the same calls itself: it waits for the trophy before it cuts, and
// from the main menu it cuts where the main menu's own way out cuts, behind
// the navigation's doors (as the cup's way in from the main menu does).
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The trophy room belongs to the isolated original game module
#endif
#include "platform/trophy_room.h"

#include "platform/menu_snapshot.h"

#include "Game/BaseGameSceneManager.h"
#include "Game/DB/CupInterface.h"
#include "Game/Drawable/DrawableObj.h"
#include "Game/Camera/CameraMan.h"
#include "Game/Camera/animcam.h"
#include "Game/FE/feCamera.h"
#include "Game/FE/feCupFlow.h"
#include "Game/GameSceneManager.h"
#include "Game/NetTournManager.h"
#include "Game/Render/FrontEndPresentation.h"
#include "Game/Render/StadiumLoading.h"
#include "Game/SH/SHNavigation.h"
#include "Game/SH/SHOnlineHub.h"
#include "NL/gl/glMaterialParameters.h"
#include "NL/gl/glMemory.h"
#include "NL/gl/glModel.h"
#include "NL/nlMemory.h"
#include "NL/nlString.h"
#include "mscharged_tweaks.h"

#include <cstdio>
#include <cstring>

// The game being played (null in the front end).
class cGame;
extern cGame* g_pGame;
// The tournament trophy's texture bundle and model, loading (StadiumLoading.cpp).
extern StadiumLoadResult gTournamentTrophyLoadResults[2];

namespace {
// The cut tournament's cameras: the trophy, and the online menu's (the main
// menu's too: camera_idle.cam).
constexpr char kTrophyCamera[] = "trophycentreofgold";
constexpr char kOnlineMenuCamera[] = "fechoosecaptains";
// The main menu's transition into the online screens, called behind the
// navigation's doors: the online menu's camera on the main menu's, then the
// Mii list.
constexpr char kMainMenuToOnline[] = "TransitionMainMenuToOnlineMatch";
// Frames the room waits: for the main menu's way out to reach its doors
// (from the main menu), and for the online menu to let go on the way back
// to the main menu (else it cuts back to the online menu itself).
constexpr int kArriveFrames = 1800;
constexpr int kLeaveFrames = 600;

int sState = CHARGED_TROPHY_ROOM_OUT;
// The host asked to leave on the way in, and where to.
bool sLeaveWanted = false;
bool sLeaveToMainMenu = false;
// The cut tournament's own persona, given back on the way out (it only
// chooses the trophy while the tournament is inactive).
int sSavedPersona = 0;
// The camera is on the trophy; the trophy is loaded and in the world.
bool sCameraOnTrophy = false;
bool sTrophyLoaded = false;
// Frames in ARRIVING before the cut, in LEAVING.
int sFrames = 0;
// A trophy still loading when the online menu left: its data is freed once
// it arrives, without putting it in the world.
bool sDiscardLoad = false;
// The set's search going back to the room is logged once a set.
bool sSearchBackSaid = false;
// The set's search screen goes back to the room (tweak patch 0075): it
// stays in the online menu's place a moment after the set ended (it leaves
// at its next update, tweak patch 0058).
bool sSearchFromRoom = false;

// The trophy room's log line, with the resource pool's free memory: in and
// out ten times over, "out" must show the same figure each time.
void Log(const char* what)
{
    GLResourcePool* pool = glGetCurrentResourcePool();
    std::fprintf(stderr, "Trophy room: %s (pool free %lu)\n", what, pool ? pool->GetFreeMemory() : 0ul);
}

// As the script's native 23 with no time, a cut (and 35 when `loop`): the
// presentation camera `name` in place of the current one.
void CutTo(const char* name, bool loop)
{
    PushPresentationCamera(name, nullptr, 0.0f, true);
    if (auto* camera = static_cast<cAnimCamera*>(cCameraManager::PeekCamera())) camera->m_bCyclic = loop;
}

SHOnlineHub* TopOnlineHub()
{
    GameSceneManager* manager = GameSceneManager::Instance();
    if (!manager) return nullptr;
    const unsigned long depth = manager->mCurrentStackDepth;
    if (depth == 0 || depth > BaseGameSceneManager::MAX_SCENE_DEPTH) return nullptr;
    if (manager->m_sceneStack[depth - 1] != SCENE_ONLINE_MENU) return nullptr;
    return static_cast<SHOnlineHub*>(manager->mBaseSceneHandlerStack[depth - 1]);
}

void Out()
{
    if (NetTournManager* tournament = NetTournManager::Instance()) tournament->mCupPersona = sSavedPersona;
    sState = CHARGED_TROPHY_ROOM_OUT;
    sLeaveWanted = false;
    sCameraOnTrophy = false;
}

// The tournament trophies are skinned models (each has its skeleton and
// animation on the disc: art/animation/trophy*.shier and .cph), yet the
// tournament draws one as a static PlanarShadowDrawable that nothing poses.
// Their packets carry per-vertex matrix indices (stream 7); with no
// SkinMatrices bound their material loads no bone matrices, the vertices
// take whatever the last draw left in the matrix slots, and the trophy
// lands off the picture. Bind the rest pose instead, as ShaderSkinMesh
// binds a character's bones: identity bone matrices in the nine slots
// glx_LoadSkinMatrices fills (GX_PNMTX1 to GX_PNMTX9).
const float kRestPose[9][3][4] = {
    {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}, {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}},
    {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}, {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}},
    {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}, {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}},
    {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}, {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}},
    {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}},
};

void PoseTrophy()
{
    static const unsigned long skinMatrices = nlStringLowerHash("SkinMatrices");
    NetTournManager* tournament = NetTournManager::Instance();
    auto* trophy = tournament ? static_cast<DrawableObject*>(tournament->mTrophyPresentation) : nullptr;
    if (!trophy || !trophy->m_pModel) return;
    for (unsigned long n = 0; n < trophy->m_pModel->numPackets; ++n) {
        glModelPacket* packet = &trophy->m_pModel->packets[n];
        if (!glModelPacketGetStream(packet, 7) || !glHasMaterialParameter(packet, skinMatrices)) continue;
        glSetMaterialBufferParameter(packet, skinMatrices, reinterpret_cast<glMaterialBufferAddress>(kRestPose),
                                     sizeof kRestPose);
    }
}

// The trophy `persona` (another value: the Mushroom trophy) begins to load.
void BeginTrophy(int persona)
{
    NetTournManager* tournament = NetTournManager::Instance();
    if (persona < CUP_PERSONA_MUSHROOM || persona > CUP_PERSONA_NINTENDO) persona = CUP_PERSONA_MUSHROOM;
    sSavedPersona = tournament->mCupPersona;
    tournament->mCupPersona = persona;
    sTrophyLoaded = false;
    sCameraOnTrophy = false;
    sLeaveWanted = false;
    sFrames = 0;
    BeginLoadTournamentTrophy();
}

// The trophy loaded: into the world, posed.
void FinishTrophy()
{
    if (sTrophyLoaded || !IsTournamentTrophyLoaded()) return;
    FinishLoadTournamentTrophy();
    PoseTrophy();
    sTrophyLoaded = true;
}

// The camera on the trophy, in its loop, the cup trophies hidden.
void CutToTrophy(const char* why)
{
    SetCupTrophiesVisible(false);
    CutTo(kTrophyCamera, true);
    sCameraOnTrophy = true;
    Log(why);
}

// The room goes without its way out: the trophy (still loading: freed once
// it arrives) and the room, the cup trophies back.
void RemoveTrophy(const char* why)
{
    if (NetTournManager* tournament = NetTournManager::Instance()) tournament->DestroyTournamentTrophy();
    sDiscardLoad = !sTrophyLoaded;
    SetCupTrophiesVisible(true);
    Out();
    Log(why);
}

// Back to the online menu: a cut to its camera, its navigation again (as
// SHOnlineHub sets it).
void BackToOnlineMenu()
{
    CutTo(kOnlineMenuCamera, false);
    if (NetTournManager* tournament = NetTournManager::Instance()) tournament->DestroyTournamentTrophy();
    SetCupTrophiesVisible(true);
    if (SHNavigation* navigation = GetNavigationScene()) {
        navigation->SetButtons(NAVIGATION_BUTTON_BACK, true);
        navigation->SetBackButtonText(NAV_LOG_OUT);
    }
    Out();
    Log("out");
}

void StartLeaving()
{
    sLeaveWanted = false;
    if (!sLeaveToMainMenu) {
        BackToOnlineMenu();
        return;
    }
    // To the main menu, as the online menu's Back (its log out): the menu
    // goes out undrawn, then the game's own way back (out of the ball); the
    // trophy stays in sight until the online menu is gone.
    ChargedCompetitiveLeaveOnline("the trophy room was left");
    sState = CHARGED_TROPHY_ROOM_LEAVING;
    sFrames = 0;
    Log("leaving for the main menu");
}

void In()
{
    // The navigation's Log Out goes with the online menu.
    if (SHNavigation* navigation = GetNavigationScene()) navigation->HideButtons();
    sState = CHARGED_TROPHY_ROOM_IN;
    Log("in");
    if (sLeaveWanted) StartLeaving();
}

// From the main menu: the camera cut to the trophy behind the main menu's
// doors (mscharged_tweak_fe_transition_called) while the walk logs in; in
// once the online menu is at rest.
void Arrive(GameSceneManager* manager)
{
    if (SHOnlineHub* hub = TopOnlineHub(); hub && hub->mState == ONLINE_HUB_READY) {
        if (!sTrophyLoaded) return;
        // (The main menu went another way into the online screens.)
        if (!sCameraOnTrophy) CutToTrophy("the camera cut to the trophy at the online menu");
        In();
        return;
    }
    // The game did not get there: the walk stopped before the doors (a
    // popup, or it never began), or the game went back to the main menu
    // (a popup the player answered, the Mii list's Back).
    const char* gone = nullptr;
    if (!sCameraOnTrophy && !ChargedCompetitiveWalking()) gone = "the walk stopped before the main menu went online";
    else if (!sCameraOnTrophy && ++sFrames > kArriveFrames) gone = "the main menu never went online";
    else if (sCameraOnTrophy && manager->IsOnStack(SCENE_MAIN_MENU)) gone = "the game went back to the main menu";
    if (!gone) return;
    ChargedCompetitiveRoomWalkStop();
    RemoveTrophy(gone);
}
} // namespace

bool ChargedTrophyRoomCanEnter()
{
    if (sState != CHARGED_TROPHY_ROOM_OUT || sDiscardLoad || ChargedCompetitiveWalking()) return false;
    SHOnlineHub* hub = TopOnlineHub();
    FrontEndPresentation* presentation = FrontEndPresentation::GetInstance();
    NetTournManager* tournament = NetTournManager::Instance();
    return hub && hub->mState == ONLINE_HUB_READY && presentation && !presentation->IsActive() && tournament
        && tournament->mState == NET_TOURN_INACTIVE;
}

bool ChargedTrophyRoomEnter(int persona)
{
    if (!ChargedTrophyRoomCanEnter()) return false;
    BeginTrophy(persona);
    sState = CHARGED_TROPHY_ROOM_ENTERING;
    std::fprintf(stderr, "Trophy room: entering (trophy %d)\n", persona);
    return true;
}

bool ChargedTrophyRoomCanPrepare()
{
    NetTournManager* tournament = NetTournManager::Instance();
    return sState == CHARGED_TROPHY_ROOM_OUT && !sDiscardLoad && !ChargedCompetitiveWalking() && tournament
        && tournament->mState == NET_TOURN_INACTIVE && GameSceneManager::Instance();
}

bool ChargedTrophyRoomPrepare(int persona)
{
    if (!ChargedTrophyRoomCanPrepare()) return false;
    BeginTrophy(persona);
    sState = CHARGED_TROPHY_ROOM_ARRIVING;
    std::fprintf(stderr, "Trophy room: arriving from the main menu (trophy %d)\n", persona);
    return true;
}

void ChargedTrophyRoomLeave(bool to_main_menu)
{
    sLeaveToMainMenu = to_main_menu;
    if (sState == CHARGED_TROPHY_ROOM_ENTERING || sState == CHARGED_TROPHY_ROOM_ARRIVING) sLeaveWanted = true;
    else if (sState == CHARGED_TROPHY_ROOM_IN) StartLeaving();
}

void ChargedTrophyRoomFrame()
{
    if (!ChargedCompetitiveWalking()) sSearchBackSaid = false;
    if (GameSceneManager* manager = GameSceneManager::Instance();
        !ChargedCompetitiveWalking() && (!manager || !manager->IsOnStack(SCENE_ONLINE_MATCHMAKING_DRAFT)))
        sSearchFromRoom = false;
    if (sDiscardLoad && IsTournamentTrophyLoaded()) {
        for (StadiumLoadResult& result : gTournamentTrophyLoadResults) {
            nlFree(result.mData);
            result.mData = nullptr;
        }
        sDiscardLoad = false;
    }
    if (sState == CHARGED_TROPHY_ROOM_OUT) return;
    GameSceneManager* manager = GameSceneManager::Instance();
    // The front end went into a game (DestroyFrontEndState frees its scenes,
    // stadium and models at once, no frame between): the stadium freed the
    // trophy with its other drawables, and the cup trophies went with the
    // world. As the cut tournament (its native 0), the trophy is only let go.
    if (!manager || g_pGame) {
        if (NetTournManager* tournament = NetTournManager::Instance()) tournament->DetachTournamentTrophy();
        sDiscardLoad = !sTrophyLoaded;
        Out();
        Log("the front end went into a game; the trophy went with its stadium");
        return;
    }
    FinishTrophy();
    if (sState == CHARGED_TROPHY_ROOM_ARRIVING) {
        Arrive(manager);
        return;
    }
    // From the online menu: the camera cuts to the trophy once it is there
    // (the online menu shows until then).
    if (sState == CHARGED_TROPHY_ROOM_ENTERING) {
        if (!manager->IsOnStack(SCENE_ONLINE_MENU)) {
            RemoveTrophy("the online menu left before the trophy was there");
            return;
        }
        if (!sTrophyLoaded) return;
        CutToTrophy("the camera cut to the trophy");
        In();
        return;
    }
    // The online menu left the stack meanwhile (its own buttons still work
    // in the trophy room; on the way back to the main menu, its own Back):
    // its next screen has its own camera, the trophy and the hidden cup
    // trophies are put right here. A popup over it is fine, and so is a set's
    // walk: its RANKED search takes the online menu's place (tweak patch
    // 0056) and is played from the room, until the set ends (back in the
    // online menu after a search left, also the search of a set called off
    // meanwhile).
    if (!manager->IsOnStack(SCENE_ONLINE_MENU) && !ChargedCompetitiveWalking() && !sSearchFromRoom) {
        if (sState == CHARGED_TROPHY_ROOM_LEAVING) {
            RemoveTrophy("out, back to the main menu");
            return;
        }
        char line[96];
        const unsigned long depth = manager->mCurrentStackDepth;
        std::snprintf(line, sizeof line, "the online menu left (top scene %d); trophy removed",
                      depth > 0 && depth <= BaseGameSceneManager::MAX_SCENE_DEPTH ? int(manager->m_sceneStack[depth - 1])
                                                                                  : -1);
        RemoveTrophy(line);
        return;
    }
    // The online menu did not let go (a popup over it, the login gone): back
    // to it instead.
    if (sState == CHARGED_TROPHY_ROOM_LEAVING && ++sFrames > kLeaveFrames) {
        Log("the online menu stayed");
        BackToOnlineMenu();
    }
}

int ChargedTrophyRoomState() { return sState; }

bool ChargedTrophyRoomHidesOnlineMenu()
{
    return sState != CHARGED_TROPHY_ROOM_OUT && sState != CHARGED_TROPHY_ROOM_ENTERING;
}

#if defined(MSCHARGED_TWEAKS)
// Tweak patch 0073: the game's online menu waits while the room shows.
bool mscharged_tweak_online_menu_held(void) { return sState != CHARGED_TROPHY_ROOM_OUT; }

// Tweak patch 0098: TOURNAMENT from the main menu. The main menu's way out
// (its ball, the navigation's doors) calls its transition into the online
// screens behind the doors: the camera cuts on from there to the trophy.
void mscharged_tweak_fe_transition_called(const char* name)
{
    if (sState != CHARGED_TROPHY_ROOM_ARRIVING || sCameraOnTrophy || !name || std::strcmp(name, kMainMenuToOnline) != 0)
        return;
    FinishTrophy();
    CutToTrophy("the camera cut to the trophy behind the main menu's doors");
}

// Tweak patch 0074: a set's match goes into its game from the trophy, as the
// cut tournament's did (its loading scene plays TransitionOnlineTournamentToGame,
// whose last call lets the trophy go: the stadium frees it with the world).
bool mscharged_tweak_trophy_room_to_game(void)
{
    if (sState != CHARGED_TROPHY_ROOM_IN || !ChargedCompetitiveWalking()) return false;
    Log("the set's match goes in from the trophy");
    return true;
}

// Tweak patch 0075: a set's search from the room goes back to the online
// menu, whose room is still there (not to the RANKED screen, out of it).
// Tweak patch 0109: so does any search a walk went into past the RANKED
// screen (competitive_match.cpp).
int mscharged_tweak_search_back_scene(int scene)
{
    if (sState != CHARGED_TROPHY_ROOM_IN || !ChargedCompetitiveWalking())
        return ChargedCompetitiveSearchBackToOnlineMenu() ? int(SCENE_ONLINE_MENU) : scene;
    // (The search's screen asks on each of its makings: said once a set.)
    if (!sSearchBackSaid) Log("the set's search goes back to the room");
    sSearchBackSaid = true;
    sSearchFromRoom = true;
    return SCENE_ONLINE_MENU;
}
#endif
