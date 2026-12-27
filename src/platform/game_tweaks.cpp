// Opt-in game tweaks ([gameplay] in recharged.ini), inside the original game
// module. The hooks of patches/mscharged-decomp-tweaks call these functions;
// each returns the original behaviour unless the player enabled its tweak.
// The host passes the enabled set once, before original main starts, and for
// a frame rate above the original ([display] frame_rate) the swap that
// presents and paces each frame.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE) || !defined(MSCHARGED_TWEAKS)
#error Game tweaks belong to the isolated original game module built with MSCHARGED_TWEAKS
#endif
#include "mscharged_tweaks.h"
#include "NL/nlLocalization.h"
#include "platform/game_tweak_state.h"
#include "platform/path.h"
#include "platform/tweak_frame_state.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <thread>

namespace {
unsigned sEnabled;

// Skip intro: the title screen is passed once per launch.
bool sTitlePassed;
// Training: the item of the team that trains (ePowerUpType, -1 none, 9 its
// captain's power-up), how many of it and whether a single one is always
// giant, and the launcher's Start training, taken by the title once it is
// passed.
int sTrainingItem = -1;
int sTrainingItemCount = 1;
bool sTrainingItemGiant;
bool sTrainingStart;
int sTrainingCaptain;
int sTrainingStadium;
int sTrainingAwayCaptain = -1;
int sTrainingAwayFielders;
bool sTrainingAwayGoalie = true;
bool sTrainingSkipGoal;
int sTrainingAwaySkill = -1;
bool sTrainingPlayAway;
// Strikers 101's TRAINING (tweak patch 0092) and the pause menu's TRAINING
// OPTIONS (tweak patch 0095): their buttons' texts, the host's
// (charged_configure_training_texts), empty for the module's English.
unsigned short sFreePlayText[33];
unsigned short sTrainingOptionsText[33];
// Competitive play: a set's game (competitive_match.cpp) passes the title as
// Skip intro does, and its menus' sounds are silent while it passes them.
bool sSetStart;
bool sMenusQuiet;
bool sPerformanceMode;
// Enforced updates (the host's src/launcher/online_gate.h): its verdict on
// this release in OnlineGateState's numbers, and the message the main menu's
// Online popup shows next (tweak patch 0054).
enum { kOnlineOpen = 0, kOnlineChecking = 1, kOnlineOutdated = 2, kOnlineUnchecked = 3 };
std::atomic<int> sOnlineGate{kOnlineOpen};
const unsigned short* sOnlineLockMessage;
// The popup's text, in English: Recharged's texts (bootstrap/texts.h) are the
// host's, and the game draws this with its own font.
const char16_t kOnlineOutdatedText[] =
    u"A newer version of Recharged is out. Online play is off until you update: close the game and start the "
    u"launcher, which installs it.";
const char16_t kOnlineUncheckedText[] =
    u"Recharged could not check for updates, so online play is off for now. Close the game and start the launcher "
    u"to check again.";
// The same two when RecompLauncher started the game, which installs the releases.
const char16_t kOnlineOutdatedRecompText[] =
    u"A newer version of Recharged is out. Online play is off until you update: close the game and update it in "
    u"RecompLauncher.";
const char16_t kOnlineUncheckedRecompText[] =
    u"Recharged could not check for updates, so online play is off for now. Close the game and start it again from "
    u"RecompLauncher to check again.";
static_assert(sizeof(char16_t) == sizeof(unsigned short), "The game's text is UTF-16");
// The main menu's Online button (tweak patch 0097): its localization key (the
// hash of the key's name) and its text in the game's languages, in letters
// its title font has on that disc. The US disc's font has no Í, and the
// Korean one no 온 (온라인, online): ONLINE in Latin letters there.
constexpr unsigned long kOnlineButtonKey = 0x1455335C;
const char16_t kOnlineButtonText[] = u"PLAY ONLINE";
const char16_t kOnlineButtonFrench[] = u"JOUER EN LIGNE";
const char16_t kOnlineButtonGerman[] = u"ONLINE SPIELEN";
const char16_t kOnlineButtonSpanish[] = u"JUGAR EN L\u00CDNEA"; // JUGAR EN LÍNEA
const char16_t kOnlineButtonNASpanish[] = u"JUGAR ONLINE";
const char16_t kOnlineButtonItalian[] = u"GIOCA ONLINE";
const char16_t kOnlineButtonJapanese[] = u"\u30AA\u30F3\u30E9\u30A4\u30F3\u30D7\u30EC\u30A4"; // オンラインプレイ
#if defined(VERSION_R4QK01)
const char16_t kOnlineButtonKorean[] = u"ONLINE \uB300\uC804"; // ONLINE 대전
#endif
// Wider view (display.wider_view, issue #91): the window's picture shape
// divided by 16:9 while the wider view fills it, 1 otherwise; and whether the
// match's stadium was drawn since the host last asked (it fills the window
// only then: the menus keep the game's own 16:9 picture).
std::atomic<float> sViewShape{1.0f};
bool sMatchView;
int sStadium = -1; // reported by the render task during a match, taken by the host each frame

// Fast menus.
// Transition time runs this much faster while the front end's presentation
// script plays one: its camera moves are over in a frame or two.
constexpr float kTransitionDilation = 30.0f;
bool sMenus;      // in the front end, outside matches and the boot screens
bool sTransition; // ... and the presentation runs a transition script
// The only task on transition time: the one that moves the cameras. Effects
// on it advanced up to 3 s a frame, too far to be drawn (issue #34), and no
// script waits for them, so they, audio and pads keep real time.
const void* sTransitionTask;
// The running task got transition time. A looping camera, a screen's idle
// view, takes its real time back: the Strikers Cup hub's orbit of the trophy
// otherwise ran on through each camera blend into it (issue #49).
bool sOnTransitionTime;
unsigned long sFrame;
// Slides set again this frame (SetActiveSlide resets a slide with Update(0)).
constexpr int kMaxResets = 256;
const void* sResets[kMaxResets];
int sResetCount;
unsigned long sResetFrame;

// Frame rate above the original ([display] frame_rate): the host's swap,
// which presents each frame and paces the next (Aurora's paced video swap).
void (*sHostSwap)();
// The HOME Button Menu steps its animations once a frame; its task state
// keeps the original pacing.
constexpr unsigned kHomeButtonMenuState = 0x2000000;
// The original frame: one VI field, or two in swap mode 2.
constexpr float kNtscField = 1001.0f / 60000.0f;
constexpr float kPalField = 1.0f / 50.0f;
float sOriginalFrameSeconds = kNtscField;
// This frame in original frames, the fraction of an original frame passed
// since the last one began, and the original frames begun so far.
float sOriginalFrames = 1.0f;
float sOriginalPhase;
bool sOriginalFrame = true;
unsigned long sOriginalFrameCount;
// European revision 1 data on the revision 2 code (tweak patch 0019): set by
// the host for such a disc, whatever the enabled tweaks.
bool sRev1Data;

// No HUD (issue #58): whether this frame hides the match HUD. Each match
// starts with the tweak's choice; H, pressed an odd number of times since,
// flips it. The host passes the key's presses from its event thread.
bool sHudHidden;
bool sHudFlipped;
std::atomic<unsigned> sHudKeyPresses;

// Sound levels ([audio] in recharged.ini, a host setting outside the tweak
// mask, issue #59), in the order of mscharged::SoundGroup: the decibels added
// to each group's sounds, and the movies' gain.
enum
{
    kMusic,
    kEffects,
    kVoices,
    kCrowd,
    kMenus,
    kCutscenes,
    kMovies,
    kSoundGroupCount
};
float sSoundDecibels[kSoundGroupCount];
bool sSoundMixed; // a group below 100 %
// The sound being set (SoundPlaybackEvent): its group's level in tenths of a
// decibel, the MIX fader MIXSetInput gives its voices.
int sSoundFader;
float sMovieGain = 1.0f;
// The game's mix categories, the calculation sliders of audio/nlxgs.bun
// (UserOptions.cpp names them): global 0, default 1, music 2, dialogue 3,
// sfx 4. Every sound has one; the Options menu sets music, dialogue and sfx.
constexpr unsigned kCategoryMusic = 2;
constexpr unsigned kCategoryDialogue = 3;

bool BankIs(const char* bank, const char* name)
{
    return bank && std::strcmp(bank, name) == 0;
}

bool BankStarts(const char* bank, const char* prefix)
{
    return bank && std::strncmp(bank, prefix, std::strlen(prefix)) == 0;
}

// A sound's group, by its mix category and its sound bank (the same names on
// every disc).
int SoundGroupOf(const char* bank, unsigned category)
{
    // The cutscenes' streams carry their own music and voices.
    if (BankIs(bank, "STREAM_GEN_NIS")) return kCutscenes;
    if (category == kCategoryMusic) return kMusic;
    if (category == kCategoryDialogue) return kVoices;
    if (BankIs(bank, "STREAM_GEN_Crowd") || BankIs(bank, "CROWD_GEN_Sfx")) return kCrowd;
    // The front end's banks and the match HUD's.
    if (BankStarts(bank, "FE_") || BankStarts(bank, "HUD_")) return kMenus;
    return kEffects;
}
} // namespace

