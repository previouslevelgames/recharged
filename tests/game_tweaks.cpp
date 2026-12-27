// The game module's tweak state (src/platform/game_tweaks.cpp): with no tweak
// enabled, every hook gets the original game's answer; each tweak acts alone.
// A frame rate above the original keeps the original's per-frame steps, and
// sound levels change only their own group's sounds, as the MIX fader of the
// sound being set.
#include "bootstrap/game_tweaks.h"
#include "bootstrap/sound_groups.h"
#include "mscharged_tweaks.h"
#include "NL/nlLocalization.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

extern "C" void charged_configure_tweaks(unsigned mask);
extern "C" void charged_set_tweaks(unsigned mask);
extern "C" void charged_configure_performance_mode(bool enabled);
extern "C" void charged_set_view_shape(float shape);
extern "C" bool charged_take_match_view(void);
extern "C" void charged_configure_frame_pacing(void (*swap)());
extern "C" void charged_configure_rev1_data(bool enabled);
extern "C" void charged_configure_sound_volumes(const int* volumes, int count);
extern "C" void charged_configure_training(int item, bool start, int captain, int stadium);
extern "C" void charged_configure_training_item(int count, bool giant);
extern "C" void charged_toggle_hud(void);
extern "C" void charged_configure_online_gate(int state);

// The native VI's TV format (VI_NTSC 0, VI_PAL 1, VI_EURGB60 5) for the
// original frame.
unsigned gTvFormat;
extern "C" unsigned int VIGetTvFormat(void) { return gTvFormat; }
// Competitive play (competitive_match.cpp): no set here.
extern "C" bool mscharged_competitive_mirror_match(void) { return false; }
extern "C" bool mscharged_tweak_replay_start_waiting(void) { return false; }
extern "C" bool mscharged_tweak_replay_awaiting_first(void) { return false; }
// The original match (Game.cpp), present while a match runs.
class cGame;
cGame* g_pGame;
// The game's texts (nlLocalization.cpp): none loaded until a check sets them.
nlLocalization* g_pLocalization;

namespace
{
unsigned checks;
void Check(bool value, const char* message)
{
    ++checks;
    if (!value) throw std::runtime_error(message);
}

// RECOMPLAUNCHER=1 is how RecompLauncher says it started the game.
void SetRecompLauncher(bool started)
{
#ifdef _WIN32
    _putenv_s("RECOMPLAUNCHER", started ? "1" : "");
#else
    if (started) setenv("RECOMPLAUNCHER", "1", 1);
    else unsetenv("RECOMPLAUNCHER");
#endif
}

// The popup's message for a lock of the online gate.
std::u16string OnlineLockMessage(int state)
{
    charged_configure_online_gate(state);
    Check(mscharged_tweak_online_locked(), "The gate kept Online open");
    const unsigned short* message = mscharged_tweak_take_online_lock_message();
    Check(message && !mscharged_tweak_take_online_lock_message(), "The lock's message is not there exactly once");
    return reinterpret_cast<const char16_t*>(message);
}

// Every hook's answer when it must leave the original behaviour alone.
void CheckOriginal(const char* what)
{
    // Wider view at the shape 1: every value as the game made it.
    float fov = 0.7f, aspect = 1.6666f, width = 854.0f, height = 480.0f, x = 100.0f, y = 50.0f;
    mscharged_tweak_view_perspective(&fov, &aspect);
    mscharged_tweak_view_extend(&width, &height);
    mscharged_tweak_view_middle(&x, &y, 640.0f, 480.0f);
    Check(fov == 0.7f && aspect == 1.6666f && width == 854.0f && height == 480.0f && x == 100.0f && y == 50.0f, what);
    float screenX = -0.6875f, screenY = 0.3f;
    mscharged_tweak_view_to_wide(&screenX, &screenY);
    mscharged_tweak_view_to_original(&screenX, &screenY);
    Check(screenX == -0.6875f && screenY == 0.3f, what);
    float uv[8] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f };
    mscharged_tweak_view_cover_uv(uv);
    Check(uv[1] == 0.0f && uv[3] == 1.0f && uv[4] == 1.0f && uv[0] == 0.0f, what);
    int position = 420, length = 300;
    mscharged_tweak_view_middle_span(1, 1, &position, &length, 640);
    Check(position == 420 && length == 300, what);
    const int task = 0, other = 0, slide = 0;
    mscharged_tweak_set_transition_task(&task);
    for (bool menus : {false, true})
        for (bool transition : {false, true})
        {
            mscharged_tweak_frontend_frame(menus, transition);
            mscharged_tweak_note_slide_reset(&slide);
            Check(!mscharged_tweak_fast_menus() && !mscharged_tweak_fast_transition(), what);
            Check(mscharged_tweak_task_dilation(&task) == 1.0f && mscharged_tweak_real_time(0.25f) == 0.25f, what);
            Check(mscharged_tweak_task_dilation(&other) == 1.0f && mscharged_tweak_real_time(0.25f) == 0.25f, what);
        }
    Check(!mscharged_tweak_title_pending() && !mscharged_tweak_take_title_press(), what);
    mscharged_tweak_hud_frame();
    Check(!mscharged_tweak_hud_hidden(), what);
}

