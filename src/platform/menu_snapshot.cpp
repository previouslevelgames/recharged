// Recharged's menus over the game (tweak patch 0070): keeps what the front end
// hands over of its players' cursors while the host draws a menu (the cursors
// are then drawn by the host, on top of it) and does what the host asks in the
// game's next frame (sounds, the game's options, a forfeit). With the
// development switch "Override retail menus" the menus also stand in for the
// game's: it reads the match's PauseMenuScene and the front end's OptionsScene
// after a frame, and counts the game's buttons Recharged's pages take.
// Reading changes nothing in the game.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE)
#error The menu snapshot belongs to the isolated original game module
#endif
#include "platform/menu_snapshot.h"
#include "platform/draft_rows.h"
#include "platform/front_end_text.h"
#include "platform/menu_rest.h"
#include "platform/online_match_snapshot.h"
#include "platform/queue_match.h"
#include "platform/trophy_room.h"

#include "Game/BaseGameSceneManager.h"
#include "Game/DB/GameProgress.h"
#include "Game/DB/SaveLoad.h"
#include "Game/DB/UserOptions.h"
#include "Game/FE/FEAudio.h"
#include "Game/FE/feCupFlow.h"
#include "Game/FE/feDPD.h"
#include "Game/FE/feRender.h"
#include "Game/FE/feFinder.h"
#include "Game/FE/feFinder_impl.h"
// InlineHasher's constructors: without them the module calls address 0 on
// Windows (its unresolved symbols link as 0) where no other unit kept a copy.
#include "Game/FE/feInlineHasher.h"
#include "Game/FE/fePackage.h"
#include "Game/FE/fePointerButton.h"
#include "Game/FE/fePresentation.h"
#include "Game/FE/feScene.h"
#include "Game/FE/feTextureResource.h"
#include "Game/FE/tlComponentInstance.h"
#include "Game/FE/tlImageInstance.h"
#include "Game/FE/tlTextInstance.h"
#include "Game/GameInfo.h"
#include "Game/GameSceneManager.h"
#include "Game/FE/feManager.h"
#include "Game/Render/RLViewLayers.h"
#include "Game/Render/ShootToScoreArrow.h"
#include "Game/FE/fePopupMenu.h"
#include "Game/NetworkSession.h"
#include "Game/SH/SHMainMenu.h"
#include "Game/SH/SHHallOfFame.h"
#include "Game/SH/SHGameResults.h"
#include "Game/SH/SHNavigation.h"
#include "Game/SH/SHOnlineFriendsDraft.h"
#include "Game/SH/SHOnlineHub.h"
#include "Game/SH/SHOnlineMatchmakingDraft.h"
#include "Game/SH/SHOptions.h"
#include "Game/SH/SHPause.h"
#include "Game/Team.h"
#include "NL/gl/glDraw2.h"
#include "NL/gl/glDraw3.h"
#include "NL/gl/glMatrix.h"
#include "NL/gl/glStruct.h"
#include "NL/glx/glxTexture.h"
#include "NL/nlString.h"
#include "NL/plat/nlFlash.h"
#include "mscharged_tweaks.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <cstring>
#include <ctime>
#include <vector>

class cGame;
extern cGame* g_pGame;