// Original SDK (the native VI): the TV format, VI_PAL being 1. The European
// game boots in VI_EURGB60 (5), which runs NTSC fields like VI_NTSC (0).
extern "C" unsigned int VIGetTvFormat(void);
// The original match (Game.cpp): set from match loading until the match ends.
class cGame;
extern cGame* g_pGame;

extern "C" {
// Host entry: the enabled tweaks as bits of mscharged::GameTweak.
__attribute__((visibility("default"))) void charged_configure_tweaks(unsigned mask)
{
    sEnabled = mask;
    sTitlePassed = false;
    sMenus = sTransition = sOnTransitionTime = false;
    sStadium = -1;
    sMatchView = false;
    sHudFlipped = false;
    sHudHidden = mscharged_tweak_enabled(MSCHARGED_TWEAK_NO_HUD);
}

// Host entry while the game runs (the overlay's Game options, between
// matches): the enabled tweaks change; the title, menus and HUD keep their
// state. Each tweak reads its bit where it acts, so most take effect from the
// next match.
__attribute__((visibility("default"))) void charged_set_tweaks(unsigned mask)
{
    sEnabled = mask;
}

// Competitive play (competitive_match.cpp, at the host's
// charged_configure_competitive_start): the title is passed at once, as by
// Skip intro, and the main menu then goes online by itself.
void mscharged_tweak_set_start(void)
{
    sSetStart = true;
}

// Competitive play (competitive_match.cpp): while a set's game passes its
// menus by itself, their sounds (Menus & HUD) are silent.
void mscharged_tweak_set_menus_quiet(bool quiet)
{
    sMenusQuiet = quiet;
}

// Competitive play: the set is over; the title is the player's again.
void mscharged_tweak_set_end(void)
{
    sSetStart = false;
    sMenusQuiet = false;
}

// Host entry (Training): the item of the team that trains (ePowerUpType, -1
// none, 9 its captain's power-up); with `start`, the launcher's Start training: the title is passed at
// once, as by Skip intro, into a match of `captain` (eTeamID) in `stadium`
// (eStadiumID).
__attribute__((visibility("default"))) void charged_configure_training(int item, bool start, int captain, int stadium)
{
    sTrainingItem = item;
    sTrainingStart = start;
    sTrainingCaptain = captain;
    sTrainingStadium = stadium;
}

// Host entry (Training): how many of its item the team that trains gets (1, 3
// or 5) and whether a single one is always thrown giant.
__attribute__((visibility("default"))) void charged_configure_training_item(int count, bool giant)
{
    sTrainingItemCount = count == 3 || count == 5 ? count : 1;
    sTrainingItemGiant = giant;
}

// Host entry (Training): the opponent, the team nobody plays: its captain
// (eTeamID, -1 for the default), how many of its four fielders play, whether
// its goalie plays, whether a goal goes straight to the kickoff, and its skill
// (0 training, 1 rookie to 5 mega striker, -1 for the game's own setting), and
// whether the player plays the away team.
__attribute__((visibility("default"))) void charged_configure_training_opponent(int captain, int fielders,
                                                                                 bool goalie, bool skip_goal,
                                                                                 int skill, bool play_away)
{
    sTrainingPlayAway = play_away;
    sTrainingAwaySkill = skill < -1 ? -1 : skill > 5 ? 5 : skill;
    sTrainingAwayCaptain = captain;
    sTrainingAwayFielders = fielders < 0 ? 0 : fielders > 4 ? 4 : fielders;
    sTrainingAwayGoalie = goalie;
    sTrainingSkipGoal = skip_goal;
}

// Host entry (Training): the texts of Training's buttons in the game, in the
// player's language: Strikers 101's TRAINING and the pause menu's TRAINING
// OPTIONS (UTF-16, at most 32 units each; null for the module's English).
__attribute__((visibility("default"))) void charged_configure_training_texts(const unsigned short* free_play,
                                                                             const unsigned short* options)
{
    const auto copy = [](const unsigned short* text, unsigned short (&to)[33]) {
        std::size_t at = 0;
        for (; text && text[at] && at + 1 < std::size(to); ++at) to[at] = text[at];
        to[at] = 0;
    };
    copy(free_play, sFreePlayText);
    copy(options, sTrainingOptionsText);
}

// Host entry: the H key was pressed (any thread). A match takes it in its
// next frame; in the menus it does nothing.
__attribute__((visibility("default"))) void charged_toggle_hud(void)
{
    sHudKeyPresses.fetch_add(1, std::memory_order_relaxed);
}

__attribute__((visibility("default"))) void charged_configure_performance_mode(bool enabled)
{
    sPerformanceMode = enabled;
}

// Host entry (enforced updates): the state of the online check, from any
// thread: 0 open, 1 checking, 2 a newer release is out, 3 the check failed.
__attribute__((visibility("default"))) void charged_configure_online_gate(int state)
{
    sOnlineGate.store(state, std::memory_order_release);
}

// Host entry (wider view): the shape of the window's picture divided by 16:9,
// from the next frame on; 1 draws the game's own 16:9 view.
__attribute__((visibility("default"))) void charged_set_view_shape(float shape)
{
    sViewShape.store(shape > 0.0f && std::isfinite(shape) ? shape : 1.0f, std::memory_order_relaxed);
}

// Host entry (wider view): whether the match's stadium was drawn since the last call.
__attribute__((visibility("default"))) bool charged_take_match_view(void)
{
    const bool drawn = sMatchView;
    sMatchView = false;
    return drawn;
}

// Host entry: the stadium of the match being rendered, -1 outside matches.
__attribute__((visibility("default"))) int charged_take_stadium(void)
{
    const int stadium = sStadium;
    sStadium = -1;
    return stadium;
}

// Host entry: the disc is a European revision 1 one (tweak patch 0019).
__attribute__((visibility("default"))) void charged_configure_rev1_data(bool enabled)
{
    sRev1Data = enabled;
}

// Host entry: the volume (0-100 %) of each sound group, in the order of
// mscharged::SoundGroup; missing groups keep 100 %.
__attribute__((visibility("default"))) void charged_configure_sound_volumes(const int* volumes, int count)
{
    sSoundMixed = false;
    for (int n = 0; n < kSoundGroupCount; ++n)
    {
        int volume = volumes && n < count ? volumes[n] : 100;
        volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
        // 0 % takes any level the game sets below its floor of -96 dB, which
        // the hook keeps and the mixer plays as silence.
        sSoundDecibels[n] = volume == 0 ? -200.0f : 20.0f * std::log10(float(volume) / 100.0f);
        sSoundMixed = sSoundMixed || volume != 100;
        if (n == kMovies) sMovieGain = float(volume) / 100.0f;
    }
}

// Revision 2 inserted FE_GEN_Music at 0x1A of the sound bank table
// (AudioBankID.h); revision 1 loads STREAM_GEN_Music, its 0x30, in that step.
int mscharged_tweak_rev1_sound_bank(int bank)
{
    constexpr int kFeGenMusic = 0x1A;
    constexpr int kRev1MusicStreams = 0x30;
    if (!sRev1Data) return bank;
    if (bank == kFeGenMusic) return kRev1MusicStreams;
    return bank > kFeGenMusic ? bank - 1 : bank;
}

// Revision 2 inserted presentation native 63 (Presentation_interp.cpp).
unsigned int mscharged_tweak_rev1_presentation_function(unsigned int function)
{
    return sRev1Data && function >= 63 ? function + 1 : function;
}

// Revision 1's in-game texture budget (AsyncLoading.cpp).
unsigned long mscharged_tweak_rev1_ingame_texture_budget(unsigned long size)
{
    return sRev1Data ? 0x966666 : size;
}

// Competitive play (competitive_match.cpp): the set's rules have Mirror match.
extern "C" bool mscharged_competitive_mirror_match(void);
// A replay waits for the title to start its match (match_replay.cpp).
extern "C" bool mscharged_tweak_replay_start_waiting(void);
extern "C" bool mscharged_tweak_replay_awaiting_first(void);

bool mscharged_tweak_enabled(int tweak)
{
    // A set's draft and games play Mirror match by its rules, whatever the
    // player's own setting: both games dress the away team alike.
    if (tweak == MSCHARGED_TWEAK_MIRROR_MATCH && mscharged_competitive_mirror_match()) return true;
    return tweak >= 0 && tweak < 32 && (sEnabled & (1u << tweak)) != 0;
}

void mscharged_tweak_hud_frame(void)
{
    const unsigned presses = sHudKeyPresses.exchange(0, std::memory_order_relaxed);
    if (!g_pGame)
        sHudFlipped = false;
    else if (presses % 2 != 0)
        sHudFlipped = !sHudFlipped;
    sHudHidden = mscharged_tweak_enabled(MSCHARGED_TWEAK_NO_HUD) != sHudFlipped;
}

bool mscharged_tweak_hud_hidden(void)
{
    return sHudHidden;
}

bool mscharged_tweak_pause_menu_replaced(void)
{
    return mscharged_tweak_enabled(MSCHARGED_TWEAK_OVERRIDE_RETAIL_MENUS);
}

void mscharged_tweak_report_stadium(int stadium)
{
    sStadium = stadium;
}

float mscharged_tweak_sound_volume(const char* bank, unsigned category)
{
    if (sMenusQuiet && SoundGroupOf(bank, category) == kMenus) return -200.0f;
    return sSoundMixed ? sSoundDecibels[SoundGroupOf(bank, category)] : 0.0f;
}

float mscharged_tweak_movie_volume(void)
{
    return sMovieGain;
}

void mscharged_tweak_set_sound_level(const char* bank, unsigned category)
{
    // Whole tenths, as the game's own (int)(10 * dB) for MIXSetInput.
    sSoundFader = int(10.0f * mscharged_tweak_sound_volume(bank, category));
}

void mscharged_tweak_silence_sound_level(void)
{
    sSoundFader = -2000; // -200 dB, as a group at 0 %
}

void mscharged_tweak_clear_sound_level(void)
{
    sSoundFader = 0;
}

int mscharged_tweak_sound_fader(void)
{
    return sSoundFader;
}

bool mscharged_tweak_performance_mode(void)
{
    return sPerformanceMode;
}

bool mscharged_tweak_online_locked(void)
{
    // A check still running gets a moment: it starts with the game, long
    // before the main menu, and a press this early is rare.
    int state = sOnlineGate.load(std::memory_order_acquire);
    for (int waited = 0; state == kOnlineChecking && waited < 150; ++waited)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        state = sOnlineGate.load(std::memory_order_acquire);
    }
    if (state == kOnlineOpen) return false;
    const bool recomp = mscharged::StartedByRecompLauncher();
    sOnlineLockMessage = reinterpret_cast<const unsigned short*>(state == kOnlineOutdated
            ? (recomp ? kOnlineOutdatedRecompText : kOnlineOutdatedText)
            : (recomp ? kOnlineUncheckedRecompText : kOnlineUncheckedText));
    std::fputs("Tweak: Online stays closed until Recharged is updated\n", stderr);
    return true;
}