// A frame of the game: the HUD state after `presses` of the H key.
bool HudHiddenAfter(int presses)
{
    for (int n = 0; n < presses; ++n) charged_toggle_hud();
    mscharged_tweak_hud_frame();
    return mscharged_tweak_hud_hidden();
}

// The frame-rate hooks' answers at the original pacing.
void CheckOriginalFrames(const char* what)
{
    Check(!mscharged_tweak_host_frames(), what);
    for (unsigned state : {1u, 2u, 4u, 8u, 16u, 0x2000000u})
        for (int mode = 0; mode < 4; ++mode)
            Check(mscharged_tweak_swap_mode(state, mode) == mode, what);
    for (float seconds : {0.0f, 1.0f / 240.0f, 1.0f / 60.0f, 0.5f})
    {
        mscharged_tweak_begin_frame(seconds);
        Check(mscharged_tweak_original_frames() == 1.0f && mscharged_tweak_original_frame(), what);
        Check(mscharged_tweak_frame_number(1234) == 1234, what);
    }
}

// Sounds of every group as the disc has them: sound bank, mix category
// (global 0, default 1, music 2, dialogue 3, sfx 4) and their group.
struct SampleSound
{
    const char* bank;
    unsigned category;
    mscharged::SoundGroup group;
};
constexpr SampleSound kSampleSounds[] = {
    {"FE_GEN_Music", 2, mscharged::SoundGroup::Music},
    {"STREAM_GEN_Music", 2, mscharged::SoundGroup::Music},
    {"FE_GEN_LoadScreen", 2, mscharged::SoundGroup::Music},
    {"STREAM_GEN_Music", 4, mscharged::SoundGroup::Effects},
    {"CHAR_GEN_Sfx", 4, mscharged::SoundGroup::Effects},
    {"CHAR_MARIO_Sfx", 4, mscharged::SoundGroup::Effects},
    {"STAD_THUNDERISLAND_Sfx", 4, mscharged::SoundGroup::Effects},
    {"WEATHER_LIGHTNING_Sfx", 4, mscharged::SoundGroup::Effects},
    {nullptr, 4, mscharged::SoundGroup::Effects},
    {"CHAR_MARIO_Sfx", 3, mscharged::SoundGroup::Voices},
    {"CHAR_CRITTER_Sfx", 3, mscharged::SoundGroup::Voices},
    {"FE_GEN_Sfx", 3, mscharged::SoundGroup::Voices},
    {"STREAM_GEN_Crowd", 4, mscharged::SoundGroup::Crowd},
    {"CROWD_GEN_Sfx", 4, mscharged::SoundGroup::Crowd},
    {"FE_GEN_Sfx", 4, mscharged::SoundGroup::Menus},
    {"FE_GEN_Sfx", 1, mscharged::SoundGroup::Menus},
    {"FE_GEN_Splash", 1, mscharged::SoundGroup::Menus},
    {"HUD_GEN_Sfx", 4, mscharged::SoundGroup::Menus},
    {"HUD_PU_Sfx", 4, mscharged::SoundGroup::Menus},
    {"STREAM_GEN_NIS", 1, mscharged::SoundGroup::Cutscenes},
    {"STREAM_GEN_NIS", 2, mscharged::SoundGroup::Cutscenes},
};

// Every sound at the game's own level, and movies at full volume.
void CheckOriginalSounds(const char* what)
{
    for (const auto& sound : kSampleSounds)
    {
        Check(mscharged_tweak_sound_volume(sound.bank, sound.category) == 0.0f, what);
        mscharged_tweak_set_sound_level(sound.bank, sound.category);
        Check(mscharged_tweak_sound_fader() == 0, what);
        mscharged_tweak_clear_sound_level();
    }
    Check(mscharged_tweak_movie_volume() == 1.0f, what);
}

// A track one of the player's songs plays for (own music, issue #186): silent
// at every level, for itself only.
void CheckSilencedSound()
{
    mscharged_tweak_set_sound_level("FE_GEN_Music", 2);
    mscharged_tweak_silence_sound_level();
    Check(mscharged_tweak_sound_fader() <= -960, "A replaced track was not silent");
    mscharged_tweak_clear_sound_level();
    Check(mscharged_tweak_sound_fader() == 0, "The silence stayed for the next sound");
}

int swaps;
void Swap() { ++swaps; }