namespace {
// The game's text code at `text` (a '{', nlEscapeSequence): its length up to
// its '}', 0 if there is none (the '{' is then text), and `shown`, what one
// line shows for it: a space for {nbs} and {p} (a new line), the brace for
// {{}, nothing (0) for a colour and the rest.
std::size_t TextCode(const unsigned short* text, unsigned& shown)
{
    std::size_t end = 1;
    while (end < 32 && text[end] && text[end] != '}') ++end;
    if (text[end] != '}') return 0;
    const auto is = [&](const char* word) {
        const std::size_t length = std::strlen(word);
        if (end - 1 != length) return false;
        for (std::size_t k = 0; k < length; ++k)
            if (text[1 + k] != static_cast<unsigned char>(word[k])) return false;
        return true;
    };
    shown = is("nbs") || is("p") ? ' ' : is("{") ? '{' : 0;
    return end + 1;
}

// The game's text (native UTF-16 of the basic plane) as UTF-8 in `out`,
// cut at a whole character.
void CopyUtf8(const unsigned short* text, char* out, std::size_t size)
{
    std::size_t at = 0;
    for (std::size_t n = 0; text && text[n] && n < 256; ++n) {
        unsigned code = text[n];
        char bytes[3];
        std::size_t count = 0;
        if (code == '{') {
            unsigned shown = 0;
            if (const std::size_t length = TextCode(text + n, shown)) {
                n += length - 1;
                // One space where the game breaks the line, none at the start.
                if (shown == 0 || (shown == ' ' && (at == 0 || out[at - 1] == ' '))) continue;
                code = shown;
            }
        }
        if (code < 0x20) continue; // the game's line breaks and markers
        if (code < 0x80) bytes[count++] = char(code);
        else if (code < 0x800) {
            bytes[count++] = char(0xC0 | (code >> 6));
            bytes[count++] = char(0x80 | (code & 0x3F));
        } else if (code >= 0xD800 && code <= 0xDFFF) continue; // no surrogates in the game's fonts
        else {
            bytes[count++] = char(0xE0 | (code >> 12));
            bytes[count++] = char(0x80 | ((code >> 6) & 0x3F));
            bytes[count++] = char(0x80 | (code & 0x3F));
        }
        if (at + count >= size) break;
        std::memcpy(out + at, bytes, count);
        at += count;
    }
    while (at > 0 && out[at - 1] == ' ') --at;
    out[at] = '\0';
}

// The text `name` on a component's slide `slide`, or null. Through the
// component's slides, as the game's own finding on a component does
// (FEFindInstance): a component instance's own children (what FEFinder's Find
// looks through for a plain TLInstance) are none, so its texts (the pause
// menu's buttons, a challenge's OBJECTIVE among them) were never found.
TLTextInstance* TextOf(TLComponentInstance* component, const char* slide, const char* name)
{
    if (!component) return nullptr;
    auto* text = static_cast<TLInstance*>(
        FEFindInstance(component, InlineHasher(slide), InlineHasher(name), 0, 0, 0, 0));
    return text && text->GetType() == TLAT_TEXT ? static_cast<TLTextInstance*>(text) : nullptr;
}

// Recharged's menus (F1, HOME, the prompts, an online match's menu) have the
// module's services: the snapshot, the commands, the players' cursors.
constexpr bool Available()
{
#if defined(MSCHARGED_TWEAKS)
    return true;
#else
    return false;
#endif
}

// The development switch "Override retail menus": Recharged's menus also
// stand in for the game's pause menu, Options and the main menu's ONLINE.
bool Replaced()
{
#if defined(MSCHARGED_TWEAKS)
    return mscharged_tweak_pause_menu_replaced();
#else
    return false;
#endif
}

// The scene on top of `manager`'s stack when it is `scene`, or null.
BaseSceneHandler* TopScene(const BaseGameSceneManager* manager, SceneList scene)
{
    if (!manager) return nullptr;
    const unsigned long depth = manager->mCurrentStackDepth;
    if (depth == 0 || depth > BaseGameSceneManager::MAX_SCENE_DEPTH) return nullptr;
    if (manager->m_sceneStack[depth - 1] != scene) return nullptr;
    return manager->mBaseSceneHandlerStack[depth - 1];
}

// The pause menu when it is the match overlays' top scene, or null.
PauseMenuScene* TopPauseMenu() { return static_cast<PauseMenuScene*>(TopScene(g_pOverlayManager, SCENE_PAUSE)); }

// The pause menu on top, its scene created and no quit under way.
PauseMenuScene* RestingPauseMenu()
{
    PauseMenuScene* scene = TopPauseMenu();
    if (!scene || !scene->IsSceneReady() || scene->mQuitDelay > 0.0f) return nullptr;
    return scene;
}

// A Strikers 101 lesson (the Striker Challenges below Mario's are its lessons).
bool StrikersLesson(const GameInfoManager* info)
{
    return info && info->IsInChallengeMode() && g_pStrikerChallenge
        && g_pStrikerChallenge->mCurrentChallenge < STRIKER_CHALLENGE_MARIO;
}

// The pause menu of an offline match to quit, at rest as above: the match's,
// or a Strikers 101 lesson's (its own scene, pausemenu101_v3.fen, of the same
// class).
PauseMenuScene* RestingQuitMenu()
{
    PauseMenuScene* scene = TopPauseMenu();
    if (!scene) scene = static_cast<PauseMenuScene*>(TopScene(g_pOverlayManager, SCENE_STRIKERS_101_PAUSE));
    if (!scene || !scene->IsSceneReady() || scene->mQuitDelay > 0.0f) return nullptr;
    return scene;
}

// The pause menu Recharged draws: the switch on, and the menu as above.
PauseMenuScene* ShownPauseMenu() { return Replaced() ? RestingPauseMenu() : nullptr; }

// The front end's Options (the main menu's OPTIONS, options_main_menu.fen)
// Recharged draws: the switch on, the scene on top of the front end's, its
// scene created, nothing of the overlays' over it.
OptionsScene* ShownOptions()
{
    if (!Replaced()) return nullptr;
    if (g_pOverlayManager && g_pOverlayManager->mCurrentStackDepth != 0) return nullptr;
    auto* scene = static_cast<OptionsScene*>(TopScene(GameSceneManager::Instance(), SCENE_OPTIONS));
    if (!scene || !scene->IsSceneReady()) return nullptr;
    return scene;
}

// Recharged's pages show over the game (the host's command): the players'
// cursors are the host's to draw.
bool sCursors = false;

// Whether Recharged draws a menu, whose players' cursors it draws too.
bool MenuShown() { return ShownPauseMenu() || ShownOptions() || sCursors; }

// The host draws the players' cursors over its own things on the game's
// menus (the community's badge on the main menu): the game leaves them out.
bool sCursorsOnTop = false;

// The main menu when it is the front end's top scene, or null.
SHMainMenu* TopMainMenu()
{
    if (g_pOverlayManager && g_pOverlayManager->mCurrentStackDepth != 0) return nullptr;
    return static_cast<SHMainMenu*>(TopScene(GameSceneManager::Instance(), SCENE_MAIN_MENU));
}

// The main menu on top and at rest: nothing chosen on it, no save loading.
SHMainMenu* RestingMainMenu()
{
    SHMainMenu* menu = TopMainMenu();
    return menu && !menu->mItemSelected && !menu->mWaitingForLoad ? menu : nullptr;
}

// The main menu's player as it took them last (tweak patch 0110): where they
// pointed (kNowhere: nowhere), and their presses there.
constexpr float kNowhere = -9999.0f;
float sMainPointerX = kNowhere, sMainPointerY = kNowhere;
unsigned sMainPresses = 0;
float sMainPressX = kNowhere, sMainPressY = kNowhere;

// Recharged's ONLINE stands in for the game's online menu (issue #219): with
// Recharged's menus on, that menu is never drawn (tweak patch 0122).
bool OnlineMenuStoodIn() { return Replaced(); }

// How many times the game went to open one of its closed online scenes (tweak
// patch 0123): there should be no way left to them.
unsigned sLegacyRefused = 0;

// The game's online menu (NINTENDO WFC CENTRAL) on top and at rest where
// Recharged's ONLINE stands in for it: not the trophy room's (on its way, in
// it, on its way out), no set or RANKED on its way from it. Null otherwise.
SHOnlineHub* StoodInOnlineMenu()
{
    if (!OnlineMenuStoodIn() || ChargedTrophyRoomState() != CHARGED_TROPHY_ROOM_OUT || ChargedCompetitiveWalking())
        return nullptr;
    auto* hub = static_cast<SHOnlineHub*>(TopScene(GameSceneManager::Instance(), SCENE_ONLINE_MENU));
    return hub && hub->mState == ONLINE_HUB_READY ? hub : nullptr;
}

// The online draft screen (a RANKED search and its draft) on top, its scene
// created, where Recharged's DOMINATION DRAFT stands in for it (tweak patch
// 0140); null otherwise.
SHOnlineMatchmakingDraft* StoodInDraft()
{
    if (!mscharged::platform::DraftStandsIn()) return nullptr;
    auto* scene = static_cast<SHOnlineMatchmakingDraft*>(
        TopScene(GameSceneManager::Instance(), SCENE_ONLINE_MATCHMAKING_DRAFT));
    return scene && scene->IsSceneReady() ? scene : nullptr;
}

// The friends' draft screen, where a set's parties draft (tweak patch 0131),
// on top, its scene created, where DOMINATION DRAFT stands in for it as well
// (tweak patch 0142); null otherwise.
SHOnlineFriendsDraft* StoodInFriendsDraft()
{
    if (!mscharged::platform::DraftStandsIn()) return nullptr;
    auto* scene = static_cast<SHOnlineFriendsDraft*>(TopScene(GameSceneManager::Instance(), SCENE_ONLINE_FRIENDS_DRAFT));
    return scene && scene->IsSceneReady() ? scene : nullptr;
}

// The RANKED queue's match between its search and its draft (tweak patch
// 0151): the screen for its connection runs undrawn, or the draft's comes up,
// and DOMINATION DRAFT stays. ChargedMenuSnapshot::draft_connection.
int HeldDraft()
{
    using mscharged::queue_match::Connection;
    if (!mscharged::queue_match::ConnectionUnseen()) return 0;
    const bool accepted = mscharged::queue_match::ConnectionState() == Connection::Accepted;
    const auto* manager = GameSceneManager::Instance();
    if (TopScene(manager, SCENE_ONLINE_CONNECTION_QUALITY)) return accepted ? 2 : 1;
    const BaseSceneHandler* draft = accepted ? TopScene(manager, SCENE_ONLINE_MATCHMAKING_DRAFT) : nullptr;
    return draft && !draft->IsSceneReady() ? 2 : 0;
}

// DOMINATION DRAFT's BACK, for the draft screen's next update (it takes it,
// mscharged_tweak_draft_back_taken).
bool sDraftBack = false;
// The screen's title as last read (it stays while the draft is held).
char sDraftTitle[sizeof ChargedMenuSnapshot::draft_title];

// The player waits in Recharged's RANKED queue (CHARGED_MENU_QUEUE_ASKS):
// the main menu's cup and Striker Challenges are taken (tweak patch 0148),
// except while the host presses them again (CHARGED_MENU_MAIN_ITEM).
bool sQueueAsks = false;
bool sItemLetThrough = false;
// The offline match was quit for the RANKED queue's match
// (CHARGED_MENU_QUIT_MATCH): the front end goes back to the main menu
// (tweak patch 0149, mscharged_tweak_queue_back_to_main_menu).
bool sQuitForQueue = false;

// The match against another machine running (ChargedNetworkMatch).
ChargedNetworkMatch NetworkMatch()
{
    if (!g_pGame || !g_pNetworkSession) return CHARGED_NETWORK_NONE;
    switch (g_pNetworkSession->GetSessionMode()) {
    case NET_MODE_LAN: return CHARGED_NETWORK_LAN;
    case NET_MODE_ONLINE: return CHARGED_NETWORK_ONLINE;
    default: return CHARGED_NETWORK_NONE;
    }
}

// The player forfeited the online match: its network popup (the connection
// it closed) is answered for them, until the game is back in its menus.
bool sForfeiting = false;

// The cursors' quads the front end handed over since the host last read them,
// and the cursor being drawn (its pad, -1 for none) with its scene's view
// offset (the front end adds it to every matrix).
ChargedMenuSnapshot::Quad sQuads[64];
int sQuadCount = 0;
int sCapturePad = -1;
float sViewX = 0.0f, sViewY = 0.0f;
// Recharged's menu shows: the cursor goes to the host only, the game leaves
// it out of its picture (else the host just learns the hand's look); and
// whether it left any of the quads read next out.
bool sCaptureHides = false;
bool sQuadsHidden = false;
// The header picture's texture (cupscreenheader_default.tga, the orange bar
// with the game's logo behind a menu's title).
constexpr unsigned long kHeaderPicture = 0xC1847BD5ul;
// The game's own menu sounds (FEAudio anim audio events), by ChargedMenuSound.
constexpr unsigned long kMenuSounds[] = {0xF6EB899Eul, 0xF0AFD586ul, 0x304FDD1Eul, 0x3021A1EEul, 0x362F2841ul};

// The game's buttons Recharged's pages took.
unsigned sTaken = 0;
int sTakenMenu = 0, sTakenButton = -1, sTakenPad = -1;

// What the host asked for, done in the game's next frame (BeginFrameTask).
ChargedMenuCommand sCommands[16];
int sCommandCount = 0;

// The front end's matrices map a row vector: (x, y, z, 1) * m.
void Transform(const float* m, float x, float y, float z, float& outX, float& outY)
{
    outX = x * m[0] + y * m[4] + z * m[8] + m[12] - sViewX;
    outY = x * m[1] + y * m[5] + z * m[9] + m[13] - sViewY;
}

ChargedMenuSnapshot::Quad* NextQuad(unsigned texture)
{
    if (sQuadCount >= int(sizeof sQuads / sizeof sQuads[0])) return nullptr;
    ChargedMenuSnapshot::Quad* quad = &sQuads[sQuadCount++];
    *quad = {};
    quad->texture = texture;
    quad->pad = sCapturePad;
    return quad;
}

// GX texture tiles (the console's order and layout) as RGBA rows.
std::uint16_t Be16(const std::uint8_t* p) { return std::uint16_t(p[0] << 8 | p[1]); }

void Put(std::uint8_t* rgba, int width, int height, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b,
         std::uint8_t a)
{
    if (x >= width || y >= height) return;
    std::uint8_t* out = rgba + (std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4;
    out[0] = r, out[1] = g, out[2] = b, out[3] = a;
}

void Rgb565(std::uint16_t v, std::uint8_t c[4])
{
    c[0] = std::uint8_t(((v >> 11) & 31) * 255 / 31);
    c[1] = std::uint8_t(((v >> 5) & 63) * 255 / 63);
    c[2] = std::uint8_t((v & 31) * 255 / 31);
    c[3] = 255;
}

void Rgb5a3(std::uint16_t v, std::uint8_t c[4])
{
    if (v & 0x8000) {
        c[0] = std::uint8_t(((v >> 10) & 31) * 255 / 31);
        c[1] = std::uint8_t(((v >> 5) & 31) * 255 / 31);
        c[2] = std::uint8_t((v & 31) * 255 / 31);
        c[3] = 255;
    } else {
        c[0] = std::uint8_t(((v >> 8) & 15) * 17);
        c[1] = std::uint8_t(((v >> 4) & 15) * 17);
        c[2] = std::uint8_t((v & 15) * 17);
        c[3] = std::uint8_t(((v >> 12) & 7) * 255 / 7);
    }
}

// Level 0 of `data` (`size` bytes) in `format` into `rgba` (width * height * 4
// bytes); a CI8 texture's colours are `palette` (`entries` RGB5A3 words, the
// console's order, as the game's TLUT). False for a format it cannot read or
// too little data.
bool DecodeGx(const std::uint8_t* data, std::size_t size, eGXTextureFormat format, int width, int height,
              const std::uint8_t* palette, int entries, std::uint8_t* rgba)
{
    int tileW = 4, tileH = 4;
    std::size_t tileBytes = 32;
    switch (format) {
    case GXTex_I4: tileW = 8, tileH = 8; break;
    case GXTex_I8: case GXTex_A8: tileW = 8; break;
    case GXTex_CI8:
        if (!palette || entries <= 0) return false;
        tileW = 8;
        break;
    case GXTex_IA8: case GXTex_RGB565: case GXTex_RGB5A3: break;
    case GXTex_RGBA8: tileBytes = 64; break;
    case GXTex_CMPR: tileW = 8, tileH = 8; break;
    default: return false;
    }
    const int tilesX = (width + tileW - 1) / tileW, tilesY = (height + tileH - 1) / tileH;
    if (std::size_t(tilesX) * std::size_t(tilesY) * tileBytes > size) return false;
    const std::uint8_t* tile = data;
    for (int ty = 0; ty < tilesY; ++ty)
        for (int tx = 0; tx < tilesX; ++tx, tile += tileBytes) {
            const int x0 = tx * tileW, y0 = ty * tileH;
            switch (format) {
            case GXTex_I4:
                for (int n = 0; n < 64; ++n) {
                    const std::uint8_t byte = tile[n / 2];
                    const std::uint8_t i = std::uint8_t((n & 1 ? byte & 15 : byte >> 4) * 17);
                    Put(rgba, width, height, x0 + n % 8, y0 + n / 8, i, i, i, i);
                }
                break;
            case GXTex_I8:
                for (int n = 0; n < 32; ++n) Put(rgba, width, height, x0 + n % 8, y0 + n / 8, tile[n], tile[n], tile[n], tile[n]);
                break;
            case GXTex_A8:
                for (int n = 0; n < 32; ++n) Put(rgba, width, height, x0 + n % 8, y0 + n / 8, 255, 255, 255, tile[n]);
                break;
            case GXTex_CI8:
                for (int n = 0; n < 32; ++n) {
                    std::uint8_t c[4] = {0, 0, 0, 0};
                    if (tile[n] < entries) Rgb5a3(Be16(palette + tile[n] * 2), c);
                    Put(rgba, width, height, x0 + n % 8, y0 + n / 8, c[0], c[1], c[2], c[3]);
                }
                break;
            case GXTex_IA8:
                for (int n = 0; n < 16; ++n) {
                    const std::uint8_t a = tile[n * 2], i = tile[n * 2 + 1];
                    Put(rgba, width, height, x0 + n % 4, y0 + n / 4, i, i, i, a);
                }
                break;
            case GXTex_RGB565:
            case GXTex_RGB5A3:
                for (int n = 0; n < 16; ++n) {
                    std::uint8_t c[4];
                    if (format == GXTex_RGB565) Rgb565(Be16(tile + n * 2), c);
                    else Rgb5a3(Be16(tile + n * 2), c);
                    Put(rgba, width, height, x0 + n % 4, y0 + n / 4, c[0], c[1], c[2], c[3]);
                }
                break;
            case GXTex_RGBA8:
                for (int n = 0; n < 16; ++n)
                    Put(rgba, width, height, x0 + n % 4, y0 + n / 4, tile[n * 2 + 1], tile[32 + n * 2], tile[32 + n * 2 + 1],
                        tile[n * 2]);
                break;
            case GXTex_CMPR:
                // Four 4x4 blocks (DXT1 with big-endian colours), left to right, top to bottom.
                for (int block = 0; block < 4; ++block) {
                    const std::uint8_t* b = tile + block * 8;
                    const std::uint16_t c0 = Be16(b), c1 = Be16(b + 2);
                    std::uint8_t colours[4][4];
                    Rgb565(c0, colours[0]);
                    Rgb565(c1, colours[1]);
                    for (int k = 0; k < 3; ++k) {
                        if (c0 > c1) {
                            colours[2][k] = std::uint8_t((2 * colours[0][k] + colours[1][k]) / 3);
                            colours[3][k] = std::uint8_t((colours[0][k] + 2 * colours[1][k]) / 3);
                        } else {
                            colours[2][k] = std::uint8_t((colours[0][k] + colours[1][k]) / 2);
                            colours[3][k] = 0;
                        }
                    }
                    colours[2][3] = 255;
                    colours[3][3] = c0 > c1 ? 255 : 0;
                    const int bx = x0 + (block & 1) * 4, by = y0 + (block >> 1) * 4;
                    for (int row = 0; row < 4; ++row)
                        for (int col = 0; col < 4; ++col) {
                            const int index = (b[4 + row] >> (6 - col * 2)) & 3;
                            Put(rgba, width, height, bx + col, by + row, colours[index][0], colours[index][1],
                                colours[index][2], colours[index][3]);
                        }
                }
                break;
            default: return false;
            }
        }
    return true;
}
} // namespace

#if defined(MSCHARGED_TWEAKS)
int mscharged_tweak_cursor_capture_begin(const void* instance)
{
    const int previous = sCapturePad;
    if (previous >= 0 || !instance) return previous;
    for (int pad = 0; pad < 4; ++pad)
        if (instance == GetPointerInstance(pad)) {
            if (!FERender::m_pRenderScene) return previous;
            sCapturePad = pad;
            sCaptureHides = MenuShown() || sCursorsOnTop;
            sViewX = FERender::m_pRenderScene->m_matView.e[12];
            sViewY = FERender::m_pRenderScene->m_matView.e[13];
            break;
        }
    return previous;
}

void mscharged_tweak_cursor_capture_end(int previous)
{
    sCapturePad = previous;
    if (previous < 0) sCaptureHides = false;
}

bool mscharged_tweak_cursor_capture_quad(unsigned long texture, const void* matrix, const void* quad)
{
    if (sCapturePad < 0 || !matrix || !quad) return false;
    const float* m = static_cast<const nlMatrix4*>(matrix)->e;
    const glQuad3& source = *static_cast<const glQuad3*>(quad);
    if (ChargedMenuSnapshot::Quad* out = NextQuad(unsigned(texture))) {
        for (int n = 0; n < 4; ++n) {
            Transform(m, source.m_pos[n].x, source.m_pos[n].y, source.m_pos[n].z, out->x[n], out->y[n]);
            out->u[n] = source.m_uv[n].x;
            out->v[n] = source.m_uv[n].y;
        }
        std::memcpy(out->rgba, source.m_colour[0].c, 4);
    }
    if (sCaptureHides) sQuadsHidden = true;
    return sCaptureHides;
}

bool mscharged_tweak_cursor_capture_text(unsigned long texture, const void* matrix_handle, const void* quads, int count)
{
    if (sCapturePad < 0 || !quads) return false;
    nlMatrix4 matrix;
    std::memset(&matrix, 0, sizeof matrix);
    matrix.e[0] = matrix.e[5] = matrix.e[10] = matrix.e[15] = 1.0f;
    if (matrix_handle) glGetMatrix(*static_cast<const glMatrixHandle*>(matrix_handle), matrix);
    const glPoly2* polys = static_cast<const glPoly2*>(quads);
    for (int n = 0; n < count; ++n) {
        ChargedMenuSnapshot::Quad* out = NextQuad(unsigned(texture));
        if (!out) break;
        // The font's corners: top left, bottom left, bottom right, top right.
        for (int k = 0; k < 4; ++k) {
            Transform(matrix.e, polys[n].m_pos[k].x, polys[n].m_pos[k].y, 0.0f, out->x[k], out->y[k]);
            out->u[k] = polys[n].m_uv[k].x;
            out->v[k] = polys[n].m_uv[k].y;
        }
        std::memcpy(out->rgba, polys[n].m_colour[0].c, 4);
    }
    if (sCaptureHides && count > 0) sQuadsHidden = true;
    return sCaptureHides;
}
#endif

namespace {
// The scene's header, title and buttons' texts from its presentation.
void ReadPausePresentation(PauseMenuScene* scene, ChargedMenuSnapshot& s)
{
    if (!scene->mFEScene || !scene->mFEScene->m_pFEPackage) return;
    FEPresentation* presentation = scene->mFEScene->m_pFEPackage->GetPresentation();
    if (!presentation) return;
    TLComponentInstance* heading = FEFinder<TLComponentInstance, 4>::Find(
        presentation->m_currentSlide, InlineHasher("Layer"), InlineHasher("TITLE2"));
    for (const char* slide : {"challenges", "tutorials"})
        if (TLTextInstance* text = TextOf(heading, slide, "TITLE")) {
            CopyUtf8(text->GetString(), s.title, sizeof s.title);
            if (s.title[0]) break;
        }
    // The header picture: the game's quad is 100 units scaled.
    if (TLImageInstance* header = FEFinder<TLImageInstance, TLAT_IMAGE>::Find(
            presentation->m_currentSlide, InlineHasher("Layer"), InlineHasher("cupscreenheader_default"))) {
        const FETextureResource* resource = header->m_pTextureResource;
        if (resource && resource->IsValid()) {
            s.header_texture = resource->GetTextureHandle();
            s.header_x = header->GetPosition().f.x;
            s.header_y = header->GetPosition().f.y;
            s.header_width = 100.0f * header->GetScale().f.x;
            s.header_height = 100.0f * header->GetScale().f.y;
        }
    }
}

// A draft screen's title as the game says it (both screens have the same file).
void ReadDraftTitle(BaseSceneHandler* scene, ChargedMenuSnapshot& s)
{
    if (!scene->mFEScene || !scene->mFEScene->m_pFEPackage) return;
    FEPresentation* presentation = scene->mFEScene->m_pFEPackage->GetPresentation();
    if (!presentation) return;
    TLComponentInstance* heading = FEFinder<TLComponentInstance, 4>::Find(
        presentation->m_currentSlide, InlineHasher("Layer"), InlineHasher("Title2"));
    if (TLSlide* slide = heading ? heading->GetActiveSlide() : nullptr)
        if (TLTextInstance* text = FEFinder<TLTextInstance, 2>::Find(slide, InlineHasher("Title")))
            CopyUtf8(text->GetString(), s.draft_title, sizeof s.draft_title);
}

// What DOMINATION DRAFT shows of the draft screen besides its rows.
void ReadDraft(SHOnlineMatchmakingDraft* scene, ChargedMenuSnapshot& s)
{
    s.draft = 1;
    // As the screen's own BACK: once its rows came in, no error over them.
    s.draft_can_cancel = scene->mCanCancel && scene->mIntroFinished && !scene->mErrorPopupOpen ? 1 : 0;
    s.draft_slots = std::clamp(scene->mPlayerCount, 0, 4);
    s.draft_connected = scene->mDraftStarted ? s.draft_slots : std::clamp(scene->mConnectionCount, 0, 4);
    ReadDraftTitle(scene, s);
    std::memcpy(sDraftTitle, s.draft_title, sizeof sDraftTitle);
}

// The same between the RANKED queue's search and its match's draft: both games
// are here, and nothing goes back any more.
void ReadHeldDraft(int connection, ChargedMenuSnapshot& s)
{
    s.draft = 1;
    s.draft_slots = s.draft_connected = 2;
    s.draft_connection = connection;
    std::memcpy(s.draft_title, sDraftTitle, sizeof s.draft_title);
}

// The friends' draft screen's (a set's parties' draft): no way out of it.
void ReadFriendsDraft(SHOnlineFriendsDraft* scene, ChargedMenuSnapshot& s)
{
    s.draft = 1;
    s.draft_can_cancel = 0;
    s.draft_slots = s.draft_connected = std::clamp(scene->mPlayerCount, 0, 4);
    ReadDraftTitle(scene, s);
}

void ReadPause(PauseMenuScene* scene, ChargedMenuSnapshot& s)
{
    s.menu = CHARGED_MENU_PAUSE;
    s.ready = scene->mInitialized && !scene->mIsInTransition;
    s.leaving = scene->mIsInTransition && scene->mTransitionTo != PauseMenuScene::TT_IN;
    s.controller = -1;
    for (int n = 0; n < 7; ++n) {
        ChargedMenuSnapshot::Button& button = s.buttons[n];
        // Its pointer region once the opening slide has set it up.
        if (scene->mInitialized) {
            FEPointerButton& region = scene->mOptionButtons[n];
            button.min_x = region.GetMinX();
            button.max_x = region.GetMaxX();
            button.min_y = region.GetMinY();
            button.max_y = region.GetMaxY();
            for (int pad = 0; pad < 4; ++pad)
                if (region.GetPointerState(pad) == POINTER_BUTTON_HOVER) button.hovered = 1;
        }
        if (TLTextInstance* text = TextOf(scene->mOptionInstances[n], "off", "option"))
            CopyUtf8(text->GetString(), button.label, sizeof button.label);
    }
    ReadPausePresentation(scene, s);
}

void ReadOptions(OptionsScene* scene, ChargedMenuSnapshot& s)
{
    s.menu = CHARGED_MENU_OPTIONS;
    s.ready = scene->mScenePhase == OptionsScene::PHASE_CHOOSING;
    s.leaving = scene->mScenePhase == OptionsScene::PHASE_EXITING_TO_OPTION
        || scene->mScenePhase == OptionsScene::PHASE_EXITING_TO_MAIN_MENU;
    s.controller = int(gFEControllerIndex);
}

// The game's own options, as its save holds them.
void ReadGameOptions(ChargedMenuSnapshot& s)
{
    GameInfoManager* info = GameInfoManager::Instance();
    if (!info) return;
    if (const AudioSettings* audio = info->GetAudioSettings()) {
        s.music_volume = audio->MusicVolume;
        s.effects_volume = audio->SFXVolume;
        s.voice_volume = audio->VoiceVolume;
    }
    const VisualSettings& visual = *info->GetVisualOptions();
    s.auto_zoom = visual.mIsAutoZoomCamera ? 1 : 0;
    s.zoom_level = std::clamp(int(4.0f * visual.mCameraZoomLevel + 0.5f), 0, 4);
}

// The game the results screen shows (CHARGED_MENU_GAME_RESULTS): the scene
// reads it each frame while it is up.
BasicGameInfo sResultsGame;
// The teams' stats for the next results screen (CHARGED_MENU_GAME_STATS):
// the parts' values by side, and which parts came (a bit each).
unsigned sResultsStats[2][2];
unsigned sResultsStatsParts = 0;

bool GameResultsUp()
{
    GameSceneManager* manager = GameSceneManager::Instance();
    return manager && manager->IsOnStack(SCENE_GAME_RESULTS);
}

// The cup's results screen of a game over the trophy room, as the cup's hub
// shows a matchup's: the captains, the goals, and the teams' stats when they
// came before (else noughts).
void ShowGameResults(int homeCaptain, int awayCaptain, int homeGoals, int awayGoals)
{
    const bool stats = sResultsStatsParts == 0xF;
    sResultsStatsParts = 0;
    if (ChargedTrophyRoomState() != CHARGED_TROPHY_ROOM_IN || GameResultsUp()) return;
    if (homeCaptain < TEAM_MARIO || homeCaptain > TEAM_PETEY || awayCaptain < TEAM_MARIO || awayCaptain > TEAM_PETEY)
        return;
    GameSceneManager* manager = GameSceneManager::Instance();
    // (Its DONE shows the scene it came from again: the online menu, undrawn
    // in the room.)
    BaseSceneHandler* hub = TopScene(manager, SCENE_ONLINE_MENU);
    if (!hub) return;
    const int captains[2] = {homeCaptain, awayCaptain}, goals[2] = {homeGoals, awayGoals};
    sResultsGame = BasicGameInfo();
    for (int side = 0; side < 2; ++side) {
        sResultsGame.mTeamIndex[side] = captains[side];
        sResultsGame.mSides[side].Initialize(eTeamID(captains[side]));
        PlayerStats& shown = sResultsGame.mSides[side].mPlayerTotalStats;
        shown.mNumGoalsFor = u16(goals[side]);
        if (stats) {
            const unsigned first = sResultsStats[side][0], second = sResultsStats[side][1];
            shown.mNumShotsOnGoal = u16(first & 0xFF);
            shown.mNumSTSAttempts = u16(first >> 8 & 0xFF);
            shown.mNumHitsMade = u16(first >> 16 & 0xFF);
            shown.mNumSteals = u16(first >> 24 & 0xFF);
            shown.mNumMegaStrikeAttempts = u16(second & 0xFF);
            shown.mNumMegaStrikeGoals = u16(second >> 8 & 0xFF);
            shown.mBallPossessionTime = second >> 16; // tenths of a second: only the share shows
        }
        sResultsGame.SetFinalScore(side, short(goals[side]));
    }
    auto* results = static_cast<GameResultsScene*>(manager->Push(SCENE_GAME_RESULTS, SCREEN_NOTHING, false));
    if (!results) return;
    results->SetResultsData(&sResultsGame, hub, nullptr);
    results->SetDisplayMode(NEWS_CUP_GAME_RESULTS);
    std::fprintf(stderr, "Menus: a game's results screen over the trophy room (%d %d - %d %d%s)\n", homeCaptain,
                 homeGoals, awayGoals, awayCaptain, stats ? ", with stats" : "");
}

// One of the host's commands, in the game's frame.
void Run(const ChargedMenuCommand& command)
{
    GameInfoManager* info = GameInfoManager::Instance();
    switch (command.kind) {
    case CHARGED_MENU_SOUND:
        if (command.which >= 0 && command.which < int(std::size(kMenuSounds)))
            FEAudio::PlayAnimAudioEvent(kMenuSounds[command.which], 0, 0, 1);
        break;
    case CHARGED_MENU_VOLUME:
        if (AudioSettings* audio = info ? info->GetAudioSettings() : nullptr) {
            const int value = std::clamp(command.value, 0, 10);
            switch (command.which) {
            case 0: audio->MusicVolume = value, audio->ApplyMusicVolume(); break;
            case 1: audio->SFXVolume = value, audio->ApplySFXVolume(); break;
            case 2: audio->VoiceVolume = value, audio->ApplyVoiceVolume(); break;
            default: break;
            }
        }
        break;
    case CHARGED_MENU_AUTO_ZOOM:
        if (info) info->mUserInfo.mVisualOptions.mIsAutoZoomCamera = command.value != 0;
        break;
    case CHARGED_MENU_ZOOM:
        if (info) info->mUserInfo.mVisualOptions.mCameraZoomLevel = float(std::clamp(command.value, 0, 4)) / 4.0f;
        break;
    case CHARGED_MENU_SAVE:
        SaveLoad::StartSave(false);
        break;
    case CHARGED_MENU_RESUME:
        // As its Resume: only from the menu at rest (Recharged's pages over
        // the game's own too: the training page).
        if (PauseMenuScene* scene = RestingPauseMenu();
            scene && scene->mInitialized && !scene->mIsInTransition && !scene->mSelectionMade)
            scene->OnSelectRESUME(nullptr);
        break;
    case CHARGED_MENU_PRESS:
        if (OptionsScene* scene = ShownOptions(); scene && scene->mScenePhase == OptionsScene::PHASE_CHOOSING
            && command.which >= 0 && command.which < 3) {
            scene->OnButtonPointerPress(int(gFEControllerIndex),
                                        reinterpret_cast<void*>(static_cast<std::intptr_t>(command.which)));
        }
        break;
    case CHARGED_MENU_BACK:
        // As its BACK (OptionsScene::Update): out to the main menu.
        if (OptionsScene* scene = ShownOptions(); scene && scene->mScenePhase == OptionsScene::PHASE_CHOOSING) {
            scene->mScenePhase = OptionsScene::PHASE_EXITING_TO_MAIN_MENU;
            if (SHNavigation* navigation = GetNavigationScene()) navigation->HideButtons();
            scene->mPresentation->SetActiveSlide("out", true);
            scene->mPresentation->Update(0.0f);
        }
        // The game's online menu under Recharged's ONLINE: as its Log Out
        // (SHOnlineHub::Update), out of the online menus to the main menu.
        else if (SHOnlineHub* hub = StoodInOnlineMenu()) {
            hub->mState = ONLINE_HUB_EXITING_BACK;
            if (SHNavigation* navigation = GetNavigationScene()) navigation->HideButtons();
            hub->mPresentation->SetActiveSlide("out", true);
            hub->mPresentation->Update(0.0f);
            std::fputs("Menus: Recharged's ONLINE left; the game leaves its online menus\n", stderr);
        }
        break;
    case CHARGED_MENU_MAIN_OPTIONS:
        // As the wheel's OPTIONS pressed (SHMainMenu::SelectItem).
        if (SHMainMenu* menu = RestingMainMenu())
            menu->SelectItem(gFEControllerIndex, reinterpret_cast<void*>(static_cast<std::intptr_t>(MAIN_MENU_OPTIONS)));
        break;
    case CHARGED_MENU_QUEUE_ASKS:
        sQueueAsks = command.value != 0;
        break;
    case CHARGED_MENU_MAIN_ITEM:
        // As the wheel's cup or Striker Challenges pressed by its player
        // (SHMainMenu::SelectItem), the RANKED queue left for it.
        if (SHMainMenu* menu = RestingMainMenu();
            menu && (command.which == MAIN_MENU_CUP || command.which == MAIN_MENU_CHALLENGE)) {
            sItemLetThrough = true;
            menu->SelectItem(gFEControllerIndex, reinterpret_cast<void*>(static_cast<std::intptr_t>(command.which)));
            sItemLetThrough = false;
        }
        break;
    case CHARGED_MENU_CURSORS:
        sCursors = command.value != 0;
        break;
    case CHARGED_MENU_CURSORS_ON_TOP:
        sCursorsOnTop = command.value != 0;
        break;
    case CHARGED_MENU_TRAINING:
        // The TRAINING page's new skill (as Choose Sides applies the skills)
        // or item (GiveTrainingItem, tweak patch 0095), in a training match.
        if (g_pGame && GetTrainingSide() >= 0) {
            if (command.which == 0 && info) info->ApplyDifficultySettings();
            else if (command.which == 1) GiveTrainingItem(true);
        }
        break;
    case CHARGED_MENU_FORFEIT:
        // As the game leaves an online match itself (the disc lid opened):
        // the loss pending, the connections closed; both games then find the
        // connection gone and go back to their menus.
        if (NetworkMatch() == CHARGED_NETWORK_ONLINE && !sForfeiting) {
            sForfeiting = true;
            // The match reports say so (the server books it for the opponent).
            ChargedOnlineSeriesForfeit();
            g_pNetworkSession->DisconnectOnlineMatch();
        }
        break;
    case CHARGED_MENU_QUIT_MATCH:
        // As its QUIT and the question's YES (PauseMenuScene::OnSelectQUIT,
        // OnSelectPopupYESFORFEIT): the match quits after the pause menu's
        // own delay and the game goes back to its menus.
        if (PauseMenuScene* scene = RestingQuitMenu();
            scene && scene->mInitialized && !scene->mIsInTransition && !scene->mSelectionMade && info
            && !info->IsOnline() && (info->IsInFriendlyMode() || StrikersLesson(info))) {
            scene->mQuittingController = PauseMenuScene::mControllingInput;
            if (FrontEnd::m_bGameOver) scene->OnSelectQUIT();
            else {
                WorldDarkening::Instance().Fade(100.0f, 1.0f);
                scene->OnSelectPopupYESFORFEIT();
            }
            sQuitForQueue = true;
            std::fputs("Menus: the offline match is quit for RANKED\n", stderr);
        }
        break;
    case CHARGED_MENU_TROPHY_ROOM:
        // From the main menu: the room on its way while the walk takes the
        // game through its online screens (it presses ONLINE at the main
        // menu's next update; a room whose walk never started goes again).
        if (command.value == 2) {
            if (RestingMainMenu() && ChargedTrophyRoomPrepare(command.which)) ChargedCompetitiveRoomWalk();
        } else if (command.value) ChargedTrophyRoomEnter(command.which);
        else ChargedTrophyRoomLeave(command.which != 0);
        break;
    case CHARGED_MENU_GAME_STATS:
        if (command.which >= 0 && command.which < 4) {
            sResultsStats[command.which / 2][command.which % 2] = unsigned(command.value);
            sResultsStatsParts |= 1u << command.which;
        }
        break;
    case CHARGED_MENU_GAME_RESULTS:
        ShowGameResults(command.which & 0xFF, (command.which >> 8) & 0xFF, command.value & 0xFFFF,
                        (command.value >> 16) & 0xFFFF);
        break;
    case CHARGED_MENU_DRAFT_BACK:
        sDraftBack = StoodInDraft() != nullptr;
        if (sDraftBack && command.value) ChargedCompetitiveLeaveOnline("the RANKED queue's offer fell through");
        break;
    default: break;
    }
}

// mariostrikers.gg's ladder the game's LEADERBOARD shows (tweak patch 0101),
// as the host last gave it; none until it does, or after it gave none.
struct LadderRow
{
    int place, rating, wins, losses;
    unsigned short name[17]; // the game's text, cut at 16 characters
};
std::vector<LadderRow> sLadder;
bool sLadderOn = false;
int sLadderYou = -1;
unsigned sLadderVersion = 0;

// What the game's online menu tells of the player (tweak patch 0102), as the
// host last gave it: their rank and rating lines (none: the game's own), and
// the end of the site's season (0: the game's own).
unsigned short sHubRank[48], sHubRating[48];
long long sSeasonEnd = 0;
// Why RANKED MATCH finds nobody (empty: it goes), and whether its popup is
// to say it.
unsigned short sRankedBlocked[200];
bool sRankedMessage = false;

// UTF-8 `text` as the game's text (the basic plane) in `out`, cut at
// `capacity` characters with the 0 that ends it; without characters outside
// the plane and broken ones.
void CopyGameText(const char* text, unsigned short* out, std::size_t capacity)
{
    std::size_t at = 0;
    const auto* bytes = reinterpret_cast<const unsigned char*>(text);
    for (std::size_t n = 0; bytes[n] && at + 1 < capacity;) {
        const unsigned lead = bytes[n];
        const std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3
            : (lead >> 3) == 0x1E ? 4 : 0;
        unsigned code = length == 1 ? lead : length == 2 ? lead & 0x1F : length == 3 ? lead & 0x0F : lead & 0x07;
        bool whole = length != 0;
        for (std::size_t k = 1; whole && k < length; ++k) {
            whole = (bytes[n + k] & 0xC0) == 0x80;
            code = code << 6 | (bytes[n + k] & 0x3F);
        }
        n += whole ? length : 1;
        if (!whole || code < 0x20 || code > 0xFFFF || (code >= 0xD800 && code <= 0xDFFF)) continue;
        out[at++] = (unsigned short)(code);
    }
    out[at] = 0;
}
} // namespace

bool ChargedMainMenuRests()
{
    SHMainMenu* menu = RestingMainMenu();
    if (!menu || !menu->IsSceneReady()) return false;
    // (As the menu itself waits before it takes a press, SHMainMenu::Update.)
    if (SaveEnabled && (!NormalSaveLoaded || nlFlashCallbackPending() || (!SaveError && SaveLoad::CardBusy())))
        return false;
    return IsHallOfFameImagePreloadStarted() && !IsHallOfFameImagePreloadPending();
}

#if defined(MSCHARGED_TWEAKS)
bool mscharged_tweak_queue_back_to_main_menu(void)
{
    const bool back = sQuitForQueue;
    sQuitForQueue = false;
    if (back) std::fputs("Menus: back to the main menu for RANKED\n", stderr);
    return back;
}

bool mscharged_tweak_menu_press_taken(int menu, int button, int pad)
{
    // A training match's TRAINING OPTIONS (in place of the Statistics, tweak
    // patch 0095): Recharged's training page, its menus on or off.
    const bool training = menu == CHARGED_MENU_PAUSE && button == PAUSE_MATCH_INFO;
    // The main menu's cup and Striker Challenges while the player waits in
    // Recharged's RANKED queue (tweak patch 0148): Recharged asks first, its
    // menus on or off.
    const bool queue = menu == CHARGED_MENU_MAIN && (button == MAIN_MENU_CUP || button == MAIN_MENU_CHALLENGE)
                       && sQueueAsks && !sItemLetThrough;
    if (!training && !queue && !Replaced()) return false;
    // The pause menu's Audio and Visual Options: Recharged's Settings on its
    // Sound and Display instead of the game's pages. The main menu's ONLINE:
    // Recharged's online menu (a set's or Play RANKED's walk into the game's
    // online screens presses it again, let through).
    const bool pause = menu == CHARGED_MENU_PAUSE && (button == 2 || button == 3);
    const bool online = menu == CHARGED_MENU_MAIN && button == MAIN_MENU_ONLINE && !ChargedCompetitiveWalking();
    if (!training && !pause && !online && !queue) return false;
    ++sTaken;
    sTakenMenu = menu;
    sTakenButton = button;
    sTakenPad = pad;
    return true;
}

void mscharged_tweak_main_menu_pointer(int pad, float x, float y, bool valid, bool pressed)
{
    // The main menu follows its player alone (the others' cursors wait), and
    // takes presses only at rest.
    if (pad != int(gFEControllerIndex) || !RestingMainMenu()) return;
    sMainPointerX = valid ? x : kNowhere;
    sMainPointerY = valid ? y : kNowhere;
    if (!pressed || !valid) return;
    ++sMainPresses;
    sMainPressX = x;
    sMainPressY = y;
}

// Tweak patch 0140: Recharged's DOMINATION DRAFT stands in for the online
// draft screen (its navigation's BACK stays hidden), and its BACK is the
// screen's.
bool mscharged_tweak_draft_stood_in(void) { return mscharged::platform::DraftStandsIn(); }
bool mscharged_tweak_draft_back_taken(void) { return std::exchange(sDraftBack, false); }

// Tweak patch 0122: the game's online menu waits, undrawn, under Recharged's
// ONLINE (StoodInOnlineMenu: the pages show once it is at rest).
bool mscharged_tweak_online_menu_stood_in(void) { return OnlineMenuStoodIn(); }

// Tweak patch 0123: with Recharged's menus on, the game's friendly matches,
// FRIEND ROSTER, friends' invitations and LEADERBOARD are closed (they wait to
// be removed). Recharged's sets go the RANKED way and use none of them.
bool mscharged_tweak_legacy_online_scene(int scene)
{
    if (!OnlineMenuStoodIn()) return false;
    switch (scene) {
    case SCENE_ONLINE_UNRANKED:
    case SCENE_ONLINE_GUEST_CONTROLLER_SELECT:
    case SCENE_ONLINE_INVITE_PLAYERS:
    case SCENE_ONLINE_INVITE_PREVIEW:
    case SCENE_ONLINE_RANKING:
    case SCENE_ONLINE_FRIENDS_DRAFT:
        // Where a set of two parties on three or four computers drafts.
        return !ChargedCompetitiveTeamDraft();
    case SCENE_ONLINE_FRIENDS:
    case SCENE_ONLINE_FRIEND_CODE_ENTRY:
    case SCENE_ONLINE_INVITE_RESPONSE:
    case SCENE_ONLINE_INVITE_STATUS:
    case SCENE_ONLINE_FRIENDS_CHOOSE_SIDES:
        return true;
    default:
        return false;
    }
}

// A way into them was left: the game shows its online menu instead (Recharged's
// ONLINE); the log says which, and the host stops a development build.
void mscharged_tweak_legacy_online_scene_refused(int scene, int from)
{
    const auto file = [](int id) {
        return id >= 0 && id <= OVERLAY_DEFENSIVE_PLAY ? SceneEntryTable[id].mFenFileName : "nothing";
    };
    ++sLegacyRefused;
    std::fprintf(stderr,
                 "Online: ERROR the game opened %s (scene %d) from %s (scene %d), closed with Recharged's menus "
                 "(issue #219); Recharged's ONLINE shows instead\n",
                 file(scene), scene, file(from), from);
}

bool mscharged_tweak_menu_scene_hidden(unsigned long scene)
{
    static const unsigned long pauseMenu = nlStringLowerHash("art/fe/pausemenu_v3.fen");
    static const unsigned long options = nlStringLowerHash("art/fe/options_main_menu.fen");
    // The trophy room: the game's online menu stays on top, undrawn, while
    // the camera is on the trophy (or on its way there and back). And never
    // drawn where Recharged's ONLINE stands in for it.
    static const unsigned long onlineMenu = nlStringLowerHash("art/fe/online_menu.fen");
    if (scene == onlineMenu && (OnlineMenuStoodIn() || ChargedTrophyRoomHidesOnlineMenu())) return true;
    // A RANKED search and its draft: Recharged's DOMINATION DRAFT draws them
    // (tweak patch 0140), and the friends' draft (the same file) where a set
    // with a party drafts (tweak patches 0131, 0132 and 0142).
    static const unsigned long draft = nlStringLowerHash("art/fe/online_draft_screen.fen");
    if (scene == draft && mscharged::platform::DraftStandsIn()) return true;
    // The connection quality of the RANKED queue's match, until it has to ask
    // (tweak patch 0151).
    static const unsigned long connection = nlStringLowerHash("art/fe/online_connection_quality.fen");
    if (scene == connection && mscharged::queue_match::ConnectionUnseen()) return true;
    return (scene == pauseMenu || scene == options) && Replaced();
}

void mscharged_tweak_menus_frame(void)
{
    // The front end's Options: once Recharged's menu stands in for them, the
    // navigation's own BACK in the corner goes (the menu has its own).
    static const OptionsScene* navigationHidden = nullptr;
    OptionsScene* options = ShownOptions();
    if (options && options != navigationHidden && options->mScenePhase == OptionsScene::PHASE_CHOOSING) {
        if (SHNavigation* navigation = GetNavigationScene()) navigation->HideButtons();
        navigationHidden = options;
    } else if (!options) navigationHidden = nullptr;
    // The main menu's own BACK (the navigation's) under Recharged's pages:
    // hidden while they show, back as the main menu sets it once they go.
    static bool mainBackHidden = false;
    SHMainMenu* mainMenu = TopMainMenu();
    if (mainMenu && sCursors && !mainBackHidden) {
        if (SHNavigation* navigation = GetNavigationScene()) navigation->HideButtons();
        mainBackHidden = true;
    } else if (mainBackHidden && !sCursors) {
        if (mainMenu && !mainMenu->mItemSelected)
            if (SHNavigation* navigation = GetNavigationScene()) navigation->SetButtons(NAVIGATION_BUTTON_BACK, true);
        mainBackHidden = false;
    } else if (!mainMenu) mainBackHidden = false;
    // Commands queued by a command's own effect wait for the next frame.
    ChargedMenuCommand commands[16];
    const int count = sCommandCount;
    std::copy(sCommands, sCommands + count, commands);
    sCommandCount = 0;
    for (int n = 0; n < count; ++n) Run(commands[n]);
    // The results screen gone puts the navigation's Log Out back: the room
    // hides it again.
    static bool resultsUp = false;
    const bool up = GameResultsUp();
    if (resultsUp && !up && ChargedTrophyRoomState() == CHARGED_TROPHY_ROOM_IN)
        if (SHNavigation* navigation = GetNavigationScene()) navigation->HideButtons();
    resultsUp = up;
    ChargedTrophyRoomFrame();
    // The game's online menu under Recharged's ONLINE: its navigation (the
    // Log Out) stays hidden, whatever put it back (the trophy room's way
    // out, a results screen or a popup gone).
    if (StoodInOnlineMenu())
        if (SHNavigation* navigation = GetNavigationScene()) navigation->HideButtons();
}

bool mscharged_tweak_hub_standing(const unsigned short** rank, const unsigned short** rating)
{
    if (!sHubRank[0] || !sHubRating[0] || !rank || !rating) return false;
    *rank = sHubRank;
    *rating = sHubRating;
    return true;
}

bool mscharged_tweak_ranked_allowed(void)
{
    sRankedMessage = sRankedBlocked[0] != 0;
    return !sRankedMessage;
}

const unsigned short* mscharged_tweak_take_ranked_message(void)
{
    const bool message = sRankedMessage;
    sRankedMessage = false;
    return message ? sRankedBlocked : nullptr;
}

int mscharged_tweak_season_seconds_left(void)
{
    if (sSeasonEnd <= 0) return -1;
    const long long left = sSeasonEnd - (long long)std::time(nullptr);
    return int(std::clamp<long long>(left, 0, 0x7FFFFFFF));
}

int mscharged_tweak_ladder_count(void) { return sLadderOn ? int(sLadder.size()) : -1; }

int mscharged_tweak_ladder_you(void) { return sLadderOn ? sLadderYou : -1; }

unsigned int mscharged_tweak_ladder_version(void) { return sLadderVersion; }

bool mscharged_tweak_ladder_row(int index, int* place, unsigned short* name, int capacity, int* wins, int* losses,
                                int* rating)
{
    if (!sLadderOn || index < 0 || index >= int(sLadder.size()) || !name || capacity <= 0) return false;
    const LadderRow& row = sLadder[std::size_t(index)];
    if (place) *place = row.place;
    if (wins) *wins = row.wins;
    if (losses) *losses = row.losses;
    if (rating) *rating = row.rating;
    const int length = std::min<int>(capacity - 1, int(std::size(row.name)) - 1);
    int at = 0;
    for (; at < length && row.name[at]; ++at) name[at] = row.name[at];
    name[at] = 0;
    return true;
}

void mscharged_tweak_font_chars(const TLTextInstance* text, unsigned short* chars)
{
    const nlFont* font = mscharged::platform::FontOf(text);
    if (!font) return;
    unsigned short* kept = chars;
    for (const unsigned short* c = chars; *c; ++c)
    {
        if (!mscharged::platform::FontHas(font, *c)) continue;
        if (*c == ' ' && (kept == chars || kept[-1] == ' ')) continue;
        *kept++ = *c;
    }
    while (kept != chars && kept[-1] == ' ') --kept;
    // Nothing left (another script): "Player", as everywhere for such a name.
    // The one caller's lines (SHOnlineRanking's rows, 40 units) have room.
    if (kept == chars && *chars)
        for (const char c : std::string_view("Player")) *kept++ = (unsigned short)c;
    *kept = 0;
}
#endif

bool ChargedMenuAnswersPopup(int popup_type)
{
    // The connection the player closed by forfeiting: back to the menus.
    return sForfeiting
        && (popup_type == POPUP_NETWORK_CONNECTION_LOST || popup_type == POPUP_NETWORK_SYNC_ERROR
            || popup_type == POPUP_NETWORK_OVERFLOW);
}

extern "C" __attribute__((visibility("default"))) bool charged_menu_texture(unsigned texture, int* width,
                                                                            int* height, int* format,
                                                                            unsigned char* rgba, unsigned capacity)
{
    if (!width || !height || !format) return false;
    const PlatTexture* source = glx_GetTex(texture);
    if (!source || !source->m_SwizzledData || source->m_Width == 0 || source->m_Height == 0) return false;
    *width = source->m_Width;
    *height = source->m_Height;
    *format = int(source->m_Format);
    if (!rgba) return true;
    const std::size_t need = std::size_t(source->m_Width) * source->m_Height * 4;
    if (capacity < need) return false;
    std::memset(rgba, 0, need);
    const int entries = source->m_PaletteData && source->m_NativePaletteBytes >= 2
        ? std::min<int>(source->m_nPaletteEntries, int(source->m_NativePaletteBytes / 2)) : 0;
    return DecodeGx(static_cast<const std::uint8_t*>(source->m_SwizzledData), source->m_NativeDataBytes,
                    source->m_Format, source->m_Width, source->m_Height,
                    reinterpret_cast<const std::uint8_t*>(source->m_PaletteData), entries, rgba);
}

extern "C" __attribute__((visibility("default"))) bool charged_menu_texture_objects(unsigned texture,
                                                                                    const void** tex_obj,
                                                                                    const void** tlut_obj)
{
    if (!tex_obj || !tlut_obj) return false;
    const PlatTexture* source = glx_GetTex(texture);
    if (!source || !source->m_SwizzledData || source->m_Width == 0 || source->m_Height == 0) return false;
    *tex_obj = source->m_TexObj;
    *tlut_obj = source->m_PaletteData ? source->m_TlutObj : nullptr;
    return true;
}

extern "C" __attribute__((visibility("default"))) bool charged_menu_command(const ChargedMenuCommand* command,
                                                                            unsigned size)
{
    if (!command || size != sizeof(ChargedMenuCommand) || !Available()) return false;
    // In a match against another machine nothing the game shares may change
    // (its sounds draw the shared random numbers): only the cursors' drawing
    // and the forfeit, refused before they take a place in the queue.
    if (NetworkMatch() != CHARGED_NETWORK_NONE && command->kind != CHARGED_MENU_CURSORS
        && command->kind != CHARGED_MENU_CURSORS_ON_TOP && command->kind != CHARGED_MENU_FORFEIT)
        return false;
    if (sCommandCount >= int(sizeof sCommands / sizeof sCommands[0])) return false;
    sCommands[sCommandCount++] = *command;
    return true;
}

extern "C" __attribute__((visibility("default"))) bool charged_menu_ladder(const ChargedLadderRow* rows, int count,
                                                                           int you, unsigned size)
{
    if (size != sizeof(ChargedLadderRow) || (count > 0 && !rows) || !Available()) return false;
    sLadderOn = count >= 0;
    sLadder.clear();
    for (int n = 0; n < count; ++n) {
        LadderRow row{rows[n].place, rows[n].rating, rows[n].wins, rows[n].losses, {}};
        char name[sizeof rows[n].name + 1] = {};
        std::memcpy(name, rows[n].name, sizeof rows[n].name);
        CopyGameText(name, row.name, std::size(row.name));
        sLadder.push_back(row);
    }
    sLadderYou = sLadderOn && you >= 0 && you < count ? you : -1;
    ++sLadderVersion;
    return true;
}

extern "C" __attribute__((visibility("default"))) bool charged_menu_hub(const ChargedHubStanding* standing,
                                                                        unsigned size)
{
    if (!standing || size != sizeof(ChargedHubStanding) || !Available()) return false;
    char rank[sizeof standing->rank + 1] = {}, rating[sizeof standing->rating + 1] = {};
    std::memcpy(rank, standing->rank, sizeof standing->rank);
    std::memcpy(rating, standing->rating, sizeof standing->rating);
    CopyGameText(rank, sHubRank, std::size(sHubRank));
    CopyGameText(rating, sHubRating, std::size(sHubRating));
    sSeasonEnd = standing->season_end;
    char blocked[sizeof standing->ranked_blocked + 1] = {};
    std::memcpy(blocked, standing->ranked_blocked, sizeof standing->ranked_blocked);
    CopyGameText(blocked, sRankedBlocked, std::size(sRankedBlocked));
    return true;
}

extern "C" __attribute__((visibility("default"))) bool charged_menu_snapshot(ChargedMenuSnapshot* snapshot,
                                                                             unsigned size)
{
    if (!snapshot || size != sizeof(ChargedMenuSnapshot) || !Available()) return false;
    ChargedMenuSnapshot s{};
    s.taken = sTaken;
    s.taken_menu = sTakenMenu;
    s.network_match = NetworkMatch();
    if (!g_pGame) sForfeiting = false;
    s.forfeiting = sForfeiting ? 1 : 0;
    s.trophy_room = ChargedTrophyRoomState();
    s.online_menu = ChargedTrophyRoomCanEnter() ? 1 : 0;
    s.room_walk = RestingMainMenu() && ChargedTrophyRoomCanPrepare() ? 1 : 0;
    s.game_results = GameResultsUp() ? 1 : 0;
    s.leaderboard = TopScene(GameSceneManager::Instance(), SCENE_ONLINE_RANKING) ? 1 : 0;
    // (Only where it shows: not under Recharged's ONLINE or the trophy room.)
    s.online_hub = TopScene(GameSceneManager::Instance(), SCENE_ONLINE_MENU) && !OnlineMenuStoodIn()
            && !ChargedTrophyRoomHidesOnlineMenu()
        ? 1
        : 0;
    s.online_stand_in = StoodInOnlineMenu() ? 1 : 0;
    s.legacy_refused = sLegacyRefused;
    if (SHOnlineMatchmakingDraft* draft = StoodInDraft()) {
        // (Not when the RANKED queue's match fell through: the game only
        // passes here on its way out.)
        if (!mscharged::queue_match::FellThrough()) ReadDraft(draft, s);
    } else {
        sDraftBack = false;
        if (const int connection = HeldDraft()) ReadHeldDraft(connection, s);
    }
    if (SHOnlineFriendsDraft* draft = StoodInFriendsDraft()) ReadFriendsDraft(draft, s);
    s.taken_button = sTakenButton;
    s.taken_pad = sTakenPad;
    ReadGameOptions(s);
    s.front_end = g_pGame == nullptr;
    if (GameInfoManager* info = GameInfoManager::Instance()) s.match = g_pGame && !info->IsInDemoMode() ? 1 : 0;
    // (Only where the Options it leads to are Recharged's, ShownOptions.)
    s.main_menu = Replaced() && RestingMainMenu() != nullptr;
    // As GetPointerPosition (feDPD.cpp) spans the picture: 854 units wide in
    // widescreen; the screen's height (also without a menu: the host's own).
    if (const gl_ScreenInfo* screen = glGetScreenInfo()) {
        s.fe_height = float(screen->ScreenHeight);
        s.fe_width = float(IsWidescreen() ? 854 : screen->ScreenWidth);
    }
    // The cursors' quads of the frame just drawn, once (also under no menu
    // of Recharged's: the host keeps each player's hand for its pages).
    s.quad_count = sQuadCount;
    std::copy(sQuads, sQuads + sQuadCount, s.quads);
    s.quads_hidden = sQuadsHidden ? 1 : 0;
    sQuadCount = 0;
    sQuadsHidden = false;
    for (int pad = 0; pad < 4; ++pad) {
        s.pointer_x[pad] = gFEPointerPositions[pad].x;
        s.pointer_y[pad] = gFEPointerPositions[pad].y;
    }
    // The main menu's player, while it is at rest (it took them last then).
    const bool mainResting = RestingMainMenu() != nullptr;
    s.main_pointer_x = mainResting ? sMainPointerX : kNowhere;
    s.main_pointer_y = mainResting ? sMainPointerY : kNowhere;
    s.main_presses = sMainPresses;
    s.main_press_x = sMainPressX;
    s.main_press_y = sMainPressY;
    // Not before its scene is loaded and created (its buttons' instances are
    // set then); a quit under way turns the picture black (the game returns
    // to its menus).
    s.pause_under = RestingPauseMenu() ? 1 : 0;
    if (GameInfoManager* info = GameInfoManager::Instance())
        s.training = g_bTrainingMatch && info->IsInFriendlyMode() && !info->IsOnline() ? 1 : 0;
    if (PauseMenuScene* scene = ShownPauseMenu()) {
        ReadPause(scene, s);
    } else if (OptionsScene* options = ShownOptions()) ReadOptions(options, s);
    // Else the header picture by its name, where the game has it loaded (the
    // host places it as the pause menu's): Recharged's pages over the main
    // menu, a question.
    // (The front end's texture handles are the textures' names.)
    if (!s.header_texture && glx_GetTex(kHeaderPicture)) s.header_texture = unsigned(kHeaderPicture);
    *snapshot = s;
    return true;
}