const unsigned short* mscharged_tweak_take_online_lock_message(void)
{
    const unsigned short* message = sOnlineLockMessage;
    sOnlineLockMessage = nullptr;
    return message;
}

// The Online button's text in the game's language (the disc's region and,
// on the US and European discs, the Wii's language).
static const char16_t* OnlineButtonText()
{
    if (!g_pLocalization) return kOnlineButtonText;
    switch (g_pLocalization->m_CurrentLanguage)
    {
    case nlLocalization::LangFrench:
    case nlLocalization::LangNAFrench:
        return kOnlineButtonFrench;
    case nlLocalization::LangGerman:
        return kOnlineButtonGerman;
    case nlLocalization::LangSpanish:
        return kOnlineButtonSpanish;
    case nlLocalization::LangNASpanish:
        return kOnlineButtonNASpanish;
    case nlLocalization::LangItalian:
        return kOnlineButtonItalian;
    case nlLocalization::LangJapanese:
        return kOnlineButtonJapanese;
#if defined(VERSION_R4QK01)
    case nlLocalization::LangKorean:
        return kOnlineButtonKorean;
#endif
    default:
        return kOnlineButtonText;
    }
}

const unsigned short* mscharged_tweak_loc_text(unsigned long key)
{
    // The main menu's Online button (NINTENDO Wi-Fi CONNECTION): Nintendo's
    // service is gone, the button opens Recharged's online play.
    if (key == kOnlineButtonKey) return reinterpret_cast<const unsigned short*>(OnlineButtonText());
    return nullptr;
}