// Original frames begun over `seconds` of frames `frame` seconds long.
unsigned long OriginalFramesOver(double seconds, float frame, int swapMode = 1)
{
    charged_configure_frame_pacing(Swap);
    Check(mscharged_tweak_swap_mode(2, swapMode) == MSCHARGED_SWAP_HOST, "Raised frame rate kept the VI swap");
    const unsigned long first = mscharged_tweak_frame_number(0);
    unsigned long begun = 0;
    for (double t = 0.0; t < seconds - 1e-9; t += frame)
    {
        mscharged_tweak_begin_frame(frame);
        begun += mscharged_tweak_original_frame() ? 1 : 0;
    }
    Check(mscharged_tweak_frame_number(0) - first == begun, "Original frame count and flags disagree");
    return begun;
}

// Wider view (issue #91) on a window of `shape` against 16:9: the extended 3D
// view shows what the game's own view shows at the same place in the picture's
// middle (to_wide) and the same size, and the 2D layouts agree with it.
void CheckWiderView(float shape)
{
    charged_set_view_shape(shape);
    const float wide = shape > 1.0f ? shape : 1.0f, tall = shape < 1.0f ? 1.0f / shape : 1.0f;
    const float fov = 0.7f, aspect = 1.6666f;
    float wideFov = fov, wideAspect = aspect;
    mscharged_tweak_view_perspective(&wideFov, &wideAspect);
    const auto project = [](float fieldOfView, float shapeAspect, const float* point, float* screenX, float* screenY)
    {
        const float focal = 1.0f / std::tan(0.5f * fieldOfView);
        *screenX = point[0] / -point[2] * focal / shapeAspect;
        *screenY = point[1] / -point[2] * focal;
    };
    const float points[2][3] = { { 3.0f, 1.2f, -20.0f }, { -11.0f, -4.0f, -9.0f } };
    for (const auto& point : points)
    {
        float originalX, originalY, wideX, wideY;
        project(fov, aspect, point, &originalX, &originalY);
        project(wideFov, wideAspect, point, &wideX, &wideY);
        mscharged_tweak_view_to_original(&wideX, &wideY);
        Check(std::fabs(wideX - originalX) < 1e-5f && std::fabs(wideY - originalY) < 1e-5f,
            "The wider view moved or resized what the game's view shows");
        mscharged_tweak_view_to_wide(&originalX, &originalY);
        project(wideFov, wideAspect, point, &wideX, &wideY);
        Check(std::fabs(wideX - originalX) < 1e-5f && std::fabs(wideY - originalY) < 1e-5f,
            "Screen positions did not follow the wider view");
    }
    // A layout of the whole picture extends by the shape; one moved into the
    // middle lands where the extended view shows the game's own spot.
    float width = 854.0f, height = 480.0f;
    mscharged_tweak_view_extend(&width, &height);
    Check(std::fabs(width - 854.0f * wide) < 1e-3f && std::fabs(height - 480.0f * tall) < 1e-3f,
        "The 2D layout did not extend to the picture");
    float x = 100.0f, y = 50.0f, screenX = 2.0f * x / 640.0f - 1.0f, screenY = 1.0f - 2.0f * y / 480.0f;
    mscharged_tweak_view_middle(&x, &y, 640.0f, 480.0f);
    mscharged_tweak_view_to_wide(&screenX, &screenY);
    Check(std::fabs(2.0f * x / 640.0f - 1.0f - screenX) < 1e-5f
            && std::fabs(1.0f - 2.0f * y / 480.0f - screenY) < 1e-5f,
        "The 16:9 middle and the wider view disagree");
    // A full-screen picture keeps its shape: what it shows is as much wider
    // than tall as the window's picture against 16:9.
    float uv[8] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f };
    mscharged_tweak_view_cover_uv(uv);
    Check(std::fabs((uv[4] - uv[0]) / (uv[3] - uv[1]) - shape) < 1e-5f && uv[0] >= 0.0f && uv[1] >= 0.0f
            && uv[4] <= 1.0f && uv[3] <= 1.0f,
        "A full-screen picture lost its shape");
    int position = 420, length = 300;
    mscharged_tweak_view_middle_span(1, 1, &position, &length, 640);
    Check(position == int(320.0f + 100.0f / wide) && length == int(300.0f / wide), "A clip box left the middle");
    position = 420;
    length = 300;
    mscharged_tweak_view_middle_span(0, 0, &position, &length, 448);
    Check(position == 420 && length == int(300.0f / tall), "A clip box moved or kept its height");
    charged_set_view_shape(1.0f);
}
}