float mscharged_tweak_view_shape(void)
{
    return sViewShape.load(std::memory_order_relaxed);
}

void mscharged_tweak_report_match_view(void)
{
    sMatchView = true;
}

namespace {
// How much wider (wide) or taller (tall) than 16:9 the wider view is; 1 each
// for the game's own view.
float ViewWide()
{
    const float shape = mscharged_tweak_view_shape();
    return shape > 1.0f ? shape : 1.0f;
}

float ViewTall()
{
    const float shape = mscharged_tweak_view_shape();
    return shape < 1.0f ? 1.0f / shape : 1.0f;
}
}

void mscharged_tweak_view_perspective(float* fov, float* aspect)
{
    // Wider: the same height, more to the sides. Taller: the same width, more
    // above and below. Either way the game's own view keeps its size.
    const float shape = mscharged_tweak_view_shape();
    if (shape < 1.0f) *fov = 2.0f * std::atan(std::tan(0.5f * *fov) / shape);
    *aspect *= shape;
}

void mscharged_tweak_view_extend(float* width, float* height)
{
    *width *= ViewWide();
    *height *= ViewTall();
}

void mscharged_tweak_view_middle(float* x, float* y, float width, float height)
{
    *x = 0.5f * width + (*x - 0.5f * width) / ViewWide();
    *y = 0.5f * height + (*y - 0.5f * height) / ViewTall();
}

void mscharged_tweak_view_to_wide(float* x, float* y)
{
    *x /= ViewWide();
    *y /= ViewTall();
}

void mscharged_tweak_view_to_original(float* x, float* y)
{
    *x *= ViewWide();
    *y *= ViewTall();
}

void mscharged_tweak_view_cover_uv(float* uv)
{
    // Wider: the texture keeps its width and loses some height; taller: the reverse.
    for (int corner = 0; corner < 4; ++corner) {
        uv[2 * corner] = 0.5f + (uv[2 * corner] - 0.5f) / ViewTall();
        uv[2 * corner + 1] = 0.5f + (uv[2 * corner + 1] - 0.5f) / ViewWide();
    }
}

void mscharged_tweak_view_middle_span(int horizontal, int move_position, int* position, int* length, int extent)
{
    const float scale = 1.0f / (horizontal ? ViewWide() : ViewTall());
    if (scale == 1.0f) return;
    if (move_position) *position = (int)(0.5f * extent + (*position - 0.5f * extent) * scale);
    *length = (int)(*length * scale);
}

bool mscharged_tweak_performance_match(void)
{
#if defined(__SWITCH__)
    return sPerformanceMode;
#else
    return sPerformanceMode && g_pGame != nullptr;
#endif
}

bool mscharged_tweak_take_title_press(void)
{
    // A watched set's first game has not begun: the title waits for it.
    if (!mscharged_tweak_title_pending() || mscharged_tweak_replay_awaiting_first()) return false;
    sTitlePassed = true;
    std::fputs("Tweak: skip intro passed the title screen\n", stderr);
    return true;
}