int main()
{
    try
    {
        static_assert(unsigned(mscharged::GameTweak::SkipIntro) == MSCHARGED_TWEAK_SKIP_INTRO
            && unsigned(mscharged::GameTweak::FastMenus) == MSCHARGED_TWEAK_FAST_MENUS
            && unsigned(mscharged::GameTweak::NoMegaStrikes) == MSCHARGED_TWEAK_NO_MEGA_STRIKES
            && unsigned(mscharged::GameTweak::UnlockAll) == MSCHARGED_TWEAK_UNLOCK_ALL
            && unsigned(mscharged::GameTweak::CpuVsCpu) == MSCHARGED_TWEAK_CPU_VS_CPU
            && unsigned(mscharged::GameTweak::FastTerrain) == MSCHARGED_TWEAK_FAST_TERRAIN
            && unsigned(mscharged::GameTweak::MirrorMatch) == MSCHARGED_TWEAK_MIRROR_MATCH
            && unsigned(mscharged::GameTweak::ThunderIslandWalls) == MSCHARGED_TWEAK_THUNDER_ISLAND_WALLS
            && unsigned(mscharged::GameTweak::BluePeach) == MSCHARGED_TWEAK_BLUE_PEACH
            && unsigned(mscharged::GameTweak::NoHud) == MSCHARGED_TWEAK_NO_HUD
            && unsigned(mscharged::GameTweak::FairBallContests) == MSCHARGED_TWEAK_FAIR_BALL_CONTESTS
            && unsigned(mscharged::GameTweak::RobotGoalies) == MSCHARGED_TWEAK_ROBOT_GOALIES
            && unsigned(mscharged::GameTweak::SuperTeam) == MSCHARGED_TWEAK_SUPER_TEAM
            && unsigned(mscharged::GameTweak::SecureStadiums) == MSCHARGED_TWEAK_SECURE_STADIUMS
            && unsigned(mscharged::GameTweak::MatchPoint) == MSCHARGED_TWEAK_MATCH_POINT
            && unsigned(mscharged::GameTweak::OverrideRetailMenus) == MSCHARGED_TWEAK_OVERRIDE_RETAIL_MENUS
            && unsigned(mscharged::GameTweak::StatsFirst) == MSCHARGED_TWEAK_STATS_FIRST
            && unsigned(mscharged::GameTweak::SecureWind) == MSCHARGED_TWEAK_SECURE_WIND,
            "Host tweak bits and the game hooks' IDs must agree");

        // Before configuration and with an empty set: the original game.
        CheckOriginal("Unconfigured tweaks changed the original game");
        Check(!mscharged_tweak_performance_mode(), "Performance mode did not default to off");
        charged_configure_performance_mode(true);
        charged_configure_tweaks(0);
        Check(mscharged_tweak_performance_mode(), "Gameplay tweak configuration changed performance mode");
        // Its match hooks act only while a match runs; menus keep every effect.
        Check(!mscharged_tweak_performance_match(), "Performance mode acted outside a match");
        alignas(8) static unsigned char match[8];
        g_pGame = reinterpret_cast<cGame*>(match);
        Check(mscharged_tweak_performance_match(), "Performance mode did not act in a match");
        charged_configure_performance_mode(false);
        Check(!mscharged_tweak_performance_mode() && !mscharged_tweak_performance_match(),
            "Performance mode could not be disabled");
        g_pGame = nullptr;
        // Wider view (issue #91): the game's own 16:9 view until the host sets
        // a window shape; nonsense shapes keep it.
        Check(mscharged_tweak_view_shape() == 1.0f, "The wider view did not default to the game's view");
        charged_set_view_shape(1.3f);
        Check(mscharged_tweak_view_shape() == 1.3f, "The wider view did not take the window's shape");
        for (const float shape : {0.0f, -2.0f, std::nanf(""), INFINITY})
        {
            charged_set_view_shape(shape);
            Check(mscharged_tweak_view_shape() == 1.0f, "A nonsense window shape changed the game's view");
        }
        // 21:9, 32:9, 16:10 and a portrait window.
        for (const float shape : {1.3125f, 2.0f, 0.9f, 0.3164f})
            CheckWiderView(shape);
        // The host fills the window only while the match's stadium is drawn:
        // each report counts once.
        Check(!charged_take_match_view(), "A match view was reported before any match");
        mscharged_tweak_report_match_view();
        Check(charged_take_match_view() && !charged_take_match_view(), "The match view report did not count once");
        CheckOriginal("Tweaks off changed the original game");
        for (int tweak = -1; tweak < 33; ++tweak)
            Check(!mscharged_tweak_enabled(tweak), "A tweak is enabled while all are off");

        // Each tweak alone enables only itself.
        for (const auto& info : mscharged::kGameTweaks)
        {
            charged_configure_tweaks(mscharged::GameTweakBit(info.tweak));
            for (const auto& other : mscharged::kGameTweaks)
                Check(mscharged_tweak_enabled(int(other.tweak)) == (other.tweak == info.tweak), "Tweak bits mixed");
        }

        // Skip intro: the title screen is passed once per launch.
        charged_configure_tweaks(mscharged::GameTweakBit(mscharged::GameTweak::SkipIntro));
        Check(mscharged_tweak_title_pending(), "Skip intro: title not pending");
        Check(mscharged_tweak_take_title_press(), "Skip intro: no title press");
        Check(!mscharged_tweak_title_pending() && !mscharged_tweak_take_title_press(), "Skip intro: second title press");
        mscharged_tweak_frontend_frame(true, true);
        Check(!mscharged_tweak_fast_menus(), "Skip intro enabled fast menus");
        // The overlay's Game options change the tweaks while the game runs:
        // the title stays passed.
        charged_set_tweaks(mscharged::GameTweakBit(mscharged::GameTweak::SkipIntro)
                           | mscharged::GameTweakBit(mscharged::GameTweak::FastTerrain));
        Check(mscharged_tweak_enabled(int(mscharged::GameTweak::FastTerrain)) && !mscharged_tweak_title_pending()
                && !mscharged_tweak_take_title_press(), "Changed tweaks: title pending again");
        charged_set_tweaks(mscharged::GameTweakBit(mscharged::GameTweak::SkipIntro));
        Check(!mscharged_tweak_enabled(int(mscharged::GameTweak::FastTerrain)), "Changed tweaks: still on");

        // Training: Start training passes the title once, as Skip intro does,
        // and its match is taken once.
        charged_configure_tweaks(0);
        charged_configure_training(4, true, 11, 7);
        int captain = -1, stadium = -1;
        Check(mscharged_tweak_training_item() == 4 && mscharged_tweak_title_pending()
                && mscharged_tweak_take_title_press(), "Training: Start training did not pass the title");
        Check(mscharged_tweak_take_training_start(&captain, &stadium) && captain == 11 && stadium == 7
                && !mscharged_tweak_take_training_start(&captain, &stadium), "Training: start not taken once");
        // And how many of its item, only the game's 1, 3 or 5, and whether always giant.
        Check(mscharged_tweak_training_item_count() == 1 && !mscharged_tweak_training_item_giant(),
              "Training: an item is not one by default");
        charged_configure_training_item(5, true);
        Check(mscharged_tweak_training_item_count() == 5 && mscharged_tweak_training_item_giant(),
              "Training: five giant items not taken");
        charged_configure_training_item(4, false);
        Check(mscharged_tweak_training_item_count() == 1 && !mscharged_tweak_training_item_giant(),
              "Training: four items not refused");
        charged_configure_training(-1, false, 0, 0);

        // Fast menus: only in the menus, and transition time only during a
        // transition and only for the camera task; effects (issue #34), audio
        // and every other task keep real time.
        charged_configure_tweaks(mscharged::GameTweakBit(mscharged::GameTweak::FastMenus));
        const int camera = 0, particles = 0, audio = 0, slide = 0, other = 0;
        mscharged_tweak_set_transition_task(&camera);
        mscharged_tweak_frontend_frame(false, true);
        Check(!mscharged_tweak_fast_menus() && !mscharged_tweak_fast_transition()
            && mscharged_tweak_task_dilation(&camera) == 1.0f, "Fast menus outside the menus");
        mscharged_tweak_frontend_frame(true, false);
        Check(mscharged_tweak_fast_menus() && !mscharged_tweak_fast_transition()
            && mscharged_tweak_task_dilation(&camera) == 1.0f, "Fast menus without a transition");
        mscharged_tweak_frontend_frame(true, true);
        Check(mscharged_tweak_fast_transition() && mscharged_tweak_task_dilation(&camera) > 1.0f
            && mscharged_tweak_task_dilation(&particles) == 1.0f && mscharged_tweak_task_dilation(&audio) == 1.0f
            && mscharged_tweak_task_dilation(nullptr) == 1.0f, "Fast menus transition time");
        // A looping camera takes the camera task's real time back (issue #49);
        // in every other task a step already is real time.
        const float frame = 1.0f / 60.0f, transition = frame * mscharged_tweak_task_dilation(&camera);
        Check(transition > frame && std::fabs(mscharged_tweak_real_time(transition) - frame) < 1e-7f,
            "Fast menus: camera task's real time");
        Check(mscharged_tweak_task_dilation(&particles) == 1.0f && mscharged_tweak_real_time(frame) == frame,
            "Fast menus: real time outside the camera task");
        mscharged_tweak_task_dilation(&camera);
        mscharged_tweak_frontend_frame(true, true);
        Check(mscharged_tweak_real_time(frame) == frame, "Fast menus: front end task's real time");
        mscharged_tweak_frontend_frame(true, false);
        Check(mscharged_tweak_task_dilation(&camera) == 1.0f && mscharged_tweak_real_time(frame) == frame,
            "Fast menus: real time without a transition");
        mscharged_tweak_frontend_frame(true, true);
        mscharged_tweak_note_slide_reset(&slide);
        Check(mscharged_tweak_slide_reset_this_frame(&slide) && !mscharged_tweak_slide_reset_this_frame(&other),
            "Slide reset not recorded for this frame only");
        mscharged_tweak_frontend_frame(true, true);
        Check(!mscharged_tweak_slide_reset_this_frame(&slide), "Slide reset kept into the next frame");
        Check(!mscharged_tweak_title_pending(), "Fast menus enabled skip intro");

        // No HUD (issue #58): each match starts with the tweak's choice and H
        // flips it during the match; presses in the menus do nothing.
        alignas(8) static unsigned char hudMatch[8];
        charged_configure_tweaks(0);
        Check(!HudHiddenAfter(1), "No HUD: H hid the HUD outside a match");
        g_pGame = reinterpret_cast<cGame*>(hudMatch);
        Check(!HudHiddenAfter(0), "No HUD: HUD hidden with the tweak off");
        Check(HudHiddenAfter(1) && HudHiddenAfter(0), "No HUD: H did not hide the HUD");
        Check(HudHiddenAfter(2), "No HUD: two presses in a frame changed the HUD");
        Check(!HudHiddenAfter(1), "No HUD: H did not show the HUD again");
        Check(HudHiddenAfter(1), "No HUD: H did not hide the HUD again");
        g_pGame = nullptr;
        Check(!HudHiddenAfter(0), "No HUD: the next match kept the HUD hidden");
        g_pGame = reinterpret_cast<cGame*>(hudMatch);
        Check(!HudHiddenAfter(0), "No HUD: a match started with the HUD hidden");
        g_pGame = nullptr;
        charged_configure_tweaks(mscharged::GameTweakBit(mscharged::GameTweak::NoHud));
        Check(HudHiddenAfter(0), "No HUD: the tweak did not hide the HUD");
        g_pGame = reinterpret_cast<cGame*>(hudMatch);
        Check(HudHiddenAfter(0), "No HUD: a match started with the HUD");
        Check(!HudHiddenAfter(1) && !HudHiddenAfter(0), "No HUD: H did not show the HUD");
        Check(HudHiddenAfter(1), "No HUD: H did not hide the HUD again");
        Check(!HudHiddenAfter(1), "No HUD: H did not show the HUD");
        g_pGame = nullptr;
        Check(HudHiddenAfter(2) && HudHiddenAfter(1), "No HUD: presses in the menus changed the HUD");
        g_pGame = reinterpret_cast<cGame*>(hudMatch);
        Check(HudHiddenAfter(0), "No HUD: the next match did not start without the HUD");
        g_pGame = nullptr;
        charged_configure_tweaks(0);
        Check(!HudHiddenAfter(0), "No HUD: HUD still hidden with the tweak off");

        // Frame rate: the original pacing until the host passes its swap.
        CheckOriginalFrames("Unconfigured frame pacing changed the original game");
        charged_configure_frame_pacing(nullptr);
        CheckOriginalFrames("Original frame rate changed the original game");
        mscharged_tweak_host_swap();

        // Above the original rate every state but the HOME Button Menu swaps
        // through the host, which presents and paces each frame.
        charged_configure_frame_pacing(Swap);
        Check(mscharged_tweak_host_frames(), "Raised frame rate not active");
        for (unsigned state : {1u, 2u, 4u, 8u, 16u, 0x10000u, 0x100000u})
            for (int mode = 0; mode < 4; ++mode)
                Check(mscharged_tweak_swap_mode(state, mode) == MSCHARGED_SWAP_HOST, "State kept the VI swap");
        Check(mscharged_tweak_swap_mode(0x2000000u, 3) == 3, "HOME Button Menu lost its VI pacing");
        mscharged_tweak_host_swap();
        Check(swaps == 1, "Host swap not called");

        // A frame's length in original frames, and original frames begun at
        // the original's rate: 59.94 a second (NTSC fields), 50 in PAL, and
        // half that where the original takes two fields a frame (mode 2).
        mscharged_tweak_swap_mode(2, 1);
        mscharged_tweak_begin_frame(1.0f / 120.0f);
        Check(mscharged_tweak_original_frames() > 0.4994f && mscharged_tweak_original_frames() < 0.4996f,
            "120 FPS frame length in original frames");
        for (const float rate : {120.0f, 144.0f, 165.0f, 240.0f, 1000.0f})
        {
            const auto begun = OriginalFramesOver(10.0, 1.0f / rate);
            Check(begun >= 598 && begun <= 600, "Original frames a second at a raised rate");
        }
        Check(OriginalFramesOver(1.0, 1.0f / 120.0f) == 60 || OriginalFramesOver(1.0, 1.0f / 120.0f) == 59,
            "Original frames in a second at 120 FPS");
        gTvFormat = 1;
        const auto pal = OriginalFramesOver(10.0, 1.0f / 144.0f);
        Check(pal >= 499 && pal <= 500, "PAL original frames at 144 FPS");
        // The European game boots in EuRGB60, which runs NTSC fields.
        gTvFormat = 5;
        const auto eurgb60 = OriginalFramesOver(10.0, 1.0f / 144.0f);
        Check(eurgb60 >= 598 && eurgb60 <= 600, "EuRGB60 original frames at 144 FPS");
        gTvFormat = 0;
        const auto locked = OriginalFramesOver(10.0, 1.0f / 120.0f, 2);
        Check(locked >= 298 && locked <= 300, "Two-field original frames at 120 FPS");
        // Frames longer than the original's each begin one, and the task
        // manager's 0.1 s bound holds for a stall.
        Check(OriginalFramesOver(1.0, 1.0f / 30.0f) == 30, "Original frames at 30 FPS");
        mscharged_tweak_begin_frame(1.0f / 30.0f);
        Check(mscharged_tweak_original_frames() > 1.99f && mscharged_tweak_original_frames() < 2.0f,
            "30 FPS frame length in original frames");
        mscharged_tweak_begin_frame(5.0f);
        Check(mscharged_tweak_original_frame() && mscharged_tweak_original_frames() < 6.0f,
            "A stalled frame exceeded the task manager's bound");
        mscharged_tweak_begin_frame(-1.0f);
        Check(mscharged_tweak_original_frames() == 0.0f, "Negative frame length");

        // European revision 1 data (tweak patch 0019): the revision 2 code's
        // numbers unchanged until the host reports such a disc, whatever the
        // tweak set; then revision 1's bank table, script natives and budget.
        for (int bank = 0; bank < 0x40; ++bank)
            Check(mscharged_tweak_rev1_sound_bank(bank) == bank, "Sound banks changed without revision 1 data");
        Check(mscharged_tweak_rev1_presentation_function(70) == 70
            && mscharged_tweak_rev1_ingame_texture_budget(0x900000) == 0x900000,
            "Revision 1 adapters active without its data");
        charged_configure_rev1_data(true);
        Check(mscharged_tweak_rev1_sound_bank(0x19) == 0x19 && mscharged_tweak_rev1_sound_bank(0x1A) == 0x30
            && mscharged_tweak_rev1_sound_bank(0x1C) == 0x1B && mscharged_tweak_rev1_sound_bank(0x35) == 0x34,
            "Revision 1 sound bank table");
        Check(mscharged_tweak_rev1_presentation_function(62) == 62
            && mscharged_tweak_rev1_presentation_function(63) == 64, "Revision 1 presentation natives");
        Check(mscharged_tweak_rev1_ingame_texture_budget(0x900000) == 0x966666, "Revision 1 texture budget");
        charged_configure_rev1_data(false);
        Check(mscharged_tweak_rev1_sound_bank(0x1A) == 0x1A, "Revision 1 data stayed on");

        // Sound levels (issue #59): the game's own levels until the
        // host passes others, whatever the tweak set.
        CheckOriginalSounds("Unconfigured sound volumes changed the game's levels");
        charged_configure_sound_volumes(mscharged::DefaultSoundVolumes().data(), int(mscharged::kSoundGroups.size()));
        charged_configure_tweaks(~0u);
        CheckOriginalSounds("Sound volumes at 100% changed the game's levels");
        charged_configure_tweaks(0);
        // Each group alone: only its sounds change, by its level in decibels;
        // 0 % takes even the loudest level (+6 dB) below the game's -96 dB floor.
        for (const auto& info : mscharged::kSoundGroups)
            for (int level : {0, 50})
            {
                auto volumes = mscharged::DefaultSoundVolumes();
                volumes[std::size_t(info.group)] = level;
                charged_configure_sound_volumes(volumes.data(), int(volumes.size()));
                for (const auto& sound : kSampleSounds)
                {
                    const float offset = mscharged_tweak_sound_volume(sound.bank, sound.category);
                    // The sound's voices get its level as their MIX fader, in
                    // whole tenths of a decibel, until the hook clears it.
                    mscharged_tweak_set_sound_level(sound.bank, sound.category);
                    const int fader = mscharged_tweak_sound_fader();
                    mscharged_tweak_clear_sound_level();
                    Check(mscharged_tweak_sound_fader() == 0, "A cleared sound level stays a fader");
                    if (sound.group != info.group)
                        Check(offset == 0.0f && fader == 0, "A sound followed another group's level");
                    else if (level == 0)
                        // MIX plays -90.4 dB and below as silence, whatever pan adds.
                        Check(offset + 6.0f < -96.0f && fader + 60 <= -904, "A silenced group stays audible");
                    else
                        Check(std::fabs(offset + 6.0206f) < 1e-3f && fader == -60, "A group at 50% is not 6 dB lower");
                }
                const bool movies = info.group == mscharged::SoundGroup::Movies;
                Check(mscharged_tweak_movie_volume() == (movies ? float(level) / 100.0f : 1.0f),
                    "Movie level follows another group");
            }
        // Out of range levels are clamped; missing groups keep 100 %.
        const int partial[] = {150, -5};
        charged_configure_sound_volumes(partial, 2);
        Check(mscharged_tweak_sound_volume("FE_GEN_Music", 2) == 0.0f
            && mscharged_tweak_sound_volume("CHAR_GEN_Sfx", 4) < -96.0f
            && mscharged_tweak_sound_volume("CHAR_MARIO_Sfx", 3) == 0.0f && mscharged_tweak_movie_volume() == 1.0f,
            "Sound volumes outside 0-100% or missing");
        charged_configure_sound_volumes(nullptr, 0);
        CheckOriginalSounds("Sound volumes not reset");
        CheckSilencedSound();

        // Enforced updates (the host's online check, 0 open, 1 checking, 2
        // outdated, 3 not checked): Online stays open until the host says
        // otherwise, and a lock leaves its message for one popup.
        Check(!mscharged_tweak_online_locked() && !mscharged_tweak_take_online_lock_message(),
            "Online was locked without a check");
        SetRecompLauncher(false);
        Check(OnlineLockMessage(2) ==
                u"A newer version of Recharged is out. Online play is off until you update: close the game and start "
                u"the launcher, which installs it.",
            "The outdated lock's message is wrong");
        Check(OnlineLockMessage(3) ==
                u"Recharged could not check for updates, so online play is off for now. Close the game and start the "
                u"launcher to check again.",
            "The failed check's message is wrong");
        SetRecompLauncher(true);
        Check(OnlineLockMessage(2) ==
                u"A newer version of Recharged is out. Online play is off until you update: close the game and update "
                u"it in RecompLauncher.",
            "RecompLauncher's outdated message is wrong");
        Check(OnlineLockMessage(3) ==
                u"Recharged could not check for updates, so online play is off for now. Close the game and start it "
                u"again from RecompLauncher to check again.",
            "RecompLauncher's failed check message is wrong");
        SetRecompLauncher(false);
        // A press while the check runs waits for its verdict.
        charged_configure_online_gate(1);
        std::thread verdict([] {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            charged_configure_online_gate(0);
        });
        Check(!mscharged_tweak_online_locked(), "A check that ended open kept Online closed");
        verdict.join();
        Check(!mscharged_tweak_take_online_lock_message(), "An open Online left a message");

        // The main menu's Online button (NINTENDO Wi-Fi CONNECTION) says PLAY
        // ONLINE; every other localized text stays the game's.
        const unsigned short* button = mscharged_tweak_loc_text(0x1455335CUL);
        const char16_t expected[] = u"PLAY ONLINE";
        Check(button && std::equal(expected, expected + sizeof(expected) / sizeof(expected[0]), button),
            "The Online button does not say PLAY ONLINE");
        Check(!mscharged_tweak_loc_text(0x4256773AUL) && !mscharged_tweak_loc_text(0),
            "Another localized text was replaced");
        // In the game's language, once its texts are loaded.
        nlLocalization localization{};
        g_pLocalization = &localization;
        const auto says = [](nlLocalization::nlLanguage language, std::u16string_view text) {
            g_pLocalization->m_CurrentLanguage = language;
            const unsigned short* shown = mscharged_tweak_loc_text(0x1455335CUL);
            return shown && std::equal(text.begin(), text.end(), shown) && shown[text.size()] == 0;
        };
        Check(says(nlLocalization::LangEnglish, u"PLAY ONLINE") && says(nlLocalization::LangUKEnglish, u"PLAY ONLINE")
                  && says(nlLocalization::LangGerman, u"ONLINE SPIELEN")
                  && says(nlLocalization::LangFrench, u"JOUER EN LIGNE")
                  && says(nlLocalization::LangNAFrench, u"JOUER EN LIGNE")
                  && says(nlLocalization::LangSpanish, u"JUGAR EN L\u00CDNEA")
                  && says(nlLocalization::LangNASpanish, u"JUGAR ONLINE")
                  && says(nlLocalization::LangItalian, u"GIOCA ONLINE")
                  && says(nlLocalization::LangJapanese, u"\u30AA\u30F3\u30E9\u30A4\u30F3\u30D7\u30EC\u30A4"),
            "The Online button is not in the game's language");
        g_pLocalization = nullptr;

        // Back to the original rate and to no tweaks: the original game again.
        charged_configure_frame_pacing(nullptr);
        CheckOriginalFrames("Frame rate turned off still changes the game");
        charged_configure_tweaks(0);
        CheckOriginal("Tweaks turned off still change the game");
        std::printf("Game tweak state: %u checks passed.\n", checks);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