bool mscharged_tweak_title_pending(void)
{
    // A watched set's next game waits at the title as the first did
    // (match_replay.cpp): it passes again.
    return (!sTitlePassed && (sTrainingStart || sSetStart || mscharged_tweak_enabled(MSCHARGED_TWEAK_SKIP_INTRO)))
        || mscharged_tweak_replay_start_waiting();
}

int mscharged_tweak_training_item(void)
{
    return sTrainingItem;
}

int mscharged_tweak_training_item_count(void)
{
    return sTrainingItemCount;
}

bool mscharged_tweak_training_item_giant(void)
{
    return sTrainingItemGiant;
}

int mscharged_tweak_training_away_captain(void)
{
    return sTrainingAwayCaptain;
}

int mscharged_tweak_training_away_fielders(void)
{
    return sTrainingAwayFielders;
}

bool mscharged_tweak_training_away_goalie(void)
{
    return sTrainingAwayGoalie;
}

bool mscharged_tweak_training_play_away(void)
{
    return sTrainingPlayAway;
}

int mscharged_tweak_training_away_skill(void)
{
    return sTrainingAwaySkill;
}

bool mscharged_tweak_training_skip_goal(void)
{
    return sTrainingSkipGoal;
}

const unsigned short* mscharged_tweak_training_free_play_text(void)
{
    return sFreePlayText[0] ? sFreePlayText : nullptr;
}

const unsigned short* mscharged_tweak_training_options_text(void)
{
    return sTrainingOptionsText[0] ? sTrainingOptionsText : nullptr;
}

bool mscharged_tweak_take_training_start(int* captain, int* stadium)
{
    if (!sTrainingStart) return false;
    sTrainingStart = false;
    *captain = sTrainingCaptain;
    *stadium = sTrainingStadium;
    std::fputs("Tweak: training starts from the title screen\n", stderr);
    return true;
}

void mscharged_tweak_frontend_frame(bool menus, bool transition)
{
    ++sFrame;
    sMenus = menus && mscharged_tweak_enabled(MSCHARGED_TWEAK_FAST_MENUS);
    sTransition = sMenus && transition;
    // The front end's task, which reports this, keeps real time.
    sOnTransitionTime = false;
}

bool mscharged_tweak_fast_menus(void)
{
    return sMenus;
}

bool mscharged_tweak_fast_transition(void)
{
    return sTransition;
}

void mscharged_tweak_set_transition_task(const void* task)
{
    sTransitionTask = task;
}

float mscharged_tweak_task_dilation(const void* task)
{
    // Asked right before each time-dilated task runs.
    sOnTransitionTime = sTransition && task != nullptr && task == sTransitionTask;
    return sOnTransitionTime ? kTransitionDilation : 1.0f;
}

float mscharged_tweak_real_time(float deltaTime)
{
    return sOnTransitionTime ? deltaTime / kTransitionDilation : deltaTime;
}

void mscharged_tweak_note_slide_reset(const void* slide)
{
    if (sResetFrame != sFrame)
    {
        sResetFrame = sFrame;
        sResetCount = 0;
    }
    if (sResetCount < kMaxResets) sResets[sResetCount++] = slide;
}

bool mscharged_tweak_slide_reset_this_frame(const void* slide)
{
    if (sResetFrame != sFrame) return false;
    for (int n = 0; n < sResetCount; ++n)
        if (sResets[n] == slide) return true;
    return false;
}

// Host entry: the swap that presents and paces each frame for a frame rate
// above the original, or null for the original pacing.
__attribute__((visibility("default"))) void charged_configure_frame_pacing(void (*swap)())
{
    sHostSwap = swap;
    sOriginalFrameSeconds = kNtscField;
    sOriginalFrames = 1.0f;
    sOriginalPhase = 0.0f;
    sOriginalFrame = true;
    sOriginalFrameCount = 0;
}

bool mscharged_tweak_host_frames(void)
{
    return sHostSwap != nullptr;
}

int mscharged_tweak_swap_mode(unsigned taskState, int swapMode)
{
    if (!sHostSwap) return swapMode;
    sOriginalFrameSeconds = (swapMode == 2 ? 2.0f : 1.0f) * (VIGetTvFormat() == 1 ? kPalField : kNtscField);
    return taskState == kHomeButtonMenuState ? swapMode : MSCHARGED_SWAP_HOST;
}

void mscharged_tweak_host_swap(void)
{
    if (sHostSwap) sHostSwap();
}

void mscharged_tweak_begin_frame(float realSeconds)
{
    if (!sHostSwap) return;
    // The task manager's own bound on a frame (g_fTaskTimeUpperBound).
    if (!(realSeconds > 0.0f)) realSeconds = 0.0f;
    if (realSeconds > 0.1f) realSeconds = 0.1f;
    sOriginalFrames = realSeconds / sOriginalFrameSeconds;
    sOriginalPhase += sOriginalFrames;
    sOriginalFrame = sOriginalPhase >= 1.0f;
    if (!sOriginalFrame) return;
    ++sOriginalFrameCount;
    // Frames longer than the original's each begin one, as in the original.
    sOriginalPhase -= 1.0f;
    if (sOriginalPhase >= 1.0f) sOriginalPhase = 0.0f;
}

float mscharged_tweak_original_frames(void)
{
    return sHostSwap ? sOriginalFrames : 1.0f;
}

bool mscharged_tweak_original_frame(void)
{
    return !sHostSwap || sOriginalFrame;
}

unsigned long mscharged_tweak_frame_number(unsigned long renderedFrame)
{
    return sHostSwap ? sOriginalFrameCount : renderedFrame;
}

void mscharged_tweak_save_frame_state(MschargedTweakFrameState* state)
{
    *state = {sOriginalFrames, sOriginalPhase, sOriginalFrameCount, sOriginalFrame};
}

void mscharged_tweak_load_frame_state(const MschargedTweakFrameState* state)
{
    sOriginalFrames = state->frames;
    sOriginalPhase = state->phase;
    sOriginalFrameCount = state->count;
    sOriginalFrame = state->frame;
}
}

namespace mscharged::platform
{
// Match replays (match_replay.cpp): what a recording keeps and a replay sets
// again before its match.
unsigned EnabledTweaks()
{
    return sEnabled;
}

void SetEnabledTweaks(unsigned mask)
{
    sEnabled = mask;
}

TrainingTweakState GetTrainingTweakState()
{
    TrainingTweakState state;
    state.item = sTrainingItem;
    state.item_count = sTrainingItemCount;
    state.item_giant = sTrainingItemGiant;
    state.away_fielders = sTrainingAwayFielders;
    state.away_goalie = sTrainingAwayGoalie;
    state.away_skill = sTrainingAwaySkill;
    state.play_away = sTrainingPlayAway;
    state.skip_goal = sTrainingSkipGoal;
    return state;
}

void SetTrainingTweakState(const TrainingTweakState& state)
{
    sTrainingItem = state.item;
    sTrainingItemCount = state.item_count == 3 || state.item_count == 5 ? state.item_count : 1;
    sTrainingItemGiant = state.item_giant;
    sTrainingAwayFielders = state.away_fielders < 0 ? 0 : state.away_fielders > 4 ? 4 : state.away_fielders;
    sTrainingAwayGoalie = state.away_goalie;
    sTrainingAwaySkill = state.away_skill < -1 ? -1 : state.away_skill > 5 ? 5 : state.away_skill;
    sTrainingPlayAway = state.play_away;
    sTrainingSkipGoal = state.skip_goal;
}
} // namespace mscharged::platform
