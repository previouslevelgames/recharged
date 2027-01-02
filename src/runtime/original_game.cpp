#include "platform/graphics_stats.h"
#include "platform/alert_sound.h"
#include "platform/app_icon.h"
#include "platform/hotkey_filter.h"
#include "platform/community.h"
#include "platform/screenshot_hotkey.h"
#include "platform/window_fit.h"
#include "runtime/original_game.h"
#include "runtime/texture_pack_loading.h"
#include "platform/graphics_backend.h"
#include "runtime/original_sh_menu_diagnostic.h"
#include <charconv>
#include <atomic>
#include <limits>

namespace mscharged {
extern std::atomic<bool> g_dkPerfMode;
#if defined(__SWITCH__)
extern std::atomic<bool> g_switchFrameLogging;
#endif
}
#include <aurora/aurora.h>
#include <aurora/hardware.h>
#include "bootstrap/antialiasing.h"
#include "bootstrap/display_shape.h"
#include "bootstrap/advanced_choices.h"
#include "bootstrap/graphics_backend.h"
#include "bootstrap/graphics_card.h"
#include "bootstrap/table_texts.h"
#include "bootstrap/texts.h"
#include "platform/name_glyphs.h"
#include "bootstrap/launch_options.h"
#include "platform/path.h"
#include "platform/disc.h"
#include "platform/disc_message_images.h"
#include "platform/game_release.h"
#include "platform/match_replay_file.h"
#include "platform/match_replay_status.h"
#include "platform/match_replay_stream.h"
#include "platform/pc_languages.h"
#include <aurora/event.h>
#include <aurora/gfx.h>
#include <aurora/gfx.hpp>
#include <aurora/input.hpp>
#include "gfx/xfb.hpp"
#include "gfx/scanout.hpp"
#include "gx/fifo.hpp"
#include <dolphin/gx/GXAurora.h>
#include <atomic>
#include <array>
#include <algorithm>
#include <tuple>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <chrono>
#include <deque>
#include <thread>
#include <aurora/video.h>
#include <aurora/dvd.h>
#include <dolphin/os.h>
#include <dolphin/vi.h>
#include "webgpu/gpu.hpp"
#include "platform/stm_device.h"
#include "platform/ios_device.h"
#include "platform/hardware_owner.h"
#include "platform/start_players.h"
#include "platform/steam_deck.h"
#include "platform/gamecube_ports.h"
#include "platform/wiimote_ids.h"
#include "platform/desktop_presented_dpd.h"
#include "platform/ai.h"
#include "platform/console.h"
#include "platform/console_build.h"
#include "platform/log_window.h"
#if defined(MSCHARGED_HAS_GRAPHICS_CARDS)
#include "platform/graphics_cards.h"
#endif
#include "platform/session_log.h"
#include "platform/launcher_reopen.h"
#include "bootstrap/watch_link.h"
#include "platform/competitive_host.h"
#include "platform/competitive_rules.h"
#include "platform/hud_snapshot.h"
#include "launcher/game_pictures.h"
#include "platform/row_picture.h"
#include "platform/game_folder_lock.h"
#include "overlay/flags.h"
#include "overlay/ranks.h"
#include "platform/wpad_sdl.h"
#include "platform/discord_presence.h"
#include "platform/game_presence.h"
#include "platform/netplay_snapshot.h"
#include "platform/http_client.h"
#include "platform/desync_dossier.h"
#include "platform/live_watch.h"
#include "platform/watch_window.h"
#include "platform/game_return.h"
#include "platform/open_here.h"
#include "runtime/live_page.h"
#include "runtime/replay_page.h"
#if defined(MSCHARGED_HAS_MATCH_REPORT)
#include "launcher/match_report.h"
#endif
#include "platform/online_reports.h"
#include "platform/online_replays.h"
#include "launcher/current_build.h"
#include "launcher/fallback_fonts.h"
#include "launcher/online_gate.h"
#include "launcher/server_message.h"
#include "platform/presence_snapshot.h"
#include "platform/menu_snapshot.h"
#include "platform/queue_match.h"
#include "platform/shader_cache.h"
#include "platform/process_exit.h"
#include "platform/native_ax_module_memory.h"
#include "platform/system.h"
#include "platform/rtc_policy.h"
#include "platform/video_device.h"
#include "platform/video_output_device.h"
#include "platform/desktop_wpad.h"
#include "platform/gamepad_labels.h"
#include "platform/gamecube_adapter.h"
#include "platform/wiimote_hid.h"
#include "platform/interrupt_controller.h"
#include "platform/filesystem_boot.h"
#include "platform/ipc_boot_buffer.h"
#include <revolution/os/OSIpc.h>
#include <revolution/ipc.h>
#include <revolution/wpad/WPAD.h>
#include "movie_hardware.h"
#include "runtime/game_window.h"
#include "runtime/host_overlay.h"
#include "runtime/parallel_jobs.h"
#include "runtime/menu_input.h"
#include "platform/match_kind.h" // also without in-game menus (Switch): the RANKED queue asks it
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
#include "runtime/draft_cards.h"
#include "runtime/host_menus.h"
#if defined(MSCHARGED_CONSOLE_MENUS)
#include "platform/console_device.h"
#include "runtime/console_profile.h"
#endif
#include "runtime/mii_heads.h"
#include "runtime/server_tournament.h"
#if defined(MSCHARGED_HAS_OWN_MUSIC)
#include "runtime/own_music_host.h"
#endif
#endif
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
#include "launcher/match_presets.h"
#include "overlay/game_overlay.h"
#include "overlay/overlay_images.h"
#include "overlay/overlay_prompt.h"
#include "overlay/queue_notice.h"
#include "platform/mii_head.h"
#include "platform/save_import.h"
#include "platform/online_panel_feed.h"
#include "platform/tournament_feed.h"
#include <aurora/imgui.h>
#endif
#include "runtime/pipeline_warmup.h"
#if defined(__SWITCH__)
#include "platform/switch/nx_init.h"
#endif
#include "mscharged/build_version.h"
#include "runtime/frame_rate.h"
#include "runtime/host_frame_pacing.h"
#include "runtime/frame_timing_log.h"
#include "runtime/in_ranked.h"
#include "runtime/netplay_report.h"
#include "runtime/queue_walk.h"
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
#include "original_game_audio_hardware.h"
#endif
#if defined(MSCHARGED_HAS_ORIGINAL_FRONTEND_RESET)
#include "original_terminal_verifier.h"
#include "platform/os_shutdown_requests.h"
#endif
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_filesystem.h>
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
#include <SDL3/SDL_misc.h> // SDL_OpenURL: the community's invite
#endif
#include "platform/native_module_loader.h"
#if defined(MSCHARGED_AUTOPILOT)
#include "platform/bank_cue.h"
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <filesystem>
#include <string>
#if defined(MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE)
#include "net/so_resolve.h"
#endif
// A console shows one picture and starts no second program: it watches matches
// inside the running game, from its main menu and back to it (serviceWatchInside).
#if defined(MSCHARGED_CONSOLE_MENUS) && defined(MSCHARGED_HAS_GAME_OVERLAY) && defined(MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE)
#define MSCHARGED_WATCHES_INSIDE 1
#endif
namespace aurora { extern AuroraConfig g_config; }
extern "C" bool __OSInitSTM();
// Whole original OSRtc software/cache owner, linked once into the host.
extern "C" void __OSInitSram();
extern "C" BOOL __OSSyncSram();
namespace {
// A display.resolution value in the player's language (RenderResolutionLabel
// keeps the English, for the log).
std::string ResolutionName(std::string_view resolution)
{
    if(resolution=="window") return mscharged::texts::T("menus.display.resolution_full");
    if(resolution=="native") return mscharged::texts::T("menus.display.resolution_native");
    return std::string(resolution);
}
// [interface] hud: the match's scoreboard, the game's own or Recharged's
// (with Recharged's menus) straight or slanted, in orange and blue or in the
// captains' colours (-captain); each named by menus.advanced.hud_styles.
constexpr std::array<std::string_view,5> kHudStyles{"classic","straight","straight-captain","slanted",
    "slanted-captain"};
// Aurora's FIFO retains every recorded command until a drain; publishing only
// hands bytes to the worker. Bound that backlog between source frames.
constexpr std::uint32_t kFifoDrainBytes=64u<<20;
// The run's competitive play, stopped when the game powers off: that path
// ends the process without unwinding, so its last calls (a set called off, a
// series reported) would never go out. They get a few seconds, never more.
std::unique_ptr<mscharged::platform::CompetitiveHost>* sCompetitive=nullptr;
// Match replays: what keeps a match still being recorded when the game powers
// off (that path ends the process without unwinding), and for a replay that
// plays, the module's speed setter and the speed its keys ask for (0 normal,
// 1 twice, 2 four times as fast).
std::function<void()>* sReplayExit=nullptr;
std::atomic<ChargedSetReplaySpeedFunction> sReplaySpeedSetter{nullptr};
std::atomic<int> sReplaySpeed{0};
// O presses while a replay plays: a watched match's players and set shown or hidden.
std::atomic<int> sPlayersToggles{0};
// M presses while a replay plays: its sound off or on again (for this window).
std::atomic<int> sSoundToggles{0};
// A match watched live (spectator mode): it plays as the stream comes, so it
// has no speed keys, nor a pause.
std::atomic<bool> sReplayLive{false};
// A watched match's buttons in its corner (runtime/watch_bar.h): those the
// mouse pressed since the last look (a bit each), whether its options page is
// open (the keyboard is the page's then), and whether the mouse's pointer
// shows (it fades with the buttons; without them it always does).
std::atomic<unsigned> sWatchBarPresses{0};
std::atomic<bool> sWatchOptionsOpen{false};
std::atomic<bool> sWatchPointer{true};
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
template<int button> void PressWatchButton() { sWatchBarPresses.fetch_or(1u<<button); }
constexpr std::array<void(*)(),mscharged::runtime::kWatchButtonCount> kWatchButtonPresses{
    PressWatchButton<mscharged::runtime::kWatchPause>,PressWatchButton<mscharged::runtime::kWatchNormal>,
    PressWatchButton<mscharged::runtime::kWatchDouble>,PressWatchButton<mscharged::runtime::kWatchQuadruple>,
    PressWatchButton<mscharged::runtime::kWatchOptions>};
static_assert(mscharged::platform::HostClickWatchLast-mscharged::platform::HostClickWatch+1
              ==mscharged::runtime::kWatchButtonCount);
#endif
// WATCH AGAIN and EXIT under a watched match's last results: whether they
// show, and what the keyboard and the mouse pressed since the last look.
enum WatchEndPress : unsigned
{
    kWatchEndLeft=1,
    kWatchEndRight=2,
    kWatchEndChoose=4, // the lit one
    kWatchEndAgain=8,
    kWatchEndExit=16
};
std::atomic<bool> sWatchEndUp{false};
// A match watched in the running game's place: Escape goes back to the game.
std::atomic<bool> sWatchInPlace{false};
std::atomic<bool> sWatchLeaves{false};
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
// A replay dropped on the game's window, or a Watch link the system hands the
// running program (macOS), for the host loop: the link or the file.
std::mutex sDroppedMutex;
std::string sDropped;
bool SDLCALL TakeDrops(void*,SDL_Event* event) {
    if(event->type!=SDL_EVENT_DROP_FILE || !event->drop.data) return true;
    if(!mscharged::IsWatchLink(event->drop.data)
       && !mscharged::replay::IsReplayFile(mscharged::PathFromUtf8(event->drop.data))) return true;
    const std::lock_guard lock(sDroppedMutex);
    sDropped=event->drop.data;
    return true;
}
#endif
std::atomic<unsigned> sWatchEndPresses{0};
// Clicks on the CANCEL of the box that shows what the player waits for (taken
// out of the game's events by the hotkey filter), for the host loop; and on
// the SHOW of the box about friends.
std::atomic<int> sStatusCancels{0};
std::atomic<int> sStatusFriends{0};
std::atomic<int> sStatusTakeIt{0}; // the box's TAKE IT: someone waits in the RANKED queue
std::atomic<int> sStatusTakeSearch{0}; // its TAKE IT for someone in the game's own RANKED search
// This program was opened as the window a live match is watched in (WATCH LIVE
// in another game of the player's), and ends to be started again for the
// match's next game.
bool sWatchWindow=false;
std::atomic<bool> sWatchWindowAgain{false};
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
// The game a match is shown in the place of, which starts again after it.
std::optional<mscharged::platform::GameReturn> gameReturn;
#endif
// What comes after the match this program shows: another one (its next game,
// or one that needs another image), else that game again. Only sEndWatch acts
// on it, as the program ends; it gives the exit code for the program that
// opened this window (0: nothing for it to do).
std::optional<std::filesystem::path> sWatchFollows;
bool sBackToGame=false;
std::function<int()> sEndWatch;

// A gamepad profile ([gamepad_profileN], a built-in one) as the game plays it.
mscharged::platform::GamepadProfile GamepadProfileOf(const mscharged::Settings::PadProfile& profile)
{
    return {mscharged::platform::ParseGamepadBindings(profile.inputs), profile.sticks, profile.follows.has_value(),
            profile.inner_deadzone, profile.outer_deadzone, profile.trigger_press, profile.octagon_stick,
            profile.gyro_pointer, profile.gyro_speed, profile.follows.value_or(mscharged::GamepadLayout::Default)};
}

// The log's line about gamepad `pad`'s profile.
std::string GamepadProfileLine(std::size_t pad, const mscharged::Settings::PadProfile& profile)
{
    return mscharged::GamepadSlotText(pad) + ": profile " + profile.name
        + (profile.octagon_stick ? ", octagonal Nunchuk stick" : "")
        + ", stick dead zones " + std::to_string(profile.inner_deadzone) + "-"
        + std::to_string(profile.outer_deadzone) + "%, trigger press point "
        + std::to_string(profile.trigger_press) + "%, pointer "
        + (profile.gyro_pointer ? "gyro (speed " + std::to_string(profile.gyro_speed) + "%)"
                                : profile.sticks == mscharged::GamepadSticks::Split ? std::string("right stick")
                                : profile.sticks == mscharged::GamepadSticks::Swapped
                                    ? std::string("left stick")
                                    : std::string("left stick, with the Nunchuk stick"));
}

// Training's options ([gameplay] training_*: saved by the TRAINING page, the
// pause menu's TRAINING OPTIONS) handed to the game module, which uses them
// from its next frame.
void ConfigureTraining(void* module,const mscharged::Settings& s)
{
    auto* configureTraining=reinterpret_cast<void(*)(int,bool,int,int)>(
        mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_training"));
    if(!configureTraining) return;
    const auto& item=mscharged::kTrainingItemKinds[std::size_t(
        std::max(mscharged::TrainingIndex(mscharged::kTrainingItems,s.training_item),0))];
    // (No Start training from the title, so no captain or stadium for it.)
    configureTraining(item.type,false,-1,-1);
    // And how many of it, and whether a single one is always giant.
    if(auto* configureItem=reinterpret_cast<void(*)(int,bool)>(
           mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_training_item")))
        configureItem(item.count,item.giant);
    if(auto* configureOpponent=reinterpret_cast<void(*)(int,int,bool,bool,int,bool)>(
           mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_training_opponent")))
        configureOpponent(-1,s.training_away_fielders,s.training_away_goalie,s.training_skip_goals,
            mscharged::TrainingIndex(mscharged::kTrainingSkills,s.training_away_skill),false);
}
// Training's buttons' texts in the game (Strikers 101's TRAINING, the pause
// menu's TRAINING OPTIONS), in the loaded language.
void ConfigureTrainingTexts(void* module,std::string_view gameId)
{
    auto* configureTrainingTexts=reinterpret_cast<void(*)(const unsigned short*,const unsigned short*)>(
        mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_training_texts"));
    if(!configureTrainingTexts) return;
    // The game draws them in its disc's font. The Japanese and Korean games
    // always play in their own language (main.cpp picks it by region) and
    // their fonts hold that language's letters, but not every Recharged
    // language's: theirs is the game's own word (both fonts have these
    // letters).
    std::u16string freePlay;
    if(gameId.substr(0,4)=="R4QJ") freePlay=u"トレーニング";
    else if(gameId.substr(0,4)=="R4QK") freePlay=u"연습";
    else freePlay=mscharged::platform::ScreenName(mscharged::texts::T("menus.training.free_play"));
    const std::u16string options=mscharged::platform::ScreenName(mscharged::texts::T("menus.training.options"));
    configureTrainingTexts(reinterpret_cast<const unsigned short*>(freePlay.c_str()),
                           reinterpret_cast<const unsigned short*>(options.c_str()));
}
// The tweaks that change only the menus, the HUD and how fast the title is
// passed: a replay keeps the viewer's (as the module does, match_replay.cpp).
constexpr unsigned kReplayViewerTweaks=mscharged::GameTweakBit(mscharged::GameTweak::SkipIntro)
    |mscharged::GameTweakBit(mscharged::GameTweak::FastMenus)|mscharged::GameTweakBit(mscharged::GameTweak::NoHud)
    |mscharged::GameTweakBit(mscharged::GameTweak::OverrideRetailMenus)
    |mscharged::GameTweakBit(mscharged::GameTweak::StatsFirst);
// The tweaks this program can carry out. Override retail menus leaves the
// game's pause menu and Options undrawn for Recharged's to take their place: a
// program without Recharged's menus (built without the launcher, the Switch's)
// keeps the game's own, else they would be invisible (issue #209).
constexpr unsigned PlayableTweaks(unsigned mask) {
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    return mask;
#else
    return mask&~mscharged::GameTweakBit(mscharged::GameTweak::OverrideRetailMenus);
#endif
}
// A replay's keys: O shows or hides the players of a match watched from the
// online server, M turns the sound off and on. A replay from a file also has
// speed keys: Ctrl+Right faster, Ctrl+Left slower, and from normal speed
// paused. Left out of the docs and the on-screen hint on purpose (owner,
// 2026-11-29): viewers who don't know them can't pause a watched match by
// accident, so no plain arrows and no D-pad; the buttons in the corner do the
// same for the mouse. A match watched live has none (owner, 2026-11-30): it
// plays the stream as well as it can, only O and M; watched again after its
// end (WATCH AGAIN) it has them. While WATCH AGAIN and EXIT show: the arrows
// light one, Enter presses it, Escape is EXIT. With WATCH OPTIONS open they
// are all the page's.
bool SDLCALL ReplaySpeedKeys(void*,SDL_Event* event) {
    const auto setter=sReplaySpeedSetter.load();
    if(!setter || sWatchOptionsOpen.load())return true;
    int step=0;
    if(event->type==SDL_EVENT_KEY_DOWN && !event->key.repeat
       && !(event->key.mod&(SDL_KMOD_ALT|SDL_KMOD_GUI|SDL_KMOD_SHIFT))) {
        const bool ctrl=(event->key.mod&SDL_KMOD_CTRL)!=0;
        if(ctrl && !sReplayLive.load() && event->key.scancode==SDL_SCANCODE_RIGHT)step=1;
        else if(ctrl && !sReplayLive.load() && event->key.scancode==SDL_SCANCODE_LEFT)step=-1;
        else if(!ctrl && event->key.scancode==SDL_SCANCODE_O)sPlayersToggles.fetch_add(1);
        else if(!ctrl && event->key.scancode==SDL_SCANCODE_M)sSoundToggles.fetch_add(1);
        else if(!ctrl && sWatchInPlace.load() && !sWatchEndUp.load() && event->key.scancode==SDL_SCANCODE_ESCAPE)
            sWatchLeaves=true;
        else if(!ctrl && sWatchEndUp.load()) {
            switch(event->key.scancode) {
            case SDL_SCANCODE_LEFT: sWatchEndPresses.fetch_or(kWatchEndLeft); break;
            case SDL_SCANCODE_RIGHT: sWatchEndPresses.fetch_or(kWatchEndRight); break;
            case SDL_SCANCODE_RETURN:
            case SDL_SCANCODE_KP_ENTER: sWatchEndPresses.fetch_or(kWatchEndChoose); break;
            case SDL_SCANCODE_ESCAPE: sWatchEndPresses.fetch_or(kWatchEndExit); break;
            default: break;
            }
        }
    }
    if(step) {
        const int speed=std::clamp(sReplaySpeed.load()+step,-1,2);
        sReplaySpeed.store(speed);
        setter(speed);
    }
    return true;
}
#if defined(MSCHARGED_AUTOPILOT)
// Test builds' autopilot (src/platform/autopilot.cpp): C, P and U held
// together hand the first player to a bot and back. Unannounced: no log line,
// only the title screen's unlock-all sound when it takes over (played here:
// the game unloads that bank for matches).
std::atomic<int(*)(int)> sSetAutopilot{nullptr};
std::atomic<bool> sAutopilotOn{false};
mscharged::platform::BankCuePlayer sAutopilotSound;
std::atomic<float> sAutopilotSoundGain{1.0f};
void SwitchAutopilot() {
    const auto set=sSetAutopilot.load();
    if(!set) return;
    const bool on=!sAutopilotOn.load();
    sAutopilotOn=on;
    set(on ? 1 : 0);
    if(on) sAutopilotSound.Play(sAutopilotSoundGain);
}
#endif
void Check(bool value, const char* reason) { if (!value) throw std::runtime_error(reason); }
// A replay or a match to watch that cannot be shown, found out before the
// game's window opens. Nothing went wrong: the launcher opens again with `notice`.
struct CannotShow : std::runtime_error {
    CannotShow(const std::string& reason, std::string text) : std::runtime_error(reason), notice(std::move(text)) {}
    std::string notice;
};
struct Snapshot : std::enable_shared_from_this<Snapshot> {
    aurora::gfx::ResolvedTargets target;
    wgpu::Buffer buffer;
    unsigned stride;std::atomic_int done;
    std::vector<unsigned char> rgb;
    static void Copy(const aurora::gfx::EncoderTaskContext& ctx,const wgpu::CommandEncoder& cmd,const void*,std::size_t,void* p) {
        auto& self=*static_cast<Snapshot*>(p);
        const wgpu::BufferDescriptor d{.usage=wgpu::BufferUsage::MapRead|wgpu::BufferUsage::CopyDst,.size=std::uint64_t(self.stride)*self.target.height};
        self.buffer=ctx.device.CreateBuffer(&d);
        const wgpu::TexelCopyTextureInfo src{.texture=self.target.colorTexture};
        const wgpu::TexelCopyBufferInfo dst{.layout={.offset=0,.bytesPerRow=self.stride,.rowsPerImage=self.target.height},.buffer=self.buffer};
        const wgpu::Extent3D extent{self.target.width,self.target.height,1};
        cmd.CopyTextureToBuffer(&src,&dst,&extent);
    }
    static void Map(const aurora::gfx::EncoderTaskCompletionContext&,const void*,std::size_t,void* p) {
        auto self=static_cast<Snapshot*>(p)->shared_from_this();
        const auto n=std::uint64_t(self->stride)*self->target.height;
        self->buffer.MapAsync(wgpu::MapMode::Read,0,n,wgpu::CallbackMode::AllowSpontaneous,[self,n](wgpu::MapAsyncStatus status,wgpu::StringView) {
            if(status!=wgpu::MapAsyncStatus::Success){self->done=-1;return;}
            auto* raw=static_cast<const unsigned char*>(self->buffer.GetConstMappedRange(0,n));
            const bool bgra=self->target.colorFormat==wgpu::TextureFormat::BGRA8Unorm;
            for(unsigned y=0;y<self->target.height;++y)for(unsigned x=0;x<self->target.width;++x) {
                auto* out=self->rgb.data()+3*(std::size_t(y)*self->target.width+x);
                const auto* in=raw+std::size_t(y)*self->stride+4*x;
                out[0]=in[bgra?2:0];out[1]=in[1];out[2]=in[bgra?0:2];
            }
            self->buffer.Unmap();self->done=1;
        });
    }
};
// Counters for the opt-in frame timing log. Aurora's render worker updates the
// statistics; aligned relaxed loads suffice for this diagnostic.
mscharged::runtime::FrameTimingCounters ReadFrameTimingCounters() {
    mscharged::runtime::FrameTimingCounters counters{};
    AuroraVIHardwareState vi{};
    if(aurora_get_video_hardware_state(&vi)) counters.retraces=vi.retrace_count;
    // Native source send presents through the VI scanout path.
    AuroraVIPresentedState presented{};
    if(aurora_get_presented_video_output_state(&presented)) counters.presents=presented.presentation_sequence;
    if(const AuroraStats* stats=aurora_get_stats()) {
        const auto load=[](const std::uint32_t& value) {
            return std::atomic_ref<std::uint32_t>(const_cast<std::uint32_t&>(value)).load(std::memory_order_relaxed);
        };
        counters.draws=load(stats->drawCallCount);
        counters.pipelines_created=load(stats->createdPipelines);
        counters.pipelines_queued=load(stats->queuedPipelines);
        counters.texture_upload_bytes=load(stats->lastTextureUploadSize);
    }
    counters.fifo_bytes=aurora::gx::fifo::get_buffer_size();
    // Where the frame time goes: the GX pipeline's phases (switched on with the
    // frame log) and the game's audio callbacks on the game thread.
    AuroraGXPhaseTimes gx{};
    aurora_get_gx_phase_times(&gx);
    using namespace mscharged::runtime;
    auto& phases=counters.phases;
    phases[kPhaseSend]=gx.ownerSendNs; phases[kPhaseUpdate]=gx.ownerUpdateNs;
    phases[kPhasePriorWait]=gx.ownerPriorWaitNs; phases[kPhaseParseWait]=gx.ownerParseWaitNs;
    phases[kPhaseDoneWait]=gx.ownerDoneWaitNs; phases[kPhaseRetraceWait]=gx.ownerRetraceWaitNs;
    phases[kPhaseAudio]=mscharged::platform::GetNativeAIObservationStatus().total_callback_duration_ns;
    phases[kPhaseFifoParse]=gx.fifoParseNs; phases[kPhaseFifoParseCpu]=gx.fifoParseCpuNs;
    phases[kPhaseFifoLatch]=gx.fifoLatchNs;
    phases[kPhaseRender]=gx.renderNs; phases[kPhaseRenderCpu]=gx.renderCpuNs;
    phases[kPhaseSubmit]=gx.submitNs; phases[kPhaseGpuWait]=gx.gpuWaitNs;
    phases[kPhaseAcquire]=gx.acquireNs; phases[kPhasePresent]=gx.presentNs;
    counters.draw_done_frames=gx.drawDoneFrames; counters.empty_draw_done_frames=gx.emptyDrawDoneFrames;
    for(std::size_t core=0;core<counters.cores.game.size();++core) {
        counters.cores.game[core]=gx.ownerCores[core];
        counters.cores.fifo[core]=gx.fifoCores[core];
        counters.cores.render[core]=gx.renderCores[core];
    }
    return counters;
}

// Read the completed resource selected by original VI. This diagnostic reads
// source copy output; it submits no game draw or diagnostic frame boundary.
void ReadSelectedXFB(const AuroraVIPresentedState& presented,
    const std::shared_ptr<const aurora::gfx::xfb::Snapshot>& copy, const std::filesystem::path& output) {
    // A diagnostic GPU readback must keep the real3ms audio/VI IRQ owner live.
    // This service runs no game task or presentation and preserves source requests.
    aurora_service_hardware_interrupts();
    Check(copy && copy->revision==presented.copy_revision &&
          copy->physical==OSCachedToPhysical(const_cast<void*>(presented.framebuffer)),
          "Selected XFB no longer matches the exact successful surface presentation");
    Check(copy && copy->gpuComplete.load(std::memory_order_acquire),
          "Selected original XFB has no completed source GX copy");
    Check(copy->width==640 && copy->height==448 && copy->stride==1280,
          "Native selected XFB copy does not preserve original source geometry");
    Check(copy->packedYuyv && copy->packedYuyv->format==wgpu::TextureFormat::RGBA8Unorm &&
          copy->packedYuyv->size.width==copy->width/2 && copy->packedYuyv->size.height==copy->height,
          "Selected XFB does not retain packed source YUYV output");
    const unsigned pitch=(copy->stride+255)&~255u;
    auto device=aurora::gfx::device();
    const wgpu::BufferDescriptor desc{.usage=wgpu::BufferUsage::MapRead|wgpu::BufferUsage::CopyDst,
        .size=std::uint64_t(pitch)*copy->height};
    const auto buffer=device.CreateBuffer(&desc); auto encoder=device.CreateCommandEncoder();
    const wgpu::TexelCopyTextureInfo source{.texture=copy->packedYuyv->texture};
    const wgpu::TexelCopyBufferInfo target{.layout={.bytesPerRow=pitch,.rowsPerImage=copy->height},.buffer=buffer};
    const wgpu::Extent3D extent{copy->width/2,copy->height,1};
    encoder.CopyTextureToBuffer(&source,&target,&extent);
    const auto command=encoder.Finish(); device.GetQueue().Submit(1,&command);
    struct Result { std::atomic_int done{0}; }; auto result=std::make_shared<Result>();
    buffer.MapAsync(wgpu::MapMode::Read,0,desc.size,wgpu::CallbackMode::AllowSpontaneous,
        [result](wgpu::MapAsyncStatus status,wgpu::StringView) {
            result->done.store(status==wgpu::MapAsyncStatus::Success?1:-1,std::memory_order_release);
        });
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!result->done.load(std::memory_order_acquire) && std::chrono::steady_clock::now()<deadline) {
        aurora_service_hardware_interrupts();
        device.Tick(); std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(result->done.load(std::memory_order_acquire)==1, "Selected source XFB GPU readback failed");
    const auto* bytes=static_cast<const unsigned char*>(buffer.GetConstMappedRange(0,desc.size));
    std::vector<unsigned char> rgb(std::size_t(copy->width)*copy->height*3);
    auto channel=[](int value) { return static_cast<unsigned char>(std::clamp(value,0,255)); };
    unsigned lit=0;
    for(unsigned y=0;y<copy->height;++y) {
        if((y&15)==0)aurora_service_hardware_interrupts();
        for(unsigned x=0;x<copy->width;++x) {
        const auto* pair=bytes+std::size_t(y)*pitch+(x/2)*4;
        const int c=int(pair[(x&1)?2:0])-16,d=int(pair[1])-128,e=int(pair[3])-128;
        auto* pixel=rgb.data()+3*(std::size_t(y)*copy->width+x);
        pixel[0]=channel((298*c+409*e+128)>>8);
        pixel[1]=channel((298*c-100*d-208*e+128)>>8);
        pixel[2]=channel((298*c+516*d+128)>>8);
        if(pixel[0]||pixel[1]||pixel[2])++lit;
        }
    }
    aurora_service_hardware_interrupts();
    // Original fades and transitions can legitimately present an all-black frame.
    buffer.Unmap();
#if defined(_WIN32)
    auto* file=_wfopen(output.c_str(),L"wb");
#else
    auto* file=std::fopen(output.c_str(),"wb");
#endif
    Check(file,"Cannot create selected XFB snapshot");
    std::fprintf(file,"P6\n%u %u\n255\n",copy->width,copy->height);
    std::size_t written=0;
    while(written<rgb.size()) {
        aurora_service_hardware_interrupts();
        const auto count=std::min<std::size_t>(65536,rgb.size()-written);
        const auto n=std::fwrite(rgb.data()+written,1,count,file);
        written+=n;
        if(n!=count)break;
    }
    const auto closed=std::fclose(file);
    aurora_service_hardware_interrupts();
    Check(written==rgb.size() && !closed,"Selected XFB snapshot write failed");
    mscharged::platform::Trace("Actual source-selected XFB %ux%u revision%llu, nonblack pixels%u; saved %s.\n",
        copy->width,copy->height,static_cast<unsigned long long>(copy->revision),lit,mscharged::PathUtf8(output).c_str());
}
void EndWithSnapshot(const std::filesystem::path& output) {
    auto s=std::make_shared<Snapshot>();
    Check(aurora::gfx::resolve_pass({},s->target),"Cannot resolve the actual original EFB");
    Check(s->target.colorFormat==wgpu::TextureFormat::BGRA8Unorm || s->target.colorFormat==wgpu::TextureFormat::RGBA8Unorm,"Unsupported snapshot color format");
    s->stride=(s->target.width*4+255)&~255u;
    s->rgb.resize(std::size_t(s->target.width)*s->target.height*3);
    const aurora::gfx::EncoderTaskDescriptor d{"Original main diagnostic snapshot",Snapshot::Copy,s.get(),Snapshot::Map};
    const auto task=aurora::gfx::register_encoder_task_type(d);
    const bool queued=aurora::gfx::push_encoder_task(task,nullptr,0);
    aurora_end_frame();aurora::gfx::synchronize();aurora::gfx::unregister_encoder_task_type(task);
    Check(queued,"Actual EFB snapshot task rejected");
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!s->done && std::chrono::steady_clock::now()<end){aurora::gfx::device().Tick();std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    Check(s->done==1,"Original main GPU readback did not complete");
#if defined(_WIN32)
    auto* f=_wfopen(output.c_str(),L"wb");
#else
    auto* f=std::fopen(output.c_str(),"wb");
#endif
    Check(f,"Cannot create the EFB snapshot");
    std::fprintf(f,"P6\n%u %u\n255\n",s->target.width,s->target.height);
    const auto written=std::fwrite(s->rgb.data(),1,s->rgb.size(),f);const auto closed=std::fclose(f);
    Check(written==s->rgb.size() && !closed,"EFB snapshot write failed");
    unsigned lit=0;for(std::size_t i=0;i<s->rgb.size();i+=3)if(s->rgb[i]||s->rgb[i+1]||s->rgb[i+2])++lit;
    Check(lit != 0, "Original actual EFB is entirely black; visibility remains unqualified");
    mscharged::platform::Trace("Actual EFB %ux%u, nonblack pixels%u; saved %s.\n",s->target.width,s->target.height,lit,mscharged::PathUtf8(output).c_str());
}
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
// RECHARGED_CAPTURE_ONLINE's sample (development: the online pages without a
// server): a player with a set, friends and players online, presets, boards;
// `rematch`: the set ended (QUICK PLAY's REMATCH and its page), `request`: a
// challenge waits for its answer (on QUICK PLAY, and in the corner's box).
void SampleOnline(mscharged::overlay::GameOverlayModel& model,const std::string& variant)
{
    namespace ov=mscharged::overlay;
    auto& online=model.online;
    online=ov::OnlinePanelModel{};
    online.me.name="Yannick";
    online.me.detail="@yannick";
    online.me.initials="Y";
    online.me.tint_seed=11;
    online.me.country="CH";
    online.me.available=true;
    online.me.can_set_available=true;
    auto row=[](const char* name,const char* country,ov::Presence presence,const char* status,ov::Tone tone,
                bool isFriend,std::int64_t id) {
        ov::OnlinePanelRow r;
        r.player_id=id;
        r.key="p"+std::to_string(id);
        r.name=name;
        r.initials=std::string(1,name[0]);
        r.tint_seed=id*7;
        r.presence=presence;
        r.state=r.status=status;
        r.tone=tone;
        r.country=country;
        r.is_friend=isFriend;
        r.can_befriend=true;
        r.can_challenge=presence==ov::Presence::Free;
        if(!r.can_challenge) r.blocked="In a set: challenge them once it is over.";
        return r;
    };
    online.set.stage=ov::OnlinePanelSet::Stage::Playing;
    online.set.opponent=row("Mario","IT",ov::Presence::Busy,"In your set",ov::Tone::Busy,true,1);
    online.set.title="Your set against Mario";
    online.set.status="Game 2 of 3: choosing teams";
    online.set.tone=ov::Tone::Busy;
    online.set.rules="Competitive: 3 minutes, best of 3, random stadium";
    online.set.games=3;
    online.set.won=1;
    online.set.lost=0;
    online.set.can_cancel=true;
    online.set.cancel_label="Cancel set";
    if(variant=="rematch") {
        // Won 2-1, the rematch Yannick's turn.
        online.set=ov::OnlinePanelSet{};
        online.set.stage=ov::OnlinePanelSet::Stage::Ended;
        auto& rematch=online.rematch;
        rematch.shown=true;
        rematch.match=7;
        rematch.opponent=row("Mario","IT",ov::Presence::Free,"Main Menu",ov::Tone::Good,true,1);
        rematch.title="You won the set";
        rematch.status="Against Mario";
        rematch.rules="Competitive: 3 minutes, best of 3, random stadium";
        rematch.tone=ov::Tone::Good;
        rematch.won=2;
        rematch.lost=1;
        rematch.games=3;
        rematch.you_pick=true;
        rematch.stadium="random";
        rematch.viewable_about=mscharged::texts::T("menus.watchable.ask_about",{{"name","Mario"}});
    } else if(variant=="request") {
        online.set=ov::OnlinePanelSet{};
        online.set.stage=ov::OnlinePanelSet::Stage::Waiting;
        online.set.opponent=row("Luigi","DE",ov::Presence::Free,"Main Menu",ov::Tone::Good,true,2);
        online.set.title="Your challenge to Luigi";
        online.set.status="Waiting for Luigi to accept";
        online.set.tone=ov::Tone::Busy;
        online.set.can_cancel=true;
        online.set.cancel_label="Withdraw";
        auto& request=online.request;
        request.waiting=true;
        request.kicker="CHALLENGE SENT";
        request.status="Waiting for Luigi's answer \u00b7 42 s";
        request.opponent=online.set.opponent;
    }
    ov::OnlinePanelSection friends;
    friends.id=ov::OnlinePanelSection::Id::Online;
    friends.aside="2 friends offline";
    friends.rows={row("Luigi","DE",ov::Presence::Free,"Main Menu",ov::Tone::Good,true,2),
                  row("Peach","FR",ov::Presence::Busy,"In a Ranked Match",ov::Tone::Ranked,true,3)};
    friends.rows[0].detail="@luigi";
    // FRIEND LIST: a friend request waiting for Yannick's answer, the friends
    // with one he sent (greyed), strangers among the last opponents, a
    // blocked player; RECHARGED_CAPTURE_ONLINE=party a party with Luigi and
    // Peach's invite to hers, =challenged Luigi's challenge to answer.
    ov::OnlinePanelSection requests;
    requests.id=ov::OnlinePanelSection::Id::Requests;
    requests.rows={row("Toad","NL",ov::Presence::Free,"Wants to be your friend",ov::Tone::Good,false,7)};
    ov::OnlinePanelSection all;
    all.id=ov::OnlinePanelSection::Id::Friends;
    all.rows={friends.rows[0],friends.rows[1],
              row("Rosalina","GB",ov::Presence::Offline,"Offline",ov::Tone::Away,true,8),
              row("Yoshi","BR",ov::Presence::Offline,"Friend request sent",ov::Tone::Away,false,9)};
    all.rows[2].blocked="Offline";
    all.rows[3].blocked="Friends only";
    ov::OnlinePanelSection recent;
    recent.id=ov::OnlinePanelSection::Id::Recent;
    recent.rows={row("Waluigi","US",ov::Presence::Free,"In the game",ov::Tone::Good,false,4),
                 row("Daisy","SE",ov::Presence::Free,"Main Menu",ov::Tone::Good,false,5),
                 row("Bowser","JP",ov::Presence::Offline,"Offline",ov::Tone::Away,false,6)};
    recent.rows[1].version="EU";
    recent.rows[2].blocked="Offline";
    for(auto& r:requests.rows) r.request=ov::OnlinePanelRow::Request::Received;
    all.rows[3].request=ov::OnlinePanelRow::Request::Sent;
    for(auto* r:{&requests.rows[0],&all.rows[3],&recent.rows[0],&recent.rows[1],&recent.rows[2]}) {
        r->stranger=true;
        r->can_challenge=false;
        if(r->blocked.empty()) r->blocked="Friends only";
    }
    ov::OnlinePanelSection blocked;
    blocked.id=ov::OnlinePanelSection::Id::Blocked;
    blocked.rows={row("Wario","IT",ov::Presence::Offline,"Blocked",ov::Tone::Away,false,10)};
    blocked.rows[0].is_blocked=true;
    blocked.rows[0].can_befriend=false;
    online.sections={friends,requests,all,recent,blocked};
    for(auto& section:online.sections)
        for(auto& r:section.rows) r.can_block=!r.is_blocked;
    online.friend_requests=1;
    if(variant=="party" || variant=="challenged") online.set=ov::OnlinePanelSet{};
    if(variant=="party") {
        auto& party=online.party;
        party.known=true;
        ov::OnlinePanelParty::Member you,luigi;
        you.you=you.leader=true;
        you.row.key="me";
        you.row.name=online.me.name;
        you.row.initials=online.me.initials;
        you.row.tint_seed=online.me.tint_seed;
        luigi.row=friends.rows[0];
        luigi.row.party_member=luigi.row.in_party=true;
        party.members={you,luigi};
        party.two_vs_two=true;
        party.invites={friends.rows[1]};
        party.invites[0].party_invites_you=true;
    } else if(variant=="challenged") {
        auto& set=online.set;
        set.stage=ov::OnlinePanelSet::Stage::Challenged;
        set.opponent=friends.rows[0];
        set.title="Luigi challenges you";
        set.status="Accept to start the set";
        set.rules="Competitive: 3 minutes, best of 3, random stadium";
        set.can_accept=set.can_decline=true;
        set.watch=mscharged::texts::T("menus.watchable.asks",{{"name","Luigi"}});
        set.viewable_about=mscharged::texts::T("menus.watchable.answer_about");
    }
    online.available_count=3;
    ov::OnlinePanelPreset competitive;
    competitive.name="Competitive";
    competitive.rule_set=1;
    competitive.rules.limit="time";
    competitive.rules.time=180;
    competitive.rules.goals=5;
    competitive.rules.games=3;
    competitive.rules.stadium="random";
    competitive.rules.tweaks={"no_mega_strikes"};
    ov::OnlinePanelPreset quick=competitive;
    quick.name="Quick game";
    quick.rules.games=1;
    quick.rule_set=2;
    online.presets={competitive,quick};
    online.can_search=true;
    auto& ranked=model.ranked;
    ranked.can_play=true;
    ranked.blocked.clear();
    ranked.signed_out=ranked.missing=ranked.loading=false;
    mscharged::platform::Leaderboard boards;
    auto entry=[](int rank,const char* player,const char* mii,int wins,int losses,int points,bool you) {
        mscharged::platform::LeaderboardEntry e;
        e.rank=rank;
        e.player=player;
        e.mii=mii;
        e.wins=wins;
        e.losses=losses;
        e.points=points;
        e.you=you;
        return e;
    };
    boards.season.first_day="2026-11-01";
    boards.season.last_day="2026-11-30";
    boards.season.players=184;
    boards.season.top={entry(1,"Luigi","Luigi",42,7,1830,false),entry(2,"","Toadsworth",38,11,1712,false),
                       entry(3,"Waluigi","Wah",31,12,1650,false),entry(4,"Daisy","Daisy",25,14,1544,false),
                       entry(5,"","Kamek",22,17,1490,false)};
    boards.season.you=entry(17,"Yannick","Yannick",9,8,1204,true);
    boards.daily=boards.season;
    boards.daily.first_day=boards.daily.last_day="2026-11-09";
    boards.daily.players=23;
    ranked.boards=boards;
}
#endif
}
int mscharged::RunOriginalGame(int argc, char** argv,
    const ResolvedLaunch* suppliedLaunch, bool interactive, OriginalMainScene scene, const char* title) {
    // Keep the cache lease through every shutdown/error path, including paths
    // that terminate with live native owners instead of unwinding them.
    std::optional<mscharged::platform::ShaderCacheUse> shaderCacheUse;
    try {
#if defined(MSCHARGED_CONSOLE_MENUS)
        mscharged::texts::Prefer("switch"); // before any of them is used
#endif
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        if((sWatchWindow=mscharged::platform::OpenedAsWatchWindow())) mscharged::platform::StartWatchControls();
#endif
        const bool optionsScene = scene == OriginalMainScene::FrontendOptions;
#if defined(MSCHARGED_HAS_ORIGINAL_FRONTEND_BOOT_SCRIPT)
        const bool sourceBoot = true;
#else
        const bool sourceBoot = false;
#endif
#if defined(MSCHARGED_HAS_ORIGINAL_FRONTEND_BOOT_TO_FE)
        const bool priorBoot = true;
#else
        const bool priorBoot = false;
#endif
        Check(!sourceBoot || !optionsScene,
              "Authored Boot script builds do not yet advance to Options; use FRONTEND_BOOT_SCRIPT=OFF for that diagnostic");
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
        const bool sourceAudio = true;
#else
        const bool sourceAudio = false;
#endif
        bool nativeSend=true, resizeCheck=false, nonInteractive=false;
        mscharged::LaunchOptions launchOptions;
        unsigned windowWidth=800, windowHeight=600;
        // Internal resolution: the source EFB is efbScale x 640 x 448 (0: window).
        float efbScale=1.0f;
        std::filesystem::path disc;
        for (int i=1;!suppliedLaunch && i<argc;++i) {
            const std::string argument=argv[i];
            if (mscharged::ParseLaunchOption(argc,argv,i,launchOptions)) {
                if(argument=="--window" || argument=="--fullscreen") interactive=true;
                continue;
            }
            if(argument=="--native-send")nativeSend=true;
            else if(argument=="--resize-check")resizeCheck=true;
            else if(argument=="--diagnostic-frame")nativeSend=false;
            else if(argument=="--non-interactive")nonInteractive=true;
            else throw std::runtime_error("Unknown or incomplete argument; use --help");
        }
        // The diagnostic run: it ends once its frame is captured, or fails at its timeout.
        if(nonInteractive) interactive=false;
        const char* basePath=SDL_GetBasePath();
        Check(basePath && *basePath,"Cannot locate the executable directory");
        const auto executableDirectory=mscharged::PathFromUtf8(basePath);
        auto launch=suppliedLaunch ? *suppliedLaunch :
            mscharged::LoadLaunch(launchOptions,executableDirectory);
        // Started again by the one before it (it may still be closing, on Windows).
        [[maybe_unused]] const bool reopened=mscharged::platform::Reopened();
        // A match watched in the place of the game it was opened from, which
        // starts again after it (platform/game_return.h).
        bool gameTurns=false; // this run is one of the two
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        std::string returnNotice; // why the match the game made room for was not shown
        if(auto back=mscharged::platform::TakeGameReturn(); back && (!launch.replay_path.empty() || !suppliedLaunch)) {
            gameTurns=true;
            // The launcher the game knew opens again when this run closes, as after the game.
            if(!back->launcher.empty()) mscharged::platform::ArmLauncherReopen(back->launcher,back->reopen);
            if(!launch.replay_path.empty()) gameReturn=std::move(back);
            else {
                launch.update_verified=back->update_verified;
                launch.competitive_mii=back->competitive_mii;
                launch.discord_friends=std::move(back->discord_friends);
                returnNotice=std::move(back->notice);
            }
        }
        // A game the server kept, which the launcher opened in this window.
        if(const auto kept=mscharged::platform::ReadKeptGame(
               mscharged::platform::TakeEnvironment(mscharged::platform::kKeptGameVariable));
           kept && !launch.replay_path.empty() && !launch.replay_match) {
            launch.replay_match=kept->match;
            launch.replay_game=kept->game;
            launch.replay_ticket=kept->ticket;
            launch.replay_next_link=kept->next_link;
        }
        const bool watchBeside=!mscharged::platform::TakeEnvironment(mscharged::platform::kWatchBesideVariable).empty()
            && !launch.replay_path.empty();
#else
        constexpr bool watchBeside=false;
#endif
        mscharged::ApplyGameModeDisplay(launch,mscharged::UnderGamescope());
        disc=launch.disc_path;
        windowWidth=launch.settings.width;windowHeight=launch.settings.height;
        const auto& aspect = launch.settings.aspect;
        Check(aspect=="auto" || aspect=="4:3" || aspect=="16:9" || aspect=="stretch",
              "The game supports 4:3 or 16:9; select --aspect 4:3, 16:9 or stretch");
        // Stage a Wii system preference. Original main queries SC and selects
        // its projection and authored scene; resizing only scales that image.
        // auto and stretch take the shape closer to the screen's, known once
        // the window is on its display (below). The picture fills the window
        // (fill) stretched, or with display.wider_view and the 16:9 layout by
        // showing more of the stadium while a match's stadium is drawn (the
        // menus keep the game's own 16:9 picture); the stretch hotkey switches
        // either (issue #91).
        bool widescreen=aspect!="4:3";
        unsigned aspectWidth=widescreen?16u:4u, aspectHeight=widescreen?9u:3u;
        bool stretch=aspect=="stretch", widerView=false, widerOn=false, fill=stretch;
        // Wider view: the module entries, the shape it draws and the last frame
        // the match's stadium was drawn (frames counts the loop's frames).
        void (*setViewShape)(float)=nullptr;
        bool (*takeMatchView)()=nullptr;
        float viewShape=1.0f;
        unsigned matchViewFrame=0;
        // advanced.verbose_console: development traces and the game's debug output.
        mscharged::platform::SetVerboseConsole(launch.settings.verbose_console);
        // advanced.log_window: the separate log window, when the launcher has not opened it.
        mscharged::platform::SetLogWindow(launch.settings.log_window);
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
        so_set_server_override(launch.settings.online_server.c_str());
#endif
        // [online] rollback and rollback_test: the game module's rollback reads
        // its switches from the environment when it loads
        // (src/platform/rollback_engine.cpp); one already set there wins.
        if ((launch.settings.rollback || launch.settings.rollback_test)
            && !std::getenv("RECHARGED_ROLLBACK") && !std::getenv("RECHARGED_ROLLBACK_TEST")) {
            const char* name=launch.settings.rollback_test ? "RECHARGED_ROLLBACK_TEST" : "RECHARGED_ROLLBACK";
            const std::string log=launch.settings.rollback_log.empty() ? "1" : launch.settings.rollback_log;
#if defined(_WIN32)
            _putenv_s(name,log.c_str());
#else
            setenv(name,log.c_str(),1);
#endif
        }
        std::printf("%s\n",mscharged::DescribeLaunch(launch).c_str());
        Check(!disc.empty() && std::filesystem::is_regular_file(launch.disc_path),"Supply your own game ISO/RVZ/WBFS with --disc FILE or [game] disc in the INI");
        // Validate native preferences before acquiring any hardware/module owner.
        // The disc decides the release and so the languages a Wii could select;
        // the original game still owns its region and localization branches
        // after reading the supplied SC language.
        const auto discProfile = mscharged::InspectDisc(launch.disc_path);
        const auto* release = mscharged::FindRelease(discProfile);
        const auto unplayable = mscharged::UnplayableReason(discProfile, release);
        Check(unplayable.empty(), unplayable.c_str());
#if defined(MSCHARGED_CONSOLE_MENUS)
        // The player's own Mii, before the game's save is opened: no launcher
        // gives it to the game here.
        if(launch.replay_path.empty())
            mscharged::runtime::PrepareConsoleProfile(launch,*release,executableDirectory,
#if defined(__SWITCH__)
                mscharged::platform::ConsoleUserName(),
#else
                "Console player",
#endif
                [](const std::string& text) { mscharged::platform::SessionLogLine(text); });
#endif
        const auto languageChoice = mscharged::ChooseLanguage(*release, launch.settings.language,
                                                              mscharged::platform::PcLanguages());
        const auto systemLanguage = languageChoice.language->sc_language;
        const auto releaseNote = mscharged::ReleaseNote(*release);
        // A replay (--replay): it plays on the release it was recorded on,
        // either European revision on the other, and a network match's on any
        // release whose game runs the rules it played by (ReplayPlaysOn).
        std::vector<std::uint8_t> replayStream;
        mscharged::replay::Setup replaySetup;
        mscharged::platform::WatchTicket watchTicket;
        // The disc ID of the game image a refused match or replay needs, if known.
        std::string neededImage;
        // Ends the start, and tells the player why in the launcher.
        const auto cannotShow=[&](const std::string& what,const std::string& why) {
            using mscharged::texts::T;
            throw CannotShow(what+why,neededImage.empty()
                ? (watchTicket.match || watchTicket.set ? std::string(T("launcher.replay.not_shown"))+": "+why : T("launcher.replay.unreadable",{{"error",why}}))
                : T("launcher.replay.no_image",{{"release",mscharged::DiscRegionName(neededImage)},{"id",neededImage}}));
        };
        // A watched network match plays by the rules its machines played by:
        // ones this game simulates (RANKED's, the European revision 2's, run
        // in every release). A stream without them (older builds) plays on
        // the release that sent it.
        [[maybe_unused]] const auto watchable=[&](const mscharged::replay::Setup& setup,bool sameRelease,std::string& why) {
            const std::uint32_t rules=setup.online ? setup.sim_profile : 0;
            if(rules==0 ? sameRelease : (mscharged::SimProfiles(release->code) & rules)!=0) return true;
            const auto* owner=mscharged::ReleaseOfRules(rules);
            neededImage=owner ? owner->game_id : rules==0 ? watchTicket.release+"01" : std::string();
            why="it plays by the rules of "+(owner ? mscharged::ReleaseLabel(*owner)+" ("+owner->game_id+")"
                                                   : std::string("another release"))
                +", so it needs that game image";
            return false;
        };
        // A watch ticket (a replay file of version 2 from the WFC server's
        // dashboard): the match plays live from the server's stream.
        std::unique_ptr<mscharged::platform::LiveWatch> liveWatch;
        std::vector<std::uint8_t> replayBytes;
        std::string replayError;
        // The match a ticket names and the game watched of it (live, or a game
        // the server kept, from the launcher): the server tells its players
        // and its set so far, shown over it.
        std::optional<mscharged::replay::WatchTicket> playersTicket;
        int playersGame=0;
        // A tournament set's game where the set's away player has the home
        // side: the set's places show the other way round.
        bool playersTurned=false;
        // The game watched first is one of a tournament set's recording (the
        // set is over: its games come whole, from their kept replays).
        bool playersRecorded=false;
        // A match or tournament set watched before its first game: the game
        // waits at its title (charged_await_live_replay) for it.
        bool awaitingFirstGame=false;
        const bool watching=!launch.replay_path.empty()
            && mscharged::replay::ReadReplayFile(launch.replay_path,replayBytes,replayError)
            && mscharged::platform::ReadWatchTicket(replayBytes,watchTicket,replayError);
        if(watching && !replayError.empty()) cannotShow("This watch ticket cannot be used: ",replayError);
        if(watching) {
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            if(launch.settings.online_server.empty())
                cannotShow("","Watching a match needs the online server that made the ticket: set it in the launcher's Online page.");
            const bool ticketRelease=watchTicket.release==std::string(release->game_id,4);
            liveWatch=std::make_unique<mscharged::platform::LiveWatch>(launch.settings.online_server,watchTicket,
                [](const std::string& text) {
                    mscharged::platform::SessionLogLine(text);
                    std::fprintf(stderr,"%s\n",text.c_str());
                });
            int game=0;
            std::string error;
            if(watchTicket.set) {
                // A tournament set: its game being played comes at once; else
                // the game waits at its title for the set's next one.
                std::fprintf(stderr,"Watching: tournament set %lld from %s\n",
                             static_cast<long long>(watchTicket.set),launch.settings.online_server.c_str());
                if(liveWatch->WaitForGame(std::chrono::seconds(4),game,replayStream,error,&playersTurned,
                                          &playersRecorded)) {
                    if(!mscharged::replay::ReadSetup(replayStream.data(),replayStream.size(),replaySetup,error)
                       || !watchable(replaySetup,ticketRelease,error))
                        cannotShow("Cannot watch this set: ",error);
                } else {
                    if(liveWatch->Failed()) cannotShow("Cannot watch this set: ",error);
                    replayStream.clear();
                    awaitingFirstGame=true;
                    game=0;
                    std::fprintf(stderr,"Watching: no game of the set is being played: waiting for the next\n");
                }
            } else {
                // A match: its game being played comes at once; one whose
                // players still draft begins later, and the game waits for
                // it at its title.
                std::fprintf(stderr,"Watching: match %lld from %s, waiting for its game\n",
                             static_cast<long long>(watchTicket.match),launch.settings.online_server.c_str());
                if(liveWatch->WaitForGame(std::chrono::seconds(4),game,replayStream,error)) {
                    if(!mscharged::replay::ReadSetup(replayStream.data(),replayStream.size(),replaySetup,error)
                       || !watchable(replaySetup,ticketRelease,error))
                        cannotShow("Cannot watch this match: ",error);
                } else {
                    if(liveWatch->Failed() || liveWatch->Over()) cannotShow("Cannot watch this match: ",error);
                    replayStream.clear();
                    awaitingFirstGame=true;
                    game=0;
                    std::fprintf(stderr,"Watching: no game of the match is being played yet: waiting for it\n");
                }
            }
            playersTicket=watchTicket;
            playersGame=game;
#else
            cannotShow("","Watching a match is not in this build.");
#endif
        } else if(!launch.replay_path.empty()) {
            std::vector<std::uint8_t> bytes;
            std::string error;
            mscharged::replay::FileInfo info;
            const bool read=mscharged::replay::ReadReplayFile(launch.replay_path,bytes,error)
                && mscharged::replay::DecodeFile(bytes.data(),bytes.size(),info,replayStream,error)
                && mscharged::replay::ReadSetup(replayStream.data(),replayStream.size(),replaySetup,error);
            if(!read) cannotShow("This replay cannot be played: ",error);
            // Its own revision, one that runs the same game code (either
            // European revision), or a network match's rules this game runs.
            if(info.revision<0 || info.revision>255
               || !mscharged::ReplayPlaysOn(info.game_id,std::uint8_t(info.revision),
                                            replaySetup.online ? replaySetup.sim_profile : 0u,discProfile)) {
                neededImage=info.game_id;
                cannotShow("","This replay was recorded with "+info.game_id+" (revision "+std::to_string(info.revision)
                           +"). Start it with that game image; this one is "+release->game_id+" (revision "
                           +std::to_string(release->revision)+").");
            }
            if(launch.replay_match>0 && launch.replay_game>0) {
                mscharged::replay::WatchTicket kept;
                kept.match=launch.replay_match;
                kept.game=launch.replay_game;
                kept.ticket=launch.replay_ticket;
                kept.release=std::string(release->game_id,4);
                playersTicket=kept;
                playersGame=kept.game;
            }
            std::string line="Replay: "+mscharged::PathUtf8(launch.replay_path)+", "
                +mscharged::replay::MatchLength(replaySetup.steps)+", recorded by "+info.build;
            if(info.game_id!=release->game_id || info.revision!=release->revision)
                line+=" on "+(info.game_id!=release->game_id ? info.game_id+" " : std::string())+"revision "
                    +std::to_string(info.revision);
            if(info.build!=mscharged::build::version)line+=" (another build: the match may play differently)";
            std::fprintf(stderr,"%s\n",line.c_str()); // the console and the log
        }
        // A replay plays (a file, or a Watch link's live match): this program
        // only shows a match played elsewhere, from its inputs. Nothing the
        // viewer does reaches it (the game sees its players stand still), the
        // system cursor shows, and nothing talks to a server but the stream:
        // no competitive play, reports, online pages, menus or Discord status.
#if defined(MSCHARGED_WATCHES_INSIDE)
        // (Also while the running game watches one: watchingHere.)
        bool spectating=!replayStream.empty() || awaitingFirstGame;
        bool watchingHere=false;
#else
        const bool spectating=!replayStream.empty() || awaitingFirstGame;
        [[maybe_unused]] constexpr bool watchingHere=false;
#endif
        // The other game's own closing opens the launcher again, not this window's.
        if(sWatchWindow) mscharged::platform::SetLauncherReopen(false);
        mscharged::platform::SessionLogLine("Game: " + std::string(release->title) + ", "
            + mscharged::ReleaseLabel(*release) + " (" + release->game_id + ")"
            + (releaseNote.empty() ? "" : ". " + releaseNote));
        // Sets pair only players of one version: the server hears which.
        mscharged::platform::ProfileService::SetPlayedGame(std::string(release->game_id,4));
        const std::string languageLabel = languageChoice.automatic
            ? "Automatic (" + std::string(languageChoice.language->label) + ")" : languageChoice.language->label;
        mscharged::platform::SessionLogLine(languageChoice.unavailable
            ? "Language: " + launch.settings.language + " is not in this release; " + languageLabel
            : "Language: " + languageLabel);
        Check(!resizeCheck || !launch.settings.fullscreen,"--resize-check requires a windowed launch; add --window");
        Check(!priorBoot || !resizeCheck,
              "The prior Boot stage retains original effects/NPC owners; resize teardown is not qualified");
        // One game module per game version; both European revisions run the EU one.
        const char* moduleFilename=MSCHARGED_ORIGINAL_FRONTEND_MODULE_US_FILENAME;
        switch(release->code) {
        case mscharged::GameCode::Europe: moduleFilename=MSCHARGED_ORIGINAL_FRONTEND_MODULE_EU_FILENAME; break;
        case mscharged::GameCode::Japan: moduleFilename=MSCHARGED_ORIGINAL_FRONTEND_MODULE_JP_FILENAME; break;
        case mscharged::GameCode::Korea: moduleFilename=MSCHARGED_ORIGINAL_FRONTEND_MODULE_KR_FILENAME; break;
        case mscharged::GameCode::Usa: break;
        }
        const auto modulePath=executableDirectory/moduleFilename;
        Check(mscharged::platform::NativeModuleAvailable(modulePath),"Original-main source module is missing beside the executable");
        // Real host window/device/FIFO owner exists before any original module
        // constructors. Original main still owns its GXInit/glStartup decisions.
        if(mscharged::MoveOldDataFolder(executableDirectory))
            mscharged::platform::SessionLogLine("Data: moved original-main-credits-data to data");
        const auto dataDirectory = std::filesystem::absolute(mscharged::DataFolder(executableDirectory));
        mscharged::platform::SessionLogLine("Data: "+mscharged::PathUtf8(dataDirectory));
        std::filesystem::create_directories(dataDirectory);
        // Two games of one folder would share its save, and both would take
        // the player's competitive sets. A game that only plays a match back
        // (a Watch link, a replay) watches beside it instead: from a copy of
        // the save, with the keyboard alone (the Wii Remotes and gamepads stay
        // the other game's), without competitive play, online pages, Discord
        // status or window memory.
        const auto titleSaveFolder=mscharged::TitleSaveFolder(
            mscharged::ResolveSaveFolder(launch.settings, launch.config.path, executableDirectory),
            mscharged::ReadDiscTitleId(launch.disc_path));
        std::filesystem::path watcherFolder;
        // (A window the launcher opened leaves the folder to the game Play starts.)
        bool folderTaken=!watchBeside && mscharged::platform::LockGameFolder(dataDirectory);
        for(int wait=0;!folderTaken && gameTurns && reopened && wait<80;++wait) {
            // The game before this one closes.
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            folderTaken=mscharged::platform::LockGameFolder(dataDirectory);
        }
        if(folderTaken)
            mscharged::platform::RemoveEndedWatchers(dataDirectory);
        else {
            Check(!launch.replay_path.empty(),
                "Recharged already runs a game from this folder. Close it first, or switch to its window.");
            watcherFolder=mscharged::platform::PrepareWatcherFolder(dataDirectory,titleSaveFolder);
            mscharged::platform::SessionLogLine(std::string(watchBeside ? "Watching in a window of its own"
                    : "Watching beside the game that runs from this folder")+": from "
                +mscharged::PathUtf8(watcherFolder)+", with a copy of its save; keyboard only, without competitive "
                "play, online pages, Discord status or window memory");
        }
        const bool watcher=!watcherFolder.empty();
        // Aurora reads its paths as UTF-8; string() would give Windows' ANSI code page (#97).
        const auto dataPath = mscharged::PathUtf8(dataDirectory);
        AuroraConfig config{};
        // Window title: the port's name and build, then the diagnostic scene.
        const std::string appTitle=title ? title : "Recharged";
        const std::string windowTitle=optionsScene ? appTitle+" | Options diagnostic" : appTitle;
        config.appName=windowTitle.c_str();
        config.userPath=config.cachePath=dataPath.c_str();
        const auto graphicsResourcesPath=mscharged::PathUtf8(executableDirectory/"assets"/"graphics");
        config.resourcesPath=graphicsResourcesPath.c_str();
        // display.backend: only auto names a second API for Aurora to try.
        const auto* graphics=&mscharged::ResolveGraphicsBackend(launch.settings.backend);
        const auto* graphicsFallback=mscharged::GraphicsBackendFallback(launch.settings.backend);
        config.desiredBackend=mscharged::platform::AuroraGraphicsBackend(graphics->backend);
        if(graphicsFallback)
            config.fallbackBackend=mscharged::platform::AuroraGraphicsBackend(graphicsFallback->backend);
        // display.gpu: a chosen card; Aurora keeps the fastest when the API does not offer it.
        if(const auto card=mscharged::ParseGraphicsCard(launch.settings.gpu)) {
            config.adapterVendorId=card->vendor;
            config.adapterDeviceId=card->device;
        }
        config.windowWidth=windowWidth;config.windowHeight=windowHeight;
        config.windowPosX=config.windowPosY=-1;
        config.mem1Size=MEM1_DEFAULT_SIZE;
        config.mem2Size=64u*1024u*1024u;
        // Host presentation/diagnostic preferences; none reaches game code.
        const auto& logLevel=launch.settings.log_level;
        config.logLevel=logLevel=="debug"?LOG_DEBUG:logLevel=="warning"?LOG_WARNING:
            logLevel=="error"?LOG_ERROR:LOG_INFO;
        // At debug level every log line begins with its time.
        mscharged::platform::SetSessionLogTimes(logLevel=="debug");
        config.logCallback=mscharged::platform::ConsoleLog;
        config.enableBackendValidation=launch.settings.graphics_validation;
        config.vsync=launch.settings.vsync;
        // display.antialiasing: Aurora multisampling of the original frame,
        // optionally shaded per sample; FXAA is the scanout's (below).
        const auto& antialiasing=mscharged::FindAntialiasing(launch.settings.antialiasing);
        config.msaa=antialiasing.samples;
        config.sampleShading=antialiasing.sample_shading;
        // mods.dump_textures: Aurora saves each game texture no pack replaces
        // to data/texture_dumps, named for texture packs.
        config.allowTextureDumps=launch.settings.dump_textures && !watcher;
        // The native Wii Remote driver (platform/wiimote_hid) owns physical
        // remotes, including DolphinBar mode 4 and its IR sensor bar; SDL's
        // own Wii HID driver must not open the same devices.
        SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_WII,"0",SDL_HINT_DEFAULT);
        // display.fullscreen_resolution on Wayland, where the compositor shows
        // other modes scaled: a mode of another shape than the display keeps
        // its shape with bars, as the picture does (SDL's default stretches it).
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_WAYLAND_MODE_SCALING,"aspect",SDL_HINT_DEFAULT);
        // Startup milestones and display settings for logs/recharged.log.
        const auto& shown=launch.settings;
        mscharged::platform::SessionLogLine("Display settings: "+std::string(shown.fullscreen?"fullscreen":"windowed")
            +" "+std::to_string(windowWidth)+"x"+std::to_string(windowHeight)+", aspect "+shown.aspect
            +", 3D resolution "+shown.resolution+", antialiasing "+shown.antialiasing+", picture "+shown.picture
            +", vsync "+(shown.vsync?"on":"off")+", display "+std::to_string(shown.monitor)
            +", graphics card "+shown.gpu
            +", performance overlay "+(shown.fps_overlay?shown.fps_overlay_corner:std::string("off"))
            +", graphics validation "+(shown.graphics_validation?"on":"off"));
        if(shown.graphics_validation)
            mscharged::platform::SessionLogLine("Graphics validation (Advanced > API validation) is on: every graphics "
                "call is checked and frames are slower than in play; turn it off to play or record frame times.");
        mscharged::platform::SessionLogLine(std::string("Startup: initializing ")
            +graphics->label+" graphics and the window");
        shaderCacheUse.emplace(mscharged::platform::ShaderCacheDirectory(executableDirectory));
        // Before SDL's joysticks start: which port of a GameCube adapter each
        // controller is in.
        mscharged::platform::WatchGameCubePorts();
        const auto host=aurora_initialize(argc,argv,&config);
        if(!host.window)
            throw std::runtime_error(mscharged::GraphicsStartFailure(*graphics,graphicsFallback));
        if(host.backend!=config.desiredBackend) {
            Check(graphicsFallback && host.backend==config.fallbackBackend,"Aurora started an unrequested graphics API");
            mscharged::platform::SessionLogLine(std::string("Startup: ")+graphics->label+" could not start; using "
                +graphicsFallback->label);
            graphics=graphicsFallback;
        }
        mscharged::platform::SetApplicationIcon(host.window);
        // The game draws its own pointer (the Wii Remote's hand) where a player
        // points, the mouse included: the system cursor stays hidden over the
        // window. A layer above that takes the mouse (ImGui) shows it again.
        // A replay's viewer points at nothing in the game: it shows, with the
        // buttons in the corner (sWatchPointer).
        const auto cursorLayer=aurora::input::register_layer({
            .label="recharged.cursor",
            .priority=aurora::input::kGameLayerPriority,
            .onEvent=[](const aurora::input::InputEvent&,void*){return aurora::input::EventResult::Pass;},
            .pointerMode=spectating ? +[](void*){return sWatchPointer.load() ? aurora::input::PointerMode::Visible
                                                                              : aurora::input::PointerMode::Hidden;}
                                    : +[](void*){return aurora::input::PointerMode::Hidden;},
        });
        if(cursorLayer==aurora::input::kInvalidLayerId && !spectating)
            mscharged::platform::SessionLogLine("Startup: the system cursor stays visible over the game");
        mscharged::platform::SessionLogLine("Startup: graphics ready");
        // [mods]: HD texture packs, swapped in by Aurora (host graphics only).
        mscharged::LoadTexturePacks(launch.settings,launch.config.path,release->game_id);
        mscharged::platform::LogSessionDisplays(host.window);
        if(launch.settings.monitor>0) {
            // Start on the selected display; fullscreen then uses that display.
            int displayCount=0;
            SDL_DisplayID* displays=SDL_GetDisplays(&displayCount);
            // display.monitor: 0 keeps the default display, N selects the Nth display.
            if(displays && launch.settings.monitor<=displayCount) {
                const auto position=SDL_WINDOWPOS_CENTERED_DISPLAY(displays[launch.settings.monitor-1]);
                if(!SDL_SetWindowPosition(host.window,int(position),int(position)))
                    std::fprintf(stderr,"Selected display %d unavailable: %s\n",launch.settings.monitor,SDL_GetError());
            } else std::fprintf(stderr,"Selected display %d is not connected; using the default display.\n",
                launch.settings.monitor);
            SDL_free(displays);
        }
        {
            const SDL_DisplayID display=SDL_GetDisplayForWindow(host.window);
            // display.fullscreen_resolution: fullscreen (at start, and with the
            // fullscreen hotkey) switches the display to that mode while the
            // game runs; desktop keeps the display's own resolution. A Retina
            // screen keeps its sharpness: the size at the highest pixel density
            // the display offers for it (issue #99).
#if defined(__APPLE__)
            constexpr bool highDensityModes=true;
#else
            constexpr bool highDensityModes=false;
#endif
            SDL_DisplayMode fullscreenMode{};
            if(const auto wanted=mscharged::ParseResolution(launch.settings.fullscreen_resolution); wanted.width) {
                const std::string name=mscharged::FormatResolution(wanted.width,wanted.height);
                if(display && SDL_GetClosestFullscreenDisplayMode(display,wanted.width,wanted.height,0.0f,
                       highDensityModes,&fullscreenMode)
                   && fullscreenMode.w==wanted.width && fullscreenMode.h==wanted.height
                   && SDL_SetWindowFullscreenMode(host.window,&fullscreenMode))
                    mscharged::platform::SessionLogLine("Startup: fullscreen resolution "+name);
                else {
                    fullscreenMode={};
                    mscharged::platform::SessionLogLine("Startup: fullscreen resolution "+name
                        +" is not one of this display's; fullscreen keeps the display's own");
                }
            }
            // display.aspect: the shape the picture fills is the screen's in
            // fullscreen, the window's otherwise.
            int shapeWidth=int(windowWidth), shapeHeight=int(windowHeight);
            SDL_Rect bounds{};
            if(launch.settings.fullscreen && fullscreenMode.w) {
                shapeWidth=fullscreenMode.w; shapeHeight=fullscreenMode.h;
            } else if(launch.settings.fullscreen && display && SDL_GetDisplayBounds(display,&bounds)) {
                shapeWidth=bounds.w; shapeHeight=bounds.h;
            }
            widescreen=mscharged::WidescreenLayout(aspect,shapeWidth,shapeHeight);
            aspectWidth=widescreen?16u:4u; aspectHeight=widescreen?9u:3u;
            widerView=widerOn=launch.settings.wider_view && widescreen && aspect!="stretch";
            mscharged::platform::SessionLogLine(std::string("Startup: game layout ")+(widescreen?"16:9":"4:3")
                +(widerView?", wider view in matches":stretch?", stretched to fill the window":""));
            // A window keeping the picture's shape takes that shape: no bars.
            if(!launch.settings.fullscreen && !stretch && !widerOn) {
                const auto snapped=mscharged::SnapToShape(int(windowWidth),int(windowHeight),
                    int(aspectWidth),int(aspectHeight));
                windowWidth=unsigned(snapped.width); windowHeight=unsigned(snapped.height);
            }
        }
        if(!launch.settings.fullscreen) {
            // A window larger than its display's usable area (an INI written
            // for a bigger screen, or pixel sizes on a Retina Mac) shrinks to
            // fit, keeping its shape, and is centred on that display.
            const SDL_DisplayID display=SDL_GetDisplayForWindow(host.window);
            SDL_Rect usable{};
            if(display && SDL_GetDisplayUsableBounds(display,&usable)) {
                const auto fit=mscharged::platform::FitWindowSize(int(windowWidth),int(windowHeight),usable.w,usable.h);
                if(fit.width!=int(windowWidth) || fit.height!=int(windowHeight)) {
                    std::fprintf(stderr,"Window %ux%u does not fit the display (%dx%d usable); using %dx%d.\n",
                        windowWidth,windowHeight,usable.w,usable.h,fit.width,fit.height);
                    windowWidth=unsigned(fit.width);windowHeight=unsigned(fit.height);
                    SDL_SetWindowSize(host.window,fit.width,fit.height);
                    const auto centred=SDL_WINDOWPOS_CENTERED_DISPLAY(display);
                    SDL_SetWindowPosition(host.window,int(centred),int(centred));
                }
            }
        }
        // The sound's volume, off while a replay plays faster than real time
        // (replaySoundHeld): its sound would only rush along. And until its
        // match is on the screen: the title it passes starts its music.
        bool replaySoundHeld=spectating;
        // M while a replay plays turns its sound off or on, for this window
        // only, whatever the Mute setting is.
        std::optional<bool> replayMute;
        const auto muted=[&] { return replayMute.value_or(launch.settings.mute); };
        // A live match watched in a window of its own has the sound.
        bool liveSoundHeld=false;
        auto outputGain=[&] {
            return muted() || replaySoundHeld || liveSoundHeld ? 0.0f :
                float(launch.settings.master_volume)/100.0f;
        };
        auto applyVolume=[&] { mscharged::platform::SetNativeAIOutputGain(outputGain()); };
        applyVolume();
        mscharged::platform::SessionLogLine(launch.settings.fullscreen ? "Startup: switching to fullscreen"
                                                                        : "Startup: setting the window size");
        Check(SDL_SetWindowFullscreen(host.window,launch.settings.fullscreen), "Requested launch window mode rejected");
        if(nativeSend) {
            // Existing Aurora policy fixes the internal source EFB at 1x.
            // Original SC/VI signal aspect controls independent desktop output.
            Check(SDL_SetWindowMinimumSize(host.window,1,1), "SDL window minimum rejected");
            // On macOS fullscreen keeps the window's created size for the
            // fullscreen hotkey: a fullscreen window at a chosen resolution is
            // a borderless window there, which a resize would shrink (issue #99).
#if defined(__APPLE__)
            const bool setWindowSize=!launch.settings.fullscreen;
#else
            const bool setWindowSize=true;
#endif
            if(setWindowSize)
                Check(SDL_SetWindowSize(host.window,static_cast<int>(windowWidth),static_cast<int>(windowHeight)),
                      "Requested window size rejected");
            // display.remember_window: the window opens where it was left.
            if(!launch.settings.fullscreen && launch.settings.remember_window &&
               mscharged::runtime::RestoreWindowPosition(host.window,launch.settings.position,launch.settings.monitor))
                mscharged::platform::SessionLogLine("Startup: window at its last position "+launch.settings.position);
            mscharged::runtime::LockWindowShape(host.window,!launch.settings.fullscreen && !stretch && !widerOn,
                aspectWidth,aspectHeight);
            // display.resolution: the source EFB's render size. Viewport, scissor,
            // copies and pixel accesses map the game's 640x448 coordinates onto it.
            efbScale=mscharged::RenderScale(launch.settings.resolution);
            // window: one EFB pixel per window pixel of the displayed 4:3/16:9
            // picture (the whole window when it fills it). Locked for every
            // resolution: the 3D resolution hotkeys can switch to it.
            VILockAspectRatio(int(aspectWidth),int(aspectHeight));
            VISetFrameBufferScale(efbScale);
            AuroraSetViewportPolicy(AURORA_VIEWPORT_FIT);
        }
        // After the window's size limits: on macOS the minimum size above gives
        // a fullscreen window at a chosen resolution its windowed size (issue #99).
        if(launch.settings.fullscreen) mscharged::runtime::PlaceFullscreenWindow(host.window);
        // Warm the actual selected GPU/backend before any original module
        // constructors, clocks or input/audio owners. The helper pumps resize
        // events before preparing the final targets and keeps the window live.
        bool graphicsPrepared=false;
        try {
            graphicsPrepared=mscharged::runtime::PrepareGraphicsForGame(
                executableDirectory/"assets"/"launcher"/"Roboto-Medium.ttf");
        } catch(...) {
            aurora_shutdown();
            throw;
        }
#if defined(__SWITCH__)
        charged_switch_end_startup_boost();
#endif
        if(!graphicsPrepared) {
            aurora_shutdown();
            // [launcher] reopen_after_game: the launcher comes back instead (POSIX: in this process).
            if(!mscharged::platform::ReopenLauncher("closed during graphics preparation, reopening the launcher"))
                mscharged::platform::SessionLogLine("=== Session ended during graphics preparation ===");
            return 0;
        }
        bool retainedWindowClose=false;
#if defined(MSCHARGED_HAS_ORIGINAL_FRONTEND_RESET)
        if(sourceAudio && nativeSend) {
            mscharged::platform::RetainNativeHardwareWindowClose(host.window);
            retainedWindowClose=true;
        }
#endif
        if(nativeSend) {
            mscharged::platform::SessionLogLine("Startup: render size "
                +std::string(efbScale==0.0f?"follows the window":"fixed"));
            mscharged::platform::LogSessionDisplays(host.window);
        }
        OSInit();
        if(!OSGetArenaLo()||!OSGetMEM2ArenaLo())
            throw std::runtime_error("Actual captured SDK arenas unavailable");
        mscharged::platform::InitializeNativeInterruptController();
        // Native EXI hardware precedes the original SRAM cache initializer.
        // Preserve an existing image; first run explicitly uses the native
        // virgin policy, independently of disc/locale/SC preferences.
        mscharged::platform::InitializeNativeRTC((watcher ? watcherFolder : dataDirectory) / "native-rtc.bin",
            mscharged::platform::CreateVirginRTCImage());
        __OSInitSram();
        Check(__OSSyncSram(), "Original SRAM initialization did not complete its real EXI read");
        // A European release boots like a PAL Wii set to 60 Hz (EuRGB60): the
        // original game then takes the USA picture, movie and pacing path.
        const bool eurgb60=release->code==mscharged::GameCode::Europe;
        const mscharged::NativeSystemSettings settings{systemLanguage,0,std::uint8_t(eurgb60),std::uint8_t(widescreen),1};
        mscharged::ConfigureNativeSystemSettings(settings);
        // No virtual Wii address record has been supplied. Original SC queries
        // retain their unavailable-record result, without inferring a country.
        mscharged::ConfigureNativeSystemSimpleAddress(std::nullopt);
        // No native IPL.IDL record is supplied. The original shutdown source
        // owns its zero/default destination and interprets actual absence.
        mscharged::ConfigureNativeSystemIdleMode(nullptr,0);
        mscharged::platform::ConfigureNativeVideoHardware(eurgb60?VI_TVMODE_EURGB60_INT:VI_TVMODE_NTSC_INT,false);
        if(nativeSend) {
            // display.picture: host desktop presentation of the original XFB,
            // with display.antialiasing's FXAA, display.tv_border's TV frame
            // and a picture filling the window (stretched or wider view).
            mscharged::platform::ConfigureNativeVideoOutputHardware(settings,
                launch.settings.picture=="sharp" ? mscharged::platform::NativeDesktopPicture::Sharp
                : launch.settings.picture=="clean" ? mscharged::platform::NativeDesktopPicture::Clean
                                                   : mscharged::platform::NativeDesktopPicture::Signal,
                mscharged::FindAntialiasing(launch.settings.antialiasing).fxaa,
                launch.settings.tv_border, fill);
            // Arm source-owned recording before original constructors/commands.
            // This mode never uses diagnostic aurora_begin/end_frame.
            aurora_configure_native_gx_hardware();
        }
        // Physical IPC boot metadata is part of the native OS foundation.
        // The whole original SDK keeps its advancing IPC buffer cursor;
        // source nlFlashInitialize/NANDInit still run at their own positions.
        alignas(32) static std::array<unsigned char, 32768> ipcBootMemory{};
        mscharged::platform::InstallNativeIPCBootBuffer(
            ipcBootMemory.data(), ipcBootMemory.size());
        __OSInitIPCBuffer();
        IPCInit();
        // One isolated native title profile. UID is an explicit native IOS
        // process identity, independent of the host account/retail console.
        // Each title keeps its own storage in the save folder (the USA one
        // the folder itself), as titles have separate homes on a Wii. A
        // watcher plays from its copy.
        const auto saveFolder=watcher ? watcherFolder/"nand" : titleSaveFolder;
        const auto discBootIdentity=mscharged::platform::InitializeNativeFilesystemForDisc(
            {launch.disc_path, saveFolder, 0x1001});
        mscharged::platform::InitializeNativeSTMDevice();
        // Report this live host IOS provider, not the disc-requested Wii IOS.
        mscharged::platform::ConfigureNativeIOSServiceRevision();
        if(!__OSInitSTM())throw std::runtime_error("Actual original STM initialization failed");
        // Borrow input into the existing AI/SDK hardware owner; source KPAD
        // and FE methods retain their original mappings and decisions. The
        // keyboard remote carries a virtual Nunchuk, which original matches
        // require of every playing controller; the mouse is its pointer.
        // Physical Wii Remotes (platform/wiimote_hid) bring their own IR
        // camera and Nunchuk. controls.rumble is the system rumble setting
        // the game reads (the HOME Menu's); controls.sensor_bar the sensor-bar
        // position (bottom/top) original KPAD aims the pointer from and
        // controls.ir_sensitivity the Wii's sensitivity (1-5);
        // controls.speaker_volume the Remotes' speaker volume (BT.SPKV, 0-127
        // as the HOME Menu's 10 steps of 12.7; 0 sends no speaker sound).
        // controls.player1-4 fix who plays as which player.
        // A Wii Remote or gamepad outside the lineup that connects takes the
        // next free player, as on a Wii; not in a watcher (it plays beside the
        // player's own game) nor in the second of two test instances on one
        // computer (RECHARGED_NET_PAIR=1), which leave the controllers alone.
        mscharged::platform::NativePlayers players{};
        players.fixed = true;
        players.mouse_with_controller = launch.settings.mouse_pointer;
        if (!watcher) players.lineup = launch.settings.players;
        const char* netPair = std::getenv("RECHARGED_NET_PAIR");
        players.free_join = !watcher && !(netPair && std::string(netPair) == "1");
        // [hotkeys]: the host's hotkeys, which the keyboard player never presses.
        // The HOTKEYS page changes them while the game runs (hotkeysChanged).
        auto hotkeys=mscharged::platform::ParseHotkeys(launch.settings.hotkeys);
        mscharged::platform::SetHotkeys(hotkeys);
        mscharged::platform::SetFullscreenF11(mscharged::platform::F11Free(launch.settings.keys));
        mscharged::platform::DesktopWpadSettings desktop{true,false,true,mscharged::platform::QueryPresentedDesktopDpd,
            nullptr,true,true,-1,mscharged::platform::ParseKeyBindings(launch.settings.keys,hotkeys)};
        // Only the European KPAD keeps its pointer centre at the sensor bar.
        desktop.kpad_sensor_height=release->code!=mscharged::GameCode::Europe;
        desktop.rumble_strength=launch.settings.rumble_strength;
        desktop.pointer_speed=launch.settings.pointer_speed;
        // Each gamepad's profile (controls.gamepadN_profile, gamecubeN_profile).
        for (std::size_t pad = 0; pad < desktop.gamepad_profiles.size(); ++pad)
            desktop.gamepad_profiles[pad] = GamepadProfileOf(launch.settings.PadProfileOf(pad));
        desktop.stick_calibrations=launch.settings.stick_calibrations;
        mscharged::platform::WpadSDLSettings wpad{static_cast<std::uint8_t>(launch.settings.sensor_bar=="top"?1:0),
            static_cast<std::uint8_t>(launch.settings.ir_sensitivity),true,launch.settings.rumble};
        wpad.speaker_volume=static_cast<std::uint8_t>((launch.settings.speaker_volume*127+50)/100);
        wpad.remote_speaker=launch.settings.speaker_volume>0;
        const bool speakerAtStart=wpad.remote_speaker;
        // Original WPADControlSpeaker ON: 0x08 in the European game, 0x80 in the others.
        wpad.remote_speaker_reg01=release->code==mscharged::GameCode::Europe ? 0x08 : 0x80;
        wpad.bluetooth_search=launch.settings.bluetooth_search && !watcher;
        wpad.nunchuk_pointer=launch.settings.nunchuk_pointer;
        mscharged::platform::InitializeNativeHardwareInput(host.window,wpad,
            mscharged::platform::GetNativeSTMInput(), desktop, players);
        if(spectating) {
            mscharged::platform::SetNativeWpadWatchHold(true);
            mscharged::platform::SessionLogLine("Controls: a replay plays; the game sees no player's input");
        }
        {
            const auto& s=launch.settings;
            const std::string line="Wii Remote settings: sensor bar "+s.sensor_bar+", sensitivity "
                +std::to_string(s.ir_sensitivity)+", speaker "+(s.speaker_volume ? std::to_string(s.speaker_volume)+"%" : "off")
                +", rumble "+(s.rumble ? "on (gamepads "+std::to_string(s.rumble_strength)+"%)" : "off")
                +", stick pointer speed "+std::to_string(s.pointer_speed)+"%, Nunchuk pointer "
                +(s.nunchuk_pointer ? "on" : "off");
            mscharged::platform::SessionLogLine(line);
            const auto key=[&](mscharged::HotkeyIndex hotkey) { return mscharged::platform::HotkeyName(hotkeys[hotkey]); };
            mscharged::platform::SessionLogLine("Hotkeys: screenshot "+key(mscharged::HotkeyScreenshot)
                +", HUD "+key(mscharged::HotkeyHud)+" (matches start with the HUD "+(s.show_hud ? "shown)" : "hidden)")
                +", stretch "+key(mscharged::HotkeyStretch)+", 3D resolution "+key(mscharged::HotkeyResolutionUp)
                +"/"+key(mscharged::HotkeyResolutionDown)+", fullscreen "+key(mscharged::HotkeyFullscreen)
                +", game menu "+key(mscharged::HotkeyPanel)+" (and "+mscharged::platform::GameMenuKeysText("")+"), game options "
                +key(mscharged::HotkeyOptions)
                +(mscharged::kOwnMusic ? ", own music "+key(mscharged::HotkeyMusic) : std::string()));
            for (const auto& device : s.players) {
                const int pad = mscharged::GamepadSlotOf(device);
                if (pad >= 0)
                    mscharged::platform::SessionLogLine(GamepadProfileLine(std::size_t(pad),
                        s.PadProfileOf(std::size_t(pad))));
            }
        }
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
        if(sourceAudio)
            mscharged::diagnostic::InitializeOriginalGameAudioHardware(
                mscharged::platform::ServiceNativeHardwareInput);
        else
#endif
            mscharged::diagnostic::InitializeMovieHardware(
                mscharged::platform::ServiceNativeHardwareInput);
        if(!aurora_dvd_open(mscharged::PathUtf8(disc).c_str())) throw std::runtime_error("Actual owned Wii data partition failed");
#if defined(MSCHARGED_HAS_ORIGINAL_FRONTEND_RESET)
        mscharged::platform::ConfigureNativeOSDiscBootIdentity(discBootIdentity);
        std::optional<mscharged::diagnostic::OriginalTerminalVerifier> terminalVerifier;
#endif
        std::unique_ptr<mscharged::platform::NativeAXModuleMemory> axModuleMemory;
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
        std::unique_ptr<mscharged::diagnostic::OriginalGameAudioHardware> gameAudioHardware;
#endif
        // Terminal diagnostics retain live source images and hardware owners on
        // failure. Unwinding a device with active source pins is not retirement.
        try {
        axModuleMemory=std::make_unique<mscharged::platform::NativeAXModuleMemory>(modulePath);
        auto* module=mscharged::platform::LoadNativeModule(modulePath);
        {
            // The module's sources must have been built for the disc's game version.
            auto* moduleVersion=reinterpret_cast<const char*(*)()>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_game_version"));
            const char* expectedVersion=mscharged::GameModuleVersion(release->code);
            Check(moduleVersion && std::strcmp(moduleVersion(),expectedVersion)==0,
                  "The game module does not match the disc's game version");
        }
        // RECHARGED_DEBUG_LAYERS_OFF: diagnostic layer switches.
        if(auto* layers=reinterpret_cast<void(*)()>(mscharged::platform::FindNativeModuleSymbol(
               module,"charged_apply_debug_layer_toggles"))) {
            layers();
            mscharged::platform::SetDebugLayerKeys(
                reinterpret_cast<void(*)()>(mscharged::platform::FindNativeModuleSymbol(module,"charged_toggle_debug_layers")),
                reinterpret_cast<void(*)()>(mscharged::platform::FindNativeModuleSymbol(module,"charged_cycle_debug_layer")));
        }
        // [gameplay] tweaks: the enabled set, before original main, with
        // the No HUD bit of [hotkeys] show_hud = false.
        {
            // A replay plays with the tweaks it was recorded with, the title
            // passed at once (Skip intro).
            // (A set watched before its first game: each game's come with it.)
            const unsigned moduleTweaks=PlayableTweaks(!spectating ? launch.settings.ModuleTweakMask()
                : (replaySetup.tweaks&~kReplayViewerTweaks)|(launch.settings.ModuleTweakMask()&kReplayViewerTweaks)
                    |mscharged::GameTweakBit(mscharged::GameTweak::SkipIntro))
#if !defined(MSCHARGED_HAS_GAME_OVERLAY)
                &~mscharged::GameTweakBit(mscharged::GameTweak::OverrideRetailMenus)
#endif
                ;
            const unsigned tweaks=!spectating ? PlayableTweaks(launch.settings.GameTweakMask()) : moduleTweaks;
            auto* configureTweaks=reinterpret_cast<void(*)(unsigned)>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_tweaks"));
            if(configureTweaks) configureTweaks(moduleTweaks);
            const auto line="Tweaks: "+(configureTweaks || !tweaks ? mscharged::DescribeGameTweaks(tweaks)
                : "none (this build's game module has no tweaks)");
            mscharged::platform::SessionLogLine(line.c_str());
            std::fprintf(stderr,"%s\n",line.c_str());
            // Texture packs: Mirror match's recoloured textures in HD.
            if(auto* configureRecolour=reinterpret_cast<void(*)(ChargedRecolouredTextureHook)>(
                   mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_hd_recolour")))
                configureRecolour(mscharged::TexturePackRecolourHook(reinterpret_cast<ChargedPresenceSnapshotFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_presence_snapshot"))));
            // Training: the item of the team that trains and its opponent.
            ConfigureTraining(module,launch.settings);
            // No HUD (issue #58): the HUD key shows or hides the match HUD, whatever show_hud says.
            mscharged::platform::SetHudKey(reinterpret_cast<void(*)()>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_toggle_hud")));
#if defined(MSCHARGED_AUTOPILOT)
            // The autopilot: only a test build's module has one (a release's says 0).
            if(auto* setAutopilot=reinterpret_cast<int(*)(int)>(
                   mscharged::platform::FindNativeModuleSymbol(module,"charged_set_pad_source"));
               setAutopilot && setAutopilot(0)==1) {
                sSetAutopilot=setAutopilot;
                mscharged::platform::SetAutopilotChord(SwitchAutopilot);
                // The unlock-all cue of the title screen (SHTitleScreen.cpp), in
                // the menus' bank, as loud as the game's menu sounds.
                sAutopilotSound.Load(launch.disc_path, "FE_GEN_Sfx",
                    std::strncmp(release->game_id, "R4QK", 4) == 0 ? 0xF0AFD586u : 0xCF37DAC7u);
                sAutopilotSoundGain = launch.settings.mute ? 0.0f : float(launch.settings.master_volume) / 100.0f
                    * float(launch.settings.sound_volumes[std::size_t(mscharged::SoundGroup::Menus)]) / 100.0f;
            }
#endif
            // display.wider_view: the module tells when the match's stadium is
            // drawn and draws the shape of the window's picture.
            if(widerView) {
                setViewShape=reinterpret_cast<void(*)(float)>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_set_view_shape"));
                takeMatchView=reinterpret_cast<bool(*)()>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_take_match_view"));
                if(!setViewShape || !takeMatchView) {
                    widerView=widerOn=false; setViewShape=nullptr; takeMatchView=nullptr;
                    mscharged::runtime::LockWindowShape(host.window,!launch.settings.fullscreen,aspectWidth,
                        aspectHeight);
                }
                mscharged::platform::SessionLogLine(widerView ? "Wider view: on (in matches)"
                    : "Wider view: off (this build's game module has no wider view)");
            }
            // Robot goalies: the map that lays the disc's unused robot goalie
            // texture onto Charged's goalie. The module keeps a view of it.
            if(tweaks & mscharged::GameTweakBit(mscharged::GameTweak::RobotGoalies)) {
                static std::vector<unsigned char> robotGoalieMap;
                const auto path=executableDirectory/"assets"/"gameplay"/"robot_goalie.map";
                std::error_code error;
                const auto size=std::filesystem::file_size(path,error);
                if(!error && size>0 && size<=(16u<<20)) {
                    robotGoalieMap.resize(size_t(size));
                    std::ifstream file(path,std::ios::binary);
                    if(!file.read(reinterpret_cast<char*>(robotGoalieMap.data()),std::streamsize(size)))
                        robotGoalieMap.clear();
                }
                auto* configureRobotGoalie=reinterpret_cast<bool(*)(const void*,unsigned long)>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_robot_goalie"));
                const bool ready=configureRobotGoalie && !robotGoalieMap.empty()
                    && configureRobotGoalie(robotGoalieMap.data(),(unsigned long)robotGoalieMap.size());
                const std::string robotLine=std::string("Robot goalies: ")+(ready ? "on"
                    : !configureRobotGoalie ? "off (this build's game module has no robot goalies)"
                    : "off (assets/gameplay/robot_goalie.map is missing or not valid)");
                mscharged::platform::SessionLogLine(robotLine.c_str());
                std::fprintf(stderr,"%s\n",robotLine.c_str());
            }
            // Super Team: the GameCube robot's model, skeleton and textures from
            // the player's Super Mario Strikers disc. The module keeps a view of them.
            if(tweaks & mscharged::GameTweakBit(mscharged::GameTweak::SuperTeam)) {
                static std::vector<std::vector<std::uint8_t>> superTeamFiles;
                std::string why;
                const auto gamecube=mscharged::ResolveGameCubeDiscPath(launch.settings,launch.config.path);
                if(gamecube.empty())
                    why="no Super Mario Strikers (GameCube) disc is set ([game] gamecube_disc)";
                else {
                    try {
                        superTeamFiles=mscharged::ReadStrikersFiles(gamecube,
                            {"art/characters/SuperTeam/SuperTeam.glg","art/animation/SuperTeam.shier",
                             "art/characters/SuperTeam/SuperTeam.glt"},16u<<20);
                    } catch(const std::exception& error) {
                        why=error.what();
                        superTeamFiles.clear();
                    }
                }
                auto* configureSuperTeam=reinterpret_cast<bool(*)(const void*,unsigned long,const void*,unsigned long,
                    const void*,unsigned long,int)>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_super_team"));
                const std::string& side=launch.settings.super_team_side;
                const int sides=side=="home" ? 1 : side=="both" ? 3 : 2;
                bool ready=false;
                if(!configureSuperTeam) why="this build's game module has no Super Team";
                else if(superTeamFiles.size()==3) {
                    const auto& f=superTeamFiles;
                    ready=configureSuperTeam(f[0].data(),(unsigned long)f[0].size(),f[1].data(),(unsigned long)f[1].size(),
                        f[2].data(),(unsigned long)f[2].size(),sides);
                    if(!ready) why="the GameCube disc's Super Team files are not the expected ones";
                }
                const std::string superTeamLine=std::string("Super Team: ")
                    +(ready ? "on ("+side+(side=="both" ? " teams)" : " team)") : "off ("+why+")");
                mscharged::platform::SessionLogLine(superTeamLine.c_str());
                std::fprintf(stderr,"%s\n",superTeamLine.c_str());
            }
        }
        // European revision 1 disc: its data runs on the revision 2 code
        // through the tweak series' adapters, whatever the tweak set.
        if(release->rev1_data) {
            auto* configureRev1=reinterpret_cast<void(*)(bool)>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_rev1_data"));
            Check(configureRev1!=nullptr,"This build's game module cannot run European revision 1 data");
            configureRev1(true);
            mscharged::platform::SessionLogLine("Release data: revision 1 on the revision 2 game code");
        }
        // Match replays (tweak patch 0071): every offline match is kept as a
        // replay ([replays] record) in the replays folder beside the program,
        // and --replay plays one back.
        const auto replayTake=reinterpret_cast<ChargedTakeReplayFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_take_replay"));
        const auto replayFinish=reinterpret_cast<ChargedFinishReplayFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_finish_replay"));
        const auto replayStatus=reinterpret_cast<ChargedReplayStatusFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_replay_status"));
        // A watched set's games one after the other in this window: the next
        // game handed to the module, and what the game counted in the last.
        [[maybe_unused]] const auto nextLiveReplay=reinterpret_cast<ChargedNextLiveReplayFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_next_live_replay"));
        // Whether that game is one of a set's recording (it plays at its own
        // pace); a module without it plays every game as live.
        [[maybe_unused]] const auto liveRecorded=reinterpret_cast<ChargedLiveRecordedFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_live_recorded"));
        [[maybe_unused]] bool watchedRecorded=false;
        [[maybe_unused]] const auto replayStats=reinterpret_cast<ChargedReplayStatsFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_replay_stats"));
        // A watched game's stream at most: the server's is 8 MB, a replay
        // file's opened in this window later may be longer.
        [[maybe_unused]] constexpr unsigned kMostLiveStream=32u<<20;
        // The live replay's feeds (the reader thread's), for each game.
        [[maybe_unused]] ChargedFeedLiveReplayFunction liveFeed=nullptr;
        [[maybe_unused]] ChargedFeedLiveSkipFunction liveSkip=nullptr;
        // The setup of the game watched now (a set's next one replaces it).
        [[maybe_unused]] auto watchedSetup=std::make_unique<mscharged::replay::Setup>(replaySetup);
        const auto replayFolder=mscharged::replay::ReplayFolder(executableDirectory);
        // Online games' replays to the WFC server: streamed as they are played
        // and sent after each game when it asks (online_replays.h), once the
        // match reports run.
        // RECHARGED_TEST_LIVE_BEHIND=<seconds> with --replay: the replay plays
        // as a match watched live that far behind its stream, which grows as
        // the match would (tests of catching up, without a server): its whole
        // steps' ends every 100 ms of the match, as the players' games send.
        struct {
            double behind=-1.0;
            std::vector<std::size_t> ends;
            std::size_t first=0,fed=0;
            std::chrono::steady_clock::time_point start{};
            ChargedFeedLiveReplayFunction feed=nullptr;
        } liveTest;
        if(const char* value=std::getenv("RECHARGED_TEST_LIVE_BEHIND"); value && *value && !liveWatch) {
            char* end=nullptr;
            const double seconds=std::strtod(value,&end);
            if(end!=value && seconds>=0.0 && seconds<3600.0) liveTest.behind=seconds;
        }
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
        // Online games are recorded for the server whether or not this PC keeps
        // replays: streamed while played, sent when the server asks.
        bool recordingOnline=false;
        std::unique_ptr<mscharged::platform::OnlineReplays> onlineReplays;
#endif
        {
            const auto configureReplays=reinterpret_cast<ChargedConfigureReplaysFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_replays"));
            const bool record=launch.settings.replays_record && !spectating && configureReplays && replayTake;
            if(configureReplays)configureReplays(record?1:0);
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            const auto configureOnline=reinterpret_cast<ChargedConfigureReplaysFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_online_replays"));
            recordingOnline=!spectating && configureOnline && replayTake;
            if(configureOnline)configureOnline(recordingOnline?1:0);
#endif
            std::string line="Replays: ";
            if(liveWatch) {
                // The stream so far, then the rest as the reader gets it.
                const auto configureLive=reinterpret_cast<ChargedConfigureLiveReplayFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_live_replay"));
                const auto feedLive=reinterpret_cast<ChargedFeedLiveReplayFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_feed_live_replay"));
                // A set before its first game: the game waits at its title.
                const auto awaitLive=reinterpret_cast<ChargedAwaitLiveReplayFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_await_live_replay"));
                if(liveRecorded) liveRecorded(playersRecorded?1:0);
                watchedRecorded=playersRecorded;
                Check(configureLive && feedLive && replayStatus
                      && (awaitingFirstGame ? awaitLive && nextLiveReplay && awaitLive(kMostLiveStream)
                                            : configureLive(replayStream.data(),unsigned(replayStream.size()),
                                                            kMostLiveStream) != 0),
                      "This build's game module cannot play this match live");
                // The parts of cutscenes its players skip (a module without
                // them plays every cutscene in full, then catches up).
                const auto feedSkip=reinterpret_cast<ChargedFeedLiveSkipFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_feed_live_skip"));
                if(!awaitingFirstGame) liveWatch->Feed(feedLive,feedSkip);
                liveFeed=feedLive;
                liveSkip=feedSkip;
                sReplayLive=true;
                sReplaySpeedSetter=reinterpret_cast<ChargedSetReplaySpeedFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_set_replay_speed"));
                SDL_AddEventWatch(ReplaySpeedKeys,nullptr);
                line+=watchTicket.set ? "watching a tournament set live, none recorded" : "watching a match live, none recorded";
            } else if(!replayStream.empty() && liveTest.behind>=0.0) {
                mscharged::replay::StreamReader reader;
                std::string error;
                Check(reader.Open(replayStream.data(),replayStream.size(),error),
                      ("This replay cannot be played: "+error).c_str());
                liveTest.ends.push_back(reader.Position());
                while(reader.SkipWholeSteps(5)>0) liveTest.ends.push_back(reader.Position());
                liveTest.first=liveTest.fed=std::min(liveTest.ends.size()-1,std::size_t(liveTest.behind*10.0));
                const auto configureLive=reinterpret_cast<ChargedConfigureLiveReplayFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_live_replay"));
                liveTest.feed=reinterpret_cast<ChargedFeedLiveReplayFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_feed_live_replay"));
                Check(configureLive && liveTest.feed && replayStatus
                      && configureLive(replayStream.data(),unsigned(liveTest.ends[liveTest.fed]),
                                       unsigned(replayStream.size())),
                      "This build's game module cannot play this match live");
                if(liveTest.fed+1==liveTest.ends.size()) liveTest.feed(nullptr,0,1); // all of it at once
                // Its players' skips, as the server would pass them on.
                if(const auto feedSkip=reinterpret_cast<ChargedFeedLiveSkipFunction>(
                       mscharged::platform::FindNativeModuleSymbol(module,"charged_feed_live_skip")))
                    for(unsigned n=0;n<replaySetup.skip_count;++n)
                        feedSkip(replaySetup.skips[n].section,replaySetup.skips[n].after);
                liveTest.start=std::chrono::steady_clock::now();
                sReplaySpeedSetter=reinterpret_cast<ChargedSetReplaySpeedFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_set_replay_speed"));
                SDL_AddEventWatch(ReplaySpeedKeys,nullptr);
                char text[96];
                std::snprintf(text,sizeof text,"playing one as if live, %.1f s behind its stream, none recorded",
                              double(liveTest.first)/10.0);
                line+=text;
            } else if(!replayStream.empty()) {
                const auto configureReplay=reinterpret_cast<ChargedConfigureReplayFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_replay"));
                Check(configureReplay && replayStatus
                      && configureReplay(replayStream.data(),unsigned(replayStream.size())),
                      "This build's game module cannot play this replay");
                sReplaySpeedSetter=reinterpret_cast<ChargedSetReplaySpeedFunction>(
                    mscharged::platform::FindNativeModuleSymbol(module,"charged_set_replay_speed"));
                SDL_AddEventWatch(ReplaySpeedKeys,nullptr);
                line+="playing one, none recorded";
            } else if(record) line+="recorded to "+mscharged::PathUtf8(replayFolder)
                +(launch.settings.replays_keep ? " (the newest "+std::to_string(launch.settings.replays_keep)+" kept)" : "");
            else line+=configureReplays ? "off" : "off (this build's game module records none)";
            std::fprintf(stderr,"%s\n",line.c_str());
        }
        // A replay poses its characters on worker threads (tweak patch 0091):
        // they help only replays, so only a program that plays one starts them.
        // RECHARGED_PARALLEL_POSE=0 turns them off.
        std::unique_ptr<mscharged::runtime::ParallelJobs> parallelJobs;
#if defined(__SWITCH__)
        {
            const auto configureJobs=reinterpret_cast<ChargedConfigureParallelJobsFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_parallel_jobs"));
            const char* setting=std::getenv("RECHARGED_PARALLEL_POSE");
            const unsigned workers=2u;
            if(configureJobs && workers && !(setting && std::strcmp(setting,"0")==0)) {
                parallelJobs=std::make_unique<mscharged::runtime::ParallelJobs>(workers);
                configureJobs(parallelJobs->Table());
                std::fprintf(stderr,"Switch: parallel character posing enabled on %u worker threads\n",workers);
            }
        }
#else
        if(spectating) {
            const auto configureJobs=reinterpret_cast<ChargedConfigureParallelJobsFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_parallel_jobs"));
            const char* setting=std::getenv("RECHARGED_PARALLEL_POSE");
            const unsigned workers=mscharged::runtime::ParallelJobs::DefaultWorkers(std::thread::hardware_concurrency());
            if(configureJobs && workers && !(setting && std::strcmp(setting,"0")==0)) {
                parallelJobs=std::make_unique<mscharged::runtime::ParallelJobs>(workers);
                configureJobs(parallelJobs->Table());
                std::fprintf(stderr,"Replays: the characters are posed on %u more threads\n",workers);
            }
        }
#endif
        // A finished recording to its file.
        auto keepReplay=[&,gameId=std::string(release->game_id),revision=int(release->revision)](
                            const std::vector<std::uint8_t>& stream) {
            mscharged::replay::Setup setup;
            std::string error;
            std::string line="Replay: ";
            if(!mscharged::replay::ReadSetup(stream.data(),stream.size(),setup,error))
                line+="not kept ("+error+")";
            else try {
                mscharged::replay::FileInfo info;
                info.build=mscharged::build::version;
                info.game_id=gameId;
                info.revision=revision;
                info.created=std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                mscharged::replay::Summarize(setup,info);
                const auto bytes=mscharged::replay::EncodeFile(info,stream.data(),stream.size());
                [[maybe_unused]] const bool online=setup.online && setup.series>0 && setup.series_game>0;
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
                // This PC keeps no replays: an online game goes to the server only.
                if(!launch.settings.replays_record) {
                    if(onlineReplays && online) {
                        onlineReplays->Kept(std::uint64_t(setup.series),setup.series_game,bytes);
                        line+="for the server only, none kept here ("+mscharged::replay::MatchLength(setup.steps)+", "
                            +std::to_string(setup.score[0])+"-"+std::to_string(setup.score[1])+")";
                    } else line+="not kept (Keep replays is off)";
                    std::fprintf(stderr,"%s\n",line.c_str());
                    return;
                }
#endif
                const auto path=mscharged::replay::WriteReplay(replayFolder,
                    mscharged::replay::ReplayFileName(info.created),bytes,error);
                if(path.empty()) line+="not kept ("+error+")";
                else {
                    line+="kept "+mscharged::PathUtf8(path.filename())+" ("+mscharged::replay::MatchLength(setup.steps)
                        +", "+std::to_string(setup.score[0])+"-"+std::to_string(setup.score[1])+", "
                        +std::to_string((bytes.size()+1023)/1024)+" KB)";
                    if(const int removed=mscharged::replay::PruneReplays(replayFolder,launch.settings.replays_keep))
                        line+="; "+std::to_string(removed)+" older removed";
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
                    // An online game's: the server may ask for it.
                    if(onlineReplays && online)
                        onlineReplays->Kept(std::uint64_t(setup.series),setup.series_game,path);
#endif
                }
            } catch(const std::exception& failure) {
                line+=std::string("not kept (")+failure.what()+")";
            }
            std::fprintf(stderr,"%s\n",line.c_str());
        };
        auto takeReplays=[&] {
            if(!replayTake)return;
            for(int n=0;n<8;++n) {
                const unsigned size=replayTake(nullptr,0);
                if(!size)break;
                std::vector<std::uint8_t> stream(size);
                if(replayTake(stream.data(),size)!=size)break;
                keepReplay(stream);
            }
        };
        // The game closes during a match: what was recorded is kept.
        std::function<void()> replayExit=[&] {
            if(replayFinish)replayFinish();
            takeReplays();
        };
        sReplayExit=&replayExit;
        struct ReplayForPowerOff { ~ReplayForPowerOff() { sReplayExit=nullptr; sReplaySpeedSetter=nullptr; } } replayForPowerOff;
        // Also switched in the menus' DISPLAY page (from the next match).
        auto* configurePerformanceMode=reinterpret_cast<void(*)(bool)>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_performance_mode"));
        {
            if(configurePerformanceMode)
                configurePerformanceMode(launch.settings.performance_mode);
            const std::string line="Performance mode: "+std::string(launch.settings.performance_mode?"on":"off")
                +(launch.settings.performance_mode && !configurePerformanceMode
                    ? " (only antialiasing: this build's game module has no Performance mode)" : "");
            mscharged::platform::SessionLogLine(line.c_str());
            std::fprintf(stderr,"%s\n",line.c_str());
        }
        // [audio] sound levels: like the master volume a host setting,
        // whatever the tweak set; the game module's hooks apply them (again
        // as the overlay's Settings change them).
        void(*configureSoundVolumes)(const int*,int)=nullptr;
        {
            const auto& volumes=launch.settings.sound_volumes;
            configureSoundVolumes=reinterpret_cast<void(*)(const int*,int)>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_sound_volumes"));
            if(configureSoundVolumes)
                configureSoundVolumes(volumes.data(),int(volumes.size()));
            const auto described=mscharged::DescribeSoundVolumes(volumes);
            const std::string line="Sound levels: "+described
                +(described!="original" && !configureSoundVolumes
                    ? " (not applied: this build's game module has no sound levels)" : "");
            mscharged::platform::SessionLogLine(line);
            std::fprintf(stderr,"%s\n",line.c_str());
        }
#if defined(MSCHARGED_HAS_OWN_MUSIC)
        // The player's own songs (issue #186): the files of the music folder
        // in place of the game's music, picked on the OWN MUSIC page.
        std::optional<mscharged::runtime::OwnMusicHost> ownMusic;
        {
            auto snapshot=reinterpret_cast<ChargedMusicSnapshotFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_music_snapshot"));
            auto silence=reinterpret_cast<ChargedConfigureOwnMusicFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_own_music"));
            if(snapshot && silence)
                ownMusic.emplace(host.window,mscharged::PlayerFolder(executableDirectory)/"music",
                    launch.settings,snapshot,silence,
                    [](const std::string& line) { mscharged::platform::SessionLogLine(line); });
            else mscharged::platform::SessionLogLine("Own music: not in this build's game module");
        }
#endif
        // The logo reads RECHARGED (issue #63): always on, whatever the tweak
        // set; RECHARGED_ORIGINAL_LOGO=1 keeps the game's own (a kill switch).
        {
            const char* original=std::getenv("RECHARGED_ORIGINAL_LOGO");
            const bool keepOriginal=original && *original && std::strcmp(original,"0")!=0;
            auto* configureLogo=reinterpret_cast<void(*)(bool)>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_title_logo"));
            if(configureLogo)
                configureLogo(!keepOriginal);
            const std::string line=std::string("Title logo: ")+(keepOriginal ? "original (RECHARGED_ORIGINAL_LOGO)"
                : configureLogo ? "RECHARGED" : "original (this build's game module has no RECHARGED logo)");
            mscharged::platform::SessionLogLine(line);
            std::fprintf(stderr,"%s\n",line.c_str());
        }
        // display.frame_rate: above the original, Aurora
        // presents each frame as the game swaps and paces the next; VI retraces
        // keep their real rate for everything that counts them.
        // display.background_throttle: in play, at most
        // display.background_frame_rate while the window is minimized or,
        // outside Steam's Game Mode, another window has the focus; the
        // original's rate included.
        // The menus' DISPLAY page changes them while the game runs (pacePlay).
        std::optional<mscharged::runtime::HostFramePacing> framePacing;
        auto* configurePacing=reinterpret_cast<void(*)(void(*)())>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_frame_pacing"));
        // The background rate the settings ask for, 0 for none.
        const auto backgroundRateOf=[interactive](const mscharged::Settings& settings,mscharged::FrameRate rate) {
            int backgroundHz=interactive && settings.background_throttle ? settings.background_frame_rate : 0;
            // 60 FPS holds nothing at the original rate.
            if(rate.kind==mscharged::FrameRate::Kind::Original
               && mscharged::BackgroundFrameRate(rate,backgroundHz,0.0)==rate) backgroundHz=0;
            return backgroundHz;
        };
        {
            const auto rate=mscharged::ParseFrameRate(launch.settings.frame_rate).value_or(mscharged::FrameRate{});
            const int backgroundHz=backgroundRateOf(launch.settings,rate);
            std::string line="Frame rate: ";
            if(!configurePacing || !nativeSend)
                line+=rate.kind==mscharged::FrameRate::Kind::Original ? mscharged::DescribeFramePacing(rate,{},0.0)
                    : "original (this build's game module has no frame pacing)";
            else if(rate.kind==mscharged::FrameRate::Kind::Original && !backgroundHz)
                line+=mscharged::DescribeFramePacing(rate,{},0.0);
            else {
                framePacing.emplace(rate,launch.settings.vsync,host.window,configurePacing,backgroundHz,
                    !mscharged::UnderGamescope());
                line+=framePacing->Description();
            }
            if(framePacing && backgroundHz)
                line+="; "+std::to_string(backgroundHz)+" FPS at most in the background";
            mscharged::platform::SessionLogLine(line);
            std::fprintf(stderr,"%s\n",line.c_str());
        }
        // The Discord status (issue #71): the game module reports what the
        // game is doing; the host shows it on this computer's Discord app.
        // A host setting like the sound levels, whatever the tweak set.
        auto presenceSnapshot=reinterpret_cast<ChargedPresenceSnapshotFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_presence_snapshot"));
        // Override retail menus (development switch): the match's pause menu,
        // read after a frame for the host's own drawing of it.
        auto menuSnapshot=reinterpret_cast<ChargedMenuSnapshotFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_menu_snapshot"));
        auto menuTexture=reinterpret_cast<ChargedMenuTextureFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_menu_texture"));
        auto menuTextureObjects=reinterpret_cast<ChargedMenuTextureObjectsFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_menu_texture_objects"));
        auto menuCommand=reinterpret_cast<ChargedMenuCommandFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_menu_command"));
        // Recharged's HUD (tweak patch 0152): what the match's scoreboard
        // shows, read after a frame and drawn by the host with its menus.
        auto hudSnapshot=reinterpret_cast<ChargedHudSnapshotFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_hud_snapshot"));
        auto configureHud=reinterpret_cast<ChargedConfigureHudFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_hud"));
        // The game's LEADERBOARD: mariostrikers.gg's ladder in place of its
        // boards (tweak patch 0101).
        auto menuLadder=reinterpret_cast<ChargedMenuLadderFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_menu_ladder"));
        // The game's online menu: the player's mariostrikers.gg standing in
        // place of their board's (tweak patch 0102).
        auto menuHub=reinterpret_cast<ChargedMenuHubFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_menu_hub"));
        std::optional<mscharged::platform::DiscordPresence> discordPresence;
        std::optional<mscharged::platform::GamePresence> gamePresence;
        const bool discordOwnApplication=!launch.settings.discord_application_id.empty();
        const std::string discordApplication=discordOwnApplication ? launch.settings.discord_application_id
            : std::string(mscharged::build::discord_application_id);
        // Started here and again when the menus' ADVANCED page switches it on.
        auto startDiscord=[&] {
            const bool ownApplication=discordOwnApplication;
            const std::string& application=discordApplication;
            std::string line="Discord status: ";
            if(!launch.settings.discord_status)
                line+="off";
            else if(watcher)
                line+="off (the game that runs from this folder shows it)";
            else if(spectating)
                line+="off (a replay plays)";
            else if(application.empty())
                line+="off (this build has no Discord application)";
            else if(!presenceSnapshot)
                line+="off (this build's game module reports no game state)";
            else {
                mscharged::platform::DiscordPresence::Options options;
                options.application_id=application;
                options.log=[](const std::string& text) {
                    mscharged::platform::SessionLogLine(text);
                    std::fprintf(stderr,"%s\n",text.c_str());
                };
                options.shown=[](const std::optional<mscharged::platform::discord::Activity>& activity) {
                    if(activity)
                        mscharged::platform::Trace("Discord: showing \"%s\" / \"%s\"%s.\n",activity->details.c_str(),
                            activity->state.c_str(),activity->start ? " with a timer" : "");
                };
                discordPresence.emplace(std::move(options));
                const auto started=std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                gamePresence.emplace(release->title,release->region,release->game_id,started);
                line+=std::string("on")+(ownApplication ? " (application from recharged.ini)" : "");
            }
            mscharged::platform::SessionLogLine(line);
            std::fprintf(stderr,"%s\n",line.c_str());
        };
        startDiscord();
        // Enforced updates: a release plays online only while it is the newest
        // release (launcher/online_gate.h). The gate tells the module its
        // verdict; the main menu's Online asks the module (tweak patch 0054).
        // The host keeps it too (OnlineGateState's numbers): its online pages
        // and challenge prompts start nothing online while it is closed.
        std::atomic<int> onlineGateState{0};
        std::unique_ptr<mscharged::launcher::OnlineGate> onlineGate;
        if(auto* configureOnlineGate=spectating ? nullptr : reinterpret_cast<void(*)(int)>(
               mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_online_gate")))
            onlineGate=std::make_unique<mscharged::launcher::OnlineGate>(mscharged::launcher::CurrentBuild(),
                executableDirectory,launch.update_verified,
                [configureOnlineGate,&onlineGateState](mscharged::launcher::OnlineGateState state,
                                                       const std::string& line) {
                    onlineGateState.store(static_cast<int>(state));
                    configureOnlineGate(static_cast<int>(state));
                    mscharged::platform::SessionLogLine(line);
                    std::fprintf(stderr,"%s\n",line.c_str());
                });
        if(spectating) mscharged::platform::SessionLogLine("Online: off (a replay plays)");
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
        // The WFC server's match reports: the online series this computer
        // plays, and the error codes its online menus show, go to the server
        // the game logs in to (online.server).
        auto onlineMatchSnapshot=reinterpret_cast<ChargedOnlineMatchSnapshotFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_online_match_snapshot"));
        const auto onlineComingMatch=reinterpret_cast<ChargedOnlineComingMatchFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_online_coming_match"));
        std::unique_ptr<mscharged::platform::OnlineReports> onlineReports;
        {
            std::string line="Match reports: ";
            const std::string http=mscharged::platform::HttpUnavailable();
            if(launch.settings.online_server.empty())
                line+="off (no online server)";
            else if(spectating)
                line+="off (a replay plays)";
            else if(!onlineMatchSnapshot)
                line+="off (this build's game module records no online matches)";
            else if(!http.empty())
                line+="off ("+http+")";
            else {
                onlineReports=mscharged::platform::OnlineReports::Start(launch.settings.online_server,
                    std::string(release->game_id,4),mscharged::build::version,[](const std::string& text) {
                        mscharged::platform::SessionLogLine(text);
                        std::fprintf(stderr,"%s\n",text.c_str());
                    });
                line+="to "+launch.settings.online_server;
            }
            mscharged::platform::SessionLogLine(line);
            std::fprintf(stderr,"%s\n",line.c_str());
        }
        // The rollback's desync dossiers (desync_dossier.h): kept in
        // data/desyncs until the server has them.
        auto desyncDossier=reinterpret_cast<ChargedDesyncDossierFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_desync_dossier"));
        if(onlineReports&&desyncDossier)onlineReports->KeepDossiers(dataDirectory/"desyncs");
        // The game's WFC login: its GPCM ticket goes with the reports, replays
        // and streams, so the server takes them from any address the network
        // sends them out by.
        const auto reportsLogin=reinterpret_cast<ChargedWfcSnapshotFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_wfc_snapshot"));
        // Recorded matches go to the server too: the reports say this game
        // sends their replays when asked, and its online games stream as they
        // are played while the server takes them.
        const auto nameOnlineSeries=reinterpret_cast<ChargedNameOnlineSeriesFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_name_online_series"));
        if(onlineReports && recordingOnline && nameOnlineSeries) {
            const auto configureLive=reinterpret_cast<ChargedConfigureLiveFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_live"));
            const auto takeLive=reinterpret_cast<ChargedTakeLiveFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_take_live"));
            const bool live=configureLive && takeLive;
            if(live)configureLive(1);
            onlineReports->SetReplays(true);
            onlineReplays=std::make_unique<mscharged::platform::OnlineReplays>(launch.settings.online_server,
                onlineReports->ReplayAnswers(),live ? takeLive : nullptr,[](const std::string& text) {
                    mscharged::platform::SessionLogLine(text);
                    std::fprintf(stderr,"%s\n",text.c_str());
                },onlineReports->Login());
            const std::string line=std::string("Online replays: sent when the server asks")
                +(live ? ", streamed while played" : "");
            mscharged::platform::SessionLogLine(line);
            std::fprintf(stderr,"%s\n",line.c_str());
        }
#endif
        if(axModuleMemory)axModuleMemory->ConfirmLoaded(module);
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
        if(sourceAudio)
            gameAudioHardware=std::make_unique<mscharged::diagnostic::OriginalGameAudioHardware>(*axModuleMemory);
#endif
        // Disc-message images (the loading message and the DVD error screens):
        // the game module only reserves their arrays and the player's own
        // main.dol fills them, as the port ships no game data. Modules without
        // this export still embed their images. A modified main.dol (a
        // Wiimmfi-patched image) is fine: the game never runs it.
        if(auto* discMessages=reinterpret_cast<mscharged::DiscMessageImageStorage>(
               mscharged::platform::FindNativeModuleSymbol(module,"charged_disc_message_image")))
            mscharged::platform::SessionLogLine(mscharged::InstallDiscMessages(
                mscharged::ReadDiscMessages(launch.disc_path,*release),discMessages));
        auto entry=reinterpret_cast<int(*)()>(mscharged::platform::FindNativeModuleSymbol(module,"charged_original_entry"));
        if(!entry)throw std::runtime_error("Original source main export unavailable");
        mscharged::platform::Trace("Entering actual source main with real Aurora %s/FIFO owner and native PI_VI under temporary MAIN_BOOTSTRAP; flow remains incomplete.\n",
                     graphics->label);
#if defined(_WIN32)
        // Its own base unless something had taken that place (#98).
        char moduleBase[24];
        std::snprintf(moduleBase,sizeof(moduleBase),"0x%llx",
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(module)));
        mscharged::platform::SessionLogLine(std::string("Startup: game module loaded at ")+moduleBase
            +", entering the game");
#else
        mscharged::platform::SessionLogLine("Startup: game module loaded, entering the game");
#endif
        std::fflush(nullptr);
        const int result=entry();
        Check(result==85, "Original main selected scene did not complete checkpoint 85");
        // Host AI delivery/starvation observations; they supply no PCM or callback.
        mscharged::platform::BeginNativeAIObservations();
        using ObserveAudio = unsigned(*)();
        using AudioAction = void(*)();
        using AudioIdle = bool(*)();
        auto observeAudio=sourceAudio ? reinterpret_cast<ObserveAudio>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_audio_observe")) : nullptr;
        auto shutdownAudio=sourceAudio ? reinterpret_cast<AudioAction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_audio_shutdown")) : nullptr;
        auto idleAudio=sourceAudio ? reinterpret_cast<AudioIdle>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_audio_idle")) : nullptr;
        auto idleBankReads=sourceAudio ? reinterpret_cast<bool(*)()>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_audio_bank_reads_idle")) : nullptr;
        auto unloadIdleBanks=sourceAudio ? reinterpret_cast<AudioAction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_audio_unload_idle_banks")) : nullptr;
        auto retireAudioPin=sourceAudio ? reinterpret_cast<AudioAction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_audio_retire_silence_pin")) : nullptr;
        if(sourceAudio) {
            Check(observeAudio && shutdownAudio && idleAudio && idleBankReads && unloadIdleBanks && retireAudioPin,
                  "Original audio source observations and retirement exports unavailable");
            // True source predicates, before the first original task/frame.
            Check(observeAudio()==7u,
                  "Original audio owner/initialization/configuration callback incomplete");
            mscharged::platform::Trace("Original main audio: source owner initialized, nlxgs configuration genuinely loaded.\n");
        }
#if defined(MSCHARGED_HAS_ORIGINAL_FRONTEND_RESET)
        if(sourceAudio && nativeSend) {
            terminalVerifier.emplace(*gameAudioHardware,*axModuleMemory,host.window);
            auto removal=terminalVerifier->Policy();
            // The opt-in frame timing log completes before the process ends.
            removal.before_removal=[](void*){
                mscharged::platform::StopFreezeWatch();
                if(sReplayExit && *sReplayExit)(*sReplayExit)();
                const int watchExit=sEndWatch ? sEndWatch() : 0;
                // The last calls get a few seconds; a stuck one doesn't hold the close.
                // A RANKED search stays for the launcher when it opens again.
                if(sCompetitive && *sCompetitive)
                    (*sCompetitive)->KeepQueueForLauncher(mscharged::platform::LauncherReopenOn());
                if(sCompetitive && *sCompetitive && !(*sCompetitive)->StopForExit(std::chrono::seconds(1)))
                    mscharged::platform::SessionLogLine("Competitive: the game closes without waiting for the server");
                mscharged::runtime::FrameTimingLog::FinishForProcessExit();
                mscharged::runtime::LogGraphicsPipelineStats();
                if(watchExit) {
                    mscharged::platform::EndSessionLog("the window opens again for what is watched next");
                    mscharged::platform::TerminateProcessNow(watchExit);
                }
                // The power-off path ends with TerminateProcessNow: hand the last lines to the log and console.
                // [launcher] reopen_after_game starts the launcher first (POSIX: in this process).
                if(!mscharged::platform::ReopenLauncher("original power off, reopening the launcher")) {
                    mscharged::platform::SessionLogLine("=== Session ended (original power off) ===");
                    mscharged::platform::FlushSessionLog();
                }
            };
            mscharged::platform::ConfigureNativeSTMPowerRemoval(removal);
            // The actual source entry/audio predicates and terminal policy now
            // exist. Only this host-window intent was deferred; service/tasks
            // deliver it through unchanged original OSStateTM/ResetTask.
            mscharged::platform::ArmNativeHardwareWindowClose();
        }
#endif
        auto observeBootScript=sourceBoot ? reinterpret_cast<ObserveAudio>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_boot_script_observe")) : nullptr;
        auto bootInstruction=sourceBoot ? reinterpret_cast<int(*)()>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_boot_script_instruction")) : nullptr;
        auto bootPhase=sourceBoot ? reinterpret_cast<int(*)()>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_boot_scene_phase")) : nullptr;
        Check(!sourceBoot || (observeBootScript && bootInstruction && bootPhase),
              "Original authored Boot observation exports unavailable");
        unsigned lastBootFlags=0;
        int lastBootInstruction=-2, lastBootPhase=-2;
        std::chrono::steady_clock::time_point bootLogoStart{};
        bool bootReady=!sourceBoot;
        auto observeBoot = [&] {
            if(!sourceBoot)return;
            const auto flags=observeBootScript();
            const int instruction=bootInstruction(), phase=bootPhase();
            Check((flags & (priorBoot ? 11u : 27u))==(priorBoot ? 11u : 27u),
                  "Original Boot bytecode callback/header or required source owner is incomplete");
            if(phase==3 && lastBootPhase!=3)bootLogoStart=std::chrono::steady_clock::now();
            if(flags!=lastBootFlags || instruction!=lastBootInstruction || phase!=lastBootPhase) {
                mscharged::platform::Trace("Original authored Boot: VM flags%u instruction%d phase%d.\n",flags,instruction,phase);
                std::fflush(stdout);
                lastBootFlags=flags;lastBootInstruction=instruction;lastBootPhase=phase;
            }
            bootReady=flags==31u && phase==4 && idleAudio();
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
            if(bootReady)bootReady=gameAudioHardware->Status().last_active_voices==0;
#endif
        };
        auto frame=reinterpret_cast<void(*)(float)>(mscharged::platform::FindNativeModuleSymbol(module,nativeSend?"charged_original_scene_native_frame":"charged_original_scene_frame"));
        Check(frame,"Same original-main module scene-frame export unavailable");
        auto stopMovie=reinterpret_cast<void(*)()>(mscharged::platform::FindNativeModuleSymbol(module,"charged_original_scene_stop_movie"));
        Check(stopMovie,"Original main movie-stop export unavailable");
        using ObserveSH = std::uint32_t(*)(OriginalSHSnapshot*,std::uint32_t);
        using RequestSH = std::uint32_t(*)();
        auto observeSH=optionsScene ? reinterpret_cast<ObserveSH>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_sh_observe")) : nullptr;
        auto requestSH=optionsScene ? reinterpret_cast<RequestSH>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_original_sh_request_options")) : nullptr;
        Check(!optionsScene || (observeSH && requestSH),
              "Original Options diagnostic requires MSCHARGED_DIAGNOSTIC_FRONTEND_SH_MENUS=ON");
        OriginalSHSnapshot sh{};
        unsigned lastRequest=0;
        int lastScene=-1, lastState=-1;
        bool optionsReady=false;
        bool optionsBoundsReported=false;
        auto observeOptions = [&] {
            if(!optionsScene)return;
            Check(observeSH(&sh,sizeof(sh)) && sh.version==1 &&
                  sh.bytes==sizeof(sh) && sh.stack_depth<=32,
                  "Original SH observation ABI mismatch");
            if(!sh.stack_depth)return;
            const auto& top=sh.stack[sh.stack_depth-1];
            if(top.scene_id!=lastScene || top.resource_state!=lastState) {
                mscharged::platform::Trace("Original SH: scene%d resources%d depth%u, owners%u navigation%u pointers%u.\n",
                    top.scene_id,top.resource_state,sh.stack_depth,sh.owners,
                    sh.navigation_ready,sh.pointer_instances);
                std::fflush(stdout);lastScene=top.scene_id;lastState=top.resource_state;
            }
            optionsReady=top.scene_id==13 && top.resource_state==6 && top.visible &&
                sh.options_initialized && sh.options_state==1 && top.slide_time>=0.2f;
            if(optionsReady && !optionsBoundsReported) {
                for(unsigned i=0;i<3;++i) {
                    const auto& b=sh.buttons[i];
                    mscharged::platform::Trace("Original Options button%u: %.6g..%.6g, %.6g..%.6g; slide%.6g/%.6g, input%u/%u lock%d.\n",
                        i,b.min_x,b.max_x,b.min_y,b.max_y,top.slide_time,top.slide_duration,
                        sh.input_allowed,sh.input_enabled,sh.input_lock_depth);
                }
                std::fflush(stdout);optionsBoundsReported=true;
            }
        };
        // Once a second, after a game frame: the game's state for the Discord status.
        std::chrono::steady_clock::time_point lastPresence{};
        std::optional<mscharged::platform::SetText> presenceSet; // a set's game: its opponent and games
        // Recharged's HUD: the players' names by side and a set's games, as
        // the online match has them (a set's, RANKED's); none: the match's
        // own (the player on their side against the CPU, else the captains).
        struct HudPlayers {
            std::array<std::string,2> names;
            std::array<int,2> wins{};
            int needed=0; // the games the set needs to win (0: no set)
            bool gameSeries=false; // the series is the game's own (RANKED's)
        };
        std::optional<HudPlayers> hudPlayers;
        auto observePresence = [&] {
            if(!discordPresence)return;
            const auto now=std::chrono::steady_clock::now();
            if(now-lastPresence<std::chrono::seconds(1))return;
            lastPresence=now;
            ChargedPresenceSnapshot snapshot{};
            if(!presenceSnapshot(&snapshot,sizeof snapshot))return;
            const auto unixNow=std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            discordPresence->Show(gamePresence->Describe(snapshot,unixNow,presenceSet ? &*presenceSet : nullptr));
        };
        // Once a second, after a game frame: the online series for the match reports.
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
        std::chrono::steady_clock::time_point lastOnlineMatch{};
#endif
        auto observeOnlineMatch = [&] {
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            if(!onlineReports)return;
            // A desync's dossier, after every frame: written before whatever
            // follows the desync. Its series seen first.
            if(desyncDossier){
                static unsigned char dossier[kDesyncDossierMaxBytes];
                if(const unsigned size=desyncDossier(dossier,sizeof dossier)){
                    ChargedOnlineMatchSnapshot snapshot{};
                    if(onlineMatchSnapshot(&snapshot,sizeof snapshot))onlineReports->Observe(snapshot);
                    onlineReports->Dossier(dossier,size);
                }
            }
            const auto now=std::chrono::steady_clock::now();
            if(now-lastOnlineMatch<std::chrono::seconds(1))return;
            lastOnlineMatch=now;
            if(reportsLogin){
                ChargedWfcSnapshot wfc{};
                if(reportsLogin(&wfc,sizeof wfc))
                    onlineReports->Login()->Set(wfc.logged_in ? std::string(wfc.login_ticket) : std::string());
            }
            ChargedOnlineMatchSnapshot snapshot{};
            if(onlineMatchSnapshot(&snapshot,sizeof snapshot))onlineReports->Observe(snapshot);
            // The match that comes, from its captains' choice on: the server
            // tells spectators, and its live stream begins while it loads.
            if(onlineComingMatch){
                ChargedOnlineMatchSnapshot coming{};
                const int phase=onlineComingMatch(&coming,sizeof coming);
                onlineReports->ObserveComing(phase,coming);
            }
            // The recordings of a series' games name it as the reports do.
            if(onlineReplays && nameOnlineSeries && onlineReports->LastModuleSeries())
                nameOnlineSeries(onlineReports->LastModuleSeries(),onlineReports->LastSeriesNumber());
            if(onlineReplays && nameOnlineSeries && onlineReports->ComingModuleSeries())
                nameOnlineSeries(onlineReports->ComingModuleSeries(),onlineReports->ComingSeriesNumber());
#endif
        };
        // Existing actual source GX/state/material/font/view initialization is
        // retained. No host GXInit, source pool restart or fixture font setup.
        AuroraSetViewportPolicy(AURORA_VIEWPORT_FIT);
        unsigned frames=0,draws=0,quiet=0; bool snapshot=false,encoded=false,exit=false,nativePresented=false;
        unsigned fieldSlots[4]{}; std::uint32_t lastRetrace=0; bool retraceKnown=false;
        bool bootLogoCaptured=false;
        const auto start=std::chrono::steady_clock::now(); auto previous=start;
        auto stageStart=start; unsigned resizeStage=0; bool stageAnnounced=false;
        // Original game frames per second, shown only in the optional overlay.
        mscharged::runtime::FrameRateMeter frameRate;
        // The host overlay: the performance overlay (display.fps_overlay) and
        // the messages of the display hotkeys.
        std::optional<mscharged::runtime::HostOverlay> hostOverlay;
        // The window's title says what this run plays after the port's name
        // and build: a replay (a file, or a game the server keeps) or a match
        // watched live.
        const auto setWatchTitle=[&](bool live) {
            if(launch.replay_path.empty()) return;
            const char* kind=live ? mscharged::texts::T("common.window.spectator") : mscharged::texts::T("common.window.replay");
            if(!SDL_SetWindowTitle(host.window,(windowTitle+" - "+kind).c_str()))
                mscharged::platform::SessionLogLine(std::string("Window title: ")+SDL_GetError());
        };
        // Recharged's own texts in the player's language ([interface]
        // language), their characters noted for the fonts: now, and again when
        // the menus' SETTINGS change it.
        const auto loadTexts=[&] {
            const auto language=mscharged::texts::Load(executableDirectory/"assets"/"lang",
                launch.settings.interface_language,mscharged::platform::PcLanguages());
            mscharged::platform::NoteNameGlyphs(mscharged::texts::AllTexts());
            mscharged::platform::SessionLogLine("Interface language: "+language);
            setWatchTitle(watching && watchTicket.game<=0);
            ConfigureTrainingTexts(module,release->game_id);
        };
        if(nativeSend) {
            loadTexts();
            hostOverlay.emplace(executableDirectory/"assets"/"launcher"/"Roboto-Medium.ttf",
                mscharged::launcher::MenuFont(executableDirectory/"assets"/"launcher"),
                launch.settings.fps_overlay ? std::optional(mscharged::runtime::ParseOverlayCorner(
                    launch.settings.fps_overlay_corner).value_or(mscharged::runtime::OverlayCorner::TopRight))
                                            : std::nullopt);
        }
        // display.remember_window: not in Steam's Game Mode, for a window size
        // from the command line or without a settings file.
        std::optional<mscharged::runtime::WindowMemory> windowMemory;
        if(nativeSend && interactive && !resizeCheck && !watcher && launch.settings.remember_window && launch.config.exists
           && launch.width_source!=mscharged::SettingSource::CommandLine && !mscharged::UnderGamescope())
            windowMemory.emplace(host.window,launch.config.path);
        // The 3D resolution the hotkeys step from, for this run.
        std::string renderResolution=launch.settings.resolution;
        // Once a second after a game frame, the network numbers: the overlay's
        // LAT in network sessions and DLY and RB in network matches with
        // rollback; and in those matches at most 60 FPS (kRollbackFrameRate).
        auto netplaySnapshot=reinterpret_cast<ChargedNetplaySnapshotFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_netplay_snapshot"));
        std::chrono::steady_clock::time_point lastNetplay{};
        // Competitive play: with the launcher's session for these settings, the
        // game's WFC login goes to the profile service, the accepted match's
        // rules to the module, and its series' result back to the server.
        auto wfcSnapshot=reinterpret_cast<ChargedWfcSnapshotFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_wfc_snapshot"));
        auto configureCompetitive=reinterpret_cast<ChargedConfigureCompetitiveFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_competitive"));
        // RANKED outside a set: the server's official rules, when it has some.
        auto configureRankedRules=reinterpret_cast<ChargedConfigureRankedRulesFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_ranked_rules"));
        std::optional<mscharged::platform::CompetitiveHost::RankedRules> rankedOfficial;
        std::optional<unsigned> rankedRulesLeft; // ChargedWfcSnapshot::ranked_rules_left seen
        // And the player's mariostrikers.gg ELO, by which RANKED drafts sort
        // the players (tweak patch 0105).
        auto configureRankedElo=reinterpret_cast<ChargedConfigureRankedEloFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_ranked_elo"));
        // And the server's ticket of that ELO, which the player's RANKED draft
        // entry carries (tweak patch 0114).
        auto configureRankedTicket=reinterpret_cast<ChargedConfigureRankedTicketFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_ranked_ticket"));
        std::unique_ptr<mscharged::platform::CompetitiveHost> competitive;
        // With the saved session of the profile server; `off`: why not.
        const auto startCompetitive=[&](std::string& off) {
            return mscharged::platform::CompetitiveHost::Start(launch.settings.profile_server,
                mscharged::platform::ProfileSessionFile(mscharged::DataFolder(executableDirectory),launch.config.path),
                [](const std::string& text) {
                    // On the console and in the log, with the time (at log level
                    // debug the log gives every line its time).
                    const std::string time=mscharged::platform::SessionLogTimes() ? std::string()
                        : mscharged::platform::LogTimeStamp();
                    std::fprintf(stderr,"%s%s\n",time.c_str(),text.c_str());
                },&off);
        };
        sCompetitive=&competitive;
        struct CompetitiveForPowerOff { ~CompetitiveForPowerOff() { sCompetitive=nullptr; } } competitiveForPowerOff;
        {
            std::string off;
            if(watcher)
                off="watching beside the game that runs from this folder";
            else if(spectating)
                off="a replay plays";
            else if(wfcSnapshot && configureCompetitive) competitive=startCompetitive(off);
            else off="this build's game module has no competitive play";
            const auto line=competitive ? "Competitive: on, signed in as "+competitive->PlayerName()
                : "Competitive: off ("+off+")";
            std::fprintf(stderr,"%s\n",line.c_str());
        }
        // A set's game (the launcher's Ready to play!, or a set that went
        // while this game runs): it starts itself into the set's RANKED search
        // with the player's own Mii, and stays open once the set is done.
        auto configureStart=reinterpret_cast<ChargedConfigureCompetitiveStartFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_competitive_start"));
        auto endSet=reinterpret_cast<ChargedCompetitiveEndSetFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_competitive_end_set"));
        // A rematch asked: the game waits for its answer in the main menu.
        auto leaveOnline=reinterpret_cast<ChargedCompetitiveLeaveOnlineFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_competitive_leave_online"));
        // The Recharged Game Menu's Play RANKED: the game goes by itself into a
        // retail RANKED search against anybody, as a set's game into its set's.
        auto startRanked=reinterpret_cast<ChargedStartRankedFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_start_ranked"));
        auto stopRanked=reinterpret_cast<ChargedStopRankedFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_stop_ranked"));
        // The match the RANKED queue found: until its kickoff the game's
        // screens lead back to the main menu when it falls through.
        auto configureQueueMatch=reinterpret_cast<ChargedConfigureQueueMatchFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_queue_match"));
        int rankedStage=CHARGED_SET_NONE;
        std::chrono::steady_clock::time_point rankedChecked{}, rankedSince{}, rankedReminded{};
        // The game's own flag for RANKED online (from its search on, and
        // still on its online menu after the match), as observeRanked saw it
        // last; and whether the game is in RANKED itself.
        bool rankedOnline=false;
        mscharged::runtime::InRanked inRanked;
        // The set's players by their profile names on its RANKED screens (the
        // game shows Mii names): this player's and the opponent's, given while
        // the game plays a set (the module drops them at its end).
        auto configureNames=reinterpret_cast<ChargedConfigureDisplayNamesFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_display_names"));
        std::optional<std::pair<std::u16string,std::u16string>> namesGiven;
        // The set's sides for its replays' stats: each its leader and its
        // second player (a party's partner), this player's side first.
        auto configureTeams=reinterpret_cast<ChargedConfigureDisplayTeamsFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_display_teams"));
        std::optional<std::array<std::u16string,4>> teamsGiven;
        // And their rank and title on mariostrikers.gg, in place of RANKED's
        // rank and record: this player's, then the opponent's; and the
        // titles' colours and glows there.
        auto configureStandings=reinterpret_cast<ChargedConfigureDisplayStandingsFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_display_standings"));
        using Standings=std::pair<std::array<std::u16string,4>,std::array<std::uint32_t,4>>;
        std::optional<Standings> standingsGiven;
        // Outside a set, a RANKED match's: its opponent's WFC profile.
        auto configureRankedOpponent=reinterpret_cast<ChargedConfigureRankedOpponentFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_ranked_opponent"));
        std::optional<unsigned> rankedOpponentGiven;
        auto configureRankedStadium=reinterpret_cast<ChargedConfigureRankedStadiumFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_ranked_stadium"));
        // The flags' atlas (assets/flags/flags.png) as RGBA pixels, read the
        // first time a flag is needed, for the game's RANKED rows.
        struct FlagAtlasImage {
            bool read=false;
            int width=0,height=0;
            std::vector<unsigned char> rgba;
        } flagAtlasImage;
        auto readFlagAtlas=[&]()->const FlagAtlasImage& {
            if(flagAtlasImage.read) return flagAtlasImage;
            flagAtlasImage.read=true;
            const auto path=mscharged::PathUtf8(executableDirectory/"assets"/"flags"/"flags.png");
            SDL_Surface* png=SDL_LoadPNG(path.c_str());
            SDL_Surface* rgba=png ? SDL_ConvertSurface(png,SDL_PIXELFORMAT_RGBA32) : nullptr;
            if(png) SDL_DestroySurface(png);
            if(rgba && rgba->w>0 && rgba->h>0) {
                flagAtlasImage.width=rgba->w;
                flagAtlasImage.height=rgba->h;
                flagAtlasImage.rgba.resize(std::size_t(rgba->w)*std::size_t(rgba->h)*4);
                for(int row=0;row<rgba->h;++row)
                    std::memcpy(flagAtlasImage.rgba.data()+std::size_t(row)*std::size_t(rgba->w)*4,
                                static_cast<const unsigned char*>(rgba->pixels)+std::size_t(row)*std::size_t(rgba->pitch),
                                std::size_t(rgba->w)*4);
            } else
                mscharged::platform::SessionLogLine("Menus: no flags ("+path+" cannot be read): "+SDL_GetError());
            if(rgba) SDL_DestroySurface(rgba);
            return flagAtlasImage;
        };
        // And the players' flags after their names on those screens: the
        // countries given (two capital letters, empty for none).
        auto configureFlags=reinterpret_cast<ChargedConfigureDisplayFlagsFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_display_flags"));
        std::optional<std::pair<std::string,std::string>> flagsGiven;
        // And their Discord pictures in place of their Miis, unless the player
        // switched them off (discord.pictures): downloaded on a thread, fitted
        // into the Mii icon's square on this one as the rows ask for them,
        // and kept for the run (a few players' at most). Not on the Switch: it
        // has no game overlay, whose image cache loads them; the Miis stay.
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        auto configurePictures=reinterpret_cast<ChargedConfigureDisplayPicturesFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_display_pictures"));
        std::deque<std::vector<std::uint8_t>> rowPictures;
        mscharged::overlay::OverlayImageLimits rowPictureLimits;
        rowPictureLimits.textures=16;
        rowPictureLimits.keys=64;
        mscharged::overlay::OverlayImageCache rowPictureCache([&rowPictures](int width,int height,const void* rgba) {
            rowPictures.push_back(mscharged::platform::FitRowPicture(width,height,static_cast<const std::uint8_t*>(rgba)));
            return ImTextureID(rowPictures.size());
        },rowPictureLimits);
        std::pair<const std::uint8_t*,const std::uint8_t*> picturesGiven{};
        // Their rows on the draft screen as Recharged's cards (tweak patch 0136).
        mscharged::runtime::DraftCards draftCards({
            reinterpret_cast<ChargedDraftRowsFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_draft_rows")),
            reinterpret_cast<ChargedShowDraftPicturesFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_show_draft_pictures")),
            menuTexture},executableDirectory/"assets");
#endif
        // A tournament's last game ends with its trophy's ceremony (tweak
        // patch 0076), given for each game of a set that may end it.
        auto configureTrophy=reinterpret_cast<ChargedConfigureTournamentTrophyFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_tournament_trophy"));
        // A tournament set's players take the home side in turn (tweak patch 0079).
        auto configureSetSide=reinterpret_cast<ChargedConfigureSetSideFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_set_side"));
        // A tournament set's game that goes on from one that broke off
        // (tweak patch 0080).
        auto configureSetResume=reinterpret_cast<ChargedConfigureSetResumeFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_set_resume"));
        // At debug level DWC's own reports of the WFC login, matchmaking and
        // NAT negotiation, which the game switches off, go to the log.
        if(launch.settings.log_level=="debug")
            if(auto dwcReport=reinterpret_cast<ChargedConfigureDwcReportFunction>(
                   mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_dwc_report")))
                dwcReport(true);
        if(launch.start_competitive) {
            if(competitive && configureStart
               && configureStart(launch.competitive_mii.data(),unsigned(launch.competitive_mii.size())))
                competitive->PlaySet(launch.competitive_set);
            else {
                const std::string line="Competitive: set "+std::to_string(launch.competitive_set)
                    +" cannot start ("+(competitive ? "this build's game module has no sets" : "competitive play is off")+")";
                std::fprintf(stderr,"%s\n",line.c_str());
            }
        }
        std::chrono::steady_clock::time_point lastCompetitive{};
        // While the game is in its menus: which keys open the online panel, in
        // the top-left corner for a few seconds (set with the overlay; none
        // without it, or once the panel has been opened: hotkeys.panel_hint).
        std::optional<mscharged::runtime::HostOverlay::Hint> panelHint;
        std::chrono::steady_clock::time_point panelHintChecked{};
        // When the game's screen was last asked whether it is the main menu
        // (where the side buttons and the friend news show),
        // and the answer.
        std::chrono::steady_clock::time_point communityChecked{};
        [[maybe_unused]] bool onMainMenu=false;
        // When the input was last told whether a match is played.
        std::chrono::steady_clock::time_point matchChecked{};
#if defined(__SWITCH__)
        std::chrono::steady_clock::time_point loadingChecked{};
#endif
        // The set this game played last, for the card that offers it again.
        std::optional<mscharged::platform::CompetitiveHost::SetEnd> afterSet;
        // The last set this game played with a result (not a tournament's):
        // QUICK PLAY's REMATCH <name>, for the rest of the run.
        std::optional<mscharged::platform::CompetitiveHost::SetEnd> sessionSet;
        // A set started in this game that waits for the main menu or the
        // online menu (the player is somewhere else in the menus).
        bool setStartedHere=false;
        std::chrono::steady_clock::time_point setWaiting{}, setReminded{};
        // The players' buttons are held while a card asks something or the
        // set's game passes its menus unseen.
        bool walkHold=false;
        // Recharged's menus all close (a set going on into the game; set once
        // they exist).
        std::function<void()> closeMenus;
        // Where Recharged's ONLINE opens when the game's online menu comes
        // next (issue #219): QUICK PLAY after RANKED or a set with a random
        // opponent, PRIVATE MATCH after a friend's set (set once the menus
        // exist).
        std::function<void(bool quickPlay)> onlineLanding;
        // A set of the profile server's tournament READY asked for: it goes on
        // from the trophy room (true when `match` is that set's), and back
        // there its page comes again (set once the menus exist).
        std::function<bool(std::int64_t match)> tournamentSetStarts;
        std::function<bool(std::int64_t match,bool over)> tournamentSetEnds;
        // The set on its way is a tournament's (one game a match): its
        // forfeit gives that game up.
        bool tournamentSetOn=false;
        auto holdButtons = [&] { mscharged::platform::SetNativeWpadHold(walkHold); };
        std::optional<mscharged::platform::AlertSound> challengeSound;
        // A challenge's chime at the master volume (not when muted, nor with
        // the notification sound off), and the window flashes while it is in
        // the background.
        auto alert = [&] {
            if(!launch.settings.mute && launch.settings.notification_sound) {
                if(!challengeSound) challengeSound.emplace();
                challengeSound->Play(float(launch.settings.master_volume)/100.0f);
            }
#if !defined(__SWITCH__) // no window to flash on the Switch
            if(host.window && !(SDL_GetWindowFlags(host.window)&SDL_WINDOW_INPUT_FOCUS))
                SDL_FlashWindow(host.window,SDL_FLASH_UNTIL_FOCUSED);
#endif
        };
        auto observeDraft = [&] {
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            if(competitive && nativeSend) draftCards.Service();
#endif
        };
        auto observeCompetitive = [&] {
            if(!competitive)return;
            const auto now=std::chrono::steady_clock::now();
            if(now-lastCompetitive<std::chrono::seconds(1))return;
            lastCompetitive=now;
            ChargedWfcSnapshot wfc{};
            if(!wfcSnapshot(&wfc,sizeof wfc))return;
            ChargedPresenceSnapshot game{};
            const bool known=!watchingHere && presenceSnapshot && presenceSnapshot(&game,sizeof game);
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            // How the online series' games ended: one that broke off is
            // reported with its score then.
            if(onlineMatchSnapshot) {
                ChargedOnlineMatchSnapshot online{};
                if(onlineMatchSnapshot(&online,sizeof online)) competitive->ObserveOnline(online);
            }
#endif
            // A RANKED search the game left for the new official rules
            // (tweak patch 0141): the player searches again by them. As the
            // game's own messages, it stays while the game goes back to its
            // menus (the default time is over before they show).
            if(rankedRulesLeft && *rankedRulesLeft!=wfc.ranked_rules_left) {
                mscharged::platform::SessionLogLine("Competitive: the player is told the RANKED rules changed");
                hostOverlay->ShowMessage(rankedOfficial
                    ? texts::T("menus.messages.ranked_rules_changed",{{"rules",rankedOfficial->name}})
                    : std::string(texts::T("menus.messages.ranked_rules_changed_retail")),now,
                    std::chrono::seconds(8));
            }
            rankedRulesLeft=wfc.ranked_rules_left;
            std::optional<ChargedCompetitiveRules> rules;
            if(competitive->Observe(wfc,known ? &game : nullptr,rules))
                configureCompetitive(rules ? &*rules : nullptr,sizeof(ChargedCompetitiveRules));
            if(configureRankedRules && competitive->TakeRankedRules(rankedOfficial))
                configureRankedRules(rankedOfficial ? &rankedOfficial->rules : nullptr,
                    sizeof(ChargedCompetitiveRules),rankedOfficial ? rankedOfficial->key : 0);
            // The stadium of the RANKED match whose draft this game hosts.
            if(const auto stadium=competitive->TakeRankedStadium(); stadium && configureRankedStadium)
                configureRankedStadium(stadium->opponent,stadium->stadium);
            if(std::optional<std::int64_t> elo; configureRankedElo && competitive->TakeOwnElo(elo))
                configureRankedElo(elo && *elo>=0 && *elo<1000000 ? int(*elo) : -1);
            if(std::optional<mscharged::platform::SignedRankedTicket> ticket;
               configureRankedTicket && competitive->TakeOwnTicket(ticket)) {
                ChargedRankedTicket given{};
                if(ticket) {
                    std::memcpy(given.ticket,ticket->ticket.data(),sizeof given.ticket);
                    std::memcpy(given.key,ticket->key.data(),sizeof given.key);
                }
                configureRankedTicket(ticket ? &given : nullptr,sizeof given);
            }
            const auto set=competitive->CurrentSet();
            if(set) presenceSet=mscharged::platform::SetText{set->opponent,set->won,set->lost,set->games};
            else presenceSet.reset();
            hudPlayers.reset();
            if(wfc.local_side==0 || wfc.local_side==1) {
                const int own=wfc.local_side;
                const auto both=[](const std::string& name,const std::string& partner) {
                    return partner.empty() ? name : name+" & "+partner;
                };
                HudPlayers players;
                if(set) {
                    players.names[own]=both(competitive->PlayerName(),set->partner.name);
                    players.names[1-own]=both(set->opponent,set->opponent_partner.name);
                    players.wins[own]=set->won;
                    players.wins[1-own]=set->lost;
                    players.needed=set->games>1 ? set->games/2+1 : 0;
                    hudPlayers=std::move(players);
                } else if(const auto ranked=competitive->CurrentRanked()) {
                    players.names[own]=ranked->own_name;
                    players.names[1-own]=ranked->their_name;
                    players.gameSeries=true;
                    hudPlayers=std::move(players);
                }
            }
            if(configureNames) {
                std::optional<std::pair<std::u16string,std::u16string>> names;
                if(set) names.emplace(mscharged::platform::ScreenName(competitive->PlayerName()),
                    mscharged::platform::ScreenName(set->opponent));
                // RANKED's: the players by their Discord usernames, once known.
                else if(const auto ranked=competitive->CurrentRanked(); ranked && configureRankedOpponent)
                    names.emplace(mscharged::platform::ScreenName(ranked->own_name),
                        mscharged::platform::ScreenName(ranked->their_name));
                if(names!=namesGiven) {
                    const auto units=[](const std::u16string& name) {
                        return name.empty() ? nullptr : reinterpret_cast<const unsigned short*>(name.c_str());
                    };
                    if(names) configureNames(units(names->first),units(names->second));
                    else configureNames(nullptr,nullptr);
                    namesGiven=std::move(names);
                }
            }
            if(configureTeams) {
                std::optional<std::array<std::u16string,4>> teams;
                if(set) {
                    using mscharged::platform::ScreenName;
                    const std::u16string own=ScreenName(competitive->PlayerName());
                    // A co-op set: the party against the CPU, whose side has no names.
                    if(set->coop)
                        teams=set->led ? std::array{ScreenName(set->opponent),own,std::u16string(),std::u16string()}
                                       : std::array{own,ScreenName(set->opponent),std::u16string(),std::u16string()};
                    else
                        teams=set->led ? std::array{ScreenName(set->partner.name),own,ScreenName(set->opponent),
                                                    ScreenName(set->opponent_partner.name)}
                                       : std::array{own,ScreenName(set->partner.name),ScreenName(set->opponent),
                                                    ScreenName(set->opponent_partner.name)};
                }
                if(teams!=teamsGiven) {
                    const auto units=[&](std::size_t n) {
                        const std::u16string& name=(*teams)[n];
                        return name.empty() ? nullptr : reinterpret_cast<const unsigned short*>(name.c_str());
                    };
                    if(teams) configureTeams(units(0),units(1),units(2),units(3));
                    else configureTeams(nullptr,nullptr,nullptr,nullptr);
                    teamsGiven=std::move(teams);
                }
            }
            if(configureStandings) {
                // A set's players, or outside one a RANKED match's.
                const auto standingsOf=[](const mscharged::platform::MarioStrikersStanding& own,
                                          const mscharged::platform::MarioStrikersStanding& theirs) {
                    const auto ownLook=mscharged::platform::TitleLookOf(own.title_style);
                    const auto theirLook=mscharged::platform::TitleLookOf(theirs.title_style);
                    return Standings{{
                        mscharged::platform::ScreenName(own.RankShown()),mscharged::platform::ScreenName(own.title),
                        mscharged::platform::ScreenName(theirs.RankShown()),mscharged::platform::ScreenName(theirs.title)},{
                        ownLook.colour,ownLook.glow.value_or(kChargedNoTitleGlow),
                        theirLook.colour,theirLook.glow.value_or(kChargedNoTitleGlow)}};
                };
                std::optional<Standings> standings;
                std::optional<unsigned> rankedOpponent; // RANKED's outside a set
                if(set) standings.emplace(standingsOf(set->own_standing,set->opponent_standing));
                else if(const auto ranked=competitive->CurrentRanked(); ranked && configureRankedOpponent) {
                    standings.emplace(standingsOf(ranked->own,ranked->theirs));
                    rankedOpponent=ranked->opponent;
                }
                if(standings!=standingsGiven || rankedOpponent!=rankedOpponentGiven) {
                    const auto units=[&](std::size_t n) {
                        const std::u16string& text=standings->first[n];
                        return text.empty() ? nullptr : reinterpret_cast<const unsigned short*>(text.c_str());
                    };
                    if(standings) configureStandings(units(0),units(1),standings->second[0],standings->second[1],
                                                     units(2),units(3),standings->second[2],standings->second[3]);
                    else configureStandings(nullptr,nullptr,0,kChargedNoTitleGlow,nullptr,nullptr,0,kChargedNoTitleGlow);
                    if(configureRankedOpponent)
                        configureRankedOpponent(rankedOpponent ? 1 : 0,rankedOpponent.value_or(0));
                    standingsGiven=std::move(standings);
                    rankedOpponentGiven=rankedOpponent;
                }
            }
            if(configureFlags) {
                // The same players' flags.
                std::optional<std::pair<std::string,std::string>> countries;
                if(set) countries.emplace(set->own_country,set->opponent_country);
                else if(const auto ranked=competitive->CurrentRanked(); ranked && configureRankedOpponent)
                    countries.emplace(ranked->own_country,ranked->their_country);
                if(countries!=flagsGiven) {
                    // A flag's cell of the atlas, or none.
                    constexpr int width=int(kChargedDisplayFlagWidth),height=int(kChargedDisplayFlagHeight);
                    static_assert(width==mscharged::overlay::kFlagWidth && height==mscharged::overlay::kFlagHeight);
                    const auto cellOf=[&](const std::string& code,std::vector<unsigned char>& pixels)->const unsigned char* {
                        const int cell=code.empty() ? -1 : mscharged::overlay::FlagCell(code);
                        if(cell<0) return nullptr;
                        const FlagAtlasImage& atlas=readFlagAtlas();
                        const int x=cell%mscharged::overlay::kFlagColumns*width,y=cell/mscharged::overlay::kFlagColumns*height;
                        if(x+width>atlas.width || y+height>atlas.height) return nullptr;
                        pixels.resize(std::size_t(width)*height*4);
                        for(int row=0;row<height;++row)
                            std::memcpy(pixels.data()+std::size_t(row)*width*4,
                                        atlas.rgba.data()+(std::size_t(y+row)*std::size_t(atlas.width)+std::size_t(x))*4,
                                        std::size_t(width)*4);
                        return pixels.data();
                    };
                    std::vector<unsigned char> own,opponent;
                    if(countries) configureFlags(cellOf(countries->first,own),cellOf(countries->second,opponent),
                                                 unsigned(width),unsigned(height));
                    else configureFlags(nullptr,nullptr,unsigned(width),unsigned(height));
                    flagsGiven=std::move(countries);
                }
            }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            if(configurePictures) {
                const auto picture=[&](const std::string& url) -> const std::uint8_t* {
                    const ImTextureID id=url.empty() ? ImTextureID(0) : rowPictureCache.Get(url);
                    return id ? rowPictures[std::size_t(id)-1].data() : nullptr;
                };
                std::pair<const std::uint8_t*,const std::uint8_t*> pictures{};
                if(launch.settings.discord_pictures) {
                    // The same players' pictures.
                    if(set) pictures={picture(set->own_avatar),picture(set->opponent_avatar)};
                    else if(const auto ranked=competitive->CurrentRanked(); ranked && configureRankedOpponent)
                        pictures={picture(ranked->own_avatar),picture(ranked->their_avatar)};
                }
                if(pictures!=picturesGiven) {
                    configurePictures(pictures.first,pictures.second);
                    picturesGiven=pictures;
                }
            }
            {
                using Cards=mscharged::runtime::DraftCards;
                const bool avatars=launch.settings.discord_pictures;
                const auto player=[&](const std::string& name,const std::string& country,const std::string& avatar,
                                      const mscharged::platform::MarioStrikersStanding& standing) {
                    return Cards::Player{name,country,avatars ? avatar : std::string(),standing};
                };
                const auto member=[&](const mscharged::platform::CompetitiveHost::SetStatus::Member& of) {
                    return player(of.name,of.country,of.avatar,of.standing);
                };
                if(set)
                    draftCards.SetPlayers(Cards::Players{
                        player(competitive->PlayerName(),set->own_country,set->own_avatar,set->own_standing),
                        player(set->opponent,set->opponent_country,set->opponent_avatar,set->opponent_standing),
                        member(set->partner),member(set->opponent_partner),false,set->players});
                else if(const auto ranked=competitive->CurrentRanked(); ranked && configureRankedOpponent)
                    draftCards.SetPlayers(Cards::Players{
                        player(ranked->own_name,ranked->own_country,ranked->own_avatar,ranked->own),
                        player(ranked->their_name,ranked->their_country,ranked->their_avatar,ranked->theirs)});
                else draftCards.SetPlayers(std::nullopt);
            }
#endif
            // A set that went while this game is in its menus: it goes on into
            // RANKED from the main menu or the online menu, without closing.
            if(const auto start=competitive->TakeSetStart()) {
                if(configureStart
                   && configureStart(launch.competitive_mii.data(),unsigned(launch.competitive_mii.size()))) {
                    competitive->PlaySet(start->match);
                    afterSet.reset();
                    setStartedHere=true;
                    alert();
                    // The menus it was challenged or accepted from close: the
                    // game goes on into the set (a tournament's from the
                    // trophy room, which stays).
                    if(!(tournamentSetStarts && tournamentSetStarts(start->match))) {
                        if(closeMenus) closeMenus();
                        if(onlineLanding) onlineLanding(start->random);
                    }
                    if(hostOverlay)
                        hostOverlay->ShowMessage(texts::T(start->coop ? "menus.coop.set_title"
                                                          : start->viewable ? "menus.messages.set_start_viewable"
                                                                            : "menus.messages.set_start",
                                                      {{"name",start->opponent}}),now);
                } else mscharged::platform::SessionLogLine("Competitive: set "+std::to_string(start->match)
                    +" cannot start here (this build's game module has no sets)");
            }
            // The set's game is done: it stays open, and the card offers the
            // set again.
            if(auto end=competitive->TakeSetEnd()) {
                if(endSet) endSet();
                namesGiven.reset();
                standingsGiven.reset();
                flagsGiven.reset();
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                picturesGiven={};
#endif
                setStartedHere=false;
                using How=mscharged::platform::CompetitiveHost::SetEnd::How;
                const std::string opponent=end->opponent.empty()
                    ? std::string(texts::T("menus.messages.unnamed_opponent")) : end->opponent;
                // Without a game played it has no result, and a stopped set the
                // server no longer keeps cannot be played again: only a message.
                // Only a set with a result (played out or forfeited) has a
                // rematch: one a player left is over, with a message.
                // A tournament's set: no rematch, its page says what comes next.
                const bool result=end->how==How::Over || end->how==How::Forfeited || end->how==How::OpponentForfeited;
                const bool tournamentSet=tournamentSetEnds && tournamentSetEnds(end->match,result);
                if(result && !tournamentSet) sessionSet=*end;
                if(tournamentSet) {
                } else if(end->how==How::Replaced) {
                    // A second Recharged of the player's took the set: this game has no part in it.
                    if(hostOverlay)
                        hostOverlay->ShowMessage(texts::T("menus.messages.set_replaced",{{"name",opponent}}),now);
                } else if(end->coop && (end->how==How::NoResult || end->how==How::Left)) {
                    // Nobody to play against: the partner is on the same team.
                    if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.set_end.stopped"),now);
                } else if(end->how==How::NoResult) {
                    if(hostOverlay)
                        hostOverlay->ShowMessage(texts::T("menus.messages.set_no_result",{{"name",opponent}}),now);
                } else if(end->how==How::Left || end->how==How::OpponentLeft || end->how==How::OpponentGone) {
                    // The opponent's Back, launcher or closed game: a line from
                    // the dressing room.
                    const std::string gone[]={
                        texts::T("menus.set_end.gone_tears",{{"name",opponent}}),
                        texts::T("menus.set_end.gone_crying",{{"name",opponent}}),
                        texts::T("menus.set_end.gone_home",{{"name",opponent}}),
                        texts::T("menus.set_end.gone_lineup",{{"name",opponent}}),
                        texts::T("menus.set_end.gone_kritters",{{"name",opponent}})};
                    if(hostOverlay)
                        hostOverlay->ShowMessage(end->how==How::Left
                            ? texts::T("menus.set_end.you_left_title",{{"name",opponent}})
                            : gone[std::uint64_t(end->match)%std::size(gone)],now);
                } else if(end->how!=How::Over && end->how!=How::Forfeited && end->how!=How::OpponentForfeited
                          && !end->can_play_again) {
                    // A lost connection ends the match without a word of the
                    // game's: its message stays while the game goes back to its menus.
                    if(hostOverlay && end->ConnectionLost())
                        hostOverlay->ShowMessage(texts::T("menus.messages.set_connection_lost",{{"name",opponent}}),now,
                            std::chrono::seconds(8));
                    else if(hostOverlay)
                        hostOverlay->ShowMessage(end->coop ? std::string(texts::T("menus.set_end.stopped"))
                            : texts::T("menus.messages.set_stopped",{{"name",opponent}}),now);
                } else afterSet=std::move(end);
            }
            // The set's game passes its menus unseen: nobody steps into them.
            if(walkHold!=(wfc.set_unseen!=0)) {
                walkHold=wfc.set_unseen!=0;
                holdButtons();
            }
            // Started here and not on its way yet: say where it goes on from
            // (not during a match).
            if(setStartedHere && wfc.set_stage==CHARGED_SET_BOOT && !competitive->InMatch()) {
                if(setWaiting==std::chrono::steady_clock::time_point{}) setWaiting=now;
                else if(hostOverlay && now-setWaiting>=std::chrono::seconds(6)
                        && now-setReminded>=std::chrono::seconds(15)) {
                    setReminded=now;
                    hostOverlay->ShowMessage(texts::T("menus.messages.set_waits"),now);
                }
            } else setWaiting={};
        };
        // A match (not the title screen's demo) is played.
        auto inMatch=[&] {
            ChargedPresenceSnapshot game{};
            return presenceSnapshot && presenceSnapshot(&game,sizeof game) && game.in_match && game.mode!=2;
        };
        // A cup or Striker Challenges run, which the RANKED queue cannot stop.
        auto cupUnderWay=[&] {
            ChargedPresenceSnapshot game{};
            return presenceSnapshot && presenceSnapshot(&game,sizeof game)
                && mscharged::platform::CupOrChallengeUnderWay(game);
        };
        // Play RANKED's way there: the buttons are held while the game passes
        // its menus unseen, and the player hears where it goes on from. Another
        // match started instead calls it off, as a challenge or a search (its
        // STOP is under ONLINE, which the menu does not have in a match).
        auto observeRanked = [&] {
            if(!startRanked || !wfcSnapshot)return;
            const auto now=std::chrono::steady_clock::now();
            if(now-rankedChecked<std::chrono::milliseconds(250))return;
            rankedChecked=now;
            ChargedWfcSnapshot wfc{};
            if(!wfcSnapshot(&wfc,sizeof wfc))return;
            rankedOnline=wfc.ranked_online!=0;
            if(wfc.ranked_stage!=rankedStage) {
                if(rankedStage!=CHARGED_SET_NONE && wfc.ranked_stage==CHARGED_SET_NONE)
                    mscharged::platform::SessionLogLine("Ranked: the game is in RANKED (or the way there stopped)");
                rankedStage=wfc.ranked_stage;
                rankedSince=now;
            }
            if(walkHold!=(wfc.set_unseen!=0)) {
                walkHold=wfc.set_unseen!=0;
                holdButtons();
            }
            if(rankedStage==CHARGED_SET_BOOT && stopRanked && inMatch()) {
                stopRanked();
                rankedStage=CHARGED_SET_NONE;
                mscharged::platform::SessionLogLine("Ranked: the way to RANKED stopped (the player started another match)");
                if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.messages.ranked_match_started"),now);
            }
            if(rankedStage==CHARGED_SET_BOOT && hostOverlay && now-rankedSince>=std::chrono::seconds(6)
               && now-rankedReminded>=std::chrono::seconds(15)) {
                rankedReminded=now;
                hostOverlay->ShowMessage(texts::T("menus.messages.ranked_waits"),now);
            }
        };
        // A question over everything (the menus' prompt page): a challenge
        // (accept, and the set starts in this game; or decline), or after a set
        // the same set again (a rematch, or Ready to play! again for one that
        // stopped; or not now).
        // The RANKED queue's cards come after AfterSet: an opponent found
        // (the game accepted for the player, the opponent's game still to
        // answer), the way out of an offline match, and when there is no
        // match (any more): stay in the queue, or leave it? Last, the queue's
        // question before a cup or the Striker Challenges (or its word at a
        // match of players at one PC).
        enum class CardKind { None, Challenge, AfterSet, QueueAccepted, QueueGoing, QueueFled, QueueStart };
        CardKind cardKind=CardKind::None;
        std::int64_t cardMatch=0;
        std::chrono::steady_clock::time_point cardSince{}; // since when it asks this
        // What it asks, and the answer (1 its first button, 2 the second, 0
        // none yet).
        struct CardPrompt {
            enum class Kind { Challenge, Rematch, SetOver, SetStopped, QueueAccepted, QueueGoing, QueueFled,
                              QueueStart } kind=Kind::Challenge;
            bool shown=false;
            int answer=0;
            std::string opponent, rules, reason;
            std::string title;  // a stopped set's own title, or empty
            std::string kicker; // a stopped set's own kicker, or empty
            std::string primary, note; // a stopped set's first button and its note, or empty
            std::string avatar; // the opponent's Discord picture (URL), or empty
            std::string mii;    // their Mii's record (base64), or empty
            bool random=false;  // a search for a random opponent asks the player
            bool coop=false;    // a co-op set against the CPU (`opponent` the partner)
            bool hasScore=false;
            int won=0, lost=0, games=0;
            // Whose turn the set is, or its rematch would be: 1 the player's,
            // 0 the opponent's, -1 not said; `pick`: the first answer picks the
            // stadium (a rematch that is the player's turn), `stadium` so far.
            int turn=-1;
            bool pick=false;
            std::string stadium;
            // The challenger lets anyone watch the set: the accept says
            // whether the player does too. `rematches`: the first answer asks
            // for a rematch, which says so for the player.
            bool viewable=false;
            bool rematches=false;
            // A partner's set (2v2): their leader's name, who answers for
            // both; the card then has one button and says so.
            std::string leader;
            // The RANKED queue's: whether it came over a match, whether the
            // player took this match with TAKE IT (else the connection's
            // screen in RANKED asks them), and why there is no match
            // (CompetitiveHost::TakeQueueNotice).
            bool inMatch=false;
            bool took=false;
            std::string fled;
            // QueueStart's: what starts (2 the cup, 3 the Striker
            // Challenges, 4 a match of players at one PC).
            int start=0;
        } cardPrompt;
        // Counts the prompts asked: the menus get a new one only when it changes.
        int cardPromptVersion=0;
        // The RANKED queue (servers from 1.3.43): the server has it; why the
        // last match didn't happen (CompetitiveHost::TakeQueueNotice), until
        // the player said whether they stay in the queue; both accepted,
        // the game still to go (out of an offline match first, its next try
        // to quit it); a card of it paused an offline match, which goes on
        // once it is gone (queueResume: now).
        bool queueServer=false;
        std::optional<std::string> queueFled;
        bool queueGo=false, queuePaused=false, queueResume=false;
        // No question at an offer: the game accepts it for the player
        // (queueAnswered: when it last did, again after a while without the
        // server's word), and the connection's screen in RANKED asks them.
        // Not who took the match with TAKE IT, here or in the launcher that
        // started the game for it (queueTook): that was their yes, the
        // screen asks them only on a poor connection.
        bool queueTook=launch.queue_took;
        std::optional<std::chrono::steady_clock::time_point> queueAnswered;
        std::chrono::steady_clock::time_point queueQuitNext{};
        // TAKE IT of someone in the game's own RANKED search (servers from
        // 1.3.44; or the launcher's, which started the game for it): the game
        // goes to RANKED, out of an offline match first (its next try to quit
        // it).
        bool searchGo=launch.start_ranked;
        std::chrono::steady_clock::time_point searchQuitNext{};
        // The game's way to the match of the queue's offer (queue_walk.h),
        // from both players' ACCEPT to its kickoff, or until the game is back;
        // the opponent's profile as the module was told; and what the game
        // said last (observeNetplay): RANKED's search or what follows it
        // shows, the match fell through (how often, and why, once each).
        mscharged::runtime::QueueWalk queueWalk;
        bool queueMet=false; // the two games met: the player heard it
        unsigned queueOpponent=0;
        bool rankedFlow=false;
        unsigned queueFailures=0;
        int queueFailure=0;
        // The question before the main menu's cup or Striker Challenges
        // (their press taken while queued, tweak patch 0148), or the word at
        // a match of players at one PC (queueCouchSeen: said once a match);
        // the item to press once the queue was left for it.
        std::optional<int> queueStart, queuePress;
        bool queueCouchSeen=false;
        // The player's party (2v2) as the feed last had it (see below); in
        // one, the sets the player starts ask every computer READY first.
        std::optional<mscharged::platform::ProfileParty> partyNow;
        auto partyReadyCheck=[&] { return partyNow && partyNow->InParty(); };
        // A rematch the player asks for on the card after a set: the game
        // leaves the online menus for the main menu and waits there; the box
        // in the corner says for whom and how long
        // (CompetitiveHost::PendingRequest), the end comes as a message.
        auto askRematch=[&](std::int64_t match,const std::string& stadium,const std::string& opponent) {
            competitive->PlayAgain(match,true,stadium,opponent,partyReadyCheck());
            if(leaveOnline) leaveOnline();
        };
        // "2:05".
        const auto clockText=[](long long seconds) {
            return std::to_string(seconds/60)+(seconds%60<10 ? ":0" : ":")+std::to_string(seconds%60);
        };
        // What the player waits for, as the box and QUICK PLAY say it: a
        // small title, and for whom and how long (a search: since when).
        struct RequestWords { std::string title, text; };
        auto describeRequest=[&](const mscharged::platform::CompetitiveHost::PendingAsk& asked,
                                 std::chrono::steady_clock::time_point now) {
            using Kind=mscharged::platform::CompetitiveHost::RequestKind;
            namespace texts=mscharged::texts;
            if(asked.kind==Kind::Search) {
                const long long seconds=std::max<long long>(0,
                    std::chrono::floor<std::chrono::seconds>(now-asked.since).count());
                return RequestWords{texts::T("menus.status.search_title"),
                                    texts::T("menus.status.search_running",{{"time",clockText(seconds)}})};
            }
            const std::string name=asked.opponent.empty()
                ? std::string(texts::T("menus.messages.unnamed_opponent")) : asked.opponent;
            const std::string left=std::to_string(std::max<long long>(0,
                std::chrono::ceil<std::chrono::seconds>(asked.deadline-now).count()));
            return asked.kind==Kind::Challenge
                ? RequestWords{texts::T("menus.status.challenge_title"),
                               texts::T("menus.status.challenge_waiting",{{"name",name},{"seconds",left}})}
                : RequestWords{texts::T("menus.status.rematch_title"),
                               texts::T("menus.status.rematch_waiting",{{"name",name},{"seconds",left}})};
        };
        // The RANKED queue as the box in the corner says it.
        auto describeQueue=[&](const mscharged::platform::CompetitiveHost::QueueStatus& queue,
                               std::chrono::steady_clock::time_point now) {
            using State=mscharged::platform::CompetitiveHost::QueueStatus::State;
            namespace texts=mscharged::texts;
            // (An offer is accepted for the player at once; the opponent's
            // game answers by itself too.)
            const bool both=queue.accepted && queue.opponent_accepted;
            if(queue.state==State::Offered && !both)
                return RequestWords{texts::T("menus.status.queue_title"),texts::T("menus.status.queue_found_soon")};
            if(queue.state==State::Offered || queue.state==State::Going)
                return RequestWords{texts::T("menus.status.queue_title"),texts::T("menus.status.queue_going")};
            const long long seconds=std::max<long long>(0,
                std::chrono::floor<std::chrono::seconds>(now-queue.since).count());
            return RequestWords{texts::T("menus.status.queue_title"),
                                texts::T("menus.status.queue_searching",{{"time",clockText(seconds)}})};
        };
        std::chrono::steady_clock::time_point rematchShown{};
        // The card about friends (FriendNews: requests to answer, the
        // player's accepted), its SHOW opening FRIEND LIST.
        std::optional<mscharged::runtime::HostOverlay::Status> friendBox;
        // The player comes back to the main menu: the news cards (which fade
        // out) show again, while they are news.
        bool wasOnMainMenu=false;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        // RECHARGED_CAPTURE_ONLINE=request's box: since when, and cancelled.
        std::chrono::steady_clock::time_point sampleRequestSince{};
        bool sampleRequestCancelled=false;
#endif
        // Online play waits for an update (the gate above): a prompt's answer
        // that would start a set (accept, rematch, play again) is not offered.
        auto onlineLocked=[&] {
            return onlineGateState.load()!=static_cast<int>(mscharged::launcher::OnlineGateState::Open);
        };
        bool netplaySession=false; // connected to the other machine (observeNetplay)
        // Someone waits in the RANKED queue, and the player could play them
        // now: TAKE IT, on the card in the corner and on the pages, says yes
        // to that, and only the one who waits is still asked. Else someone in
        // the game's own RANKED search (`searching`; a game before the queue,
        // servers from 1.3.44), whom the queue never offers, also beside the
        // player's own wait in the queue: TAKE IT leaves the queue and goes
        // to RANKED, where the two meet. Not while the player waits for a
        // challenge of their own, in a network match or a set, nor in a match
        // of players at one PC (none is offered then), nor in RANKED itself.
        struct RankedToTake {
            bool searching=false;
            mscharged::platform::CompetitiveHost::QueueWaiting who;
        };
        auto rankedToTake=[&]()->std::optional<RankedToTake> {
            if(!competitive || !competitive->QueueServer() || !startRanked || rankedStage!=CHARGED_SET_NONE
               || inRanked.On() || searchGo || netplaySession || queueCouchSeen || queueFled || onlineLocked()
               || competitive->PendingRequest() || competitive->CurrentSet() || competitive->RankedTicketMissing()
               || competitive->RankedNeedsSiteProfile() || cupUnderWay())
                return std::nullopt;
            if(const auto waiting=competitive->OthersWaiting()) return RankedToTake{false,*waiting};
            if(const auto searching=competitive->OthersSearching()) return RankedToTake{true,*searching};
            return std::nullopt;
        };
        // "Someone wants to play RANKED · waiting 2:05".
        auto describeToTake=[&](const RankedToTake& other,std::chrono::steady_clock::time_point now) {
            const long long seconds=std::max<long long>(0,
                std::chrono::floor<std::chrono::seconds>(now-other.who.since).count());
            return RequestWords{mscharged::texts::T("menus.status.waiting_title"),
                                mscharged::texts::T("menus.status.waiting_text",{{"time",clockText(seconds)}})};
        };
        auto serviceChallengeCard = [&](std::chrono::steady_clock::time_point now) {
            if(!competitive || !hostOverlay)return;
            if(const auto notice=competitive->TakeNotice()) hostOverlay->ShowMessage(*notice,now);
            const auto invitation=competitive->PendingInvitation();
            // The RANKED queue: no match (any more), both accepted.
            using QueueState=mscharged::platform::CompetitiveHost::QueueStatus::State;
            const auto queue=competitive->CurrentQueue();
            if(auto fled=competitive->TakeQueueNotice()) {
                queueFled=*fled;
                mscharged::platform::SessionLogLine("Ranked queue: no match ("+*fled
                    +"); the player is asked whether they stay in the queue");
            }
            if(competitive->TakeQueueGo()) {
                queueGo=true;
                queueFled.reset();
                mscharged::platform::SessionLogLine("Ranked queue: both accepted the offer; off to RANKED");
            }
            // (Not asked any more: out of the queue, the next offer is there,
            // or their games play all the same.)
            if(!queue || queue->state==QueueState::Offered || (netplaySession && inMatch())) queueFled.reset();
            if(!queue || queue->state!=QueueState::Going) queueGo=false;
            // The question without the queue (left meanwhile): the cup or the
            // Challenges go on at once; on the way to RANKED, nothing starts.
            if(queueStart && (!queue || queue->state==QueueState::Going)) {
                if(!queue && *queueStart!=4) queuePress=*queueStart;
                queueStart.reset();
            }
            const bool playing=inMatch();
            // Waiting again (a match that fell through, and the player
            // stayed): the next match is not one they took.
            if(queue && queue->state==QueueState::Waiting) queueTook=false;
            // An offer: accepted for the player at once, chimed for (again
            // after 5 seconds without the server's word). Who took it with
            // TAKE IT accepted already.
            if(!queue || queue->state!=QueueState::Offered || queue->accepted) queueAnswered.reset();
            else if(!queueAnswered || now-*queueAnswered>=std::chrono::seconds(5)) {
                const bool first=!queueAnswered;
                queueAnswered=now;
                if(onlineLocked()) {
                    // (Online play waits for an update: no RANKED match.)
                    competitive->AnswerQueue(false);
                    mscharged::platform::SessionLogLine("Ranked queue: an opponent found while online play waits for "
                                                        "an update; out of the queue");
                    hostOverlay->ShowMessage(mscharged::texts::T("menus.messages.queue_left"),now);
                } else {
                    competitive->AnswerQueue(true);
                    if(first) {
                        mscharged::platform::SessionLogLine(std::string("Ranked queue: an opponent found; accepted for "
                            "the player, the connection's screen asks them")+(playing ? " (the match pauses)" : ""));
                        alert();
                    }
                }
            }
            CardKind kind=CardKind::None;
            std::int64_t match=0;
            const bool queueReady=queue && queue->opponent_accepted;
            if(queue && queue->state==QueueState::Offered) {
                // Accepted for the player (or by their TAKE IT): the
                // opponent's game, then the server's word still to come.
                kind=!queueReady ? CardKind::QueueAccepted : playing ? CardKind::QueueGoing : CardKind::None;
                match=-1;
            } else if(queue && queue->state==QueueState::Going && playing) {
                kind=CardKind::QueueGoing;
                match=-1;
            } else if(queueFled && !netplaySession) {
                // (Once their games' connection is closed.)
                kind=CardKind::QueueFled;
                match=-1;
            } else if(queueStart) {
                kind=CardKind::QueueStart;
                match=-1-*queueStart;
            } else if(invitation) {
                // A challenge (their rematch, too) takes the place of the
                // card that offers the last set again.
                kind=CardKind::Challenge;
                match=invitation->match;
                afterSet.reset();
            } else if(afterSet && !competitive->InMatch()) {
                // The last set again, once back in the menus.
                kind=CardKind::AfterSet;
                match=afterSet->match;
            }
            if(kind!=cardKind || match!=cardMatch) {
                // The stadium the player was picking for the rematch, which
                // the opponent's rematch (their invitation) takes over.
                const std::string picking=cardKind==CardKind::AfterSet && cardPrompt.pick ? cardPrompt.stadium
                    : std::string();
                // The queue's cards gone: the match they paused goes on.
                if(cardKind>=CardKind::QueueAccepted && kind<CardKind::QueueAccepted && queuePaused) {
                    queueResume=playing && !queueGo;
                    queuePaused=false;
                }
                cardKind=kind;
                cardMatch=match;
                cardSince=now;
                cardPrompt=CardPrompt{};
                cardPrompt.shown=kind!=CardKind::None;
                ++cardPromptVersion;
                if(kind>=CardKind::QueueAccepted) {
                    cardPrompt.kind=kind==CardKind::QueueAccepted ? CardPrompt::Kind::QueueAccepted
                        : kind==CardKind::QueueGoing              ? CardPrompt::Kind::QueueGoing
                        : kind==CardKind::QueueFled               ? CardPrompt::Kind::QueueFled
                                                                  : CardPrompt::Kind::QueueStart;
                    cardPrompt.inMatch=playing;
                    cardPrompt.took=queueTook;
                    cardPrompt.fled=queueFled ? *queueFled : std::string();
                    cardPrompt.start=queueStart ? *queueStart : 0;
                    if(playing) queuePaused=true;
                } else if(kind==CardKind::Challenge) {
                    cardPrompt.kind=invitation->rematch ? CardPrompt::Kind::Rematch : CardPrompt::Kind::Challenge;
                    cardPrompt.random=invitation->random;
                    cardPrompt.opponent=invitation->from;
                    cardPrompt.avatar=invitation->avatar;
                    cardPrompt.mii=invitation->mii;
                    cardPrompt.rules=invitation->rules;
                    cardPrompt.turn=invitation->turn;
                    cardPrompt.viewable=invitation->viewable;
                    cardPrompt.pick=invitation->rematch && invitation->turn==1;
                    cardPrompt.stadium=cardPrompt.pick && !picking.empty() ? picking : invitation->stadium;
                    mscharged::platform::SessionLogLine("Competitive: "+invitation->from
                        +(invitation->rematch ? " wants a rematch" : " challenges you")
                        +" (match "+std::to_string(match)+(invitation->viewable ? ", for anyone to watch)" : ")"));
                    alert();
                } else if(kind==CardKind::AfterSet) {
                    using How=mscharged::platform::CompetitiveHost::SetEnd::How;
                    const auto& end=*afterSet;
                    const std::string opponent=end.opponent.empty()
                        ? std::string(texts::T("menus.messages.unnamed_opponent")) : end.opponent;
                    namespace texts=mscharged::texts;
                    // A set with a result: its rematch is the other player's turn.
                    if(end.how==How::Over || end.how==How::Forfeited || end.how==How::OpponentForfeited) {
                        cardPrompt.turn=end.rematch_turn;
                        cardPrompt.pick=end.rematch_turn==1;
                        cardPrompt.stadium=end.stadium;
                        cardPrompt.rematches=!end.coop;
                    }
                    if(end.how==How::Over) {
                        cardPrompt.kind=CardPrompt::Kind::SetOver;
                    } else if(end.how==How::Forfeited || end.how==How::OpponentForfeited) {
                        // A set given up in its match: over, for the one who stayed.
                        const bool mine=end.how==How::Forfeited;
                        cardPrompt.kind=CardPrompt::Kind::SetStopped;
                        if(!mine) cardPrompt.kicker=texts::T("menus.set_end.opponent_forfeited_kicker");
                        cardPrompt.title=mine ? texts::T("menus.set_end.forfeited_title",{{"name",opponent}})
                            : texts::T("menus.set_end.opponent_forfeited_title",{{"name",opponent}});
                        cardPrompt.reason=mine ? std::string(texts::T("menus.set_end.forfeited_reason"))
                            : texts::T("menus.set_end.opponent_forfeited_reason",{{"name",opponent}});
                        cardPrompt.primary=texts::T("menus.set_end.rematch");
                        cardPrompt.note=texts::T("menus.set_end.rematch_note",{{"name",opponent}});
                    } else {
                        // A set that stopped before its games met and that the
                        // server keeps: it waits, and Not now calls it off.
                        cardPrompt.kind=CardPrompt::Kind::SetStopped;
                        if(!end.coop) cardPrompt.title=texts::T("menus.set_end.stopped_title",{{"name",opponent}});
                        cardPrompt.reason=end.ConnectionLost() ? texts::T("menus.set_end.connection_lost_reason",{{"name",opponent}})
                            : end.how==How::Failed ? std::string(texts::T("menus.set_end.failed_reason"))
                            : texts::T("menus.set_end.not_ready_reason",{{"name",opponent}});
                        cardPrompt.primary=texts::T("menus.set_end.play_again");
                        cardPrompt.note=texts::T("menus.set_end.play_again_call_off_note",{{"name",opponent}});
                    }
                    cardPrompt.opponent=opponent;
                    cardPrompt.avatar=end.opponent_avatar;
                    cardPrompt.mii=end.opponent_mii;
                    cardPrompt.hasScore=end.how==How::Over || end.won+end.lost>0;
                    cardPrompt.won=end.won;
                    cardPrompt.lost=end.lost;
                    cardPrompt.games=end.games;
                    cardPrompt.leader=end.leader;
                    cardPrompt.coop=end.coop;
                }
            }
            if(kind==CardKind::None)return;
            // The prompt's buttons (B or BACK: the second, but the queue's
            // question whether to stay). A press the player began before the
            // card came up answers nothing: the card stays.
            if(!cardPrompt.answer)return;
            const int answered=cardPrompt.answer;
            // Locked, the prompt's one button is its second answer (buildPrompt).
            const bool accept=cardPrompt.answer==1 && !onlineLocked() && cardPrompt.leader.empty();
            cardPrompt.answer=0;
            if(now-cardSince<std::chrono::milliseconds(700))return;
            // Waiting for the opponent, or on the way out of a match: its one
            // button leaves the queue (B does nothing: it only takes seconds).
            if(kind==CardKind::QueueAccepted || kind==CardKind::QueueGoing) {
                if(answered==1) {
                    competitive->LeaveQueue();
                    mscharged::platform::SessionLogLine("Ranked queue: left on the offer's card");
                    hostOverlay->ShowMessage(texts::T("menus.messages.queue_left"),now);
                }
                return;
            }
            // No match (any more): the first answer (B too) stays in the
            // queue, the second leaves it.
            if(kind==CardKind::QueueFled) {
                queueFled.reset();
                if(answered==1) competitive->StayInQueue(std::string(release->game_id,4));
                else competitive->LeaveQueue();
                mscharged::platform::SessionLogLine(answered==1 ? "Ranked queue: STAY IN THE QUEUE"
                    : "Ranked queue: LEAVE THE QUEUE");
                hostOverlay->ShowMessage(answered==1 ? texts::T("menus.messages.queue_joined_auto")
                    : texts::T("menus.messages.queue_left"),now);
                return;
            }
            // Before the cup or the Striker Challenges: the first answer
            // leaves the queue and starts it, the second (B too) stays in the
            // queue on the main menu. At a match of players at one PC: PLAY
            // ON (B too), in the queue.
            if(kind==CardKind::QueueStart) {
                const int item=*queueStart;
                queueStart.reset();
                if(item!=4 && answered==1) {
                    competitive->LeaveQueue(item==2 ? "cup" : "challenge");
                    queuePress=item;
                    hostOverlay->ShowMessage(texts::T("menus.messages.queue_left"),now);
                } else if(item!=4) {
                    mscharged::platform::SessionLogLine(std::string("Ranked queue: stays; the ")
                        +(item==2 ? "cup" : "Striker Challenges")+" not started");
                }
                return;
            }
            if(kind==CardKind::Challenge) {
                competitive->Answer(cardMatch,accept,cardPrompt.pick ? cardPrompt.stadium : std::string());
                hostOverlay->ShowMessage(accept ? texts::T("menus.messages.challenge_accepted")
                    : texts::T("menus.messages.challenge_declined"),now);
                return;
            }
            using How=mscharged::platform::CompetitiveHost::SetEnd::How;
            // A set with a result goes again as a rematch (a new challenge);
            // one that only stopped, by Ready to play! again.
            const How how=afterSet->how;
            const bool rematch=how==How::Over || how==How::Forfeited || how==How::OpponentForfeited;
            const std::string opponent=afterSet->opponent.empty()
                ? std::string(texts::T("menus.messages.unnamed_opponent")) : afterSet->opponent;
            if(accept && rematch) askRematch(cardMatch,cardPrompt.pick ? cardPrompt.stadium : std::string(),opponent);
            else if(accept) {
                competitive->PlayAgain(cardMatch,false);
                hostOverlay->ShowMessage(texts::T("menus.messages.ready_again",{{"name",opponent}}),now);
            } else if((how==How::CalledOff || how==How::Failed) && cardPrompt.leader.empty()) {
                // Not now: the stopped set is called off, so neither player
                // keeps it and both can take another challenge at once.
                competitive->CallOff(cardMatch);
            }
            afterSet.reset();
        };
        int netplaySilence=0; // how long the other machine is out of reach, in ms, or 0
        unsigned questions=0, searchesOn=0; // as the snapshot last counted them
        mscharged::runtime::NetplayReport netplayReport;
        auto observeNetplay = [&] {
            const auto now=std::chrono::steady_clock::now();
            inRanked.See(rankedOnline,rankedOnline && (rankedStage!=CHARGED_SET_NONE || rankedFlow || netplaySession
                                                       || inMatch()),now);
            if((!hostOverlay && !framePacing) || !netplaySnapshot)return;
            netplayReport.Frame(now);
            if(now-lastNetplay<std::chrono::seconds(1))return;
            lastNetplay=now;
            ChargedNetplaySnapshot snapshot{};
            if(!netplaySnapshot(&snapshot,sizeof snapshot))return;
            netplaySession=snapshot.network!=0;
            rankedFlow=snapshot.ranked_flow!=0;
            if(snapshot.queue_failures!=queueFailures) {
                queueFailures=snapshot.queue_failures;
                queueFailure=snapshot.queue_failure;
            }
            if(const auto line=netplayReport.Read(snapshot,now)) mscharged::platform::SessionLogLine(*line);
            // An opponent is found, and the match needs this player's ACCEPT
            // (issue #249): who looks elsewhere hears it, and Recharged's
            // menus make room for the game's question.
            if(snapshot.questions!=questions) {
                questions=snapshot.questions;
                if(closeMenus) closeMenus();
                alert();
            }
            if(snapshot.searches_on!=searchesOn) {
                searchesOn=snapshot.searches_on;
                if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.messages.ranked_not_accepted"),now,
                    std::chrono::seconds(8));
            }
            if(framePacing && framePacing->SetRollbackCap(snapshot.rollback!=0)) {
                const auto line="Frame rate: "+framePacing->Description();
                mscharged::platform::SessionLogLine(line);
                std::fprintf(stderr,"%s\n",line.c_str());
            }
            // The other machine is out of reach (it sends a sign of life each
            // second): a match waits for it until the connection closes.
            constexpr int kSilent=3000;
            const int silence=snapshot.network && snapshot.silence_ms>=kSilent ? snapshot.silence_ms : 0;
            if((silence!=0)!=(netplaySilence!=0)) {
                const auto seconds=std::to_string((silence ? silence : netplaySilence)/1000)+" s";
                const auto line="Network: "+(silence ? "nothing from the other player for "+seconds
                    : snapshot.network ? "the other player is back after "+seconds
                    : "the connection closed, the other player silent for "+seconds);
                mscharged::platform::SessionLogLine(line);
                std::fprintf(stderr,"%s\n",line.c_str());
            }
            netplaySilence=silence;
            if(!hostOverlay)return;
            if(silence) {
                const auto set=competitive ? competitive->CurrentSet() : std::nullopt;
                hostOverlay->ShowMessage(texts::T("menus.messages.connection_waiting",{
                    {"name",set ? set->opponent : std::string(texts::T("menus.messages.unnamed_opponent"))},
                    {"seconds",std::to_string(std::max(0,snapshot.silence_limit_ms-silence+999)/1000)}}),now);
            }
            mscharged::runtime::HostOverlay::Network network;
            network.session=snapshot.network!=0;
            if(snapshot.round_trip_ms>=0)network.latency_ms=snapshot.round_trip_ms;
            network.rollback=snapshot.rollback!=0;
            if(network.rollback){
                network.delay_ms=snapshot.input_delay_ms;
                network.rollback_frames=snapshot.predicted_steps;
            }
            hostOverlay->SetNetwork(network);
        };
        // The input of Recharged's menus (F1 or HOME): online the game goes
        // on; in an offline match in play opening them presses the game's pause.
        // The players point at its pages as at the game's menus (the same
        // pointer centre as the mouse's camera).
        std::optional<mscharged::runtime::MenuInput> menuInput;
        // (None while a replay plays: they pause an offline match, and their
        // pages go online.)
        if(hostOverlay && interactive && !spectating) {
            menuInput.emplace(host.window,desktop.kpad_sensor_height);
            menuInput->SetPauseRule([&] {
                ChargedPresenceSnapshot game{};
                if(netplaySession || !presenceSnapshot || !presenceSnapshot(&game,sizeof game))return false;
                // Not online, nor the title screen's demo (mode 2), nor with the
                // computer playing both teams (none of this machine's pads pause).
                if(!game.in_match || game.online || game.mode==2 || !game.human_sides)return false;
                // Paused already (its pause menu is open), and only in play.
                if(game.match_menu)return false;
                return game.game_state==1 || game.game_state==5 || game.game_state==6; // kick-off, play, overtime
            });
        }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        // The menus' online pages (the player's set, friends online, players
        // available, with their data from the server on a thread of its own
        // while the menus show) and Recharged's options (saved to the settings
        // file at once; the game gets them between matches).
        // The players' pictures: downloaded on a thread, uploaded to Aurora's
        // ImGui on the menus' (owner) thread when drawn; initials until then.
        mscharged::overlay::OverlayImageCache overlayPictures([](int width,int height,const void* rgba) {
            return aurora_imgui_add_texture(std::uint32_t(width),std::uint32_t(height),rgba);
        });
        std::string overlayPicturesError;
        std::unique_ptr<mscharged::platform::OnlinePanelFeed> panelFeed;
        bool panelFeedLate=false; // started once more after a sign-in in this game
        // The friend news the corner's box tells, from the feed's answers (the
        // last one read), and when the feed last heard what the game does.
        mscharged::overlay::FriendNews friendNews;
        std::uint64_t friendNewsVersion=0;
        std::string friendNewsLogged; // the news the log has (its text)
        std::chrono::steady_clock::time_point feedActivityAt{};
        auto optionTweaks=launch.settings.tweaks;
        // The player's own Mii (the one sets use) as the face on the Online
        // tab's own card when there is no Discord picture: drawn on a thread
        // from the game image's Mii parts, uploaded to ImGui once.
        struct OwnMiiFace {
            std::vector<std::uint8_t> rgba;
            int width=0, height=0;
        };
        std::future<std::optional<OwnMiiFace>> ownMiiFace;
        ImTextureID ownMiiTexture{};
        // Other players' Mii heads in the menus, from their records the server
        // sends (the game's menus show Miis, never Discord pictures).
        mscharged::runtime::MiiHeads miiHeads(launch.disc_path);
#if defined(MSCHARGED_CONSOLE_MENUS)
        // ACCOUNT: the player's profile, made and changed in the game.
        std::unique_ptr<mscharged::runtime::ConsoleProfile> consoleProfile;
        if(launch.replay_path.empty())
            consoleProfile=std::make_unique<mscharged::runtime::ConsoleProfile>(launch,*release,executableDirectory,
                [](const std::string& text) { mscharged::platform::SessionLogLine(text); });
#endif
        // The Miis of the player's save that went online (each has its WFC
        // profile in its friend code), for the server: others' menus show them.
        auto ownMiisForServer=[&]() {
            std::vector<mscharged::platform::UploadedMii> miis;
            try {
                const auto installed=mscharged::platform::InstalledMiis(
                    mscharged::TitleSaveFolder(mscharged::ResolveSaveFolder(launch.settings,launch.config.path,
                        executableDirectory),release->title_id),
                    mscharged::platform::SaveTitle{release->title_id,0x1001,release->title_group});
                for(const auto& mii:installed.miis)
                    if(mii.friend_code!=0 && mii.record.size()==74 && miis.size()<32)
                        miis.push_back({std::int32_t(std::uint32_t(mii.friend_code&0xFFFFFFFFu)),mii.record,
                            mscharged::platform::ReadOnlineSlot(mii.slot) ? mii.slot : std::string()});
            } catch(const std::exception& error) {
                mscharged::platform::SessionLogLine(std::string("Menus: your Miis are not sent (")+error.what()+")");
            }
            return miis;
        };
        // The player's own Mii (the launcher's): RANKED and TOURNAMENT with it,
        // its face in the menus.
        const bool ownMii=std::any_of(launch.competitive_mii.begin(),launch.competitive_mii.end(),
            [](auto b) { return b!=0; });
        if(ownMii)
            if(auto configureOwnMii=reinterpret_cast<ChargedConfigureOwnMiiFunction>(
                   mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_own_mii")))
                configureOwnMii(launch.competitive_mii.data(),unsigned(launch.competitive_mii.size()));
        // The party (2v2): its second player at this computer (P2), by their
        // controller's channel; the module plays them beside player 1 in the
        // sets' games. When the server was last told, the invites answered
        // here (until the server's list drops them) and the last party news
        // said (the party as the feed last had it: partyNow, above).
        const auto configureCompetitiveGuest=reinterpret_cast<ChargedConfigureCompetitiveGuestFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_configure_competitive_guest"));
        int partyGuestPad=-1;
        std::chrono::steady_clock::time_point partyGuestSentAt{};
        std::vector<std::int64_t> partyInvitesAnswered;
        std::int64_t partyPromptFrom=0;
        if(ownMii)
            ownMiiFace=std::async(std::launch::async,
                [disc=launch.disc_path,id=launch.competitive_mii,
                 nand=mscharged::TitleSaveFolder(mscharged::ResolveSaveFolder(launch.settings,launch.config.path,
                     executableDirectory),release->title_id),
                 title=mscharged::platform::SaveTitle{release->title_id,0x1001,release->title_group}]()
                    -> std::optional<OwnMiiFace> {
                    try {
                        const auto miis=mscharged::platform::InstalledMiis(nand,title);
                        for(const auto& mii:miis.miis)
                            if(mii.create_id==id) {
                                namespace head=mscharged::platform::mii;
                                head::MiiHeadOptions options;
                                options.width=options.height=128;
                                options.background=head::MiiHeadOptions::Background::Favorite;
                                auto image=head::RenderMiiHead(head::ReadMiiPartsFromImage(disc),mii.record,options);
                                return OwnMiiFace{std::move(image.pixels),image.width,image.height};
                            }
                    } catch(const std::exception& error) {
                        mscharged::platform::SessionLogLine(std::string("Overlay: your Mii's face is not drawn (")
                            +error.what()+")");
                    }
                    return std::nullopt;
                });
        // [online] challenge_rules: chosen in the launcher or on the Online tab.
        std::string challengeRules=launch.settings.challenge_rules;
        // [online] challenge_viewable: the player lets anyone watch their
        // friends' sets (ANYONE CAN WATCH, here or in the launcher).
        bool letWatch=launch.settings.challenge_viewable;
        if(competitive) competitive->LetWatch(letWatch);
        // The player's own presets (the launcher's Match rules page, files in
        // match-presets beside the settings file), read as the menus open.
        std::vector<mscharged::overlay::OnlinePanelPreset> myPresets;
        std::vector<mscharged::overlay::OnlinePanelPreset> builtInPresets;
        for(const auto& preset:mscharged::launcher::BuiltInMatchPresets())
            builtInPresets.push_back({preset.name,mscharged::launcher::ChallengeRules(preset),0});
        // The 3D resolutions the Settings tab offers, by the height they draw at.
        std::vector<std::string> displayResolutions;
        std::optional<unsigned> pendingTweaks;
        std::string overlayNotice;
        bool overlayOpen=false; // the menus show (the online data comes)
        auto setTweaks=reinterpret_cast<void(*)(unsigned)>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_set_tweaks"));
        // The server's version is at least major.minor.patch ("1.2.1").
        auto versionAtLeast=[](const std::string& text,int major,int minor,int patch) {
            int parts[3]={0,0,0};
            if(std::sscanf(text.c_str(),"%d.%d.%d",&parts[0],&parts[1],&parts[2])<2)return false;
            return std::tie(parts[0],parts[1],parts[2])>=std::tie(major,minor,patch);
        };
        // The Settings tab's and Recharged's menus' model of the display and
        // sound, and their changes of the settings and the game options: at
        // once, and saved for the next time.
        // The launcher's Advanced settings the menus show: as saved (most
        // count from the next start; the running game keeps its own).
        mscharged::Settings advanced=launch.settings;
        std::vector<std::string> menuLanguages; // the choices' settings, as the menus list them
        std::vector<std::string> graphicsApis;
        std::vector<std::string> graphicsCards;
        std::optional<std::vector<texts::LanguageChoice>> languagesFound;
#if defined(MSCHARGED_HAS_GRAPHICS_CARDS)
        std::future<std::vector<mscharged::platform::GraphicsCard>> cardScan;
        std::optional<std::vector<mscharged::platform::GraphicsCard>> cardsFound;
#endif
        // The graphics cards, listed once in the background from the first
        // time a menu shows (a Vulkan instance of its own: not while the
        // Advanced page is being used).
        auto pollGraphicsCards=[&] {
#if defined(MSCHARGED_HAS_GRAPHICS_CARDS) && !defined(__APPLE__)
            if(!cardsFound && !cardScan.valid())
                cardScan=std::async(std::launch::async,mscharged::platform::ListGraphicsCards);
            if(!cardsFound && cardScan.valid()
               && cardScan.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
                try { cardsFound=cardScan.get(); } catch(const std::exception&) { cardsFound.emplace(); }
            }
#endif
        };
        const auto fillHudStyles=[](mscharged::overlay::GameSettingsModel& settings,const std::string& chosen) {
            settings.hud_styles.clear();
            settings.hud_style=0;
            for(std::size_t n=0;n<kHudStyles.size();++n) {
                settings.hud_styles.push_back(texts::T("menus.advanced.hud_styles."+std::string(kHudStyles[n])));
                if(chosen==kHudStyles[n]) settings.hud_style=int(n);
            }
        };
        auto buildAdvanced=[&](mscharged::overlay::GameSettingsModel& settings) {
            // The languages there are, each by its own name (read once: a new
            // folder shows at the next start).
            if(!languagesFound) {
                languagesFound=texts::Languages(executableDirectory/"assets"/"lang");
                for(const auto& choice:*languagesFound) mscharged::platform::NoteNameGlyphs(choice.name);
            }
            menuLanguages.assign(1,"auto");
            settings.menu_languages.assign(1,texts::T("settings.advanced.interface.menu_language.automatic"));
            for(const auto& choice:*languagesFound) {
                menuLanguages.push_back(choice.code);
                settings.menu_languages.push_back(choice.name);
            }
            auto language=std::find(menuLanguages.begin(),menuLanguages.end(),advanced.interface_language);
            if(language==menuLanguages.end()) {
                // Its folder is gone: kept as it is.
                language=menuLanguages.insert(language,advanced.interface_language);
                settings.menu_languages.push_back(advanced.interface_language);
            }
            settings.menu_language=int(language-menuLanguages.begin());
            settings.launcher_sizes.clear();
            settings.launcher_size=0;
            for(std::size_t n=0;n<mscharged::kLauncherSizes.size();++n) {
                settings.launcher_sizes.push_back(texts::ChoiceLabel("launcher_sizes",mscharged::kLauncherSizes[n]));
                if(advanced.ui_scale==mscharged::kLauncherSizes[n].value) settings.launcher_size=int(n);
            }
            fillHudStyles(settings,advanced.hud);
            // The graphics API: Automatic only where it may pick between two (Windows).
            graphicsApis.clear();
            settings.graphics_apis.clear();
            if(mscharged::kGraphicsBackends.size()>1) {
                graphicsApis.push_back("auto");
                settings.graphics_apis.push_back(texts::T("menus.advanced.automatic"));
            }
            for(const auto& choice:mscharged::kGraphicsBackends) {
                graphicsApis.push_back(choice.value);
                settings.graphics_apis.push_back(choice.label);
            }
            settings.graphics_api=0;
            for(std::size_t n=0;n<graphicsApis.size();++n)
                if(advanced.backend==graphicsApis[n]) settings.graphics_api=int(n);
            // The graphics cards, listed once in the background.
            graphicsCards.assign(1,"auto");
            settings.graphics_cards.assign(1,texts::T("menus.advanced.automatic_fastest"));
            settings.graphics_card=0;
#if defined(MSCHARGED_HAS_GRAPHICS_CARDS) && !defined(__APPLE__)
            settings.graphics_cards_shown=true;
            pollGraphicsCards();
            settings.graphics_cards_listing=!cardsFound;
            if(cardsFound)
                for(const auto& card:*cardsFound) {
                    bool twin=false;
                    for(const auto& other:*cardsFound) twin=twin || (other.id!=card.id && other.name==card.name);
                    const std::string id=mscharged::GraphicsCardSetting(card.id);
                    graphicsCards.push_back(id);
                    settings.graphics_cards.push_back(card.name+(twin ? " ("+id+")" : ""));
                }
            if(advanced.gpu!="auto") {
                const auto found=std::find(graphicsCards.begin(),graphicsCards.end(),advanced.gpu);
                if(found!=graphicsCards.end()) settings.graphics_card=int(found-graphicsCards.begin());
                else {
                    // Not (yet) listed: kept as it is.
                    graphicsCards.push_back(advanced.gpu);
                    settings.graphics_cards.push_back(cardsFound
                        ? texts::T("menus.advanced.card_not_found",{{"card",advanced.gpu}}) : advanced.gpu);
                    settings.graphics_card=int(graphicsCards.size())-1;
                }
            }
#endif
            settings.frame_logging=advanced.frame_logging;
            settings.graphics_validation=advanced.graphics_validation;
            settings.log_detail=mscharged::kDefaultLogLevel;
            for(std::size_t n=0;n<mscharged::kLogLevels.size();++n)
                if(advanced.log_level==mscharged::kLogLevels[n].value) settings.log_detail=int(n);
            settings.verbose_console=advanced.verbose_console;
#if defined(_WIN32) || defined(__APPLE__)
            settings.log_window_shown=true;
#endif
            settings.log_window=advanced.log_window;
        };
        // A display.frame_rate value as the DISPLAY page names it.
        auto frameRateName=[](const std::string& value)->std::string {
            if(value=="original") return texts::T("menus.display.rate_original");
            if(value=="display") return texts::T("menus.display.rate_display");
            if(value=="unlimited") return texts::T("menus.display.rate_unlimited");
            return texts::T("menus.display.rate_fps",{{"rate",value}});
        };
        // The frame rate, VSync and background rate as the settings have them
        // now: the host paces (or the game's VI again) from the next frame.
        auto pacePlay=[&] {
            const auto rate=mscharged::ParseFrameRate(launch.settings.frame_rate).value_or(mscharged::FrameRate{});
            const int backgroundHz=backgroundRateOf(launch.settings,rate);
            if(framePacing) framePacing->Configure(rate,launch.settings.vsync,backgroundHz);
            else if(configurePacing && nativeSend
                    && (rate.kind!=mscharged::FrameRate::Kind::Original || backgroundHz)) {
                framePacing.emplace(rate,launch.settings.vsync,host.window,configurePacing,backgroundHz,
                    !mscharged::UnderGamescope());
                mscharged::platform::SessionLogLine("Frame rate: changed in the settings; "+framePacing->Description());
            }
        };
        // The picture's style as the settings have it, from the next frame.
        auto showPicture=[&] {
            if(!nativeSend) return;
            const auto& picture=launch.settings.picture;
            mscharged::platform::SetNativeVideoOutputPicture(
                picture=="sharp" ? mscharged::platform::NativeDesktopPicture::Sharp
                : picture=="clean" ? mscharged::platform::NativeDesktopPicture::Clean
                                   : mscharged::platform::NativeDesktopPicture::Signal,
                launch.settings.tv_border);
            mscharged::platform::SessionLogLine("Display: picture "+picture+(launch.settings.tv_border
                ? ", TV border" : "")+" (Settings)");
        };
        // The GAMEPAD pages: by gamepad, the profiles last offered
        // (Settings::PadProfileAt indices), which a choice refers to, and
        // what the latest change did.
        std::array<std::vector<int>,mscharged::kGamepadSlots> padProfileChoices;
        std::string padsResult;
        // The profile kind of gamepad `slot`'s controller ("" when it is not
        // connected) and the family its buttons are named and laid out for.
        auto padKind=[&](std::size_t slot,
                         const std::array<mscharged::platform::DesktopGamepad,mscharged::kGamepadSlots>& pads) {
            namespace mp=mscharged::platform;
            return pads[slot].connected
                ? std::string(mp::GamepadProfileKind(mp::GamepadFamilyOf(SDL_GamepadType(pads[slot].type))))
                : std::string();
        };
        // The gamepads play with the profiles of launch.settings at once.
        auto padProfilesChanged=[&] {
            std::array<mscharged::platform::GamepadProfile,mscharged::kGamepadSlots> profiles;
            for(std::size_t pad=0;pad<profiles.size();++pad)
                profiles[pad]=GamepadProfileOf(launch.settings.PadProfileOf(pad));
            mscharged::platform::SetNativeGamepadProfiles(profiles);
        };
        // The profile gamepad `slot` plays with, to change: a built-in one
        // never changes, so its first change goes into an own copy, which
        // the gamepad then plays with (as in the launcher); null when all
        // profiles are taken.
        auto ownPadProfile=[&](std::size_t slot) -> mscharged::Settings::PadProfile* {
            namespace mp=mscharged::platform;
            auto& s=launch.settings;
            const int index=s.PadProfileIndex(slot);
            if(index>=0) return &s.pad_profiles[std::size_t(index)];
            const auto& builtin=s.PadProfileAt(index);
            if(s.pad_profiles.size()>=mscharged::kMaxGamepadProfiles) {
                padsResult=texts::T("settings.controls.gamepad.builtin_full",{{"name",builtin.name}});
                return nullptr;
            }
            const auto pads=mp::DesktopGamepads();
            std::string kind=padKind(slot,pads);
            if(kind.empty()) kind=builtin.controller;
            auto copy=builtin;
            if(copy.follows)
                copy.inputs=mp::DefaultGamepadInputs(pads[slot].connected
                    ? mp::GamepadFamilyOf(SDL_GamepadType(pads[slot].type)) : mp::GamepadFamilyOfKind(kind),
                    *copy.follows);
            for(int number=int(s.pad_profiles.size())+1;;++number) {
                copy.name=texts::T("settings.controls.gamepad.new_profile_name",{{"number",std::to_string(number)}});
                if(std::none_of(s.pad_profiles.begin(),s.pad_profiles.end(),[&](const auto& profile) {
                       return mscharged::SamePadProfileName(profile.name,copy.name); }))
                    break;
            }
            copy.controller=kind;
            copy.follows.reset();
            s.pad_profiles.push_back(copy);
            s.pad_profile_names[slot]=copy.name;
            padsResult=texts::T("settings.controls.gamepad.copy_made",{{"name",builtin.name},{"copy",copy.name}})
                +" "+texts::T("settings.controls.gamepad.copy_assigned",{{"gamepad",texts::GamepadName(slot)}});
            return &s.pad_profiles.back();
        };
        // The other actions of `bindings` that `input` presses too, by name.
        auto sharedPadActions=[](const mscharged::platform::GamepadBindings& bindings,std::size_t action,
                                 mscharged::platform::GamepadInput input) {
            std::string actions;
            for(std::size_t other=0;other<mscharged::GamepadActionCount;++other)
                if(other!=action && mscharged::platform::GamepadBindingHas(bindings[other],input))
                    actions+=(actions.empty() ? "" : ", ")+std::string(texts::PadActionName(other));
            return actions;
        };
        // The BUTTONS pages: the gamepad, action and input (0-2) that wait
        // for a press on that gamepad (-1: none; platform::
        // SetDesktopGamepadCapture keeps it), and since when (ten seconds).
        int padWait=-1,padWaitAction=-1,padWaitInput=-1;
        // The gamepad whose GAMEPAD page shows: its sticks and triggers only
        // move the page's test (SetDesktopGamepadTest).
        int padTested=-1;
        std::chrono::steady_clock::time_point padWaitSince{};
        auto stopPadWait=[&] {
            if(padWait<0) return;
            padWait=padWaitAction=padWaitInput=-1;
            mscharged::platform::SetDesktopGamepadCapture(-1);
        };
        // The gamepad profiles and their choice saved, as the GAMEPAD pages
        // save them (outside applySetting: a press taken in the host frame).
        auto savePads=[&] {
            const auto save=[profiles=launch.settings.pad_profiles,names=launch.settings.pad_profile_names](
                                mscharged::Settings& s) {
                s.pad_profiles=profiles;
                s.pad_profile_names=names;
            };
            save(advanced);
            try {
                mscharged::SaveSettings(launch.config.path,save);
            } catch(const std::exception& error) {
                overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
            }
        };
        // `binding` becomes action's of gamepad `slot`'s profile (a built-in
        // one makes an own copy first); at once, logged and saved. `result`
        // says what happened, after the copy's notice. False with no room for
        // a copy.
        auto setPadBinding=[&](std::size_t slot,std::size_t action,const mscharged::platform::GamepadBinding& binding,
                               const std::string& result) {
            namespace mp=mscharged::platform;
            padsResult.clear();
            auto* profile=ownPadProfile(slot);
            if(!profile) return false;
            const std::string copied=padsResult;
            profile->inputs[action]=mp::FormatGamepadBinding(binding);
            padProfilesChanged();
            padsResult=copied.empty() ? result : copied+" "+result;
            mp::SessionLogLine(mscharged::GamepadSlotText(slot)+": "+mscharged::kGamepadActions[action].key+" = "
                +profile->inputs[action]+" in "+profile->name+" (BUTTONS page)");
            savePads();
            return true;
        };
        // A press while an input waited: it takes that input's place, or is
        // added, as in the launcher's gamepad view (a press may press other
        // actions too; the result says so).
        auto padPressed=[&](mscharged::platform::GamepadInput input) {
            namespace mp=mscharged::platform;
            const int slot=padWait,action=padWaitAction,place=padWaitInput;
            stopPadWait();
            if(slot<0 || action<0 || std::size_t(action)>=mscharged::GamepadActionCount
               || mp::GamepadInputName(input).empty())
                return;
            const auto pads=mp::DesktopGamepads();
            const std::string name=mp::GamepadInputLabel(input,SDL_GamepadType(pads[std::size_t(slot)].type));
            const char* actionName=texts::PadActionName(std::size_t(action));
            auto bindings=mp::ParseGamepadBindings(launch.settings.PadProfileOf(std::size_t(slot)).inputs);
            auto mine=bindings[std::size_t(action)];
            if(mp::GamepadBindingHas(mine,input)) {
                padsResult=texts::T("menus.pad_buttons.already",{{"button",name},{"action",actionName}});
                return;
            }
            if(std::size_t(place)<mp::GamepadBindingSize(mine)) mine[std::size_t(place)]=input;
            else mp::AddGamepadInput(mine,input);
            bindings[std::size_t(action)]=mine;
            const auto shared=sharedPadActions(bindings,std::size_t(action),input);
            setPadBinding(std::size_t(slot),std::size_t(action),mine,shared.empty()
                ? texts::T("settings.controls.gamepad.now_presses",{{"button",name},{"action",actionName}})
                : texts::T("settings.controls.gamepad.now_presses_shared",{{"button",name},{"action",actionName},
                      {"others",shared}}));
        };
        // The STICK CALIBRATION page: the gamepad whose sticks are measured
        // (-1: none), its controller (platform::GamepadCalibrationId), what
        // is measured (1 the centre, 2 the range) and what the latest one did.
        int calibrating=-1,calibratingStep=0;
        std::string calibratingController,calibrationResult;
        std::optional<mscharged::platform::StickCenterMeasure> centerMeasure;
        std::array<mscharged::platform::StickRangeTrace,2> rangeTraces;
        auto stopCalibrating=[&] {
            calibrating=-1;
            calibratingStep=0;
            centerMeasure.reset();
        };
        // Both sticks as the controller reports them now.
        auto rawSticks=[](std::size_t slot) -> std::optional<std::array<mscharged::platform::StickTilt,2>> {
            const auto axes=mscharged::platform::DesktopGamepadAxes(int(slot));
            if(!axes) return std::nullopt;
            const auto axis=[&](std::size_t n) { return std::clamp(float((*axes)[n])/32767.0f,-1.0f,1.0f); };
            return std::array{mscharged::platform::StickTilt{axis(0),axis(1)},
                mscharged::platform::StickTilt{axis(2),axis(3)}};
        };
        // The controller's sticks are `sticks` from now on: at once, logged and saved.
        auto setCalibration=[&](std::size_t slot,const mscharged::StickCalibrations& sticks) {
            namespace mp=mscharged::platform;
            const auto pad=mp::DesktopGamepads()[slot];
            auto& all=launch.settings.stick_calibrations;
            mscharged::SetStickCalibrations(all,{pad.calibration.id,pad.name,sticks});
            mp::SetNativeStickCalibrations(all);
            mp::SessionLogLine(mscharged::GamepadSlotText(slot)+": left stick "+mp::StickCalibrationText(sticks[0])
                +"; right stick "+mp::StickCalibrationText(sticks[1])+" (STICK CALIBRATION page)");
            const auto save=[all](mscharged::Settings& s) { s.stick_calibrations=all; };
            save(advanced);
            try {
                mscharged::SaveSettings(launch.config.path,save);
            } catch(const std::exception& error) {
                overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
            }
        };
        // One stick's part of what the calibration did.
        auto calibrationSaid=[&](const std::string& text) {
            calibrationResult+=(calibrationResult.empty() ? "" : " ")+text;
        };
        auto stickName=[](std::size_t stick) {
            return texts::T(stick==0 ? "settings.controls.pad.left_stick" : "settings.controls.pad.right_stick");
        };
        // The measuring is over: a stick that kept still has its new centre,
        // one that was rolled all the way round its new range.
        auto centersMeasured=[&] {
            namespace mp=mscharged::platform;
            const std::size_t slot=std::size_t(calibrating);
            auto sticks=mscharged::FindStickCalibrations(launch.settings.stick_calibrations,calibratingController);
            bool changed=false;
            for(std::size_t n=0;n<sticks.size();++n) {
                const auto center=centerMeasure->Center(int(n));
                if(!center) {
                    calibrationSaid(texts::T("menus.pad_calibration.center_kept",{{"stick",stickName(n)}}));
                    continue;
                }
                const bool ranged=sticks[n].HasRange();
                sticks[n]=mp::MovedStickCenter(sticks[n],center->x,center->y);
                changed=true;
                calibrationSaid(texts::T(ranged && !sticks[n].HasRange() ? "menus.pad_calibration.center_range_gone"
                                                                         : "menus.pad_calibration.center_set",
                    {{"stick",stickName(n)},
                     {"percent",std::to_string(int(std::lround(std::hypot(center->x,center->y)*100.0f)))}}));
            }
            stopCalibrating();
            if(changed) setCalibration(slot,sticks);
        };
        auto rangesMeasured=[&] {
            const std::size_t slot=std::size_t(calibrating);
            auto sticks=mscharged::FindStickCalibrations(launch.settings.stick_calibrations,calibratingController);
            bool changed=false;
            for(std::size_t n=0;n<sticks.size();++n) {
                if(const auto measured=rangeTraces[n].Result()) {
                    sticks[n]=*measured;
                    changed=true;
                    const auto [low,high]=std::minmax_element(sticks[n].reach.begin(),sticks[n].reach.end());
                    calibrationSaid(texts::T("menus.pad_calibration.range_set",{{"stick",stickName(n)},
                        {"low",std::to_string((*low+5)/10)},{"high",std::to_string((*high+5)/10)}}));
                } else if(rangeTraces[n].Percent()>0)
                    calibrationSaid(texts::T("menus.pad_calibration.range_short",{{"stick",stickName(n)},
                        {"percent",std::to_string(rangeTraces[n].Percent())}}));
            }
            if(calibrationResult.empty()) calibrationResult=texts::T("menus.pad_calibration.range_none");
            stopCalibrating();
            if(changed) setCalibration(slot,sticks);
        };
        // The GAMEPAD rows and pages: the connected gamepads and the
        // lineup's, each with the profiles that fit its controller (all of
        // them while it is not connected), as the launcher offers them. A
        // controller in a GameCube adapter only once it is chosen.
        auto buildPads=[&](mscharged::overlay::GameSettingsModel& settings) {
            namespace mp=mscharged::platform;
            const auto& s=launch.settings;
            const auto pads=mp::DesktopGamepads();
            for(std::size_t slot=0;slot<settings.gamepads.size();++slot) {
                auto& model=settings.gamepads[slot];
                model.connected=pads[slot].connected;
                model.shown=(model.connected && !mscharged::IsGameCubeSlot(slot))
                    || std::find(s.players.begin(),s.players.end(),mscharged::GamepadSlotId(slot))!=s.players.end();
                model.controller=pads[slot].name;
                const std::string kind=padKind(slot,pads);
                const int current=s.PadProfileIndex(slot);
                auto& choices=padProfileChoices[slot];
                choices.assign(1,-1);
                for(std::size_t n=0;n<mscharged::Settings::BuiltinPadProfiles().size();++n)
                    choices.push_back(mscharged::Settings::BuiltinPadProfileIndex(n));
                for(int n=0;n<int(s.pad_profiles.size());++n) choices.push_back(n);
                model.profiles.clear();
                model.profile=0;
                std::vector<int> offered;
                for(const int n:choices) {
                    const auto& profile=s.PadProfileAt(n);
                    const bool fixed=!profile.follows;
                    if(fixed && n!=current && !kind.empty() && profile.controller!=kind) continue;
                    std::string label=n<0 ? texts::T("settings.controls.gamepad.built_in",{{"name",profile.name}})
                                          : profile.name;
                    if(fixed && (kind.empty() || profile.controller!=kind))
                        label=texts::T("settings.controls.gamepad.for_kind",{{"profile",label},
                            {"kind",profile.controller=="nintendo" || profile.controller=="gamecube"
                                ? std::string(mp::GamepadKindName(profile.controller))
                                : std::string(texts::T("settings.controls.gamepad.xbox_and_playstation"))}});
                    if(n==current) model.profile=int(offered.size());
                    offered.push_back(n);
                    model.profiles.push_back(label);
                }
                choices=offered;
                const auto& profile=s.PadProfileAt(current);
                model.profile_name=profile.name;
                model.builtin=current<0;
                model.sticks=int(profile.sticks);
                model.inner_deadzone=profile.inner_deadzone;
                model.outer_deadzone=profile.outer_deadzone;
                model.trigger_press=profile.trigger_press;
                model.octagon_stick=profile.octagon_stick;
                model.gyro_pointer=profile.gyro_pointer;
                model.gyro_speed=profile.gyro_speed;
                model.gyro=pads[slot].gyro;
                // Its buttons, named as this controller (or the profile's
                // kind of controller) prints them.
                const auto type=pads[slot].connected ? SDL_GamepadType(pads[slot].type)
                    : mp::GamepadTypeOfKind(kind.empty() ? profile.controller : kind);
                const auto bindings=mp::ParseGamepadBindings(profile.inputs);
                for(std::size_t action=0;action<mscharged::GamepadActionCount;++action) {
                    auto& inputs=model.inputs[action];
                    auto& shared=model.shared[action];
                    inputs.clear();
                    shared.clear();
                    for(std::size_t k=0;k<mp::GamepadBindingSize(bindings[action]);++k) {
                        const auto input=bindings[action][k];
                        inputs.push_back(mp::GamepadInputLabel(input,type));
                        const auto others=sharedPadActions(bindings,action,input);
                        if(!others.empty())
                            shared+=(shared.empty() ? "" : "; ")+texts::T("settings.controls.gamepad.also_presses",
                                {{"button",inputs.back()},{"others",others}});
                    }
                    if(!shared.empty()) shared+=".";
                }
                // The page's test: its sticks and triggers now, as the
                // launcher's dead-zone preview shows them.
                model.sticks_now={};
                model.triggers_now={};
                const auto calibration=mscharged::FindStickCalibrations(s.stick_calibrations,pads[slot].calibration.id);
                model.calibrated=calibration[0].Any() || calibration[1].Any();
                model.shared_calibration=pads[slot].calibration.shared;
                model.calibrating=calibrating==int(slot) ? calibratingStep : 0;
                model.raw_sticks={};
                const auto raw=rawSticks(slot);
                for(std::size_t n=0;raw && n<2;++n) {
                    auto& stick=model.raw_sticks[n];
                    stick.x=(*raw)[n].x;
                    stick.y=(*raw)[n].y;
                    stick.rest_x=calibration[n].center[0]/1000.0f;
                    stick.rest_y=calibration[n].center[1]/1000.0f;
                    if(model.calibrating==2) {
                        stick.edge=rangeTraces[n].Reach();
                        stick.percent=rangeTraces[n].Percent();
                    } else for(std::size_t k=0;k<stick.edge.size();++k)
                        stick.edge[k]=calibration[n].reach[k]/1000.0f;
                }
                if(const auto axes=mp::DesktopGamepadAxes(int(slot))) {
                    using Role=mscharged::overlay::GameSettingsModel::Gamepad::Stick::Role;
                    using mscharged::GamepadSticks;
                    for(int n=0;n<2;++n) {
                        auto& stick=model.sticks_now[std::size_t(n)];
                        const bool left=n==0;
                        const bool nunchuk=left ? profile.sticks!=GamepadSticks::Swapped
                                                : profile.sticks==GamepadSticks::Swapped;
                        const bool pointer=!profile.gyro_pointer && (left ? profile.sticks!=GamepadSticks::Split
                                                                         : profile.sticks==GamepadSticks::Split);
                        bool buttons=false;
                        for(const auto& binding:bindings)
                            for(std::size_t k=0;k<mp::GamepadBindingSize(binding);++k)
                                buttons=buttons || (mp::IsGamepadStickDirection(binding[k])
                                    && (binding[k]-mp::kGamepadStickBase>=mp::RightStickUp)!=left);
                        stick.role=nunchuk && pointer ? Role::NunchukPointer : nunchuk ? Role::Nunchuk
                            : pointer ? Role::Pointer : buttons ? Role::Buttons : Role::Unused;
                        const auto at=mp::CalibratedStick(calibration[std::size_t(n)],(*raw)[std::size_t(n)].x,
                            (*raw)[std::size_t(n)].y);
                        float x=at.x,y=at.y;
                        if(const float length=std::hypot(x,y);length>1.0f) { x/=length; y/=length; }
                        if(nunchuk && profile.octagon_stick) {
                            const auto counts=mp::OctagonNunchukStickCounts({x,-y});
                            stick.octagon=true;
                            stick.dead=float(mp::kNunchukStickDeadCounts)/float(mp::kNunchukGateCounts);
                            stick.x=counts[0]/float(mp::kNunchukGateCounts);
                            stick.y=-counts[1]/float(mp::kNunchukGateCounts);
                            stick.pushed=mp::NunchukStickPushed(counts);
                        } else {
                            const auto tilt=mp::ApplyStickDeadzones(at.x,at.y,profile.inner_deadzone,
                                profile.outer_deadzone);
                            stick.x=x;
                            stick.y=y;
                            stick.pushed=std::min(1.0f,std::hypot(tilt.x,tilt.y));
                        }
                    }
                    for(int n=0;n<2;++n) {
                        auto& trigger=model.triggers_now[std::size_t(n)];
                        const Sint16 raw=(*axes)[std::size_t(4+n)];
                        trigger.name=mp::GamepadInputLabel(mp::kGamepadTriggerBase+SDL_GAMEPAD_AXIS_LEFT_TRIGGER+n,type);
                        trigger.travel=std::clamp(float(raw)/32767.0f,0.0f,1.0f);
                        trigger.pressed=raw>mp::GamepadTriggerThreshold(profile.trigger_press);
                    }
                }
            }
            settings.gamepads_result=padsResult;
            settings.calibration_result=calibrationResult;
            settings.pad_waiting=padWait;
            settings.pad_waiting_action=padWaitAction;
            settings.pad_waiting_input=padWaitInput;
        };
        // The PLAYERS rows (CONTROLS): each player's controller and the ones
        // to choose from, named as the launcher names them; the ids of the
        // controllers last shown, which a choice refers to.
        std::vector<std::string> playerControllers;
        // The KEYS pages: the action and its key (0 or 1) that wait for a new
        // key (-1: none; the hotkey filter keeps the next press for
        // TakeKeyCapture), and what the latest key pressed there did.
        int keyWaitAction=-1,keyWaitSlot=-1;
        std::string keysResult;
        // The keys changed there: they count at once and are saved.
        auto keysChanged=[&](const std::array<std::string,mscharged::KeyActionCount>& keys) {
            namespace mp=mscharged::platform;
            launch.settings.keys=keys;
            mp::SetNativeKeys(mp::ParseKeyBindings(keys,mp::ParseHotkeys(launch.settings.hotkeys)));
            mp::SetFullscreenF11(mp::F11Free(keys));
            const auto save=[keys](mscharged::Settings& s) { s.keys=keys; };
            save(advanced);
            try {
                mscharged::SaveSettings(launch.config.path,save);
            } catch(const std::exception& error) {
                overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
            }
        };
        auto stopKeyWait=[&] {
            if(keyWaitAction<0) return;
            keyWaitAction=keyWaitSlot=-1;
            mscharged::platform::SetKeyCapture(false);
        };
        // A key (or mouse button) pressed while one waited: it takes that
        // key's place, as in the launcher's keyboard view (AssignKey).
        auto keyPressed=[&](int input) {
            namespace mp=mscharged::platform;
            const std::size_t action=std::size_t(keyWaitAction);
            const int slot=keyWaitSlot;
            stopKeyWait();
            if(input==mp::kKeyNone || action>=mscharged::KeyActionCount) return;
            const std::string name=mp::KeyInputLabel(input);
            const auto hotkeys=mp::ParseHotkeys(launch.settings.hotkeys);
            const auto assignment=mp::AssignKey(mp::ParseKeyBindings(launch.settings.keys,hotkeys),hotkeys,action,slot,
                input);
            const char* actionName=texts::KeyActionName(mscharged::kKeyActions[action]);
            switch(assignment.result) {
            case mp::KeyAssignment::IsHotkey:
                keysResult=texts::T("menus.keys.is_hotkey",{{"key",name},
                    {"hotkey",texts::HotkeyActionName(mscharged::kHotkeys[assignment.hotkey])}});
                return;
            case mp::KeyAssignment::OnlyKey:
                keysResult=texts::T("settings.controls.keyboard.only_key",{{"key",name},
                    {"action",texts::KeyActionName(mscharged::kKeyActions[assignment.other])}});
                return;
            case mp::KeyAssignment::Unchanged:
                keysResult=texts::T("settings.controls.keyboard.now_presses",{{"key",name},{"action",actionName}});
                return;
            case mp::KeyAssignment::Set:
            case mp::KeyAssignment::Moved:
                break;
            default: return;
            }
            auto keys=launch.settings.keys;
            keys[action]=mp::FormatKeyBinding(assignment.bindings[action]);
            const bool moved=assignment.result==mp::KeyAssignment::Moved;
            if(moved) keys[assignment.other]=mp::FormatKeyBinding(assignment.bindings[assignment.other]);
            keysChanged(keys);
            keysResult=moved ? texts::T("settings.controls.keyboard.now_presses_moved",{{"key",name},
                                   {"action",actionName},
                                   {"from",texts::KeyActionName(mscharged::kKeyActions[assignment.other])}})
                             : texts::T("settings.controls.keyboard.now_presses",{{"key",name},{"action",actionName}});
            mscharged::platform::SessionLogLine("Keys: "+std::string(mscharged::kKeyActions[action].key)+" = "
                +keys[action]+(moved ? std::string(", ")+mscharged::kKeyActions[assignment.other].key+" = "
                                       +keys[assignment.other] : std::string())+" (KEYS page)");
        };
        // The HOTKEYS page: the hotkey that waits for its new keys (-1: none;
        // the hotkey filter keeps them for TakeKeyCapture), and what the
        // latest keys pressed there did.
        int hotkeyWait=-1;
        std::string hotkeysResult;
        // The hotkeys changed there: they count at once (a hotkey's key
        // alone presses no keyboard & mouse action, so the keys follow) and
        // are saved.
        auto hotkeysChanged=[&](const std::array<std::string,mscharged::HotkeyCount>& names) {
            namespace mp=mscharged::platform;
            launch.settings.hotkeys=names;
            hotkeys=mp::ParseHotkeys(names);
            mp::SetHotkeys(hotkeys);
            mp::SetNativeKeys(mp::ParseKeyBindings(launch.settings.keys,hotkeys));
            const auto save=[names](mscharged::Settings& s) { s.hotkeys=names; };
            save(advanced);
            try {
                mscharged::SaveSettings(launch.config.path,save);
            } catch(const std::exception& error) {
                overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
            }
        };
        auto stopHotkeyWait=[&] {
            if(hotkeyWait<0) return;
            hotkeyWait=-1;
            mscharged::platform::SetKeyCapture(false);
        };
        // The keys pressed while a hotkey waited, with their Ctrl, Shift and
        // Alt: they become the hotkey (AssignHotkey). A click stopped the
        // wait.
        auto hotkeyPressed=[&](const mscharged::platform::CapturedKey& pressed) {
            namespace mp=mscharged::platform;
            const int which=hotkeyWait;
            stopHotkeyWait();
            if(which<0 || which>=int(mscharged::HotkeyCount) || pressed.input<=mp::kKeyNone
               || pressed.input>=mp::kMouseKeyBase)
                return;
            const auto index=mscharged::HotkeyIndex(which);
            const char* hotkeyName=texts::HotkeyActionName(mscharged::kHotkeys[index]);
            const auto assignment=mp::AssignHotkey(hotkeys,mp::ParseKeyBindings(launch.settings.keys,hotkeys),index,
                SDL_Scancode(pressed.input),SDL_Keymod(pressed.mod));
            const std::string keys=mp::HotkeyLabel(assignment.hotkey);
            using Result=mp::HotkeyAssignment;
            switch(assignment.result) {
            case Result::SystemKeys:
                hotkeysResult=texts::T("menus.hotkeys.system_keys");
                return;
            case Result::HotkeyTaken:
                hotkeysResult=texts::T("menus.hotkeys.already",{{"key",keys},
                    {"hotkey",texts::HotkeyActionName(mscharged::kHotkeys[assignment.other])}});
                return;
            case Result::ActionTaken:
                hotkeysResult=texts::T("menus.hotkeys.key_taken",{{"key",keys},
                    {"action",texts::KeyActionName(mscharged::kKeyActions[assignment.action])}});
                return;
            case Result::Set:
            case Result::Cleared:
                break;
            default: return; // Escape, an unused hotkey cleared again, a key no hotkey can be
            }
            auto names=launch.settings.hotkeys;
            names[index]=mp::HotkeyName(assignment.hotkeys[index]);
            hotkeysChanged(names);
            hotkeysResult=assignment.result==Result::Cleared
                ? texts::T("menus.hotkeys.cleared",{{"hotkey",hotkeyName}})
                : texts::T("menus.hotkeys.now_hotkey",{{"key",keys},{"hotkey",hotkeyName}});
            mscharged::platform::SessionLogLine("Hotkeys: "+std::string(mscharged::kHotkeys[index].key)+" = "
                +names[index]+" (HOTKEYS page)");
        };
        // CONTROLS' help for a controller that can't play: the GameCube
        // adapters, looked at in the background every 2 s while SETTINGS shows
        // (gamecube_adapter.h), and what the latest help did.
        std::future<mscharged::platform::GameCubeAdapterState> adapterScan;
        mscharged::platform::GameCubeAdapterState adapters;
        std::chrono::steady_clock::time_point nextAdapterScan{};
        std::string devicesResult;
        auto pollAdapters=[&](bool shown,std::chrono::steady_clock::time_point now) {
            if(adapterScan.valid() && adapterScan.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
                try { adapters=adapterScan.get(); } catch(const std::exception&) { adapters={}; }
            }
            if(!shown || adapterScan.valid() || now<nextAdapterScan) return;
            nextAdapterScan=now+std::chrono::seconds(2);
            adapterScan=std::async(std::launch::async,mscharged::platform::ProbeGameCubeAdapters);
        };
        // What keeps a controller from playing: Wii Remotes the driver can't
        // open, a DolphinBar in another mode, a GameCube adapter in Wii U mode
        // the game can't use.
        auto buildDevices=[&](mscharged::overlay::GameSettingsModel& settings) {
            using Adapter=mscharged::overlay::GameSettingsModel::Adapter;
#if defined(__linux__)
            settings.udev=true;
#endif
            const auto status=mscharged::platform::GetWiimoteHidStatus();
            settings.remotes_blocked=status.no_permission;
            settings.dolphinbar_mode=status.dolphinbar_other_mode;
            settings.adapter=Adapter::Fine;
            if(!adapters.adapters.empty()) {
                if(adapters.library.empty()) settings.adapter=Adapter::PcMode;
#if defined(_WIN32)
                else if(adapters.Blocked()) settings.adapter=Adapter::Driver;
#else
                else if(adapters.Blocked()) settings.adapter=Adapter::NoAccess;
#endif
            }
            settings.devices_result=devicesResult;
        };
        auto buildPlayers=[&](mscharged::overlay::GameSettingsModel& settings) {
            namespace mp=mscharged::platform;
            const auto now=mp::GetNativePlayers();
            const auto name=[](const std::string& id,const mp::NativePlayerDevice* device)->std::string {
                if(id=="keyboard") return texts::T("menus.controls.keyboard");
                if(id.empty() || id=="off") return texts::T("menus.controls.off");
                if(const int pad=mp::LineupGamepad(id);pad>=0) {
                    // Those in a GameCube adapter are all one model: by port only.
                    if(device && !device->name.empty() && !mscharged::IsGameCubeSlot(std::size_t(pad)))
                        return texts::T("settings.controls.players.gamepad_named",{{"number",std::to_string(pad+1)},
                            {"name",device->name}});
                    return texts::GamepadName(std::size_t(pad));
                }
                const std::string model=texts::T(device && device->plus ? "settings.controls.remote.wii_remote_plus"
                                                                          : "settings.controls.remote.wii_remote");
                const int slot=mp::WiimoteDolphinBarSlot(id);
                std::string remote=slot>=0
                    ? texts::T("settings.controls.remote.in_dolphinbar",{{"model",model},
                        {"slot",std::to_string(slot+1)}})
                    : texts::T("settings.controls.remote.over_bluetooth",{{"model",model},
                        {"address",mp::WiimoteBluetoothAddress(id)}});
                if(device && device->nunchuk)
                    remote=texts::T("settings.controls.players.remote_nunchuk",{{"remote",remote}});
                return remote;
            };
            const auto deviceOf=[&now](const std::string& id)->const mp::NativePlayerDevice* {
                for(const auto& device:now.devices) if(device.id==id && device.connected) return &device;
                return nullptr;
            };
            const auto battery=[](const mp::NativePlayerDevice* device)->std::string {
                if(!device || device->battery<0) return {};
                return texts::T("menus.controls.battery_about",{{"value",std::to_string(device->battery)}});
            };
            using Kind=mscharged::overlay::GameSettingsModel::Controller::Kind;
            const auto kindOf=[](const std::string& id,const mp::NativePlayerDevice* device) {
                if(id=="keyboard") return Kind::Keyboard;
                if(id.empty() || id=="off") return Kind::Off;
                if(mp::LineupGamepad(id)>=0) return Kind::Gamepad;
                return device && device->nunchuk ? Kind::Nunchuk : Kind::Remote;
            };
            settings.players_live=now.live;
            for(std::size_t n=0;n<4;++n) {
                auto& player=settings.players[n];
                const auto& id=now.players[n];
                const auto* device=deviceOf(id);
                player.id=id;
                player.name=name(id,device);
                player.connected=!now.waiting[n];
                player.about=battery(device);
                player.kind=kindOf(id,device);
                player.battery=device ? device->battery : -1;
                if(now.waiting[n]) {
                    player.name=texts::T("menus.controls.missing",{{"name",player.name}});
                    player.about=texts::T(n==0 && now.keyboard_stands_in ? "menus.controls.waiting_keyboard_about"
                                                                         : "menus.controls.waiting_about");
                }
                // Keyboard & mouse play as player 1 until its controller is back.
                else if(n>0 && id=="keyboard" && now.keyboard_stands_in)
                    player.about=texts::T("menus.controls.keyboard_moved_about");
            }
            settings.controllers.clear();
            playerControllers.clear();
            bool gamecube=false,gamecubePlays=false;
            for(const auto& device:now.devices) {
                if(mscharged::platform::kConsole && device.id=="keyboard") continue;
                if(const int slot=mp::LineupGamepad(device.id);
                   slot>=0 && mscharged::IsGameCubeSlot(std::size_t(slot)) && device.connected) {
                    gamecube=true;
                    gamecubePlays=gamecubePlays
                        || std::find(now.players.begin(),now.players.end(),device.id)!=now.players.end();
                }
                const auto* connected=device.connected ? &device : nullptr;
                settings.controllers.push_back({device.id,name(device.id,connected),battery(connected),device.connected,
                    kindOf(device.id,connected),connected ? device.battery : -1});
                playerControllers.push_back(device.id);
            }
            settings.gamecube_unchosen=gamecube && !gamecubePlays;
        };
        // The modern picture to go back to from the TV's.
        std::string modernPicture=launch.settings.picture=="soft" ? std::string("sharp") : launch.settings.picture;
        // What a watched match's options have too (WATCH OPTIONS).
        auto fillWatched=[&](mscharged::overlay::GameSettingsModel& settings) {
            settings.fullscreen=(SDL_GetWindowFlags(host.window)&SDL_WINDOW_FULLSCREEN)!=0;
            settings.performance_numbers=launch.settings.fps_overlay;
            settings.performance_corner=1;
            for(std::size_t n=0;n<std::size(mscharged::overlay::kPerformanceCorners);++n)
                if(launch.settings.fps_overlay_corner==mscharged::overlay::kPerformanceCorners[n])
                    settings.performance_corner=int(n);
            settings.master_volume=launch.settings.master_volume;
            settings.mute=muted();
            settings.sound_volumes=launch.settings.sound_volumes;
        };
        auto buildSettings=[&](mscharged::overlay::GameSettingsModel& settings) {
            settings.pictures={widescreen ? "16:9" : "4:3",texts::T("menus.display.stretch")};
            if(widerView) settings.pictures.push_back(texts::T("menus.display.wider_view"));
            settings.picture=widerOn ? 2 : stretch ? 1 : 0;
            const std::string shape=widescreen ? "16:9" : "4:3";
            settings.picture_about=widerView ? texts::T("menus.display.picture_about_wider",{{"shape",shape}})
                : texts::T("menus.display.picture_about",{{"shape",shape}});
            displayResolutions.clear();
            if(nativeSend) {
                const auto size=aurora_get_window_size();
                const auto picture=mscharged::PictureSize(int(size.native_fb_width),int(size.native_fb_height),
                    int(aspectWidth),int(aspectHeight),fill);
                // As the launcher has them: Full, Native, 2x, 3x, 4x.
                displayResolutions.emplace_back("window");
                // (A console's GPU has no room for more than its picture: only
                // what recharged.ini asks for.)
                for(const auto value:mscharged::kRenderResolutions)
                    if(value!="window" && (!mscharged::platform::kConsole || value=="native" || value==renderResolution))
                        displayResolutions.emplace_back(value);
                for(std::size_t n=0;n<displayResolutions.size();++n) {
                    const auto& value=displayResolutions[n];
                    settings.resolutions.emplace_back(ResolutionName(value));
                    if(value==renderResolution) settings.resolution=int(n);
                }
                const auto drawn=[&](std::string_view value) {
                    return std::to_string(mscharged::RenderWidth(value,picture.width))+" \xC3\x97 "
                        +std::to_string(mscharged::RenderHeight(value,picture.height));
                };
                settings.resolution_about=texts::T("menus.display.resolution_about",
                    {{"full",drawn("window")},{"native",drawn("native")}});
            }
            settings.console=mscharged::platform::kConsole;
            fillWatched(settings);
            settings.performance_mode=launch.settings.performance_mode;
            settings.picture_style=launch.settings.picture=="soft" ? 1 : 0;
            settings.sharp=launch.settings.picture!="clean";
            settings.upscaling_shown=nativeSend && renderResolution!="window";
            settings.tv_border=launch.settings.tv_border;
            settings.vsync=launch.settings.vsync;
            settings.frame_rates.clear();
            settings.frame_rate=-1;
            // (A console's picture has at most 60 a second.)
            const std::size_t rates=mscharged::platform::kConsole ? 4 : std::size(mscharged::overlay::kFrameRates);
            for(std::size_t n=0;n<rates;++n) {
                settings.frame_rates.push_back(frameRateName(mscharged::overlay::kFrameRates[n]));
                if(launch.settings.frame_rate==mscharged::overlay::kFrameRates[n]) settings.frame_rate=int(n);
            }
            settings.frame_rate_other=frameRateName(launch.settings.frame_rate);
            settings.background_rate=0;
            if(launch.settings.background_throttle)
                for(std::size_t n=0;n<std::size(mscharged::kBackgroundFrameRates);++n)
                    if(launch.settings.background_frame_rate==mscharged::kBackgroundFrameRates[n])
                        settings.background_rate=int(n)+1;
            settings.rumble=launch.settings.rumble;
            settings.rumble_strength=launch.settings.rumble_strength;
            settings.pointer_speed=launch.settings.pointer_speed;
            settings.mouse_pointer=launch.settings.mouse_pointer;
            settings.show_hud=launch.settings.show_hud;
            settings.sensor_bar_top=launch.settings.sensor_bar=="top";
            settings.nunchuk_pointer=launch.settings.nunchuk_pointer;
            settings.ir_sensitivity=launch.settings.ir_sensitivity;
            settings.speaker_volume=launch.settings.speaker_volume;
            buildPlayers(settings);
            // The KEYS pages: each action's keys, by name.
            {
                namespace mp=mscharged::platform;
                const auto bindings=mp::ParseKeyBindings(launch.settings.keys,
                    mp::ParseHotkeys(launch.settings.hotkeys));
                for(std::size_t n=0;n<mscharged::KeyActionCount;++n)
                    for(std::size_t k=0;k<2;++k) settings.keys[n][k]=mp::KeyInputLabel(bindings[n][k]);
                settings.key_waiting_action=keyWaitAction;
                settings.key_waiting_slot=keyWaitSlot;
                settings.keys_default=launch.settings.keys==mscharged::Settings::DefaultKeys();
                settings.keys_result=keysResult;
                // The HOTKEYS page: each hotkey's keys as the keyboard names
                // them; while one waits, the Ctrl, Shift and Alt held so far.
                for(std::size_t n=0;n<mscharged::HotkeyCount;++n) settings.hotkeys[n]=mp::HotkeyLabel(hotkeys.keys[n]);
                settings.hotkey_waiting=hotkeyWait;
                settings.hotkey_held.clear();
                if(hotkeyWait>=0) {
                    auto held=mp::HotkeyKeys({SDL_SCANCODE_A,mp::HotkeyModifiers(SDL_GetModState())});
                    held.pop_back();
                    for(const auto& key:held) settings.hotkey_held+=(settings.hotkey_held.empty() ? "" : "+")+key;
                }
                settings.hotkeys_default=launch.settings.hotkeys==mp::DefaultHotkeyNames(launch.settings.keys);
                settings.hotkeys_result=hotkeysResult;
            }
            buildDevices(settings);
            buildPads(settings);
            // Windows: the BLUETOOTH page, as the launcher's pairing rows.
            {
                const auto bluetooth=mscharged::platform::GetWiimoteHidBluetooth();
                settings.bluetooth=bluetooth.supported;
#if !defined(_WIN32)
                settings.bluetooth_system=true;
#endif
                settings.bluetooth_adapter=bluetooth.adapter;
                settings.bluetooth_scanning=launch.settings.bluetooth_search;
                settings.bluetooth_syncing=bluetooth.syncing;
                settings.bluetooth_resetting=bluetooth.resetting;
                // Its last three bytes, as the launcher names a Remote.
                const auto& address=bluetooth.remote;
                const std::string remote=address.size()>8 ? address.substr(address.size()-8) : address;
                using Outcome=mscharged::platform::WiimoteBluetoothOutcome;
                switch(bluetooth.outcome) {
                case Outcome::Paired:
                    settings.bluetooth_result=texts::T("settings.controls.bluetooth.notices.paired",
                        {{"remote",remote}});
                    break;
                case Outcome::Connected:
                    settings.bluetooth_result=texts::T("settings.controls.bluetooth.notices.connected",
                        {{"remote",remote}});
                    break;
                case Outcome::NotPaired:
                    settings.bluetooth_result=texts::T("settings.controls.bluetooth.notices.not_paired",
                        {{"remote",remote}});
                    break;
                case Outcome::NotFound:
                    settings.bluetooth_result=texts::T("settings.controls.bluetooth.notices.not_found");
                    break;
                case Outcome::None: settings.bluetooth_result=bluetooth.last; break;
                }
            }
            settings.discord_available=!discordApplication.empty() && presenceSnapshot;
            settings.discord_status=launch.settings.discord_status;
            settings.discord_pictures=launch.settings.discord_pictures;
            settings.notification_sound=launch.settings.notification_sound;
#if defined(MSCHARGED_HAS_OWN_MUSIC)
            if(ownMusic) ownMusic->Fill(settings.own_music);
#endif
            settings.reopen_launcher=mscharged::platform::LauncherReopenOn();
            settings.reopen_known=mscharged::platform::LauncherReopenKnown();
            settings.training_item=std::max(mscharged::TrainingIndex(mscharged::kTrainingItems,
                launch.settings.training_item),0);
            settings.training_fielders=launch.settings.training_away_fielders;
            settings.training_goalie=launch.settings.training_away_goalie;
            settings.training_skip_goals=launch.settings.training_skip_goals;
            settings.training_skill=std::max(mscharged::TrainingIndex(mscharged::kTrainingSkills,
                launch.settings.training_away_skill),0);
            buildAdvanced(settings);
        };
        auto applyOption=[&](const mscharged::overlay::GameOptionChange& change) {
            const std::size_t index=mscharged::GameTweakIndex(change.tweak);
            if(index<optionTweaks.size()) {
                optionTweaks[index]=change.on;
                try {
                    mscharged::SaveGameTweak(launch.config.path,change.tweak,change.on);
                } catch(const std::exception& error) {
                    overlayNotice=texts::T("menus.notices.option_not_saved",{{"error",error.what()}});
                }
                auto settings=launch.settings;
                settings.tweaks=optionTweaks;
                pendingTweaks=settings.ModuleTweakMask();
            }
        };
        auto applySetting=[&](const mscharged::overlay::GameSettingChange& change) {
            namespace ov=mscharged::overlay;
            const bool on=change.value!=0;
            using ov::GameSetting;
            std::function<void(mscharged::Settings&)> save;
            switch(change.setting) {
            case GameSetting::Fullscreen:
                if(SDL_SetWindowFullscreen(host.window,on)) {
                    if(on) mscharged::runtime::PlaceFullscreenWindow(host.window);
                    mscharged::runtime::LockWindowShape(host.window,!on && !stretch && !widerOn,aspectWidth,
                        aspectHeight);
                    mscharged::platform::SessionLogLine(std::string("Display: ")+(on?"fullscreen":"windowed")
                        +" (Settings)");
                }
                launch.settings.fullscreen=on;
                save=[on](mscharged::Settings& s) { s.fullscreen=on; };
                break;
            case GameSetting::Picture: {
                // As the stretch hotkey: the wider view when set up, else stretching.
                widerOn=widerView && change.value==2;
                stretch=change.value==1;
                const bool windowed=!(SDL_GetWindowFlags(host.window)&SDL_WINDOW_FULLSCREEN);
                mscharged::runtime::LockWindowShape(host.window,windowed && !stretch && !widerOn,aspectWidth,
                    aspectHeight);
                const bool wider=widerOn, stretched=stretch;
                const std::string keep=launch.settings.aspect=="stretch"?std::string("auto"):launch.settings.aspect;
                launch.settings.aspect=stretched?"stretch":keep;
                if(widerView) launch.settings.wider_view=wider;
                save=[wider,stretched,keep,canWiden=widerView](mscharged::Settings& s) {
                    s.aspect=stretched?"stretch":keep;
                    if(canWiden) s.wider_view=wider;
                };
                break;
            }
            case GameSetting::Resolution:
                if(change.value>=0 && std::size_t(change.value)<displayResolutions.size()
                   && displayResolutions[std::size_t(change.value)]!=renderResolution) {
                    renderResolution=displayResolutions[std::size_t(change.value)];
                    VISetFrameBufferScale(mscharged::RenderScale(renderResolution));
                    mscharged::platform::SessionLogLine("Display: 3D resolution "+renderResolution+" (Settings)");
                    launch.settings.resolution=renderResolution;
                    save=[value=renderResolution](mscharged::Settings& s) { s.resolution=value; };
                }
                break;
            case GameSetting::PerformanceNumbers:
                launch.settings.fps_overlay=on;
                hostOverlay->SetPerformance(on ? std::optional(mscharged::runtime::ParseOverlayCorner(
                    launch.settings.fps_overlay_corner).value_or(mscharged::runtime::OverlayCorner::TopRight))
                    : std::nullopt);
                save=[on](mscharged::Settings& s) { s.fps_overlay=on; };
                break;
            case GameSetting::MasterVolume:
            case GameSetting::Mute:
                if(change.setting==GameSetting::Mute) launch.settings.mute=on;
                else launch.settings.master_volume=std::clamp(change.value,0,100);
                applyVolume();
                save=[volume=launch.settings.master_volume,mute=launch.settings.mute](mscharged::Settings& s) {
                    s.master_volume=volume;
                    s.mute=mute;
                };
                break;
            case GameSetting::NotificationSound:
                launch.settings.notification_sound=on;
                save=[on](mscharged::Settings& s) { s.notification_sound=on; };
                break;
            case GameSetting::SoundVolume:
                if(change.group>=0 && std::size_t(change.group)<launch.settings.sound_volumes.size()) {
                    launch.settings.sound_volumes[std::size_t(change.group)]=std::clamp(change.value,0,100);
                    const auto& volumes=launch.settings.sound_volumes;
                    if(configureSoundVolumes) configureSoundVolumes(volumes.data(),int(volumes.size()));
                    save=[volumes](mscharged::Settings& s) { s.sound_volumes=volumes; };
                }
                break;
#if defined(MSCHARGED_HAS_OWN_MUSIC)
            case GameSetting::OwnMusic:
            case GameSetting::OwnMusicSong:
            case GameSetting::OwnMusicFolder:
            case GameSetting::ResetOwnMusic:
                if(ownMusic) save=ownMusic->Apply(change);
                break;
#endif
            case GameSetting::MenuLanguage:
                if(change.value>=0 && std::size_t(change.value)<menuLanguages.size()) {
                    const std::string language=menuLanguages[std::size_t(change.value)];
                    launch.settings.interface_language=language;
                    loadTexts();
                    save=[language](mscharged::Settings& s) { s.interface_language=language; };
                }
                break;
            case GameSetting::ReopenLauncher:
                mscharged::platform::SetLauncherReopen(on);
                launch.settings.reopen_after_game=on;
                save=[on](mscharged::Settings& s) { s.reopen_after_game=on; };
                break;
            // The launcher's Advanced settings: saved for the launcher or the
            // next start; the console's detail and the log window at once too.
            case GameSetting::LauncherSize:
                if(change.value>=0 && std::size_t(change.value)<mscharged::kLauncherSizes.size()) {
                    const std::string size=mscharged::kLauncherSizes[std::size_t(change.value)].value;
                    save=[size](mscharged::Settings& s) { s.ui_scale=size; };
                }
                break;
            // The match's scoreboard: at once.
            case GameSetting::HudStyle:
                if(change.value>=0 && std::size_t(change.value)<kHudStyles.size()) {
                    const std::string style(kHudStyles[std::size_t(change.value)]);
                    launch.settings.hud=style;
                    save=[style](mscharged::Settings& s) { s.hud=style; };
                }
                break;
            case GameSetting::GraphicsApi:
                if(change.value>=0 && std::size_t(change.value)<graphicsApis.size()) {
                    const std::string api=graphicsApis[std::size_t(change.value)];
                    save=[api](mscharged::Settings& s) { s.backend=api; };
                }
                break;
            case GameSetting::GraphicsCard:
                if(change.value>=0 && std::size_t(change.value)<graphicsCards.size()) {
                    const std::string card=graphicsCards[std::size_t(change.value)];
                    save=[card](mscharged::Settings& s) { s.gpu=card; };
                }
                break;
            case GameSetting::FrameLogging:
                save=[on](mscharged::Settings& s) { s.frame_logging=on; };
                break;
            case GameSetting::GraphicsValidation:
                save=[on](mscharged::Settings& s) { s.graphics_validation=on; };
                break;
            case GameSetting::LogDetail:
                if(change.value>=0 && std::size_t(change.value)<mscharged::kLogLevels.size()) {
                    const std::string level=mscharged::kLogLevels[std::size_t(change.value)].value;
                    save=[level](mscharged::Settings& s) { s.log_level=level; };
                }
                break;
            case GameSetting::VerboseConsole:
                mscharged::platform::SetVerboseConsole(on);
                save=[on](mscharged::Settings& s) { s.verbose_console=on; };
                break;
            case GameSetting::LogWindow:
                mscharged::platform::SetLogWindow(on);
                save=[on](mscharged::Settings& s) { s.log_window=on; };
                break;
            case GameSetting::ResetSoundLevels: {
                launch.settings.sound_volumes=mscharged::DefaultSoundVolumes();
                const auto volumes=launch.settings.sound_volumes;
                if(configureSoundVolumes) configureSoundVolumes(volumes.data(),int(volumes.size()));
                save=[volumes](mscharged::Settings& s) { s.sound_volumes=volumes; };
                break;
            }
            case GameSetting::PerformanceCorner:
                if(change.value>=0 && std::size_t(change.value)<std::size(ov::kPerformanceCorners)) {
                    const std::string corner=ov::kPerformanceCorners[std::size_t(change.value)];
                    launch.settings.fps_overlay_corner=corner;
                    if(launch.settings.fps_overlay)
                        hostOverlay->SetPerformance(mscharged::runtime::ParseOverlayCorner(corner)
                            .value_or(mscharged::runtime::OverlayCorner::TopRight));
                    save=[corner](mscharged::Settings& s) { s.fps_overlay_corner=corner; };
                }
                break;
            case GameSetting::PerformanceMode:
                launch.settings.performance_mode=on;
                if(configurePerformanceMode) configurePerformanceMode(on);
                mscharged::platform::SessionLogLine(std::string("Performance mode: ")+(on ? "on" : "off")
                    +" from the next match (Settings)");
                save=[on](mscharged::Settings& s) { s.performance_mode=on; };
                break;
            case GameSetting::PictureStyle:
            case GameSetting::Upscaling:
            case GameSetting::TvBorder: {
                auto& picture=launch.settings.picture;
                if(change.setting==GameSetting::PictureStyle) {
                    if(on && picture!="soft") modernPicture=picture;
                    picture=on ? std::string("soft") : modernPicture;
                } else if(change.setting==GameSetting::Upscaling) {
                    picture=modernPicture=on ? "sharp" : "clean";
                } else launch.settings.tv_border=on;
                showPicture();
                save=[picture,border=launch.settings.tv_border](mscharged::Settings& s) {
                    s.picture=picture;
                    s.tv_border=border;
                };
                break;
            }
            case GameSetting::VSync:
                launch.settings.vsync=on;
                aurora_enable_vsync(on);
                pacePlay();
                mscharged::platform::SessionLogLine(std::string("Display: vsync ")+(on ? "on" : "off")+" (Settings)");
                save=[on](mscharged::Settings& s) { s.vsync=on; };
                break;
            case GameSetting::FrameRate:
                if(change.value>=0 && std::size_t(change.value)<std::size(ov::kFrameRates)) {
                    const std::string rate=ov::kFrameRates[std::size_t(change.value)];
                    launch.settings.frame_rate=rate;
                    pacePlay();
                    save=[rate](mscharged::Settings& s) { s.frame_rate=rate; };
                }
                break;
            case GameSetting::BackgroundRate:
                if(change.value>=0 && std::size_t(change.value)<=std::size(mscharged::kBackgroundFrameRates)) {
                    const bool throttle=change.value>0;
                    if(throttle)
                        launch.settings.background_frame_rate=mscharged::kBackgroundFrameRates[std::size_t(change.value)-1];
                    launch.settings.background_throttle=throttle;
                    pacePlay();
                    save=[throttle,rate=launch.settings.background_frame_rate](mscharged::Settings& s) {
                        s.background_throttle=throttle;
                        s.background_frame_rate=rate;
                    };
                }
                break;
            case GameSetting::Rumble:
                // As the HOME Menu's Wii Remote settings switch it.
                launch.settings.rumble=on;
                mscharged::platform::SetNativeWpadMotorEnabled(on);
                mscharged::platform::SetWiimoteHidBindRumble(on);
                save=[on](mscharged::Settings& s) { s.rumble=on; };
                break;
            case GameSetting::RumbleStrength:
                launch.settings.rumble_strength=std::clamp(change.value,0,100);
                mscharged::platform::SetDesktopRumbleStrength(launch.settings.rumble_strength);
                save=[strength=launch.settings.rumble_strength](mscharged::Settings& s) {
                    s.rumble_strength=strength;
                };
                break;
            case GameSetting::PointerSpeed:
                launch.settings.pointer_speed=std::clamp(change.value,mscharged::kMinPointerSpeed,
                    mscharged::kMaxPointerSpeed);
                mscharged::platform::SetDesktopPointerSpeed(launch.settings.pointer_speed);
                mscharged::platform::SetWiimoteHidPointerSpeed(launch.settings.pointer_speed);
                save=[speed=launch.settings.pointer_speed](mscharged::Settings& s) { s.pointer_speed=speed; };
                break;
            case GameSetting::MousePointer:
                launch.settings.mouse_pointer=on;
                if(!watcher) mscharged::platform::SetNativeMousePointer(on);
                if(menuInput) menuInput->PlayersChanged();
                save=[on](mscharged::Settings& s) { s.mouse_pointer=on; };
                break;
            case GameSetting::NunchukPointer:
                launch.settings.nunchuk_pointer=on;
                mscharged::platform::SetWiimoteHidNunchukPointer(on);
                save=[on](mscharged::Settings& s) { s.nunchuk_pointer=on; };
                break;
            case GameSetting::ShowHud: {
                launch.settings.show_hud=on;
                auto settings=launch.settings;
                settings.tweaks=optionTweaks;
                pendingTweaks=settings.ModuleTweakMask();
                save=[on](mscharged::Settings& s) { s.show_hud=on; };
                break;
            }
            case GameSetting::WatchNewWindow:
                launch.settings.replays_new_window=on;
                save=[on](mscharged::Settings& s) { s.replays_new_window=on; };
                break;
            case GameSetting::SensorBar: {
                // From the next start, like the Wii's own setting.
                const std::string bar=on ? "top" : "bottom";
                launch.settings.sensor_bar=bar;
                save=[bar](mscharged::Settings& s) { s.sensor_bar=bar; };
                break;
            }
            case GameSetting::IrSensitivity:
                if(change.value>=1 && change.value<=5) {
                    launch.settings.ir_sensitivity=change.value;
                    save=[level=change.value](mscharged::Settings& s) { s.ir_sensitivity=level; };
                }
                break;
            case GameSetting::SpeakerVolume: {
                // Speakers the game started with play at the new volume; off or
                // on counts from the next start.
                const int volume=std::clamp(change.value,0,100);
                if(speakerAtStart)
                    mscharged::platform::SetNativeWpadSpeakerVolume(static_cast<std::uint8_t>((volume*127+50)/100));
                launch.settings.speaker_volume=volume;
                save=[volume](mscharged::Settings& s) { s.speaker_volume=volume; };
                break;
            }
            case GameSetting::Player: {
                // As the controllers play now (the free ones too), with the
                // chosen one as that player; at once, and from the next start.
                if(change.group<0 || change.group>3) break;
                const std::string device=change.value>=0 && std::size_t(change.value)<playerControllers.size()
                    ? playerControllers[std::size_t(change.value)] : std::string("off");
                const auto lineup=mscharged::platform::ChoosePlayer(mscharged::platform::GetNativePlayers().players,
                    change.group,device);
                if(!mscharged::platform::SetNativePlayers(lineup)) break;
                if(menuInput) menuInput->PlayersChanged();
                launch.settings.players=lineup;
                save=[lineup](mscharged::Settings& s) { s.players=lineup; };
                break;
            }
            // The BLUETOOTH page (Windows): the Wii Remote driver's own search.
            case GameSetting::BluetoothScanning:
                launch.settings.bluetooth_search=on;
                if(!watcher) mscharged::platform::SetWiimoteHidBluetoothSearch(on);
                save=[on](mscharged::Settings& s) { s.bluetooth_search=on; };
                break;
            case GameSetting::BluetoothRefresh:
                mscharged::platform::RequestWiimoteHidBluetooth(mscharged::platform::WiimoteBluetoothRequest::Refresh);
                break;
            case GameSetting::BluetoothSync:
                mscharged::platform::RequestWiimoteHidBluetooth(mscharged::platform::WiimoteBluetoothRequest::Sync);
                break;
            case GameSetting::BluetoothReset:
                mscharged::platform::RequestWiimoteHidBluetooth(mscharged::platform::WiimoteBluetoothRequest::Reset);
                break;
            // The KEYS pages: a key waits for the next press (taken in the
            // host frame, keyPressed), the second key goes, all reset.
            case GameSetting::KeyWait:
                stopKeyWait();
                stopHotkeyWait();
                if(change.value<0 || change.value>1 || change.group<0
                   || std::size_t(change.group)>=mscharged::KeyActionCount)
                    break;
                keyWaitAction=change.group;
                keyWaitSlot=change.value;
                mscharged::platform::SetKeyCapture(true);
                break;
            case GameSetting::KeyRemove: {
                namespace mp=mscharged::platform;
                if(change.group<0 || std::size_t(change.group)>=mscharged::KeyActionCount) break;
                const std::size_t action=std::size_t(change.group);
                stopKeyWait();
                const auto bindings=mp::ParseKeyBindings(launch.settings.keys,
                    mp::ParseHotkeys(launch.settings.hotkeys));
                if(bindings[action][1]==mp::kKeyNone) break;
                auto keys=launch.settings.keys;
                keys[action]=mp::FormatKeyBinding({bindings[action][0],mp::kKeyNone});
                keysChanged(keys);
                keysResult=texts::T("menus.keys.removed",{{"action",
                    texts::KeyActionName(mscharged::kKeyActions[action])},{"key",mp::KeyInputLabel(bindings[action][0])}});
                mscharged::platform::SessionLogLine("Keys: "+std::string(mscharged::kKeyActions[action].key)+" = "
                    +keys[action]+" (KEYS page)");
                break;
            }
            case GameSetting::ResetKeys:
                stopKeyWait();
                keysChanged(mscharged::Settings::DefaultKeys());
                keysResult=texts::T("menus.keys.reset_done");
                mscharged::platform::SessionLogLine("Keys: the defaults (KEYS page)");
                break;
            // The HOTKEYS page: a hotkey waits for its new keys (taken in
            // the host frame, hotkeyPressed), or all go back to the defaults.
            case GameSetting::HotkeyWait:
                stopKeyWait();
                stopHotkeyWait();
                if(change.value<0 || change.group<0 || std::size_t(change.group)>=mscharged::HotkeyCount) break;
                hotkeyWait=change.group;
                hotkeysResult.clear();
                mscharged::platform::SetKeyCapture(true,true);
                break;
            case GameSetting::ResetHotkeys:
                stopHotkeyWait();
                hotkeysChanged(mscharged::platform::DefaultHotkeyNames(launch.settings.keys));
                hotkeysResult=texts::T("menus.hotkeys.reset_done");
                mscharged::platform::SessionLogLine("Hotkeys: the defaults (HOTKEYS page)");
                break;
            // CONTROLS' help for a controller that can't play: the udev
            // rule's commands to the clipboard (Linux), Zadig's website for
            // the GameCube adapter's driver (Windows).
            case GameSetting::CopyUdevRule:
#if defined(__linux__)
                if(SDL_SetClipboardText(change.value==1 ? mscharged::platform::kGameCubeAdapterUdevCommands
                                                        : mscharged::platform::kWiimoteUdevCommands))
                    devicesResult=texts::T("menus.devices.copied");
                else devicesResult=texts::T("menus.devices.not_copied",{{"error",SDL_GetError()}});
#endif
                break;
            case GameSetting::OpenZadig:
                if(!SDL_OpenURL("https://zadig.akeo.ie/"))
                    devicesResult=texts::T("menus.devices.not_opened",{{"error",SDL_GetError()}});
                break;
            // The GAMEPAD pages: the profile a gamepad plays with, and that
            // profile's sticks, dead zones and gyro (a built-in one's change
            // goes into an own copy); at once, and saved.
            case GameSetting::PadProfile:
            case GameSetting::PadSticks:
            case GameSetting::PadOctagon:
            case GameSetting::PadInnerDeadzone:
            case GameSetting::PadOuterDeadzone:
            case GameSetting::PadTriggerPress:
            case GameSetting::PadGyro:
            case GameSetting::PadGyroSpeed: {
                if(change.group<0 || std::size_t(change.group)>=mscharged::kGamepadSlots) break;
                const std::size_t slot=std::size_t(change.group);
                if(change.setting==GameSetting::PadProfile) {
                    const auto& choices=padProfileChoices[slot];
                    if(change.value<0 || std::size_t(change.value)>=choices.size()) break;
                    launch.settings.pad_profile_names[slot]=
                        launch.settings.PadProfileAt(choices[std::size_t(change.value)]).name;
                    padsResult.clear();
                } else {
                    auto* profile=ownPadProfile(slot);
                    if(!profile) break;
                    switch(change.setting) {
                    case GameSetting::PadSticks:
                        if(change.value>=0 && change.value<=2) profile->sticks=mscharged::GamepadSticks(change.value);
                        break;
                    case GameSetting::PadOctagon: profile->octagon_stick=on; break;
                    case GameSetting::PadInnerDeadzone:
                        profile->inner_deadzone=std::clamp(change.value,mscharged::kMinInnerDeadzone,
                            mscharged::kMaxInnerDeadzone);
                        break;
                    case GameSetting::PadOuterDeadzone:
                        profile->outer_deadzone=std::clamp(change.value,mscharged::kMinOuterDeadzone,
                            mscharged::kMaxOuterDeadzone);
                        break;
                    case GameSetting::PadTriggerPress:
                        profile->trigger_press=std::clamp(change.value,mscharged::kMinTriggerPress,
                            mscharged::kMaxTriggerPress);
                        break;
                    case GameSetting::PadGyro: profile->gyro_pointer=on; break;
                    case GameSetting::PadGyroSpeed:
                        profile->gyro_speed=std::clamp(change.value,mscharged::kMinGyroSpeed,mscharged::kMaxGyroSpeed);
                        break;
                    default: break;
                    }
                }
                padProfilesChanged();
                mscharged::platform::SessionLogLine(GamepadProfileLine(slot,launch.settings.PadProfileOf(slot))
                    +" (GAMEPAD page)");
                save=[profiles=launch.settings.pad_profiles,names=launch.settings.pad_profile_names](
                         mscharged::Settings& s) {
                    s.pad_profiles=profiles;
                    s.pad_profile_names=names;
                };
                break;
            }
            // The PROFILE page: the gamepad's own profile renamed (every
            // gamepad playing with it follows) or deleted (they play with
            // Default); at once, and saved.
            case GameSetting::PadProfileRename:
            case GameSetting::PadProfileDelete: {
                if(change.group<0 || std::size_t(change.group)>=mscharged::kGamepadSlots) break;
                const std::size_t slot=std::size_t(change.group);
                auto& s=launch.settings;
                const int index=s.PadProfileIndex(slot);
                if(index<0) break;
                const std::string old=s.pad_profiles[std::size_t(index)].name;
                if(change.setting==GameSetting::PadProfileRename) {
                    const std::string& name=change.text;
                    const bool taken=std::any_of(s.pad_profiles.begin(),s.pad_profiles.end(),[&](const auto& other) {
                        return &other!=&s.pad_profiles[std::size_t(index)]
                            && mscharged::SamePadProfileName(other.name,name); });
                    if(!mscharged::ValidPadProfileName(name)) {
                        padsResult=texts::T("menus.pad_profile.invalid_name");
                        break;
                    }
                    if(taken) {
                        padsResult=texts::T("menus.pad_profile.name_taken",{{"name",name}});
                        break;
                    }
                    if(name==old) break;
                    for(auto& assigned:s.pad_profile_names)
                        if(mscharged::SamePadProfileName(assigned,old)) assigned=name;
                    s.pad_profiles[std::size_t(index)].name=name;
                    padsResult=texts::T("menus.pad_profile.renamed",{{"old",old},{"name",name}});
                    mscharged::platform::SessionLogLine("Gamepad profile "+old+" renamed "+name+" (PROFILE page)");
                } else {
                    s.pad_profiles.erase(s.pad_profiles.begin()+index);
                    for(auto& assigned:s.pad_profile_names)
                        if(mscharged::SamePadProfileName(assigned,old)) assigned=mscharged::kDefaultGamepadProfile;
                    padsResult=texts::T("menus.pad_profile.deleted",
                        {{"name",old},{"default",mscharged::kDefaultGamepadProfile}});
                    mscharged::platform::SessionLogLine("Gamepad profile "+old+" deleted (PROFILE page)");
                    padProfilesChanged();
                }
                save=[profiles=s.pad_profiles,names=s.pad_profile_names](mscharged::Settings& saved) {
                    saved.pad_profiles=profiles;
                    saved.pad_profile_names=names;
                };
                break;
            }
            // The STICK CALIBRATION page: its measuring starts (the host
            // frame feeds it and ends the centre's), the range's ends, or
            // the controller's sticks play as it reports them again.
            case GameSetting::PadCalibrateCenter:
            case GameSetting::PadCalibrateRange:
            case GameSetting::PadCalibrateReset: {
                namespace mp=mscharged::platform;
                if(change.group<0 || std::size_t(change.group)>=mscharged::kGamepadSlots) break;
                const std::size_t slot=std::size_t(change.group);
                calibrationResult.clear();
                if(change.setting==GameSetting::PadCalibrateRange && !on) {
                    if(calibrating==change.group && calibratingStep==2) rangesMeasured();
                    break;
                }
                stopCalibrating();
                mp::TakeDesktopStickPath(); // from here on
                const auto pad=mp::DesktopGamepads()[slot];
                if(!pad.connected || pad.calibration.id.empty()) break;
                if(change.setting==GameSetting::PadCalibrateReset) {
                    setCalibration(slot,{});
                    calibrationResult=texts::T("menus.pad_calibration.reset_done");
                    break;
                }
                calibrating=change.group;
                calibratingController=pad.calibration.id;
                if(change.setting==GameSetting::PadCalibrateCenter) {
                    calibratingStep=1;
                    centerMeasure.emplace(std::chrono::steady_clock::now());
                } else {
                    calibratingStep=2;
                    const auto sticks=mscharged::FindStickCalibrations(launch.settings.stick_calibrations,
                        calibratingController);
                    for(std::size_t n=0;n<rangeTraces.size();++n) rangeTraces[n]=mp::StickRangeTrace(sticks[n]);
                }
                break;
            }
            // The BUTTONS pages: an input waits for a press on its gamepad
            // (taken in the host frame, padPressed), the last input goes.
            case GameSetting::PadButtonWait: {
                stopPadWait();
                const int slot=change.group/mscharged::overlay::kPadActionGroup;
                const int action=change.group%mscharged::overlay::kPadActionGroup;
                if(change.value<0 || change.value>2 || change.group<0 || std::size_t(slot)>=mscharged::kGamepadSlots
                   || std::size_t(action)>=mscharged::GamepadActionCount)
                    break;
                if(!mscharged::platform::DesktopGamepads()[std::size_t(slot)].connected) {
                    padsResult=texts::T("menus.pad_buttons.not_connected",
                        {{"gamepad",texts::GamepadName(std::size_t(slot))}});
                    break;
                }
                mscharged::platform::SetDesktopGamepadCapture(slot);
                if(mscharged::platform::DesktopGamepadCaptureSlot()!=slot) break;
                padWait=slot;
                padWaitAction=action;
                padWaitInput=change.value;
                padWaitSince=std::chrono::steady_clock::now();
                break;
            }
            case GameSetting::PadButtonRemove: {
                namespace mp=mscharged::platform;
                stopPadWait();
                const int slot=change.group/mscharged::overlay::kPadActionGroup;
                const int action=change.group%mscharged::overlay::kPadActionGroup;
                if(change.group<0 || std::size_t(slot)>=mscharged::kGamepadSlots
                   || std::size_t(action)>=mscharged::GamepadActionCount)
                    break;
                auto binding=mp::ParseGamepadBindings(launch.settings.PadProfileOf(std::size_t(slot)).inputs)
                    [std::size_t(action)];
                const auto used=mp::GamepadBindingSize(binding);
                if(used==0) break;
                const auto pads=mp::DesktopGamepads();
                const auto& profile=launch.settings.PadProfileOf(std::size_t(slot));
                const auto type=pads[std::size_t(slot)].connected ? SDL_GamepadType(pads[std::size_t(slot)].type)
                    : mp::GamepadTypeOfKind(profile.controller);
                const std::string name=mp::GamepadInputLabel(binding[used-1],type);
                binding[used-1]=mp::kGamepadNone;
                setPadBinding(std::size_t(slot),std::size_t(action),binding,texts::T("menus.pad_buttons.removed",
                    {{"button",name},{"action",texts::PadActionName(std::size_t(action))}}));
                break;
            }
            case GameSetting::DiscordStatus:
                launch.settings.discord_status=on;
                if(on && !discordPresence) startDiscord();
                else if(!on && discordPresence) {
                    discordPresence.reset();
                    gamePresence.reset();
                    mscharged::platform::SessionLogLine("Discord status: off (Settings)");
                }
                save=[on](mscharged::Settings& s) { s.discord_status=on; };
                break;
            case GameSetting::DiscordPictures:
                // The rows take it at their next frame.
                launch.settings.discord_pictures=on;
                mscharged::platform::SessionLogLine(std::string("Discord pictures in RANKED: ")+(on ? "on" : "off")
                    +" (Settings)");
                save=[on](mscharged::Settings& s) { s.discord_pictures=on; };
                break;
            // A training match's options (the TRAINING page): the module has
            // them for its next frame, and the next start.
            case GameSetting::TrainingItem:
                if(change.value>=0 && std::size_t(change.value)<mscharged::kTrainingItems.size()) {
                    const std::string item=mscharged::kTrainingItems[std::size_t(change.value)];
                    launch.settings.training_item=item;
                    save=[item](mscharged::Settings& s) { s.training_item=item; };
                }
                break;
            case GameSetting::TrainingFielders: {
                const int fielders=std::clamp(change.value,0,4);
                launch.settings.training_away_fielders=fielders;
                save=[fielders](mscharged::Settings& s) { s.training_away_fielders=fielders; };
                break;
            }
            case GameSetting::TrainingGoalie:
                launch.settings.training_away_goalie=on;
                save=[on](mscharged::Settings& s) { s.training_away_goalie=on; };
                break;
            case GameSetting::TrainingSkipGoals:
                launch.settings.training_skip_goals=on;
                save=[on](mscharged::Settings& s) { s.training_skip_goals=on; };
                break;
            case GameSetting::TrainingSkill:
                if(change.value>=0 && std::size_t(change.value)<mscharged::kTrainingSkills.size()) {
                    const std::string skill=mscharged::kTrainingSkills[std::size_t(change.value)];
                    launch.settings.training_away_skill=skill;
                    save=[skill](mscharged::Settings& s) { s.training_away_skill=skill; };
                }
                break;
            }
            switch(change.setting) {
            case GameSetting::TrainingItem:
            case GameSetting::TrainingFielders:
            case GameSetting::TrainingGoalie:
            case GameSetting::TrainingSkipGoals:
            case GameSetting::TrainingSkill:
                ConfigureTraining(module,launch.settings);
                // The item and the opponent's skill count at once.
                if(menuCommand && (change.setting==GameSetting::TrainingItem
                                   || change.setting==GameSetting::TrainingSkill)) {
                    const ChargedMenuCommand command{CHARGED_MENU_TRAINING,
                        change.setting==GameSetting::TrainingItem ? 1 : 0,0};
                    menuCommand(&command,sizeof command);
                }
                mscharged::platform::SessionLogLine("Training: "+launch.settings.training_item+", "
                    +std::to_string(launch.settings.training_away_fielders)+" opponent fielders, goalie "
                    +(launch.settings.training_away_goalie ? "on" : "off")+", skill "
                    +launch.settings.training_away_skill+", skip goals "
                    +(launch.settings.training_skip_goals ? "on" : "off")+" (TRAINING page)");
                break;
            default: break;
            }
            // The menus' Advanced page shows what is saved (most of it counts
            // from the next start).
            if(save) save(advanced);
            // A slider being dragged saves once it is let go.
            if(save && !change.live) {
                try {
                    mscharged::SaveSettings(launch.config.path,save);
                } catch(const std::exception& error) {
                    overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
                }
            }
        };
        // Recharged's menus' players' pictures (the player's own Mii, the
        // others' Miis), and their Online, Ranked and prompt: the model as it
        // is now and what the player did.
        // A picture of the program's as a menu's texture (the overlay cannot
        // free one), or none.
        auto assetTexture=[&](const std::filesystem::path& file,const char* what)->ImTextureID {
            const auto path=mscharged::PathUtf8(executableDirectory/"assets"/file);
            SDL_Surface* png=SDL_LoadPNG(path.c_str());
            SDL_Surface* rgba=png ? SDL_ConvertSurface(png,SDL_PIXELFORMAT_RGBA32) : nullptr;
            if(png) SDL_DestroySurface(png);
            ImTextureID texture{};
            if(rgba && rgba->w>0 && rgba->h>0) {
                std::vector<unsigned char> pixels(std::size_t(rgba->w)*std::size_t(rgba->h)*4);
                for(int row=0;row<rgba->h;++row)
                    std::memcpy(pixels.data()+std::size_t(row)*std::size_t(rgba->w)*4,
                                static_cast<const unsigned char*>(rgba->pixels)+std::size_t(row)*std::size_t(rgba->pitch),
                                std::size_t(rgba->w)*4);
                texture=aurora_imgui_add_texture(std::uint32_t(rgba->w),std::uint32_t(rgba->h),pixels.data());
            } else
                mscharged::platform::SessionLogLine(std::string("Menus: no ")+what+" ("+path+" cannot be read): "
                    +SDL_GetError());
            if(rgba) SDL_DestroySurface(rgba);
            return texture;
        };
        // The flags' atlas, the large one (the menus draw flags taller than
        // the game's rows), made the first time a menu or the scorebug shows
        // a flag, and the ranks', made the first time one shows a rank.
        std::optional<ImTextureID> flagAtlas, rankAtlas;
        auto flagAtlasTexture=[&]()->ImTextureID {
            if(!flagAtlas) flagAtlas=assetTexture(std::filesystem::path("flags")/"flags_large.png","flags");
            return *flagAtlas;
        };
        auto rankAtlasTexture=[&]()->ImTextureID {
            if(!rankAtlas) rankAtlas=assetTexture(std::filesystem::path("ranks")/"ranks.png","rank icons");
            return *rankAtlas;
        };
        // The season's logo on PLAY ONLINE and a Ranked Rush's, each made
        // when its name changes; none for a name without one (it stands in).
        struct NamedLogo {
            std::string_view prefix;
            std::string (*file)(std::string_view);
            const char* folder;
            const char* label;
            std::string key{};
            ImTextureID texture{};
        };
        NamedLogo namedLogos[]={
            {mscharged::overlay::kSeasonLogo,mscharged::overlay::SeasonLogoFile,"seasons","season logo"},
            {mscharged::overlay::kRushLogo,mscharged::overlay::RushLogoFile,"rushes","Ranked Rush logo"},
        };
        auto namedLogoTexture=[&](NamedLogo& logo,const std::string& key)->ImTextureID {
            if(key==logo.key) return logo.texture;
            logo.key=key;
            logo.texture={};
            const std::string file=logo.file(std::string_view(key).substr(logo.prefix.size()));
            if(!file.empty()) logo.texture=assetTexture(std::filesystem::path(logo.folder)/file,logo.label);
            return logo.texture;
        };
        // The stadiums on STADIUM PREFERENCES, read one a frame once it opens.
        std::map<std::string,ImTextureID> stadiumPictures;
        int stadiumReadFrame=-1;
        auto stadiumTexture=[&](const std::string& stadium)->ImTextureID {
            if(const auto found=stadiumPictures.find(stadium);found!=stadiumPictures.end()) return found->second;
            if(stadiumReadFrame==ImGui::GetFrameCount()) return {};
            stadiumReadFrame=ImGui::GetFrameCount();
            return stadiumPictures[stadium]=assetTexture(std::filesystem::path("stadiums")/(stadium+".png"),
                                                         "stadium picture");
        };
        auto overlayImage=[&](const std::string& key)->ImTextureID {
#if defined(MSCHARGED_CONSOLE_MENUS)
            // (ACCOUNT changed its face: not in the save before the next start.)
            if(key=="mii:own" && consoleProfile && consoleProfile->Model().changed
               && !consoleProfile->Model().face.empty())
                return ImTextureID(miiHeads.Head(consoleProfile->Model().face));
#endif
            if(key=="mii:own") return ownMiiTexture;
            if(key==mscharged::overlay::kFlagAtlas) return flagAtlasTexture();
            if(key==mscharged::overlay::kRankAtlas) return rankAtlasTexture();
            for(NamedLogo& logo:namedLogos)
                if(key.rfind(logo.prefix,0)==0) return namedLogoTexture(logo,key);
            if(key.rfind("miidata:",0)==0) return ImTextureID(miiHeads.Head(key));
            if(key.rfind("stadium:",0)==0) return stadiumTexture(key.substr(8));
            return overlayPictures.Images()(key);
        };
        // The game's LEADERBOARD (tweak patch 0101) or online menu (0102)
        // shows: the leaderboards are fetched for it, and looked at now and
        // then; what the LEADERBOARD was last given (`sent`: the ladder's
        // rows, none for its own boards), and the online menu.
        struct {
            bool shown=false;
            std::chrono::steady_clock::time_point next{};
            bool given=false;
            std::optional<std::vector<ChargedLadderRow>> sent;
            int you=-1;
            std::optional<ChargedHubStanding> hub;
        } gameLadder;
        // The server's clock now, from what it said (`now`) when the feed
        // had it (`fetched`).
        auto serverNow=[](std::int64_t now,std::chrono::steady_clock::time_point fetched) {
            return now+std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now()-fetched).count();
        };
        // The Ranked Rush to show from the feed's answer (`rush`, which came
        // `fetched`): one to come or running, its seconds left by the server's
        // clock (a start passed meanwhile: running).
        auto rushShown=[&](const std::optional<mscharged::platform::RankedRush>& rush,
                           std::chrono::steady_clock::time_point fetched)
            -> std::optional<mscharged::overlay::RankedModel::Rush> {
            if(!rush || (rush->stage!="scheduled" && rush->stage!="running")) return std::nullopt;
            const std::int64_t now=serverNow(rush->now,fetched);
            mscharged::overlay::RankedModel::Rush shown;
            shown.name=rush->name;
            shown.running=now>=rush->starts_at;
            shown.left=(shown.running ? rush->ends_at : rush->starts_at)-now;
            if(shown.left<=0) return std::nullopt;
            shown.me=rush->me;
            shown.players=rush->players;
            return shown;
        };
        // `online` and `settings`: those parts are built (they cost; the rest
        // of the model stays as made); `leaderboard`: it shows, its data is
        // fetched; `find`: FIND A PLAYER looks for players by that part of a
        // name (empty: it doesn't).
        auto buildOverlayModel=[&](mscharged::overlay::GameOverlayModel& model,bool leaderboard,bool online=true,
                                   bool settings=true,bool stats=false,const std::string& find={},
                                   bool titles=false,bool stadiums=false) {
            namespace ov=mscharged::overlay;
            // Competitive play that started after the overlay: its data from now on.
            if(!panelFeed && competitive && !panelFeedLate) {
                panelFeedLate=true;
                std::string off;
                panelFeed=mscharged::platform::OnlinePanelFeed::Start(launch.settings.profile_server,
                    mscharged::platform::ProfileSessionFile(mscharged::DataFolder(executableDirectory),launch.config.path),
                    challengeRules,launch.discord_friends,
                    [](const std::string& text) { mscharged::platform::SessionLogLine(text); },&off);
                if(!panelFeed) mscharged::platform::SessionLogLine("Overlay: the Online tab is off ("+off+")");
                else panelFeed->SetOwnMiis(ownMiisForServer());
            }
            if(panelFeed) if(auto notice=panelFeed->TakeNotice()) overlayNotice=*notice;
            const bool inMatchNow=inMatch();
            if(online) {
                const auto snapshot=panelFeed ? panelFeed->Latest() : mscharged::platform::OnlinePanelFeed::Snapshot{};
                ov::OnlinePanelContext context;
                context.me=snapshot.me;
                context.discord_friends=snapshot.discord_friends;
                if(context.me.name.empty() && competitive) context.me.name=competitive->PlayerName();
                context.in_match=inMatchNow;
                {
                    using Gate=mscharged::launcher::OnlineGateState;
                    using Lock=ov::UpdateLock;
                    const auto gate=static_cast<Gate>(onlineGateState.load());
                    context.update_lock=gate==Gate::Checking ? Lock::Checking
                        : gate==Gate::Outdated               ? Lock::Outdated
                        : gate==Gate::Unchecked              ? Lock::Unchecked
                                                             : Lock::None;
                }
                context.game=std::string(release->game_id,4);
                if(competitive)
                    if(const auto set=competitive->CurrentSet())
                        context.score=ov::OnlinePanelContext::Score{set->won,set->lost};
                // What a challenge starts from: the server's rule sets and the
                // player's presets, the one used last ([online] challenge_rules) first.
                context.rule_sets=snapshot.rule_sets;
                context.my_presets=myPresets;
                context.built_in_presets=builtInPresets;
                context.chosen_rules=challengeRules;
                // Sets anyone may watch (servers from 1.3.49).
                if(versionAtLeast(snapshot.server_version,1,3,49)) context.viewable=letWatch;
                context.can_challenge=!snapshot.rule_sets.empty();
                context.random_games=versionAtLeast(snapshot.server_version,1,2,1);
                // A search for a random opponent (servers 1.2.4 on), and how long it runs.
                context.searches=versionAtLeast(snapshot.server_version,1,2,4);
                context.search=snapshot.search;
                if(snapshot.search)
                    context.search_seconds=int(snapshot.server_time-snapshot.search->since
                        +std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now()
                            -snapshot.fetched).count());
                context.loading=panelFeed && !snapshot.loaded;
                if(!snapshot.party_missing) context.party=snapshot.party;
                // Party invites between Discord friends (servers 1.3.42 on).
                context.discord_party=versionAtLeast(snapshot.server_version,1,3,42);
                context.guest_here=partyGuestPad>=0;
                // FIND A PLAYER's players, once the answer is for its name.
                context.find_name=find;
                context.found_missing=snapshot.found_missing;
                context.found_answered=!find.empty() && snapshot.found_name==find;
                if(context.found_answered) context.found=snapshot.found;
                // Without a player profile the tab invites to make one.
                context.signed_out=!panelFeed;
                if(panelFeed && !snapshot.error.empty()) {
                    context.message=snapshot.error;
                    context.error=true;
                } else context.message=overlayNotice;
                model.online=ov::MakeOnlinePanelModel(snapshot.lists,snapshot.match,context);
                // What the player sent from this game and waits for: on top
                // of QUICK PLAY, with its cancel.
                const auto now=std::chrono::steady_clock::now();
                std::optional<mscharged::platform::CompetitiveHost::PendingAsk> asked;
                if(competitive && panelFeed) asked=competitive->PendingRequest();
                if(asked) {
                    using Kind=mscharged::platform::CompetitiveHost::RequestKind;
                    auto& request=model.online.request;
                    const auto words=describeRequest(*asked,now);
                    request.waiting=true;
                    request.search=asked->kind==Kind::Search;
                    request.kicker=words.title;
                    request.status=words.text;
                    if(asked->match && model.online.set.match==asked->match)
                        request.opponent=model.online.set.opponent;
                    else {
                        request.opponent.name=asked->opponent;
                        request.opponent.initials=ov::Initials(asked->opponent);
                    }
                }
                // The last set played here: REMATCH <name> under QUICK PLAY's
                // three, unless another set goes on or a request waits.
                if(sessionSet && competitive && panelFeed) {
                    using How=mscharged::platform::CompetitiveHost::SetEnd::How;
                    using Stage=ov::OnlinePanelSet::Stage;
                    const auto& last=*sessionSet;
                    const auto& set=model.online.set;
                    auto& rematch=model.online.rematch;
                    const std::string name=last.opponent.empty()
                        ? std::string(texts::T("menus.messages.unnamed_opponent")) : last.opponent;
                    const bool thisSet=set.match==last.match;
                    rematch.shown=!asked && (set.stage==Stage::None || set.stage==Stage::Ended);
                    rematch.match=last.match;
                    if(thisSet) rematch.opponent=set.opponent;
                    else {
                        rematch.opponent.name=name;
                        rematch.opponent.image=ov::PictureKey(last.opponent_avatar,last.opponent_mii);
                        rematch.opponent.initials=ov::Initials(name);
                        rematch.opponent.tint_seed=last.match;
                    }
                    const bool won=last.how==How::OpponentForfeited || (last.how==How::Over && last.won>last.lost);
                    const bool lost=last.how==How::Forfeited || (last.how==How::Over && last.lost>last.won);
                    rematch.title=won ? texts::T("menus.sets.won") : lost ? texts::T("menus.sets.lost")
                        : texts::T("menus.sets.draw");
                    rematch.tone=won ? ov::Tone::Good : lost ? ov::Tone::Bad : ov::Tone::Neutral;
                    rematch.status=texts::T("menus.sets.against",{{"name",name}});
                    rematch.rules=last.rules;
                    rematch.won=last.won;
                    rematch.lost=last.lost;
                    rematch.games=last.games;
                    rematch.you_pick=last.rematch_turn==1;
                    rematch.stadium=last.stadium;
                    if(!last.coop) rematch.viewable_about=texts::T("menus.watchable.ask_about",{{"name",name}});
                    if(context.in_match) rematch.blocked=texts::T("menus.blocked.you_in_match");
                    else if(context.update_lock!=ov::UpdateLock::None)
                        rematch.blocked=ov::UpdateLockReason(context.update_lock);
                    else if(thisSet && set.opponent.presence==ov::Presence::Offline)
                        rematch.blocked=texts::T("menus.rematch.offline",{{"name",name}});
                    rematch.can=rematch.blocked.empty();
                }
                // Ranked: Play RANKED (the player's own Mii, else one they
                // choose in the game), and the leaderboards while it is shown.
                {
                    auto& ranked=model.ranked;
                    ranked.going=rankedStage!=CHARGED_SET_NONE;
                    // The RANKED queue (servers from 1.3.43): Play RANKED joins it.
                    queueServer=competitive && competitive->QueueServer();
                    ranked.queued=false;
                    if(const auto queue=competitive ? competitive->CurrentQueue() : std::nullopt) {
                        ranked.queued=true;
                        ranked.queue_status=describeQueue(*queue,std::chrono::steady_clock::now()).text;
                    }
                    ranked.waiting=rankedStage==CHARGED_SET_BOOT
                        && std::chrono::steady_clock::now()-rankedSince>=std::chrono::seconds(2);
                    if(!startRanked) ranked.blocked=texts::T("menus.ranked.blocked_game");
                    // (The queue waits through an offline match.)
                    else if(context.in_match && !(queueServer && !netplaySession))
                        ranked.blocked=texts::T("menus.ranked.blocked_match");
                    else if(context.update_lock!=ov::UpdateLock::None)
                        ranked.blocked=ov::UpdateLockReason(context.update_lock);
                    else if(competitive && competitive->CurrentSet())
                        ranked.blocked=texts::T("menus.ranked.blocked_set");
                    else if(snapshot.search) ranked.blocked=texts::T("menus.ranked.blocked_search");
                    // RANKED is one against one: not with a party (2v2 sets are).
                    else if(model.online.party.full()) ranked.blocked=texts::T("menus.ranked.blocked_party");
                    // A RANKED draft goes by the server's tickets, which only
                    // competitive play asks for (the launcher signed in as the
                    // game started): without it every draft would end at once.
                    else if(!competitive) ranked.blocked=texts::T("menus.ranked.blocked_signed_out");
                    // The server's RANKED meets only Discord players (a test
                    // player counts on a test server).
                    else if(snapshot.ranked_needs_discord && snapshot.me.account!="discord"
                            && snapshot.me.account!="test")
                        ranked.blocked=texts::T("menus.ranked.blocked_discord");
                    // The server gives no ticket while mariostrikers.gg,
                    // which rates RANKED, has no profile for the player.
                    else if(competitive->RankedNeedsSiteProfile())
                        ranked.blocked=texts::T("menus.ranked.blocked_mariostrikers");
                    // Logged in, the server's ticket comes within seconds;
                    // without it the draft would end at once.
                    else if(competitive->RankedTicketMissing())
                        ranked.blocked=texts::T("menus.ranked.blocked_ticket");
                    ranked.can_play=ranked.blocked.empty() && !ranked.going && !ranked.queued;
                    // The corner's TAKE IT too: the pages hide the cards,
                    // and over the game's online menu, where a RANKED match
                    // ends, the ONLINE hub always shows.
                    if(ranked.blocked.empty() && !context.in_match)
                        if(const auto other=rankedToTake())
                            ranked.take=describeToTake(*other,std::chrono::steady_clock::now()).text;
                    ranked.official=rankedOfficial ? rankedOfficial->name : std::string();
                    ranked.official_rules=rankedOfficial ? rankedOfficial->about : std::string();
                    ranked.signed_out=!panelFeed;
                    ranked.boards=snapshot.leaderboard;
                    ranked.season_left.reset();
                    if(const auto& boards=ranked.boards; boards && boards->mariostrikers
                       && !boards->mariostrikers->season.empty())
                        if(const auto end=mscharged::launcher::ParseRfc3339(boards->mariostrikers->ends_at))
                            if(const auto left=*end-std::int64_t(std::time(nullptr)); left>0) ranked.season_left=left;
                    ranked.missing=snapshot.leaderboard_missing;
                    ranked.rush=rushShown(snapshot.rush,snapshot.rush_fetched);
                    // The Rushes beside RANKED's own on the LEADERBOARD,
                    // each one's time left by the server's clock.
                    ranked.board_rushes.clear();
                    for(const auto& rush:snapshot.board_rushes) {
                        const std::int64_t now=serverNow(rush.now,snapshot.board_rushes_fetched);
                        const std::string stage=rush.stage=="running" && now>=rush.ends_at ? "settling" : rush.stage;
                        ranked.board_rushes.push_back({rush.id,rush.name,stage,std::max<std::int64_t>(0,rush.ends_at-now),
                                                       rush.published});
                    }
                    ranked.rush_standings=snapshot.rush_standings;
                    ranked.stadiums=snapshot.stadiums;
                    ranked.stadiums_missing=snapshot.stadiums_missing;
                }
                // The player's records, for their profile.
                model.online.stats=snapshot.stats;
                model.online.stats_missing=snapshot.stats_missing;
                // The titles to pick, for TITLE.
                model.online.titles=snapshot.titles;
                model.online.titles_error=snapshot.titles_error;
                model.online.title_picking=snapshot.title_picking;
            }
            if(panelFeed) panelFeed->WantLeaderboard(leaderboard || gameLadder.shown);
            if(panelFeed) panelFeed->WantStats(stats);
            if(panelFeed) panelFeed->WantTitles(titles);
            if(panelFeed) panelFeed->WantStadiums(stadiums);
            if(panelFeed) panelFeed->FindPlayers(online ? find : std::string());
            if(ownMiiFace.valid() && ownMiiFace.wait_for(std::chrono::seconds(0))==std::future_status::ready)
                if(const auto face=ownMiiFace.get())
                    ownMiiTexture=aurora_imgui_add_texture(std::uint32_t(face->width),std::uint32_t(face->height),
                        face->rgba.data());
            // Without a Discord picture the player is their Mii: the one drawn here.
            if(online && ownMiiTexture && model.online.me.image.rfind("http",0)!=0) model.online.me.image="mii:own";
            model.options.tweaks=optionTweaks;
            // Settings: the display and sound as they are now.
            if(settings) buildSettings(model.settings);
            else pollGraphicsCards();
            // (WATCH LIVE and REPLAYS have it, not the options.)
            model.settings.watch_new_window=launch.settings.WatchInNewWindow(true);
            model.settings.console=mscharged::platform::kConsole;
        };
        // P2 joins (their controller's channel) or leaves (-1): the module
        // plays them beside player 1, the server pairs the sets by it (a pair
        // at one computer meets another pair); `tell`: the server hears it
        // (not when it refused P2 itself).
        auto setPartyGuest=[&](int pad,std::chrono::steady_clock::time_point now,bool tell=true) {
            if(pad==partyGuestPad)return;
            partyGuestPad=pad;
            if(configureCompetitiveGuest) configureCompetitiveGuest(pad);
            if(tell && panelFeed) {
                panelFeed->SetPartyGuest(pad>=0);
                partyGuestSentAt=now;
            }
            mscharged::platform::SessionLogLine(pad>=0 ? "Party: player 2 joined on controller "+std::to_string(pad+1)
                                                       : std::string("Party: player 2 left"));
            if(hostOverlay)
                hostOverlay->ShowMessage(pad>=0 ? texts::T("menus.party.messages.guest_joined",
                                                           {{"number",std::to_string(pad+1)}})
                                                : texts::T("menus.party.messages.guest_left"),now);
        };
        // RECHARGED_CAPTURE_ONLINE's stadium preferences, kept here alone.
        std::optional<mscharged::platform::StadiumPreferences> sampleStadiums;
        if(std::getenv("RECHARGED_CAPTURE_ONLINE"))
            sampleStadiums=mscharged::platform::StadiumPreferences{{"lava_pit","storm_ship"},{"the_dump","the_wastelands"}};
        auto applyOnline=[&](const mscharged::overlay::OnlinePanelActions& online,
                             const mscharged::overlay::RankedActions& ranked,
                             const mscharged::overlay::GameOverlayModel& model)->bool {
            bool started=false;
            // With a server that has the RANKED queue, Play RANKED joins it
            // and leaves the player where they are.
            if(ranked.play && model.ranked.can_play && queueServer && competitive && cupUnderWay()) {
                mscharged::platform::SessionLogLine("Ranked queue: not joined during a cup or Striker Challenges");
                hostOverlay->ShowMessage(texts::T("menus.messages.queue_not_in_cup"),std::chrono::steady_clock::now(),
                    std::chrono::seconds(8));
            } else if(ranked.play && model.ranked.can_play && queueServer && competitive) {
                competitive->JoinQueue(std::string(release->game_id,4));
                queueTook=false;
                mscharged::platform::SessionLogLine("Ranked queue: Play RANKED joins the RANKED queue");
                hostOverlay->ShowMessage(texts::T("menus.messages.queue_joined_auto"),std::chrono::steady_clock::now(),
                    std::chrono::seconds(8));
                started=true;
                // Over the game's online menu the pages come back at once:
                // to QUICK PLAY, which has the queue and TAKE IT.
                if(onlineLanding) onlineLanding(true);
            } else if(ranked.play && startRanked && model.ranked.can_play) {
                if(startRanked(ownMii ? launch.competitive_mii.data() : nullptr,
                               ownMii ? unsigned(launch.competitive_mii.size()) : 0u)) {
                    mscharged::platform::SessionLogLine(std::string("Ranked: Play RANKED")
                        +(ownMii ? " with the player's own Mii" : " with the Mii online last in the game (no own Mii)"));
                    rankedStage=CHARGED_SET_BOOT;
                    rankedSince=std::chrono::steady_clock::now();
                    started=true;
                    if(onlineLanding) onlineLanding(true);
                    // Off to another match: what the player waits for is called off.
                    if(competitive) competitive->CallOffRequest();
                    hostOverlay->ShowMessage(texts::T("menus.messages.off_to_ranked"),std::chrono::steady_clock::now());
                } else overlayNotice=texts::T("menus.notices.ranked_cannot_start");
            }
            if(ranked.stop && stopRanked) {
                stopRanked();
                mscharged::platform::SessionLogLine("Ranked: the way to RANKED stopped");
                rankedStage=CHARGED_SET_NONE;
                // On the way for the queue's offer: its opponent hears it at once.
                if(competitive && competitive->CurrentQueue()) competitive->LeaveQueue();
            }
            // TAKE IT on a page: as on the card in the corner.
            if(ranked.take)
                if(const auto other=rankedToTake()) {
                    (other->searching ? sStatusTakeSearch : sStatusTakeIt).fetch_add(1);
                    started=true;
                }
            if(ranked.leave_queue && competitive && competitive->CurrentQueue()) {
                competitive->LeaveQueue();
                mscharged::platform::SessionLogLine("Ranked queue: left on the RANKED page");
                hostOverlay->ShowMessage(texts::T("menus.messages.queue_left"),std::chrono::steady_clock::now());
            }
            if(ranked.stadiums) {
                if(sampleStadiums) sampleStadiums=ranked.stadiums;
                else if(panelFeed) panelFeed->ChooseStadiums(*ranked.stadiums);
            }
            // First: what goes out below goes with it.
            if(online.set_viewable) {
                letWatch=*online.set_viewable;
                if(competitive) competitive->LetWatch(letWatch);
                mscharged::platform::SessionLogLine(letWatch ? "Menus: anyone can watch the player's friends' sets"
                    : "Menus: the player's friends' sets stay private");
                try {
                    mscharged::SaveSettings(launch.config.path,[&](mscharged::Settings& settings) {
                        settings.challenge_viewable=letWatch;
                    });
                } catch(const std::exception& error) {
                    overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
                }
            }
            const std::int64_t set=model.online.set.match;
            // Online play waits for an update: the pages offer nothing that
            // goes online (the model), and nothing that would gets through.
            const bool locked=onlineLocked();
            // A challenge, a search or a rematch sent: the menus close and the
            // box in the corner waits for it (CompetitiveHost::PendingRequest),
            // the game back from its online menus to the main menu.
            bool sent=false;
            using Kind=mscharged::platform::CompetitiveHost::RequestKind;
            const auto asked=competitive ? competitive->PendingRequest() : std::nullopt;
            if(online.cancel_request && competitive) competitive->CancelRequest();
            if(panelFeed) {
                if(online.challenge && !locked) {
                    const auto& challenge=*online.challenge;
                    if(competitive) {
                        mscharged::platform::CompetitiveHost::ChallengeRequest request{challenge.player,
                            challenge.rule_set,challenge.rules,challenge.name,challenge.discord_friend,
                            challenge.opponent};
                        // A party's set (either side's): every computer says READY first.
                        const auto* row=mscharged::overlay::FindRow(model.online,"p"+std::to_string(challenge.player));
                        request.ready_check=partyReadyCheck() || (row && row->in_party);
                        competitive->Challenge(std::move(request));
                        sent=true;
                    } else {
                        panelFeed->Challenge(challenge.player,challenge.rule_set,challenge.rules,challenge.name,
                                             challenge.discord_friend,letWatch);
                        overlayNotice=texts::T("menus.notices.challenge_sent");
                    }
                }
                // A co-op set against the CPU with the party's partner: it
                // goes at once (the game moves on to it like any set).
                if(online.coop && !locked && competitive) {
                    const auto& coop=*online.coop;
                    mscharged::platform::CompetitiveHost::ChallengeRequest request;
                    request.rule_set=coop.rule_set;
                    request.rules=coop.rules;
                    request.name=coop.name;
                    request.opponent=coop.opponent;
                    request.coop=true;
                    request.ready_check=true;
                    competitive->Challenge(std::move(request));
                    sent=true;
                }
                // Do not disturb stops a search first; a search makes the
                // player available first (give and take).
                if(online.stop_search) {
                    if(asked && asked->kind==Kind::Search) competitive->CancelRequest();
                    else {
                        panelFeed->StopSearch();
                        overlayNotice=texts::T("menus.notices.search_stopped");
                    }
                }
                const bool search=online.search && !locked;
                if(online.set_available && !(search && competitive)) panelFeed->SetAvailable(*online.set_available);
                if(search) {
                    const auto& rules=*online.search;
                    if(competitive) {
                        competitive->Search({rules.rule_set,rules.rules,rules.name,std::string(release->game_id,4),
                                             online.set_available.value_or(false)});
                        sent=true;
                    } else {
                        panelFeed->StartSearch(rules.rule_set,rules.rules,rules.name,std::string(release->game_id,4));
                        overlayNotice=texts::T("menus.notices.searching");
                    }
                }
                // The party (2v2).
                if(online.party_invite && !locked) {
                    const auto* row=mscharged::overlay::FindRow(model.online,"p"+std::to_string(*online.party_invite));
                    panelFeed->InviteToParty(*online.party_invite,row && row->discord);
                    if(row)
                        overlayNotice=texts::T("menus.party.messages.invite_sent",{{"name",row->name}});
                }
                if(online.party_accept && !locked) panelFeed->AnswerPartyInvite(*online.party_accept,true);
                if(online.party_decline) panelFeed->AnswerPartyInvite(*online.party_decline,false);
                if(online.party_withdraw) panelFeed->WithdrawPartyInvite(*online.party_withdraw);
                if(online.party_leader) panelFeed->MakePartyLeader(*online.party_leader);
                if(online.party_kick) panelFeed->KickFromParty(*online.party_kick);
                if(online.party_leave) panelFeed->LeaveParty();
                if(online.add_friend) panelFeed->AddFriend(*online.add_friend);
                if(online.remove_friend) panelFeed->RemoveFriend(*online.remove_friend);
                for(const auto& [player,block]:{std::pair(online.block,true),std::pair(online.unblock,false)}) {
                    if(!player) continue;
                    panelFeed->Block(*player,block);
                    if(const auto* row=mscharged::overlay::FindRow(model.online,"p"+std::to_string(*player)))
                        overlayNotice=texts::T(block ? "menus.notices.blocked" : "menus.notices.unblocked",
                            {{"name",row->name}});
                }
                if(online.add_mii_friend) panelFeed->AddMiiFriend(*online.add_mii_friend);
                if(online.remove_mii_friend) panelFeed->RemoveMiiFriend(*online.remove_mii_friend);
                // The pick's Discord token comes from the link the launcher
                // keeps (closed while the game runs).
                if(online.pick_title)
                    panelFeed->PickTitle(*online.pick_title,mscharged::platform::DiscordLinkFile(
                        mscharged::DataFolder(executableDirectory),launch.config.path));
                if(online.ready && !locked) panelFeed->ReadyToPlay(set,true);
                // The set's Withdraw of what the player waits for: its cancel.
                if(online.cancel) {
                    if(asked && asked->kind!=Kind::Search && asked->match==set) competitive->CancelRequest();
                    else panelFeed->Cancel(set);
                }
            }
            if(online.party_guest_out) setPartyGuest(-1,std::chrono::steady_clock::now());
            if(competitive) {
                // An accept starts the set in this game; a rematch (QUICK
                // PLAY's, of the last set played here) asks the opponent.
                if((online.accept && !locked) || online.decline)
                    competitive->Answer(set,online.accept && !locked,online.accept ? online.stadium : std::string());
                const auto& rematch=model.online.rematch;
                if(online.rematch && !locked && rematch.shown && rematch.can) {
                    competitive->PlayAgain(rematch.match,true,online.stadium,rematch.opponent.name,
                                           partyReadyCheck());
                    sent=true;
                }
            }
            if(sent) {
                // (Only from the game's online menu: elsewhere its wish to
                // leave would wait for the next visit.)
                ChargedMenuSnapshot menu{};
                if(leaveOnline && menuSnapshot && menuSnapshot(&menu,sizeof menu) && menu.online_menu) leaveOnline();
                started=true;
            }
            if(online.set_challenge_rules) {
                challengeRules=*online.set_challenge_rules;
                if(panelFeed) panelFeed->SetChallengeRules(challengeRules);
                try {
                    mscharged::SaveChallengeRules(launch.config.path,challengeRules);
                } catch(const std::exception& error) {
                    overlayNotice=texts::T("menus.notices.rules_not_saved",{{"error",error.what()}});
                }
            }
            return started;
        };
        auto buildPrompt=[&](mscharged::overlay::OverlayPrompt& prompt) {
            namespace ov=mscharged::overlay;
            using Kind=CardPrompt::Kind;
            const std::string& who=cardPrompt.opponent;
            prompt.opponent.name=who;
            prompt.opponent.image=mscharged::overlay::PictureKey(cardPrompt.avatar,cardPrompt.mii);
            prompt.opponent.initials=ov::Initials(who);
            prompt.opponent.tint_seed=std::int64_t(std::hash<std::string>{}(who)&0x7FFFFFFF);
            switch(cardPrompt.kind) {
            case Kind::Challenge:
            case Kind::Rematch: {
                const bool rematch=cardPrompt.kind==Kind::Rematch;
                prompt.kind=rematch ? ov::OverlayPrompt::Kind::Rematch : ov::OverlayPrompt::Kind::Challenge;
                prompt.kicker=rematch ? texts::T("menus.prompt.rematch")
                    : cardPrompt.random ? texts::T("menus.prompt.random_challenge")
                    : texts::T("menus.prompt.challenge");
                prompt.title=rematch ? texts::T("menus.prompt.wants_rematch",{{"name",who}})
                    : texts::T("menus.prompt.challenges_you",{{"name",who}});
                prompt.detail=cardPrompt.rules;
                // Who picked the stadium and drafts first, or that the player picks it now.
                prompt.turn=cardPrompt.pick ? std::string(texts::T("menus.prompt.your_pick"))
                    : cardPrompt.turn==0 ? texts::T("menus.prompt.their_pick",{{"name",who}}) : std::string();
                prompt.primary=texts::T("menus.prompt.accept");
                prompt.secondary=texts::T("menus.prompt.decline");
                prompt.note=cardPrompt.random ? texts::T("menus.prompt.random_note") : texts::T("menus.prompt.note");
                break;
            }
            case Kind::SetOver:
                prompt.kind=ov::OverlayPrompt::Kind::SetOver;
                prompt.kicker=texts::T("menus.set_end.over_kicker");
                prompt.title=cardPrompt.won>cardPrompt.lost ? texts::T("menus.set_end.won")
                    : cardPrompt.lost>cardPrompt.won ? texts::T("menus.set_end.lost") : texts::T("menus.set_end.draw");
                prompt.primary=texts::T("menus.set_end.rematch");
                prompt.secondary=texts::T("menus.set_end.not_now");
                prompt.note=texts::T("menus.set_end.rematch_asks_note",{{"name",who}});
                // Together against the CPU: the rematch goes at once.
                if(cardPrompt.coop) {
                    prompt.kicker=texts::T("menus.coop.kicker");
                    prompt.note=texts::T("menus.coop.rematch_note",{{"name",who}});
                }
                break;
            // An opponent found: no question, the game goes to RANKED (out of
            // the match first); there the connection's screen asks whoever
            // didn't take the match with TAKE IT.
            case Kind::QueueAccepted:
                prompt.kind=ov::OverlayPrompt::Kind::Queue;
                prompt.kicker=texts::T("menus.prompt.queue_kicker");
                prompt.title=texts::T("menus.prompt.queue_found");
                prompt.detail=texts::T(cardPrompt.inMatch ? "menus.prompt.queue_going_soon_match"
                    : "menus.prompt.queue_going_soon");
                if(rankedOfficial) prompt.turn=texts::T("menus.ranked.official",{{"rules",rankedOfficial->about}});
                if(!cardPrompt.took) prompt.note=texts::T("menus.prompt.queue_screen_note");
                prompt.primary=texts::T("menus.prompt.leave_queue");
                break;
            case Kind::QueueGoing:
                prompt.kind=ov::OverlayPrompt::Kind::Queue;
                prompt.kicker=texts::T("menus.prompt.queue_kicker");
                prompt.title=texts::T("menus.prompt.queue_going");
                prompt.detail=texts::T("menus.prompt.queue_off_detail");
                if(!cardPrompt.took) prompt.note=texts::T("menus.prompt.queue_screen_note");
                prompt.primary=texts::T("menus.prompt.leave_queue");
                break;
            case Kind::QueueStart:
                prompt.kind=ov::OverlayPrompt::Kind::Queue;
                prompt.kicker=texts::T("menus.prompt.queue_kicker");
                prompt.title=texts::T("menus.prompt.queue_start_title");
                if(cardPrompt.start==4) {
                    prompt.detail=texts::T("menus.prompt.queue_couch_wait_detail");
                    prompt.primary=texts::T("menus.prompt.play_on");
                    prompt.note=texts::T("menus.prompt.queue_couch_note");
                } else {
                    prompt.detail=cardPrompt.start==2 ? texts::T("menus.prompt.queue_cup_detail")
                        : texts::T("menus.prompt.queue_challenges_detail");
                    prompt.primary=cardPrompt.start==2 ? texts::T("menus.prompt.start_cup")
                        : texts::T("menus.prompt.start_challenges");
                    prompt.secondary=texts::T("menus.prompt.stay_in_queue");
                }
                break;
            case Kind::QueueFled: {
                prompt.kind=ov::OverlayPrompt::Kind::Queue;
                prompt.kicker=texts::T("menus.prompt.queue_kicker");
                const auto question=ov::QueueQuestionFor(cardPrompt.fled);
                prompt.title=question.title;
                prompt.detail=question.detail;
                prompt.primary=texts::T("menus.prompt.stay_in_queue");
                prompt.secondary=texts::T("menus.prompt.leave_queue");
                prompt.back=1; // B changes nothing: they are in the queue
                break;
            }
            case Kind::SetStopped:
                prompt.kind=ov::OverlayPrompt::Kind::SetStopped;
                prompt.kicker=cardPrompt.kicker.empty() ? std::string(texts::T("menus.set_end.stopped_kicker"))
                    : cardPrompt.kicker;
                prompt.title=cardPrompt.title.empty() ? std::string(texts::T("menus.set_end.stopped"))
                    : cardPrompt.title;
                prompt.detail=cardPrompt.reason;
                prompt.primary=cardPrompt.primary.empty() ? std::string(texts::T("menus.set_end.play_again"))
                    : cardPrompt.primary;
                prompt.secondary=texts::T("menus.set_end.not_now");
                prompt.note=cardPrompt.note.empty() ? texts::T("menus.set_end.play_again_note",{{"name",who}})
                    : cardPrompt.note;
                break;
            }
            // After a set: whose turn its rematch is.
            if(cardPrompt.kind==Kind::SetOver || cardPrompt.kind==Kind::SetStopped)
                prompt.turn=cardPrompt.turn==1 ? std::string(texts::T("menus.set_end.rematch_your_pick"))
                    : cardPrompt.turn==0 ? texts::T("menus.set_end.rematch_their_pick",{{"name",who}}) : std::string();
            // Together against the CPU: no turns, the leader always picks.
            if(cardPrompt.coop && cardPrompt.kind==Kind::SetOver) prompt.turn=prompt.note;
            if(cardPrompt.pick) prompt.stadium=cardPrompt.stadium.empty() ? std::string("random") : cardPrompt.stadium;
            // Who may watch: the challenger asks, and the accept answers; a
            // rematch asks the other player.
            if(cardPrompt.viewable) {
                prompt.watch=texts::T("menus.watchable.asks",{{"name",who}});
                prompt.viewable=letWatch;
                prompt.viewable_about=texts::T("menus.watchable.answer_about");
            } else if(cardPrompt.rematches && panelFeed
                      && versionAtLeast(panelFeed->Latest().server_version,1,3,49)) {
                prompt.viewable=letWatch;
                prompt.viewable_about=texts::T("menus.watchable.ask_about",{{"name",who}});
            }
            prompt.has_score=cardPrompt.hasScore;
            prompt.won=cardPrompt.won;
            prompt.lost=cardPrompt.lost;
            prompt.games=cardPrompt.games;
            // A partner's set: their leader answers for both.
            if(!cardPrompt.leader.empty() && (cardPrompt.kind==Kind::SetOver || cardPrompt.kind==Kind::SetStopped)) {
                prompt.primary=texts::T("menus.set_end.close");
                prompt.secondary.clear();
                prompt.stadium.clear();
                prompt.viewable.reset();
                prompt.turn.clear();
                prompt.note=texts::T("menus.set_end.leader_decides",{{"name",cardPrompt.leader}});
            }
            // Online play waits for an update: every first answer here would
            // start a set, so only the second one is offered, and why (the
            // queue's cards: an update ends its stay anyway).
            if(onlineLocked() && prompt.kind!=ov::OverlayPrompt::Kind::Queue) {
                using Gate=mscharged::launcher::OnlineGateState;
                using Lock=ov::UpdateLock;
                const auto gate=static_cast<Gate>(onlineGateState.load());
                prompt.primary=prompt.secondary;
                prompt.secondary.clear();
                prompt.stadium.clear();
                prompt.viewable.reset();
                prompt.note=ov::UpdateLockNote(gate==Gate::Checking ? Lock::Checking
                    : gate==Gate::Outdated ? Lock::Outdated : Lock::Unchecked);
            }
        };
        // A ready check (a party's set: every computer says READY before it
        // goes): its card comes before the other prompts while it waits and a
        // moment after it ended. The one hidden with BACK (its match), the
        // stadium picked on it, the last one seen (its end's message once it
        // goes) and the last one alerted.
        using ReadyCheck=mscharged::platform::CompetitiveHost::ReadyCheck;
        std::int64_t readyHidden=0, readyAlerted=0, readyStadiumOf=0;
        std::string readyStadium, readyShownKey;
        std::optional<ReadyCheck> readyLast;
        auto readyName=[&](const std::string& name) {
            return name.empty() ? std::string(texts::T("menus.messages.unnamed_opponent")) : name;
        };
        auto readySecondsLeft=[](const ReadyCheck& check,std::chrono::steady_clock::time_point now) {
            return std::max<long long>(0,std::chrono::ceil<std::chrono::seconds>(check.deadline-now).count());
        };
        // Who it ran out waiting for (the first but the player still waiting).
        auto readyMissing=[&](const ReadyCheck& check) {
            for(const auto* side:{&check.top,&check.bottom})
                for(const auto& computer:*side)
                    if(!computer.you && computer.answer=="waiting") return readyName(computer.name);
            return std::string();
        };
        // The stadium of a rematch the player's READY picks: picked here, else the set's.
        auto readyPick=[&](const ReadyCheck& check) {
            if(!check.pick) return std::string();
            if(readyStadiumOf==check.match && !readyStadium.empty()) return readyStadium;
            return check.stadium.empty() ? std::string("random") : check.stadium;
        };
        // What the card shows changes: a second gone, an answer, its end.
        auto readyPromptKey=[&](const ReadyCheck& check,std::chrono::steady_clock::time_point now) {
            std::string key=std::to_string(check.match)+"/"+check.ended+"/"+check.ended_by+"/"
                +std::to_string(check.ended.empty() ? readySecondsLeft(check,now) : 0)+"/"+readyPick(check)
                +(check.you_answer ? "/a" : "/-")+(onlineLocked() ? "/l" : "/-")+(check.viewable ? "/v" : "/-");
            for(const auto* side:{&check.top,&check.bottom})
                for(const auto& computer:*side) key+="/"+computer.answer;
            return key;
        };
        auto buildReadyPrompt=[&](const ReadyCheck& check,std::chrono::steady_clock::time_point now,
                                  mscharged::overlay::OverlayPrompt& prompt) {
            namespace ov=mscharged::overlay;
            using Side=ov::OverlayPrompt::ReadySide;
            using Player=ov::OverlayPrompt::ReadyPlayer;
            prompt.kind=ov::OverlayPrompt::Kind::ReadyCheck;
            prompt.kicker=texts::T("menus.ready_check.title");
            auto& card=prompt.ready;
            const auto row=[&](const ReadyCheck::Computer& computer) {
                ov::OnlinePanelRow made;
                made.name=readyName(computer.name);
                made.image=ov::PictureKey(computer.avatar,computer.mii);
                made.initials=ov::Initials(made.name);
                made.tint_seed=computer.player;
                made.country=computer.country;
                return made;
            };
            int players=0,yourPlayers=0;
            for(const auto* side:{&check.top,&check.bottom})
                for(const auto& computer:*side) {
                    players+=computer.players;
                    if((side==&check.top)==check.top_yours) yourPlayers+=computer.players;
                }
            card.mode=check.coop ? std::string(texts::T("menus.coop.kicker"))
                : check.rematch  ? std::string(texts::T("menus.prompt.rematch"))
                : check.random   ? std::string(texts::T("menus.prompt.random_challenge"))
                : players>=4     ? std::string(texts::T("menus.ready_check.friendly"))
                                 : std::string(texts::T("menus.prompt.challenge"));
            // Who started it (first on top).
            if(!check.top.empty()) prompt.opponent=row(check.top.front());
            const std::string starter=readyName(check.starter);
            prompt.title=check.you_started ? std::string(texts::T("menus.ready_check.you_started"))
                : check.rematch            ? texts::T("menus.ready_check.wants_rematch",{{"name",starter}})
                : !check.top_yours         ? texts::T(yourPlayers>=2 ? "menus.ready_check.challenges_party"
                                                                     : "menus.ready_check.challenges_you",
                                                          {{"name",starter}})
                                           : texts::T("menus.ready_check.wants_to_play",{{"name",starter}});
            const std::string skill=mscharged::platform::RuleChoiceLabel(mscharged::platform::CpuSkillChoices(),
                                                                         check.cpu_skill);
            prompt.detail=check.coop ? texts::T("menus.coop.rules",{{"rules",check.rules},{"skill",skill}})
                : check.rules;
            if(check.ended.empty()) {
                const long long seconds=readySecondsLeft(check,now);
                card.clock_label=texts::T("menus.ready_check.cancels_in");
                card.clock=clockText(seconds);
                card.left=std::clamp(float(seconds)/60.0f,0.0f,1.0f);
            }
            card.versus=texts::T("menus.ready_check.versus");
            const auto fill=[&](const std::vector<ReadyCheck::Computer>& computers,bool yours,Side& side) {
                int count=0;
                for(const auto& computer:computers) count+=computer.players;
                side.label=yours ? std::string(texts::T(count>=2 ? "menus.ready_check.your_party"
                                                                  : "menus.ready_check.your_side"))
                    : count>=2 && !computers.empty()
                    ? mscharged::texts::Upper(texts::T("menus.ready_check.their_party",
                                                       {{"name",readyName(computers.front().name)}}))
                    : std::string(texts::T("menus.ready_check.opponent"));
                if(computers.size()>=2) side.aside=texts::Count("menus.ready_check.computers",
                                                                 static_cast<long long>(computers.size()));
                for(const auto& computer:computers) {
                    Player player;
                    player.person=row(computer);
                    player.name=player.person.name;
                    player.you=computer.you;
                    if(computer.you) player.note=texts::T("menus.ready_check.you");
                    // One that never answered, once it ran out; who called it off.
                    const bool missed=check.ended=="expired" && computer.answer=="waiting";
                    const bool calledOff=check.ended=="cancelled" && check.ended_by_id==computer.player;
                    player.tag=missed ? texts::T("menus.ready_check.tag_no_answer")
                        : calledOff                  ? texts::T("menus.ready_check.tag_called_off")
                        : computer.answer=="ready"   ? texts::T("menus.ready_check.tag_ready")
                        : computer.answer=="not_now" ? texts::T("menus.ready_check.tag_not_now")
                                                     : texts::T("menus.ready_check.tag_waiting");
                    player.tone=missed ? ov::Tone::Away
                        : calledOff                  ? ov::Tone::Bad
                        : computer.answer=="ready"   ? ov::Tone::Good
                        : computer.answer=="not_now" ? ov::Tone::Bad
                                                     : ov::Tone::Neutral;
                    side.players.push_back(player);
                    // Their player 2 at that computer: its answer is theirs.
                    if(computer.players>=2) {
                        Player guest=player;
                        guest.person=ov::OnlinePanelRow{};
                        guest.person.initials=texts::T("menus.party.guest_initials");
                        guest.person.tint_seed=computer.player+1;
                        guest.name=texts::T("menus.party.guest_name");
                        guest.note=texts::T("menus.ready_check.one_answer");
                        guest.you=false;
                        side.players.push_back(std::move(guest));
                    }
                }
            };
            fill(check.top,check.top_yours,card.top);
            // Co-op: the party together, the CPU below.
            if(check.coop) {
                card.bottom.label=texts::T("menus.coop.cpu");
                card.bottom.cpu=texts::T("menus.ready_check.cpu",{{"skill",mscharged::texts::Upper(skill)}});
            } else fill(check.bottom,!check.top_yours,card.bottom);
            if(check.ended=="declined") {
                card.banner=check.ended_by_you
                    ? texts::T("menus.ready_check.ended_you_not_now",{{"name",mscharged::texts::Upper(starter)}})
                    : texts::T("menus.ready_check.ended_not_ready",
                               {{"name",mscharged::texts::Upper(readyName(check.ended_by))}});
                card.banner_tone=ov::Tone::Bad;
            } else if(check.ended=="expired") {
                card.banner=texts::T("menus.ready_check.ended_time");
                card.banner_tone=ov::Tone::Away;
            } else if(!check.ended.empty()) {
                card.banner=check.ended_by.empty() ? std::string(texts::T("menus.ready_check.ended_party_changed"))
                    : check.ended_by_you ? std::string(texts::T("menus.ready_check.ended_you_called_off"))
                    : texts::T("menus.ready_check.ended_called_off",
                               {{"name",mscharged::texts::Upper(check.ended_by)}});
                card.banner_tone=ov::Tone::Bad;
            }
            if(!check.ended.empty()) return; // its banner only; BACK closes it
            // Everybody so far lets anyone watch: the player's READY says
            // whether they do too.
            if(check.viewable) {
                prompt.watch=check.you_answer ? texts::T("menus.watchable.asks",{{"name",starter}})
                    : std::string(texts::T("menus.watchable.if_all_agree"));
                if(check.you_answer) {
                    prompt.viewable=letWatch;
                    prompt.viewable_about=texts::T("menus.watchable.answer_about");
                }
            }
            if(check.you_started) {
                prompt.primary=texts::T("menus.ready_check.cancel");
                prompt.note=texts::T("menus.ready_check.note_starter");
            } else if(check.you_answer) {
                prompt.primary=texts::T("menus.ready_check.ready");
                prompt.secondary=texts::T("menus.ready_check.not_now");
                prompt.stadium=readyPick(check);
                prompt.note=check.pick ? std::string(texts::T("menus.prompt.your_pick"))
                    : std::string(texts::T("menus.ready_check.note"));
                // Online play waits for an update: READY would start a set.
                if(onlineLocked()) {
                    using Gate=mscharged::launcher::OnlineGateState;
                    using Lock=ov::UpdateLock;
                    const auto gate=static_cast<Gate>(onlineGateState.load());
                    prompt.primary=prompt.secondary;
                    prompt.secondary.clear();
                    prompt.stadium.clear();
                    prompt.viewable.reset();
                    prompt.note=ov::UpdateLockNote(gate==Gate::Checking ? Lock::Checking
                        : gate==Gate::Outdated ? Lock::Outdated : Lock::Unchecked);
                }
            } else prompt.note=texts::T("menus.ready_check.note_ready");
        };
        // How a ready check that went ended, as a message (none for the
        // player's own NOT NOW or call-off, nor for one that went on to its
        // set: the set's start says that).
        auto readyEndMessage=[&](const ReadyCheck& check) {
            if(check.ended=="declined" && !check.ended_by_you)
                return texts::T("menus.messages.ready_check_not_ready",{{"name",readyName(check.ended_by)}});
            if(check.ended=="expired") {
                const std::string missing=readyMissing(check);
                return missing.empty() ? std::string(texts::T("menus.messages.ready_check_time_up"))
                    : texts::T("menus.messages.ready_check_no_answer",{{"name",missing}});
            }
            if(check.ended=="cancelled" && !check.ended_by_you)
                return check.ended_by.empty() ? std::string(texts::T("menus.messages.ready_check_party_changed"))
                    : texts::T("menus.messages.ready_check_called_off",{{"name",check.ended_by}});
            return std::string();
        };
        // The card's answer (1 its first button, 2 the second, B or BACK).
        auto answerReadyCheck=[&](const ReadyCheck& check,int answer) {
            // Ended, or already answered here: BACK hides it.
            if(!check.ended.empty() || (!check.you_started && !check.you_answer)) {
                if(answer==2 || !check.ended.empty()) readyHidden=check.match;
                return;
            }
            // The starter: CANCEL calls it off; BACK hides the card (the box
            // in the corner keeps its CANCEL).
            if(check.you_started) {
                if(answer==1) {
                    // Not asked by this game (asked before a restart): the
                    // match itself is called off.
                    const auto asked=competitive->PendingRequest();
                    if(asked && asked->match==check.match) competitive->CancelRequest();
                    else competitive->CallOff(check.match);
                }
                else readyHidden=check.match;
                mscharged::platform::SessionLogLine(std::string("Competitive: the ready check of match ")
                    +std::to_string(check.match)+(answer==1 ? " called off" : " hidden"));
                return;
            }
            const bool ready=answer==1 && !onlineLocked();
            competitive->AnswerReadyCheck(check.match,ready,ready ? readyPick(check) : std::string());
        };
        if(menuInput && !watcher) {
            std::string off;
            // The Discord friends come from the launcher (the game has no
            // Discord SDK); the feed asks which of them play.
            panelFeed=mscharged::platform::OnlinePanelFeed::Start(launch.settings.profile_server,
                mscharged::platform::ProfileSessionFile(mscharged::DataFolder(executableDirectory),launch.config.path),
                launch.settings.challenge_rules,launch.discord_friends,
                [](const std::string& text) { mscharged::platform::SessionLogLine(text); },&off);
            if(!panelFeed) mscharged::platform::SessionLogLine("Menus: the online pages are off ("+off+")");
            else panelFeed->SetOwnMiis(ownMiisForServer());
            if(panelFeed && !launch.discord_friends.empty())
                mscharged::platform::SessionLogLine("Menus: "+std::to_string(launch.discord_friends.size())
                    +" Discord friends from the launcher");
            if(launch.settings.panel_hint) {
                const std::string key=mscharged::platform::HotkeyLabel(hotkeys[mscharged::HotkeyPanel]);
                panelHint=mscharged::runtime::HostOverlay::Hint{mscharged::platform::GameMenuKeys(key),
                    texts::T("menus.hint.game_menu")};
            }
        }
        // Recharged's menus in the game's look (the UI kit): the Recharged menu
        // on F1/HOME, the prompts, an online match's menu, and with the
        // development switch "Override retail menus" the game's pause menu,
        // Options and the main menu's ONLINE too (declared after what their
        // callbacks use, which outlives them).
        // (The feeds' versions start at 0: never shown, the first one is built.)
        constexpr std::uint64_t kNotShown=~std::uint64_t{0};
        // The TOURNAMENT page shows the profile server's tournament (asked on a thread of its own while the page is
        // open), whose sets are the server's.
        std::unique_ptr<mscharged::platform::TournamentFeed> tournamentFeed;
        std::uint64_t tournamentShown=kNotShown, tournamentListShown=kNotShown;
        std::int64_t tournamentShownId=0;
        // The last moment of the player's set told (TournamentCallOf), at
        // which feed answer.
        std::string tournamentCallKey;
        std::uint64_t tournamentCalled=0;
        // The opponent's READY that came while the player was busy (its key):
        // asked again once they are free.
        std::string tournamentCallHeld;
        // The trophy room showed at the last look (READY holds only there).
        bool tournamentInRoom=false;
        if(!spectating) {
            std::string off;
            tournamentFeed=mscharged::platform::TournamentFeed::Start(launch.settings.profile_server,
                mscharged::platform::ProfileSessionFile(mscharged::DataFolder(executableDirectory),launch.config.path),
                [](const std::string& text) { mscharged::platform::SessionLogLine(text); },&off);
            if(!tournamentFeed) mscharged::platform::SessionLogLine("Menus: TOURNAMENT has no tournaments ("+off+")");
        }
        // WATCH LIVE: the games being played now, and the window the player
        // watches one in, beside this game.
        const auto pageLog=[](const std::string& text) { mscharged::platform::SessionLogLine(text); };
        mscharged::runtime::TeamPictures teamPictures(launch.disc_path,pageLog);
        std::unique_ptr<mscharged::runtime::LivePage> livePage;
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
        if(!spectating && (!launch.settings.online_server.empty() || std::getenv("RECHARGED_CAPTURE_LIVE")))
            livePage=std::make_unique<mscharged::runtime::LivePage>(launch.settings.online_server,teamPictures,pageLog);
#endif
        // REPLAYS: the player's own matches, watched the same way.
        std::unique_ptr<mscharged::runtime::ReplayPage> replayPage;
        // (A console plays them on the image the game runs, no other.)
        if(!spectating)
            replayPage=std::make_unique<mscharged::runtime::ReplayPage>(replayFolder,launch.disc_path,
                mscharged::platform::kConsole ? mscharged::launcher::LibraryFolder{}
                    : mscharged::launcher::LibraryFolder{
                          mscharged::ResolveGameFolder(launch.settings,launch.config.path),
                          launch.settings.folder_subfolders},teamPictures,pageLog);
        mscharged::platform::WatchWindow liveWindow;
        mscharged::runtime::WatchPads livePads;
        bool liveHolds=false; // that window has the controllers and the sound
        bool liveClicked=false,replaysClicked=false,communityClicked=false; // the side buttons
        std::optional<std::chrono::steady_clock::time_point> liveLeaves; // told to close
        std::chrono::steady_clock::time_point liveChecked{};
        // Until that window comes to the front: when it was opened, and when
        // the message saying so was last renewed.
        std::optional<std::chrono::steady_clock::time_point> liveOpens;
        std::chrono::steady_clock::time_point liveOpensShown{};
        const char* liveFailed="menus.live.failed"; // what to say when it closes with an error
        // The window: this program once more, with `replay` on `image`.
        // `ticket` (a watch ticket) goes once it has ended.
        // Without a new window ([replays] new_window) the game closes and this
        // program starts again with the match in its place, then with the game
        // once more; not while the player waits for a match or plays a set.
        const auto openFolder=std::filesystem::absolute(mscharged::DataFolder(executableDirectory));
        mscharged::platform::OpenHere openHere(openFolder,spectating ? mscharged::platform::OpenHere::Order::Watching
                                                                     : mscharged::platform::OpenHere::Order::Game);
        bool leavesForMatch=false;
#if defined(MSCHARGED_WATCHES_INSIDE)
        // A console's watching: what was picked, and how far it is. Starting
        // waits for the main menu to rest, Ending for the game to be on its
        // way back there (charged_begin_watch, charged_end_watch).
        struct {
            enum class Step { Off, Starting, On, Ending } step=Step::Off;
            std::filesystem::path file;
            bool ticket=false; // a watch ticket: it goes once it is read
            std::string name;
            const char* failed="";
            std::chrono::steady_clock::time_point asked{}; // when Starting began
            bool said=false;
            bool keys=false;   // ReplaySpeedKeys is registered
            bool cleared=false; // Ending: the watched match's own screens are gone
            bool asks=false;   // a question of the player's own game shows over the match
            bool yields=false; // and has the controllers (the player's own menus)
            // The controllers: the button in the corner they lit (-1 none
            // yet: the first press only shows the buttons), where each stick
            // leans, since when each holds B, and when the way back was said.
            int lit=-1;
            std::array<int,4> sticks{};
            std::array<std::optional<std::chrono::steady_clock::time_point>,4> holdsB{};
            std::chrono::steady_clock::time_point wayBackSaid{};
        } inside;
#endif
        // Nothing of the player's own is under way that watching would end.
        const auto freeToWatch=[&] {
            return !inMatch() && !cupUnderWay() && !netplaySession && !inRanked.On() && !searchGo
                && rankedStage==CHARGED_SET_NONE
                && !(competitive && (competitive->CurrentSet() || competitive->CurrentQueue()
                                     || competitive->PendingRequest()));
        };
        const auto watchesInPlace=[&] {
#if defined(MSCHARGED_WATCHES_INSIDE)
            return inside.step==decltype(inside)::Step::Off && freeToWatch();
#else
            return !launch.settings.WatchInNewWindow(true) && !leavesForMatch && freeToWatch();
#endif
        };
        // A match offered to the open window, until that says whether it takes it.
        std::optional<mscharged::platform::Offer> liveOffer;
        std::string liveOffered;
        // `arguments`: the image and the match, for the launcher's part of
        // this program where the image is to be found.
        const auto leaveForMatch=[&](std::vector<std::string> arguments,const std::string& name) {
            namespace mp=mscharged::platform;
            mp::GameReturn back;
            const std::vector<std::string> own{"--disc",mscharged::PathUtf8(std::filesystem::absolute(launch.disc_path)),
                "--config",mscharged::PathUtf8(std::filesystem::absolute(launch.config.path))};
            back.arguments=own;
            if(mp::LauncherReopenKnown()) {
                back.launcher=mp::LauncherReopenArguments();
                back.reopen=mp::LauncherReopenOn();
            } else // started without the launcher: with its own arguments again
                for(int n=1;n<argc;++n) {
                    const std::string_view argument=argv[n];
                    if(argument=="--disc" || argument=="--disk" || argument=="--config") ++n;
                    else if(argument.rfind("--disc=",0)!=0 && argument.rfind("--disk=",0)!=0
                            && argument.rfind("--config=",0)!=0) back.arguments.emplace_back(argument);
                }
            back.update_verified=launch.update_verified;
            back.competitive_mii=launch.competitive_mii;
            back.discord_friends=launch.discord_friends;
            mp::LeaveGameReturn(back);
            arguments.insert(arguments.end(),{own[2],own[3],
                (SDL_GetWindowFlags(host.window)&SDL_WINDOW_FULLSCREEN) ? "--fullscreen" : "--window"});
            mp::ReopenAs(arguments);
            leavesForMatch=true;
            mp::SessionLogLine("Live: the game closes to watch "+name+" in its place, and starts again after it");
            if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.live.in_place"),std::chrono::steady_clock::now(),
                                                     std::chrono::seconds(10));
            SDL_Event quit{};
            quit.type=SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        };
        // What was dropped on this window, as a file (a link's ticket).
        SDL_AddEventWatch(TakeDrops,nullptr);
        const auto takeDropped=[&]()->std::optional<std::filesystem::path> {
            std::string dropped;
            {
                const std::lock_guard lock(sDroppedMutex);
                dropped.swap(sDropped);
            }
            if(dropped.empty()) return std::nullopt;
            if(!mscharged::IsWatchLink(dropped)) return mscharged::PathFromUtf8(dropped);
            std::string error;
            std::error_code ignored;
            const auto ticket=mscharged::WriteWatchLinkTicket(dropped,std::filesystem::temp_directory_path(ignored),error);
            if(!ticket.empty()) return ticket;
            mscharged::platform::SessionLogLine("Live: a link did not open: "+error);
            return std::nullopt;
        };
        // (Without an image the launcher's part of the program finds it.)
        auto openWatch=[&](const std::filesystem::path& image,const std::filesystem::path& replay,
                           const std::filesystem::path& ticket,const std::string& name,const char* failed) {
            const auto now=std::chrono::steady_clock::now();
            using mscharged::PathUtf8;
#if defined(MSCHARGED_WATCHES_INSIDE)
            if(!watchesInPlace()) {
                mscharged::platform::SessionLogLine("Watching: "+name+" did not open: the player is not free");
                if(hostOverlay) hostOverlay->ShowMessage(texts::T("switch.watch.busy"),now,std::chrono::seconds(6));
                return;
            }
            inside.step=decltype(inside)::Step::Starting;
            inside.file=replay;
            inside.ticket=!ticket.empty();
            inside.name=name;
            inside.failed=failed;
            inside.asked=now;
            inside.said=false;
            return;
#endif
            if(leavesForMatch) return;
            // A match is watched already: this one goes into its window.
            if(liveWindow.Running()) {
                if(liveOffer) return;
                liveOffered=name;
                if(!liveOffer.emplace().Make(openFolder,replay)) {
                    liveOffer.reset();
                    mscharged::platform::SessionLogLine("Live: "+name+": the open window takes no match now");
                    if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.live.running"),now);
                }
                return;
            }
            const std::vector<std::string> on=image.empty() ? std::vector<std::string>{"--launcher"}
                : std::vector<std::string>{"--disc",PathUtf8(std::filesystem::absolute(image))};
            if(watchesInPlace()) {
                auto arguments=on;
                arguments.insert(arguments.end(),{"--replay",PathUtf8(std::filesystem::absolute(replay))});
                leaveForMatch(std::move(arguments),name);
                return;
            }
            liveFailed=failed;
            std::string error;
            auto arguments=on;
            arguments.insert(arguments.end(),{"--config",PathUtf8(std::filesystem::absolute(launch.config.path)),
                "--window","--replay",PathUtf8(std::filesystem::absolute(replay))});
            if(!liveWindow.Open(mscharged::platform::ThisProgram(),arguments,ticket,error)) {
                mscharged::platform::SessionLogLine("Live: "+name+" did not open: "+error);
                if(hostOverlay) hostOverlay->ShowMessage(texts::T(failed),now);
                return;
            }
            mscharged::platform::SessionLogLine("Live: watching "+name+" in a window of its own");
            liveLeaves.reset();
            liveOpens=liveOpensShown=now;
            if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.live.opening"),now);
        };
#if defined(MSCHARGED_CONSOLE_MENUS)
        // ACCOUNT changes nothing in a match, in a set or on the way to one.
        const auto profileLocked=[&] {
            return inMatch() || rankedStage!=CHARGED_SET_NONE
                || (competitive && (competitive->InMatch() || competitive->CurrentSet() || competitive->CurrentQueue()
                                    || competitive->PendingRequest()));
        };
#endif
        auto watchLive=[&](const std::string& key) {
            const auto now=std::chrono::steady_clock::now();
            const auto say=[&](const std::string& text) { if(hostOverlay) hostOverlay->ShowMessage(text,now); };
#if defined(MSCHARGED_WATCHES_INSIDE)
            if(!watchesInPlace()) {
                if(hostOverlay) hostOverlay->ShowMessage(texts::T("switch.watch.busy"),now,std::chrono::seconds(6));
                return;
            }
            const auto& tickets=openFolder;
#else
            std::error_code ignored;
            const auto tickets=std::filesystem::temp_directory_path(ignored);
#endif
            if(mscharged::ui::IsReplayKey(key)) {
                if(!replayPage || !replayPage->Prepare(key)) say(texts::T("menus.replays.failed"));
                else if(!liveWindow.Running() && !watchesInPlace()) say(texts::T("menus.live.opening"));
                return;
            }
            const auto game=livePage ? livePage->Find(key) : std::nullopt;
            if(!game) return say(texts::T("menus.live.over"));
            std::string error;
            const auto ticket=mscharged::WriteWatchLinkTicket(game->watch,tickets,error);
            const std::string name=(game->tournament ? "tournament set " : "match ")+std::to_string(game->id);
            if(ticket.empty()) {
                mscharged::platform::SessionLogLine("Live: "+name+" did not open: "+error);
                return say(texts::T("menus.live.failed"));
            }
            openWatch(launch.disc_path,ticket,ticket,name,"menus.live.failed");
        };
        // The game shows its menus, past the start's screens. SceneList: LEGAL,
        // SUPER_LOADING, BOOT_LOADING(_JPN), MOVIE_PLAYER, NLG_LOGO,
        // INTRO_MOVIE; ASYNC_LOADING, WIDESCREEN_LOADING.
        auto pastStart=[&] {
            ChargedPresenceSnapshot game{};
            if(!presenceSnapshot || !presenceSnapshot(&game,sizeof game) || game.scene_count<=0
               || (game.in_match && game.mode!=2)) return false;
            const int top=game.scenes[0];
            return !((top>=16 && top<=22) || top==25 || top==26);
        };
        // What the watched match's window changed of the settings (WATCH
        // OPTIONS) counts for this game too.
        auto adoptWatchOptions=[&] {
            using mscharged::overlay::GameSetting;
            mscharged::Settings saved;
            try {
                saved=mscharged::LoadConfig(launch.config.path,true).settings;
            } catch(const std::exception&) {
                return; // it is told where it matters: the next save
            }
            const auto apply=[&](GameSetting setting,int value) {
                mscharged::overlay::GameSettingChange change{setting,value};
                change.live=true; // it is saved already
                applySetting(change);
            };
            auto& now=launch.settings;
            now.replays_show_players=saved.replays_show_players;
            if(saved.master_volume!=now.master_volume) apply(GameSetting::MasterVolume,saved.master_volume);
            if(saved.mute!=now.mute) apply(GameSetting::Mute,saved.mute);
            if(saved.sound_volumes!=now.sound_volumes) {
                now.sound_volumes=saved.sound_volumes;
                if(configureSoundVolumes)
                    configureSoundVolumes(now.sound_volumes.data(),int(now.sound_volumes.size()));
                advanced.sound_volumes=saved.sound_volumes;
            }
            for(std::size_t n=0;saved.hud!=now.hud && n<kHudStyles.size();++n)
                if(saved.hud==kHudStyles[n]) apply(GameSetting::HudStyle,int(n));
            for(std::size_t n=0;saved.fps_overlay_corner!=now.fps_overlay_corner
                                && n<std::size(mscharged::overlay::kPerformanceCorners);++n)
                if(saved.fps_overlay_corner==mscharged::overlay::kPerformanceCorners[n])
                    apply(GameSetting::PerformanceCorner,int(n));
            if(saved.fps_overlay!=now.fps_overlay && hostOverlay) apply(GameSetting::PerformanceNumbers,saved.fps_overlay);
        };
        auto serviceLive=[&](std::chrono::steady_clock::time_point now) {
            // A Watch link or a replay opened while the game is at its menus
            // comes here when the player wants no new windows; what was
            // dropped on the window in any case (not while a match is played).
            if(!spectating) {
                if(!returnNotice.empty() && hostOverlay && pastStart()) {
                    mscharged::platform::SessionLogLine("Live: "+returnNotice);
                    hostOverlay->ShowMessage(std::exchange(returnNotice,{}),now,std::chrono::seconds(8));
                }
                openHere.Accept(hostOverlay && bootReady && !liveWindow.Running() && watchesInPlace());
                auto file=openHere.Take();
                if(!file) file=takeDropped();
                if(file && (inMatch() || (competitive && competitive->CurrentSet()))) {
                    mscharged::platform::SessionLogLine("Live: "+mscharged::PathUtf8(file->filename())
                                                        +" was not opened: a match is being played");
                    if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.live.in_match"),now,std::chrono::seconds(6));
                } else if(file) openWatch({},*file,{},"what was opened","menus.live.failed");
            }
            if(const auto took=liveOffer ? liveOffer->Answer(1500) : std::nullopt) {
                mscharged::platform::SessionLogLine("Live: "+liveOffered+(*took ? " goes on in the open window"
                                                                               : " was not taken by the open window"));
                if(!*took && hostOverlay) hostOverlay->ShowMessage(texts::T("menus.live.running"),now);
                liveOffer.reset();
            }
            // The replay picked, and the image it plays on.
            if(const auto ready=replayPage ? replayPage->Take() : std::nullopt) {
                if(!ready->image.empty())
                    openWatch(ready->image,ready->replay,{},"replay "+mscharged::PathUtf8(ready->replay.filename()),
                              "menus.replays.failed");
                else if(hostOverlay) hostOverlay->ShowMessage(ready->why,now,std::chrono::seconds(6));
            }
            if(const auto code=liveWindow.Ended()) {
                mscharged::platform::SessionLogLine("Live: the watched match's window closed ("+std::to_string(*code)+")");
                const bool left=liveLeaves.has_value();
                liveLeaves.reset();
                liveOpens.reset();
                adoptWatchOptions();
                // It goes on with a match that window could not play.
                const auto next=*code==mscharged::platform::kWatchOtherExit
                    ? mscharged::platform::TakeFromWindow(openFolder) : std::nullopt;
                if(next && !left && !inMatch() && !(competitive && competitive->CurrentSet()))
                    openWatch({},*next,{},mscharged::PathUtf8(next->filename()),"menus.live.failed");
                else if(!left) {
                    if(*code && hostOverlay) hostOverlay->ShowMessage(texts::T(liveFailed),now,std::chrono::seconds(6));
                    SDL_RaiseWindow(host.window);
                }
            }
            // A match of the player's own begins: that window closes.
            if(liveWindow.Running() && !liveLeaves && now-liveChecked>=std::chrono::milliseconds(250)) {
                liveChecked=now;
                if(inMatch() || (competitive && competitive->CurrentSet())) {
                    liveWindow.Send(mscharged::platform::kWatchControlQuit);
                    liveLeaves=now;
                    SDL_RaiseWindow(host.window);
                }
            }
            if(liveLeaves && liveWindow.Running() && now-*liveLeaves>=std::chrono::seconds(3)) liveWindow.Kill();
            // While it has the keyboard, the players' controllers steer it and
            // not this game, whose sound is off.
            const bool holds=liveWindow.Running() && !liveLeaves
                && !(SDL_GetWindowFlags(host.window)&SDL_WINDOW_INPUT_FOCUS);
            if(holds || liveLeaves || (liveOpens && now-*liveOpens>=std::chrono::seconds(60))) liveOpens.reset();
            if(liveOpens && hostOverlay && now-liveOpensShown>=std::chrono::seconds(1)) {
                liveOpensShown=now;
                hostOverlay->ShowMessage(texts::T("menus.live.opening"),now);
            }
            if(holds!=liveHolds) {
                liveHolds=holds;
                if(!holds && (!menuInput || !menuInput->PagesOpen())) mscharged::platform::SetNativeWpadPanelHold(false);
                if(holds) livePads={};
                else {
                    mscharged::platform::TakeNativeWpadHomePresses();
                    mscharged::platform::TakeNativeWpadPausePresses();
                }
                liveSoundHeld=holds;
                applyVolume();
            }
            if(holds) {
                mscharged::platform::SetNativeWpadPanelHold(true);
                liveWindow.Send(livePads.Take(now));
            }
        };
        std::optional<mscharged::runtime::HostMenus> hostMenus;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        // The match's scoreboard while a replay plays, which has no menus: its
        // items' textures, and who played a replay file's match (a watched
        // one's players are the server's: observePlayers).
        std::optional<mscharged::runtime::GameTextures> watchedTextures;
        std::array<std::string,2> replayNames;
        const auto namesOf=[](const mscharged::replay::Setup& setup) {
            std::array<std::string,2> names;
            for(int side=0;side<2;++side) {
                const auto named=[](int kind) {
                    return kind==mscharged::replay::kNameProfile || kind==mscharged::replay::kNameMii;
                };
                if(!named(mscharged::replay::NameKind(setup,side))) continue;
                names[std::size_t(side)]=mscharged::platform::PlainName(setup.stats.names[side]);
                if(named(mscharged::replay::PartnerKind(setup,side)))
                    names[std::size_t(side)]+=" & "+mscharged::platform::PlainName(setup.stats.partners[side]);
            }
            return names;
        };
        // (With the game's own too: WATCH OPTIONS can switch to Recharged's.)
        if(hostOverlay && spectating && hudSnapshot
           && (launch.settings.ModuleTweakMask() & mscharged::GameTweakBit(mscharged::GameTweak::OverrideRetailMenus))) {
            watchedTextures.emplace(menuTexture,menuTextureObjects);
            hostOverlay->ShowHudAlone();
        }
        if(spectating && !playersTicket) {
            replayNames=namesOf(*watchedSetup);
            for(const auto& player:replayNames) mscharged::platform::NoteNameGlyphs(player);
        }
        // A watched match's menus: WATCH OPTIONS alone (F1, or its button in
        // the picture's corner), the sound and the picture as they are saved
        // for the game too. Nothing of it reaches the game: a replay goes on
        // as it was recorded. It pauses while they are open; a live match
        // plays on behind them.
        std::optional<mscharged::runtime::MenuInput> watchInput;
        std::optional<mscharged::runtime::HostMenus> watchMenus;
        mscharged::runtime::WatchBarFade watchFade;
        mscharged::runtime::WatchPlayback watchPlayback;
        bool watchPlays=false;  // a replay plays (observeReplays): it has the playback buttons
        bool watchShows=false;  // the watched match is on the screen
        bool watchBarShown=false; // the buttons showed once, as the first match came
        const auto makeWatchMenus=[&] {
            if(!hostOverlay || watchMenus) return;
            watchInput.emplace(host.window,desktop.kpad_sensor_height);
            watchInput->SetWatching();
            mscharged::runtime::HostMenus::Host watching;
            watching.watching=true;
            watching.model=[&](mscharged::ui::PageModel& model,const mscharged::runtime::HostMenus::ModelNeeds&) {
                auto& settings=model.overlay.settings;
                fillWatched(settings);
                if(watchedTextures || watchingHere) fillHudStyles(settings,launch.settings.hud);
                settings.console=mscharged::platform::kConsole;
                settings.watched_players_known=playersTicket.has_value();
                settings.watched_players=launch.settings.replays_show_players;
            };
            watching.setting=[&](const mscharged::overlay::GameSettingChange& change) {
                using mscharged::overlay::GameSetting;
                auto applied=change;
                switch(change.setting) {
                case GameSetting::WatchedPlayers: // as O
                    if((change.value!=0)!=launch.settings.replays_show_players) sPlayersToggles.fetch_add(1);
                    return;
                case GameSetting::Mute: replayMute.reset(); break;
                // This window's alone, as with the fullscreen hotkey: the game
                // keeps its own.
                case GameSetting::Fullscreen: applied.live=true; break;
                default: break;
                }
                applySetting(applied);
            };
            watchMenus.emplace(mscharged::runtime::HostMenus::Game{menuTexture,nullptr,menuTextureObjects},*watchInput,
                               std::move(watching));
            hostOverlay->SetMenus(&*watchMenus);
        };
        if(spectating) makeWatchMenus();
        // The player's own menus have the picture and the controllers: always,
        // but while a console watches, only for a question of their own game.
        const auto ownMenus=[&] {
#if defined(MSCHARGED_WATCHES_INSIDE)
            return !watchingHere || inside.step==decltype(inside)::Step::Ending || inside.asks
                || (hostMenus && hostMenus->IsShown());
#else
            return true;
#endif
        };
        const auto setReplaySpeed=[](int speed) {
            sReplaySpeed=speed;
            if(const auto setter=sReplaySpeedSetter.load()) setter(speed);
        };
        // Each frame: the options page, what the mouse pressed of the buttons,
        // and the replay's pause while the page is open.
        auto serviceWatchMenus=[&](std::chrono::steady_clock::time_point now) {
            if(!watchMenus || !spectating) return;
            const unsigned presses=sWatchBarPresses.exchange(0);
#if defined(MSCHARGED_WATCHES_INSIDE)
            if(watchingHere) hostOverlay->SetMenus(ownMenus() && hostMenus ? &*hostMenus : &*watchMenus);
            if(ownMenus()) {
                // The question first: WATCH OPTIONS goes, a replay pauses.
                watchMenus->CloseAll();
                watchInput->ClosePages();
                watchMenus->Service(nullptr,now);
                // (What is down as they open counts once released.)
                if(!std::exchange(inside.yields,true) && !(menuInput && menuInput->PagesOpen()))
                    mscharged::platform::SetNativeWpadPanelHold(false);
                sWatchOptionsOpen=true;
                if(const auto speed=watchPlayback.Update(sReplaySpeed.load(),watchPlays,true)) setReplaySpeed(*speed);
                return;
            }
            inside.yields=false;
#endif
            if(presses&(1u<<mscharged::runtime::kWatchOptions)) watchMenus->ToggleWatchOptions();
            watchInput->Service(now);
            watchMenus->Service(nullptr,now);
            const bool open=watchInput->PagesOpen();
            sWatchOptionsOpen=open;
            for(int button=0;button<mscharged::runtime::kWatchOptions;++button)
                if(watchPlays && (presses&(1u<<button)))
                    setReplaySpeed(watchPlayback.Press(mscharged::runtime::WatchButton(button),sReplaySpeed.load()));
            if(const auto speed=watchPlayback.Update(sReplaySpeed.load(),watchPlays,open)) setReplaySpeed(*speed);
        };
        // The buttons in the corner and the mouse's pointer, before the
        // overlay is drawn: they come with the mouse and go when it rests.
        // `inWindow`: a drawn area in the window's coordinates.
        auto updateWatchBar=[&](std::chrono::steady_clock::time_point now,const auto& inWindow) {
            if(!watchMenus || !spectating) return;
#if defined(MSCHARGED_WATCHES_INSIDE)
            if(watchingHere && inside.step!=decltype(inside)::Step::On) return;
#endif
            const bool open=watchInput->PagesOpen();
            std::optional<std::array<float,2>> mouse;
            bool pressed=false;
#if !defined(__SWITCH__)
            if(SDL_GetMouseFocus()==host.window) {
                float x=0,y=0;
                pressed=SDL_GetMouseState(&x,&y)!=0;
                mouse={x,y};
            }
#endif
            mscharged::runtime::HostOverlay::WatchBar bar;
            const auto& areas=hostOverlay->WatchBarAreas();
            for(std::size_t n=0;mouse && n<areas.size();++n)
                if(const auto area=inWindow(areas[n]); area && (*mouse)[0]>=(*area)[0] && (*mouse)[0]<(*area)[2]
                   && (*mouse)[1]>=(*area)[1] && (*mouse)[1]<(*area)[3])
                    bar.hover=int(n);
            watchFade.MouseAt(mouse,pressed,now);
            if(watchShows && !watchBarShown) {
                watchBarShown=true;
                watchFade.Wake(now);
            }
            watchFade.Update(now,bar.hover>=0 || open);
            sWatchPointer=watchFade.Pointer(now);
#if defined(MSCHARGED_WATCHES_INSIDE)
            // (Gone, or a live match, which has the last alone.)
            if(watchFade.Level()<=0.0f) inside.lit=-1;
            else if(inside.lit>=0 && !watchPlays) inside.lit=mscharged::runtime::kWatchOptions;
            bar.chosen=bar.hover<0 && inside.lit>=0;
            if(bar.chosen) bar.hover=inside.lit;
#endif
            bar.options=texts::T("menus.watch_options.button");
            bar.key=mscharged::platform::HotkeyLabel(hotkeys[mscharged::HotkeyPanel]);
            if(mscharged::platform::kConsole) bar.key=mscharged::platform::GameMenuKeysText(bar.key);
            bar.playback=watchPlays;
            bar.paused=sReplaySpeed.load()<0;
            const int speed=watchPlayback.Playing();
            bar.speed=speed==1 ? mscharged::runtime::kWatchDouble : speed==2 ? mscharged::runtime::kWatchQuadruple
                : mscharged::runtime::kWatchNormal;
            bar.level=watchFade.Level();
            hostOverlay->SetWatchBar(std::move(bar));
        };
        // Recharged's HUD: when the game last would have drawn its scoreboard
        // (its count then), how far in it is (0..1, it slides) and when an
        // item last came (it pops in).
        unsigned hudDrawn=0;
        std::chrono::steady_clock::time_point hudDrawnAt{},hudFrameAt{},hudFreshSince{};
        float hudShown=0.0f;
        bool hudFresh=false;
        // The captains' icons the scoreboard loads (captain_icons_<team>), by
        // captain and side (a mirror match's away icon is recoloured): made
        // once each, as the overlay cannot free a texture. The game's handle
        // of one is its pick for the match, so it is no key; a texture
        // pack's image of it is looked up as its handle changes.
        struct HudHead {
            void* original=nullptr;
            bool made=false;
            unsigned handle=0;
            void* replacement=nullptr;
        };
        std::array<std::array<HudHead,2>,12> hudHeads{};
        auto headTexture=[&](int team,int side,unsigned handle) -> ImTextureID {
            if(team<0 || team>=int(hudHeads.size()) || !handle || !menuTexture) return ImTextureID(0);
            HudHead& head=hudHeads[std::size_t(team)][std::size_t(side)];
            if(handle!=head.handle) {
                head.handle=handle;
                head.replacement=nullptr;
                const void* texObj=nullptr;
                const void* tlutObj=nullptr;
                std::uint32_t width=0,height=0;
                if(menuTextureObjects && menuTextureObjects(handle,&texObj,&tlutObj))
                    head.replacement=reinterpret_cast<void*>(
                        aurora_imgui_texture_replacement(texObj,tlutObj,&width,&height));
            } else if(head.made || head.replacement) {
                return reinterpret_cast<ImTextureID>(head.replacement ? head.replacement : head.original);
            } else {
                return ImTextureID(0); // tried at this handle already
            }
            if(head.replacement) return reinterpret_cast<ImTextureID>(head.replacement);
            if(!head.made) {
                int width=0,height=0,format=-1;
                if(menuTexture(handle,&width,&height,&format,nullptr,0) && width>0 && height>0 && width<=2048
                   && height<=2048) {
                    std::vector<unsigned char> rgba(std::size_t(width)*std::size_t(height)*4);
                    if(menuTexture(handle,&width,&height,&format,rgba.data(),unsigned(rgba.size()))) {
                        head.original=reinterpret_cast<void*>(
                            aurora_imgui_add_texture(std::uint32_t(width),std::uint32_t(height),rgba.data()));
                        head.made=true;
                    }
                }
                mscharged::platform::SessionLogLine("HUD: captain "+std::to_string(team)+"'s icon "
                    +(head.made ? "made ("+std::to_string(width)+"x"+std::to_string(height)+")" : "unavailable"));
            }
            return reinterpret_cast<ImTextureID>(head.original);
        };
        // After a game frame: the scoreboard's model from what the game's
        // shows, the players by side, the textures the menus make.
        auto updateHud=[&](std::chrono::steady_clock::time_point now) {
            // The game's own scoreboard (interface.hud classic) or Recharged's,
            // straight or slanted, in orange and blue or the captains' colours.
            // (Each frame: the module's state starts again with each game it runs.)
            const std::string& style=launch.settings.hud;
            if(style=="classic") {
                if(configureHud) configureHud(false);
                hudShown=0.0f;
                hostOverlay->SetHud(std::nullopt);
                return;
            }
            if(configureHud) configureHud(true);
            ChargedHudSnapshot hud{};
            const bool read=hudSnapshot(&hud,sizeof hud) && hud.present;
            if(read && hud.drawn!=hudDrawn) {
                hudDrawn=hud.drawn;
                hudDrawnAt=now;
            }
            // On the screen while the game would draw it; it slides in over a
            // quarter of a second and leaves at once (a goal, a Mega Strike),
            // as the game's team panels.
            const bool onScreen=read && now-hudDrawnAt<std::chrono::milliseconds(150);
            const float step=hudFrameAt==std::chrono::steady_clock::time_point{} ? 1.0f
                : std::chrono::duration<float>(now-hudFrameAt).count()/0.25f;
            hudFrameAt=now;
            hudShown=onScreen && hud.slid_in ? std::min(hudShown+step,1.0f) : 0.0f;
            if(hudShown<=0.0f) {
                hostOverlay->SetHud(std::nullopt);
                return;
            }
            mscharged::ui::HudModel model;
            model.shown=hudShown;
            model.slanted=style.starts_with("slanted");
            model.captain_colours=style.ends_with("-captain");
            ChargedPresenceSnapshot game{};
            // (A watched match's are the server's: observePlayers.)
            const bool online=hudPlayers && (spectating
                || (presenceSnapshot && presenceSnapshot(&game,sizeof game) && game.online));
            const bool gameSeries=!online || hudPlayers->gameSeries;
            const auto texture=[&](unsigned key) {
                if(!key) return ImTextureID(0);
                return reinterpret_cast<ImTextureID>(hostMenus ? hostMenus->Texture(key) : watchedTextures->Get(key));
            };
            bool fresh=false;
            for(int side=0;side<2;++side) {
                auto& to=side==0 ? model.home : model.away;
                const int team=hud.teams[side];
                to.score=hud.scores[side];
                to.captain=team;
                to.away_kit=hud.away_kit[side]!=0;
                to.made_away_colour=hud.made_away_colour[side];
                // The captain's icon the game's scoreboard shows, as it
                // shows it.
                to.head=headTexture(team,side,hud.heads[side]);
                to.head_mirrored=hud.heads_mirrored[side]!=0;
                for(int slot=0;slot<2;++slot) {
                    const ChargedHudItem& item=hud.items[side][slot];
                    to.items[slot]={texture(item.texture),item.count,item.fresh!=0};
                    fresh=fresh || item.fresh;
                }
                to.meter=hud.meter[side];
                // Online the players' names (a set's, RANKED's), offline the
                // captains'; a set's games, else the game's own series.
                to.name=online ? hudPlayers->names[std::size_t(side)] : replayNames[std::size_t(side)];
                to.wins=gameSeries ? hud.wins[side] : hudPlayers->wins[std::size_t(side)];
                if(to.name.empty() && team>=0)
                    if(const char* captain=mscharged::platform::CaptainName(team)) to.name=mscharged::ui::Upper(captain);
            }
            model.needed=!gameSeries ? hudPlayers->needed : hud.games>1 ? hud.games/2+1 : 0;
            // Items that just came pop in, a beat each 0.4 seconds.
            if(fresh && !hudFresh) hudFreshSince=now;
            hudFresh=fresh;
            if(fresh)
                model.pop=std::fmod(std::chrono::duration<float>(now-hudFreshSince).count()/0.4f,1.0f);
            if(hud.clock_hidden) {
            } else if(hud.training) {
                model.centre=texts::T("menus.hud.training");
            } else if(hud.overtime || hud.match_point) {
                model.centre=texts::T("menus.hud.sudden_death");
                model.centre_red=true;
                model.centre_small=true;
            } else if(hud.limit==1) {
                model.centre=texts::T("menus.hud.goals",{{"goals",std::to_string(hud.goal_limit)}});
            } else {
                // As the game's clock: minutes and seconds, in the last 30
                // seconds the seconds and tenths, in red.
                const float left=std::max(0.0f,hud.remaining);
                char clock[16];
                if(left<30.0f) {
                    const int tenths=int(left*10.0f);
                    std::snprintf(clock,sizeof clock,"%d.%d",tenths/10,tenths%10);
                } else {
                    const int seconds=int(left);
                    std::snprintf(clock,sizeof clock,"%d:%02d",seconds/60,seconds%60);
                }
                model.centre=clock;
                model.centre_red=left<30.0f;
            }
            hostOverlay->SetHud(std::move(model));
        };
#endif
        // A set's forfeit sent: the game leaves its match once the server
        // answered, or after a moment without an answer.
        bool forfeitWaits=false;
        int shownPromptKey=0; // the prompt the menus have (cardPromptVersion; -1 the sample)
        std::chrono::steady_clock::time_point forfeitAsked{};
        // Recharged's menus with sample data (development, screenshots without
        // a server or a match): RECHARGED_CAPTURE_ONLINE players, a set and
        // leaderboards; RECHARGED_CAPTURE_PROMPT a challenge until answered
        // ("viewable": one that asks to let anyone watch);
        // RECHARGED_CAPTURE_MATCH_MENU the menus as over an online match (the 1
        // button opens the match menu anywhere; the game knows of none, so
        // nothing is forfeited); RECHARGED_CAPTURE_BLUETOOTH the BLUETOOTH page
        // on any system ("" idle, "syncing", "paired", "no-adapter"; nothing
        // is searched).
        struct {
            bool online=std::getenv("RECHARGED_CAPTURE_ONLINE")!=nullptr;
            std::string variant=online ? std::getenv("RECHARGED_CAPTURE_ONLINE") : "";
            bool prompt=std::getenv("RECHARGED_CAPTURE_PROMPT")!=nullptr;
            bool match=std::getenv("RECHARGED_CAPTURE_MATCH_MENU")!=nullptr;
            const char* bluetooth=std::getenv("RECHARGED_CAPTURE_BLUETOOTH");
        } menuSamples;
        if(hostOverlay && menuInput && menuSnapshot && menuCommand) {
            mscharged::runtime::HostMenus::Host menusHost;
            menusHost.model=[&](mscharged::ui::PageModel& model,const mscharged::runtime::HostMenus::ModelNeeds& needs) {
                buildOverlayModel(model.overlay,needs.leaderboard,needs.online,needs.settings,needs.stats,
                                  needs.find_players,needs.titles,needs.stadiums);
                // DOMINATION DRAFT's cards (the game's draft screen's rows).
                if(needs.draft) {
                    // The RANKED queue's match searches for nobody: its
                    // opponent is found, the two games connect.
                    using QueueState=mscharged::platform::CompetitiveHost::QueueStatus::State;
                    const auto queue=competitive ? competitive->CurrentQueue() : std::nullopt;
                    const bool coming=queue && queue->state==QueueState::Going;
                    auto menu=draftCards.MenuCards(overlayImage,
                        needs.draft_connection ? texts::T("menus.draft.here")
                        : coming ? texts::T("menus.draft.connecting_to") : texts::T("menus.draft.looking"));
                    // Here: their connection's check, then the opponent's side
                    // of it (tweak patch 0151).
                    model.draft.meeting=needs.draft_connection==1 ? texts::T("menus.draft.checking")
                        : needs.draft_connection==2 ? texts::T("menus.draft.their_answer") : "";
                    model.draft.coming=coming ? texts::T("menus.draft.connecting_time",
                        {{"time",clockText(std::max<long long>(0,std::chrono::ceil<std::chrono::seconds>(
                            queue->deadline-std::chrono::steady_clock::now()).count()))}}) : std::string();
                    model.draft.cards=std::move(menu.cards);
                    model.draft.teams=std::move(menu.teams);
                    model.draft.players=menu.players;
                    model.draft.search=menu.search;
                    model.draft.compact=menu.compact;
                }
                // PLAY ONLINE's Rush and DOMINATION DRAFT's: asked while they show.
                if(panelFeed) panelFeed->WantRush(needs.online || needs.draft);
                if(panelFeed) panelFeed->WantRushStandings(needs.rush_standings);
                // DOMINATION DRAFT: the running Rush its match counts for. A
                // RANKED search is by the official rules there are (it leaves
                // when they change, tweak patch 0141), the Rush's while it
                // runs; a set's match counts for none.
                if(needs.draft && panelFeed && !(competitive && competitive->CurrentSet())) {
                    const auto [latest,fetched]=panelFeed->LatestRush();
                    if(auto rush=rushShown(latest,fetched); rush && rush->running) model.draft.rush=std::move(rush);
                }
                if(menuSamples.online) {
                    SampleOnline(model.overlay,menuSamples.variant);
                    model.overlay.online.viewable=letWatch;
                    model.overlay.ranked.stadiums=sampleStadiums;
                    model.overlay.ranked.stadiums_missing=false;
                }
                if(menuSamples.bluetooth && needs.settings) {
                    auto& settings=model.overlay.settings;
                    const std::string variant=menuSamples.bluetooth;
                    settings.bluetooth=true;
                    settings.bluetooth_system=false;
                    settings.bluetooth_adapter=variant!="no-adapter";
                    settings.bluetooth_syncing=variant=="syncing";
                    settings.bluetooth_resetting=false;
                    settings.bluetooth_result=variant=="paired"
                        ? texts::T("settings.controls.bluetooth.notices.paired",{{"remote","D1:D4:C0"}})
                        : std::string();
                }
#if defined(MSCHARGED_CONSOLE_MENUS)
                if(consoleProfile) {
                    model.account=consoleProfile->Model();
                    model.account.locked=profileLocked();
                }
#if defined(__SWITCH__)
                model.type_text=mscharged::platform::TypeOnConsole;
#endif
#endif
                if(needs.live && livePage) livePage->Fill(model.live,overlayImage);
                model.replays=needs.live && replayPage ? &replayPage->Model() : nullptr;
                model.replay=needs.live && replayPage ? &replayPage->Stats() : nullptr;
                model.set_match=competitive && competitive->CurrentSet().has_value();
                model.tournament_match=model.set_match && tournamentSetOn;
            };
            menusHost.image=overlayImage;
            menusHost.watch=watchLive;
            if(tournamentFeed) {
                menusHost.tournament=[&](mscharged::ui::TournamentModel& model,bool open,const std::string& shown) {
                    // The player's set is ready, or the opponent READY: said
                    // once, with the challenge's chime (not during a set's
                    // game or its way there: a set ready then goes unsaid,
                    // the opponent's READY waits until the player is free).
                    const bool busy=competitive && (competitive->InMatch() || competitive->CurrentSet());
                    if(const auto version=tournamentFeed->Version(); version!=tournamentCalled
                       || (!tournamentCallHeld.empty() && !busy)) {
                        tournamentCalled=version;
                        const auto call=mscharged::runtime::TournamentCallOf(tournamentFeed->Latest(),std::int64_t(std::time(nullptr)));
                        using Kind=mscharged::runtime::TournamentCall::Kind;
                        const bool held=busy && call.kind==Kind::OpponentReady;
                        tournamentCallHeld=held ? call.key : std::string();
                        // (Of the player's own tournament, whatever the pages
                        // show.)
                        if(!call.key.empty() && call.key!=tournamentCallKey && !held) {
                            tournamentCallKey=call.key;
                            if(call.kind!=Kind::None && !busy) {
                                mscharged::platform::SessionLogLine(std::string("Tournament: ")
                                    +(call.kind==Kind::SetReady ? "the set against " : "READY from ")+call.opponent
                                    +(call.kind==Kind::SetReady ? " is ready" : ""));
                                alert();
                                if(hostOverlay)
                                    hostOverlay->ShowMessage(texts::T(call.kind==Kind::SetReady
                                            ? "menus.messages.tournament_set_ready"
                                            : "menus.messages.tournament_opponent_ready",
                                        {{"tournament",call.tournament},{"name",call.opponent}}),
                                        std::chrono::steady_clock::now());
                            }
                        }
                    }
                    // READY holds in the trophy room only: out of it (its
                    // BACK, the online menu left) before the set goes, it is
                    // taken back, so that a set always goes on from the room.
                    const bool inRoom=hostMenus && hostMenus->InTrophyRoom();
                    if(tournamentInRoom && !inRoom && !(competitive && competitive->CurrentSet())) {
                        const auto latest=tournamentFeed->Latest();
                        if(latest.match && latest.match->you_ready && latest.match->stage=="open") {
                            mscharged::platform::SessionLogLine("Tournament: READY taken back (the player left the trophy room)");
                            tournamentFeed->Ready(false);
                        }
                    }
                    tournamentInRoom=inRoom;
                    tournamentFeed->SetOpen(open);
                    std::int64_t id=0;
                    if(!shown.empty()) std::from_chars(shown.data(),shown.data()+shown.size(),id);
                    tournamentFeed->Show(id);
                    if(const auto version=tournamentFeed->Version();
                       version!=tournamentShown || id!=tournamentShownId) {
                        model=mscharged::runtime::ServerTournament(tournamentFeed->Latest(),id,std::int64_t(std::time(nullptr)));
                        tournamentShown=version;
                        tournamentShownId=id;
                    }
                };
                menusHost.tournaments=[&](mscharged::ui::TournamentListModel& model) {
                    if(const auto version=tournamentFeed->Version(); version!=tournamentListShown) {
                        model=mscharged::runtime::ServerTournaments(tournamentFeed->Latest(),std::int64_t(std::time(nullptr)));
                        tournamentListShown=version;
                    }
                };
                // READY (or taken back) goes to the server: the set starts
                // once both are ready (observeCompetitive, tournamentSetStarts).
                menusHost.tournament_ready=[&] {
                    if(!competitive) {
                        mscharged::platform::SessionLogLine("Tournament: READY, but competitive play is off"
                            " (not signed in to the profile server)");
                        return false;
                    }
                    const auto latest=tournamentFeed->Latest();
                    const bool ready=!(latest.match && latest.match->you_ready);
                    tournamentFeed->Ready(ready);
                    return false;
                };
                menusHost.tournament_entry=[&](bool join) {
                    if(join) tournamentFeed->Join();
                    else tournamentFeed->Leave();
                };
            }
            menusHost.online=applyOnline;
            menusHost.setting=applySetting;
            menusHost.game_volumes=[&](const mscharged::GameVolumes& game) {
                const auto volumes=mscharged::TakeGameVolumes(launch.settings.sound_volumes,game);
                if(volumes==launch.settings.sound_volumes) return;
                launch.settings.sound_volumes=volumes;
                if(configureSoundVolumes) configureSoundVolumes(volumes.data(),int(volumes.size()));
                mscharged::platform::SessionLogLine("Sound levels: "+mscharged::DescribeSoundVolumes(volumes)
                    +" (from the save: the game's music "+std::to_string(game.music)+", effects "
                    +std::to_string(game.effects)+", voices "+std::to_string(game.voices)+" of 10)");
                try {
                    mscharged::SaveSettings(launch.config.path,
                        [volumes](mscharged::Settings& s) { s.sound_volumes=volumes; });
                } catch(const std::exception& error) {
                    overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
                }
            };
            menusHost.option=applyOption;
#if defined(MSCHARGED_CONSOLE_MENUS)
            menusHost.account=[&](const mscharged::overlay::ConsoleProfileAction& action) {
                if(consoleProfile && !profileLocked()) consoleProfile->Do(action,std::chrono::steady_clock::now());
            };
#endif
            // A set's forfeit goes to the server first (the match plays on
            // meanwhile); the game then leaves the match.
            menusHost.forfeit=[&] {
                forfeitAsked=std::chrono::steady_clock::now();
                forfeitWaits=competitive && competitive->Forfeit();
                if(!forfeitWaits) hostMenus->LeaveMatch();
            };
            // As closing the window: Aurora's exit, then the game's own shutdown.
            menusHost.quit=[] {
                SDL_Event quit{};
                quit.type=SDL_EVENT_QUIT;
                SDL_PushEvent(&quit);
            };
            hostMenus.emplace(mscharged::runtime::HostMenus::Game{menuTexture,menuCommand,menuTextureObjects},*menuInput,
                std::move(menusHost));
            hostOverlay->SetMenus(&*hostMenus);
            closeMenus=[&] { hostMenus->CloseAll(); };
            onlineLanding=[&](bool quickPlay) {
                hostMenus->SetOnlineLanding(quickPlay ? mscharged::ui::PageId::Play : mscharged::ui::PageId::PrivateMatch);
            };
            if(tournamentFeed) {
                tournamentSetStarts=[&](std::int64_t match) {
                    if(match!=tournamentFeed->ReadyMatch())return false;
                    mscharged::platform::SessionLogLine("Tournament: set's match "+std::to_string(match)
                        +" goes on from the trophy room");
                    const auto latest=tournamentFeed->Latest();
                    if(configureSetSide) {
                        const int side=latest.own ? mscharged::runtime::TournamentSideOf(*latest.own,match) : -1;
                        configureSetSide(side);
                        if(side>=0)
                            mscharged::platform::SessionLogLine(std::string("Tournament: this player is ")
                                +(side==0 ? "home" : "away")+" in this game (the set's turn)");
                    }
                    if(configureSetResume) {
                        const auto resume=latest.match && latest.match->id==match
                            ? mscharged::runtime::TournamentResumeOf(*latest.match) : std::nullopt;
                        configureSetResume(resume ? &*resume : nullptr,sizeof(ChargedSetResume));
                        if(resume)
                            mscharged::platform::SessionLogLine("Tournament: this game goes on from "
                                +std::to_string(resume->own_score)+"-"+std::to_string(resume->opponent_score)
                                +" at "+std::to_string(int(resume->seconds))+" seconds, the same teams");
                    }
                    if(configureTrophy) {
                        const auto ending=latest.own
                            ? mscharged::runtime::TournamentEndingOf(*latest.own,match)
                            : mscharged::runtime::TournamentEnding{};
                        const auto ceremony=latest.own
                            ? mscharged::runtime::TournamentCeremonyOf(*latest.own,match)
                            : mscharged::runtime::TournamentCeremony{};
                        const auto units=[](const std::u16string& text) {
                            return reinterpret_cast<const unsigned short*>(text.c_str());
                        };
                        configureTrophy(ending.own || ending.opponent ? mscharged::runtime::kTournamentTrophy : -1,
                            ending.own,ending.opponent,units(ceremony.title),units(ceremony.own),
                            units(ceremony.opponent));
                        if(ending.own || ending.opponent)
                            mscharged::platform::SessionLogLine(std::string("Tournament: this game can end the"
                                " tournament (with the trophy's ceremony) if ")+(ending.own && ending.opponent ? "either"
                                : ending.own ? "this player" : "the opponent")+" wins it");
                    }
                    hostMenus->TournamentSetStarts();
                    tournamentSetOn=true;
                    return true;
                };
                tournamentSetEnds=[&](std::int64_t match,bool over) {
                    if(match!=tournamentFeed->ReadyMatch())return false;
                    mscharged::platform::SessionLogLine("Tournament: set's match "+std::to_string(match)
                        +(over ? " is over" : " ended without its series"));
                    if(configureTrophy) configureTrophy(-1,false,false,nullptr,nullptr,nullptr);
                    if(configureSetSide) configureSetSide(-1);
                    if(configureSetResume) configureSetResume(nullptr,sizeof(ChargedSetResume));
                    tournamentSetOn=false;
                    hostMenus->TournamentSetDone(over);
                    return true;
                };
            }
            const bool replaced=launch.settings.GameTweakMask()
                & mscharged::GameTweakBit(mscharged::GameTweak::OverrideRetailMenus);
            mscharged::platform::SessionLogLine(replaced ? "Menus: Recharged's, also for the game's (Override retail menus)"
                                                         : "Menus: Recharged's");
        }
#endif
        // The persisted launcher toggle is authoritative; recordings live with
        // the session log (logs/ beside this executable), independently of the
        // working directory.
        const auto sessionLog=mscharged::platform::SessionLogPath();
        const auto frameTiming=mscharged::runtime::FrameTimingLog::FromSettings(launch.settings.frame_logging,
            sessionLog.empty() ? mscharged::PlayerFolder(executableDirectory)/"logs" : sessionLog.parent_path());
        auto* takeStadium=reinterpret_cast<int(*)()>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_take_stadium"));
        // The frame log also times the GX pipeline's phases (off otherwise).
        aurora_set_gx_phase_timing(frameTiming!=nullptr);
#if defined(__SWITCH__)
        mscharged::g_switchFrameLogging.store(launch.settings.frame_logging,std::memory_order_relaxed);
#endif
        if(frameTiming)
            frameTiming->SetContext(std::string("Session: version ")+mscharged::build::version+" ("
                +mscharged::build::channel+")\nSettings: "+(shown.fullscreen?"fullscreen":"windowed")+" "
                +std::to_string(windowWidth)+"x"+std::to_string(windowHeight)+", graphics "+graphics->label
                +", 3D resolution "+shown.resolution+", antialiasing "+shown.antialiasing
                +", frame rate "+shown.frame_rate+", vsync "+(shown.vsync?"on":"off")
                +", performance mode "+(shown.performance_mode?"on":"off")
                +", graphics validation "+(shown.graphics_validation?"on":"off")+"\n");
        // After a game frame: finished recordings to their files; a replay's
        // speed in the corner (for a few seconds as its match begins and
        // after each change), a note when it no longer matches its recording,
        // and its end, which closes the game a moment later.
        std::optional<mscharged::runtime::HostOverlay::Hint> replayHint;
        std::optional<std::chrono::steady_clock::time_point> replayEnded,replayHintUntil;
        std::chrono::steady_clock::time_point replayOptionsAt{}; // when WATCH OPTIONS was last open
        int replaySpeedShown=-1;
        bool replayStepsSeen=false,replayDiffersShown=false,replayQuit=false;
        int replaySoundToggles=0; // M presses taken
        // A live match: catching up shown as it changes; at a game's end the
        // next one, or the match's end.
        bool liveCatchingUp=false,liveWaitingShown=false,liveBrokeShown=false;
        // The reader is connecting again after the connection broke; the
        // message saying so, last shown (it stays while it lasts).
        bool liveReconnecting=false;
        std::chrono::steady_clock::time_point liveReconnectingShown{};
        // Turbo (a live match far behind, as fast as this computer can): the
        // steps at its last look, how fast it gains on the stream, its hint.
        struct {
            std::chrono::steady_clock::time_point at{};
            unsigned steps=0;
            double gain=0.0;
            std::string text;
        } liveCatchUp;
        std::string liveBehindShown;
        std::chrono::steady_clock::time_point liveLoggedAt{};
        // The catch-up screen: shown, held for one frame after the match
        // stopped hiding (that frame drew nothing yet), last updated.
        bool catchUpShown=false,catchUpHeld=false;
        std::chrono::steady_clock::time_point catchUpAt{};
        // A set's next game watched in this window: the state of the last
        // one's replay goes.
        [[maybe_unused]] auto resetWatchedGame=[&] {
            replayHint.reset();
            replayEnded.reset();
            replayHintUntil.reset();
            replaySpeedShown=-1;
            replayStepsSeen=replayDiffersShown=replayQuit=false;
            liveCatchingUp=liveWaitingShown=false;
            liveCatchUp={};
            liveBehindShown.clear();
            liveLoggedAt={};
            if(hostOverlay) {
                hostOverlay->SetHint(std::nullopt);
                if(catchUpShown) hostOverlay->SetCatchUp(std::nullopt);
            }
            catchUpShown=catchUpHeld=false;
        };
        // A replay's end, in the log: its steps and how many of its checks matched.
        auto logReplayEnd=[](const ChargedReplayStatus& status) {
            // A live one has no count of its steps until it ends.
            std::string line="Replay: ended after "+std::to_string(status.steps)
                +(status.live ? std::string() : " of "+std::to_string(status.total))
                +" steps; "+std::to_string(status.checked-status.differences)+" of "+std::to_string(status.checked)
                +" checks matched the recording";
            if(status.differences)line+=" (the first difference at step "+std::to_string(status.first_difference)+")";
            if(status.error[0])line+=std::string("; ")+status.error;
            std::fprintf(stderr,"%s\n",line.c_str());
        };
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
        // A match watched from the online server: its players (name and
        // flag) and its set so far at the bottom, unless O hid them ([replays]
        // show_players, kept for the match's next games). The server is
        // asked as the replay starts, then every half minute while it does
        // not know every game before this one yet; a server that tells none
        // (before 1.3.7) is not asked again.
        struct PlayersAnswer {
            std::optional<mscharged::platform::WatchedMatch> match;
            bool absent=false;
            std::string error;
        };
        struct {
            std::future<PlayersAnswer> asking;
            std::optional<mscharged::platform::WatchedMatch> known;
            std::chrono::steady_clock::time_point askedAt{};
            bool asked=false,absent=false,failureLogged=false,atlasMade=false;
            // Asked while the window waited for the first game: the players'
            // sides may change until it kicks off, so once more after that.
            bool early=false;
            int toggles=0;
            // A game that ended, whose result the results screen waits for:
            // asked every few seconds for a while (its reports come after it).
            int want=0;
            std::chrono::steady_clock::time_point wantSince{};
            // Each side (home, away) of the game playing: a player and their
            // guest at one computer.
            std::array<bool,2> guests{};
        } players;
        // A side's second player for the overlay: the server's online
        // partner, else a guest the game shows at the first's computer.
        auto addPartner=[&](auto& side,const mscharged::platform::WatchedMatch::Side* of,int gameSide) {
            if(of && !of->partner.empty()) {
                side.partner=of->partner;
                side.partner_country=of->partner_country;
            } else if(players.guests[std::size_t(gameSide)]) {
                side.partner=std::string(texts::T("menus.messages.watch_guest"));
                side.partner_guest=true;
            }
        };
        // A watched match between its games and after its last (the module
        // plays a set's next game in this window, charged_next_live_replay):
        // the results screen over the finished game, until the next one's
        // match loads behind it; after the last it stays.
        struct {
            bool shown=false;  // the results screen is up
            bool handed=false; // the next game went to the module: its match loads
            bool failed=false; // the module took no next game
            std::chrono::steady_clock::time_point since{},loading{};
            // The watched game reached its end (the final whistle): the
            // results come a moment later, over the rest of its stream (the
            // players' screens after it), which plays on unseen.
            std::chrono::steady_clock::time_point over{};
            bool noted=false;
            int game=0;                // the game whose results show; 0 before a set's first
            bool turned=false;         // a set's game the set's away player hosted
            std::array<int,2> goals{}; // its score as its game had it (home, away)
            std::array<int,2> captains{-1,-1};
            std::vector<mscharged::runtime::HostOverlay::Results::Row> rows; // its stats
            std::optional<mscharged::runtime::HostOverlay::Results> shownResults;
            // WATCH AGAIN was pressed, and when: the first game comes next,
            // as soon as the module is done with the one before it.
            bool again=false;
            std::chrono::steady_clock::time_point againAt{};
            bool decided=false; // what the results said then: they stay so
            // Another match was opened in this window: its way here, and a
            // file's sides (a side without a player: its captain).
            bool switching=false;
            std::array<std::string,2> sides;
        } between;
        // WATCH AGAIN and EXIT under the results nothing follows (issue #237).
        struct {
            bool up=false;       // they show
            bool canAgain=false; // WATCH AGAIN is there (a game came), before EXIT
            bool behind=false;   // WATCH OPTIONS is open over them
            int selected=0;      // the lit one
            std::array<int,4> sticks{}; // where each controller's stick leans
            float mouseX=-1.0f,mouseY=-1.0f;
        } watchEnd;
        // The watched games once more, from the first, like a replay: each
        // from its start, at its own pace, its results after it.
        auto watchAgain=[&] {
            if(!liveWatch->Again()) return;
            between.again=true;
            between.failed=false;
            between.againAt=std::chrono::steady_clock::now();
            liveReconnecting=false;
            sReplayLive=false;
            sReplaySpeed=0;
            if(const auto setter=sReplaySpeedSetter.load()) setter(0);
        };
        // As the program ends: what was watched goes on (this program starts
        // again with sWatchFollows, or the one that opened this window does
        // it), or the game this match was opened from starts again.
        sEndWatch=[&] {
            if(sWatchWindowAgain) return mscharged::platform::kWatchAgainExit;
            if(sWatchFollows) {
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                if(sWatchWindow && mscharged::platform::WatchOpenerRuns()
                   && mscharged::platform::LeaveForOpener(openFolder,*sWatchFollows))
                    return mscharged::platform::kWatchOtherExit;
                if(!mscharged::platform::LauncherReopenKnown())
                    mscharged::platform::ReopenAs({"--launcher","--config",
                        mscharged::PathUtf8(std::filesystem::absolute(launch.config.path)),
                        "--disc",mscharged::PathUtf8(std::filesystem::absolute(launch.disc_path)),
                        "--replay",mscharged::PathUtf8(std::filesystem::absolute(*sWatchFollows))});
                else
#endif
                    mscharged::platform::ReopenWithReplay(*sWatchFollows);
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                if(gameReturn) mscharged::platform::LeaveGameReturn(*gameReturn);
                if(watchBeside) mscharged::platform::SetEnvironment(mscharged::platform::kWatchBesideVariable,"1");
            } else if(sBackToGame && gameReturn) {
                mscharged::platform::ReopenAs(gameReturn->arguments);
                mscharged::platform::LeaveGameReturn(*gameReturn);
#endif
            }
            return 0;
        };
        // The game's own shutdown, as when a replay ends (and the launcher's
        // page again that the match was opened from).
        auto exitWatch=[&] {
            mscharged::platform::SessionLogLine("Watching: closed with EXIT");
            replayQuit=true;
#if defined(MSCHARGED_WATCHES_INSIDE)
            if(watchingHere) {
                inside.step=decltype(inside)::Step::Ending;
                if(hostOverlay) hostOverlay->ShowMessage({},{}); // what it said of the match
                return;
            }
#endif
            sWatchWindowAgain=false;
            sWatchFollows.reset();
            sBackToGame=true;
            SDL_Event quit{};
            quit.type=SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        };
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        // This window was opened by the player's running game: it passes on
        // what their controllers press (WatchPads), and closes this window
        // when a match of their own begins.
        mscharged::runtime::WatchPads backPads;
        std::chrono::steady_clock::time_point backSaid{};
        auto serviceWatchWindow=[&](std::chrono::steady_clock::time_point now) {
            if(replayQuit) return;
            using namespace mscharged::platform;
            // In the place of the player's game: Escape, or B held for a
            // second, goes back to it. Said as the match begins, and when a
            // button is pressed.
            if(gameReturn) {
                sWatchInPlace=true;
                if(sWatchLeaves.exchange(false)) return exitWatch();
                // (With WATCH OPTIONS open the controllers are its.)
                if(!watchEnd.up && !(watchInput && watchInput->PagesOpen())) {
                    SetNativeWpadPanelHold(true);
                    const unsigned pressed=backPads.Take(now);
                    if(pressed&kWatchControlHeld) return exitWatch();
                    const bool first=backSaid==std::chrono::steady_clock::time_point{} && replayStepsSeen && !between.shown;
                    if(hostOverlay && (first || (pressed && now-backSaid>=std::chrono::seconds(3)))) {
                        backSaid=now;
                        hostOverlay->ShowMessage(texts::T("menus.live.go_back"),now,std::chrono::seconds(6));
                    }
                }
            }
            if(!sWatchWindow) return;
            const unsigned told=TakeWatchControls();
            if(!told) return;
            if(told&(kWatchControlQuit|kWatchControlHeld)) return exitWatch();
            if(watchInput && watchInput->PagesOpen()) {
                if(told&kWatchControlBack) watchMenus->ToggleWatchOptions();
                return;
            }
            if(sWatchEndUp.load())
                sWatchEndPresses.fetch_or((told&kWatchControlLeft ? kWatchEndLeft : 0u)
                    |(told&kWatchControlRight ? kWatchEndRight : 0u)
                    |(told&kWatchControlChoose ? kWatchEndChoose : 0u)|(told&kWatchControlBack ? kWatchEndExit : 0u));
            else if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.live.hold"),now);
        };
#endif
        // The buttons while `offer`: what the keyboard, the mouse and the
        // controllers pressed, done; their labels for the results screen.
        // `again`: with WATCH AGAIN (not before a set's first game).
        auto serviceWatchEnd=[&](bool offer,bool again)->std::vector<std::string> {
            const auto show=[&](bool on) {
                if(on==watchEnd.up) return;
                watchEnd={};
                watchEnd.up=on;
                watchEnd.canAgain=on && again && liveWatch->CanAgain();
                mscharged::platform::SetNativeWpadPanelHold(on || sWatchOptionsOpen);
                sWatchEndPresses=0;
                sWatchEndUp=on;
            };
            show(offer && !replayQuit);
            if(!watchEnd.up) return {};
            std::vector<std::string> labels;
            if(watchEnd.canAgain) labels.emplace_back(texts::T("menus.messages.watch_again"));
            labels.emplace_back(texts::T("menus.messages.watch_exit"));
            // WATCH OPTIONS over them has the input; they get it back after it.
            if(sWatchOptionsOpen) {
                watchEnd.behind=true;
                sWatchEndPresses=0;
                return labels;
            }
            if(std::exchange(watchEnd.behind,false)) mscharged::platform::SetNativeWpadPanelHold(true);
            const int exitAt=watchEnd.canAgain ? 1 : 0;
            unsigned presses=sWatchEndPresses.exchange(0);
            // (The keyboard's player has its keys above, and no A from a
            // click beside the buttons.)
            const auto buttons=mscharged::platform::TakeNativeWpadPanelButtons();
            const int keyboard=mscharged::platform::DesktopKeyboardWpadChannel();
            for(std::size_t n=0;n<buttons.pressed.size();++n) {
                if(int(n)==keyboard) continue;
                const unsigned pressed=buttons.pressed[n];
                const int x=buttons.stick_x[n],lean=x<=-50 ? -1 : x>=50 ? 1 : std::abs(x)<30 ? 0 : watchEnd.sticks[n];
                if((pressed&WPAD_BUTTON_LEFT) || (lean<0 && watchEnd.sticks[n]>=0)) presses|=kWatchEndLeft;
                if((pressed&WPAD_BUTTON_RIGHT) || (lean>0 && watchEnd.sticks[n]<=0)) presses|=kWatchEndRight;
                if(pressed&WPAD_BUTTON_A) presses|=kWatchEndChoose;
                if(pressed&WPAD_BUTTON_B) presses|=kWatchEndExit;
                watchEnd.sticks[n]=lean;
            }
            if(presses&kWatchEndLeft) watchEnd.selected=0;
            if(presses&kWatchEndRight) watchEnd.selected=exitAt;
            if(presses&kWatchEndChoose) presses|=watchEnd.selected==exitAt ? kWatchEndExit : kWatchEndAgain;
            if(presses&kWatchEndExit) exitWatch();
            else if((presses&kWatchEndAgain) && watchEnd.canAgain) watchAgain();
            if(replayQuit || between.again) show(false);
            if(!watchEnd.up) return {};
            return labels;
        };
        auto observePlayers=[&](std::chrono::steady_clock::time_point now,bool kickedOff) {
            if(!playersTicket || !hostOverlay) return;
            if(const int toggles=sPlayersToggles.load(); toggles!=players.toggles) {
                const bool flip=((toggles-players.toggles)&1)!=0;
                players.toggles=toggles;
                if(flip) {
                    const bool on=!launch.settings.replays_show_players;
                    launch.settings.replays_show_players=on;
                    try {
                        mscharged::SaveSettings(launch.config.path,[on](mscharged::Settings& s) {
                            s.replays_show_players=on;
                        });
                    } catch(const std::exception& error) {
                        mscharged::platform::SessionLogLine(
                            std::string("Watching: whether the players show is not saved: ")+error.what());
                    }
                    mscharged::platform::SessionLogLine(std::string("Watching: the players ")
                                                        +(on ? "show" : "are hidden"));
                }
            }
            if(players.asking.valid()
               && players.asking.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
                auto answer=players.asking.get();
                if(answer.match) {
                    const auto& match=*answer.match;
                    mscharged::platform::NoteNameGlyphs(match.home.name);
                    mscharged::platform::NoteNameGlyphs(match.away.name);
                    mscharged::platform::NoteNameGlyphs(match.home.partner);
                    mscharged::platform::NoteNameGlyphs(match.away.partner);
                    const auto named=[](const mscharged::platform::WatchedMatch::Side& side) {
                        std::string text=side.name+" ("+(side.country.empty() ? "no flag" : side.country)+")";
                        if(!side.partner.empty())
                            text+=" & "+side.partner+" ("
                                +(side.partner_country.empty() ? "no flag" : side.partner_country)+")";
                        return text;
                    };
                    if(!players.known)
                        mscharged::platform::SessionLogLine("Watching: "+named(match.home)+" against "
                            +named(match.away)+", game "+std::to_string(playersGame)+" of a best of "
                            +std::to_string(match.best_of));
                    players.known=std::move(answer.match);
                } else {
                    players.absent=answer.absent;
                    if(!players.failureLogged)
                        mscharged::platform::SessionLogLine("Watching: no players shown: "+answer.error);
                    players.failureLogged=true;
                }
            }
            const auto complete=[&] {
                if(!players.known) return false;
                for(int number=1;number<playersGame;++number)
                    if(std::none_of(players.known->games.begin(),players.known->games.end(),
                                    [&](const auto& game) { return game.number==number; }))
                        return false;
                return true;
            };
            // The game the results wait for, while the server does not know it yet.
            const bool want=players.want && now-players.wantSince<std::chrono::minutes(3)
                && !(players.known && std::any_of(players.known->games.begin(),players.known->games.end(),
                                                  [&](const auto& game) { return game.number==players.want; }));
            const bool again=players.early && kickedOff;
            if(!players.asking.valid() && !players.absent && (!complete() || want || again)
               && (!players.asked || now-players.askedAt>=std::chrono::seconds(want || again ? 5 : 30))) {
                players.asked=true;
                players.early=awaitingFirstGame;
                players.askedAt=now;
                players.asking=std::async(std::launch::async,
                    [server=launch.settings.online_server,ticket=*playersTicket] {
                        PlayersAnswer answer;
                        mscharged::platform::WatchedMatch match;
                        if(mscharged::platform::FetchWatchedMatch(server,ticket,match,answer.absent,answer.error))
                            answer.match=std::move(match);
                        return answer;
                    });
            }
            if(!players.known || !launch.settings.replays_show_players) {
                hostOverlay->SetScorebug(std::nullopt);
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                hudPlayers.reset();
#endif
                return;
            }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            // The flags' atlas, once (the menus make it; without them, as on
            // the Switch, the scorebug shows no flags).
            if(!players.atlasMade) {
                players.atlasMade=true;
                if(const ImTextureID atlas=flagAtlasTexture())
                    hostOverlay->SetFlagAtlas(reinterpret_cast<void*>(atlas));
            }
#endif
            // A tournament set's places as this game has them.
            const auto match=playersTurned ? players.known->Turned() : *players.known;
            const auto [homeWins,awayWins]=match.WinsBefore(playersGame);
            mscharged::runtime::HostOverlay::Scorebug scorebug;
            scorebug.home={match.home.name,match.home.country,homeWins};
            scorebug.away={match.away.name,match.away.country,awayWins};
            addPartner(scorebug.home,&match.home,0);
            addPartner(scorebug.away,&match.away,1);
            scorebug.set=match.best_of>1;
            if(scorebug.set)
                scorebug.caption=texts::T("menus.messages.watch_set_game",
                    {{"game",std::to_string(playersGame)},{"best_of",std::to_string(match.best_of)}});
            // The winners' celebration has the game's own banner there. Our
            // scoreboard names the players from the kickoff on.
            ChargedPresenceSnapshot game{};
            const int state=presenceSnapshot && presenceSnapshot(&game,sizeof game) ? game.game_state : -1;
            scorebug.whole=state!=3; // GS_END_GAME
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            if((watchedTextures || watchingHere) && launch.settings.hud!="classic") scorebug.whole=state<=0; // GS_PRE_GAME
            // The scoreboard's names and lamps, as the players' own has them.
            const auto both=[](const mscharged::runtime::HostOverlay::Scorebug::Side& side) {
                return side.partner.empty() || side.partner_guest ? side.name : side.name+" & "+side.partner;
            };
            hudPlayers=HudPlayers{{both(scorebug.home),both(scorebug.away)},{homeWins,awayWins},
                                  scorebug.set ? match.best_of/2+1 : 0};
#endif
            hostOverlay->SetScorebug(std::move(scorebug));
        };
        // The game that just ended: its score as its game had it, its
        // captains and the stats the game counted, for the results screen;
        // the server is asked for its result until it knows it.
        auto noteFinishedGame=[&](const ChargedReplayStatus& status) {
            between.game=playersGame;
            between.turned=playersTurned;
            between.captains={watchedSetup->home_team,watchedSetup->away_team};
            between.goals={0,0};
            ChargedPresenceSnapshot game{};
            if(presenceSnapshot && presenceSnapshot(&game,sizeof game) && game.in_match)
                between.goals={game.scores[0],game.scores[1]};
            between.rows.clear();
#if defined(MSCHARGED_HAS_MATCH_REPORT)
            auto setup=std::make_unique<mscharged::replay::Setup>(*watchedSetup);
            if(replayStats && replayStats(&setup->stats,sizeof setup->stats)) {
                setup->steps=status.steps;
                setup->score[0]=between.goals[0];
                setup->score[1]=between.goals[1];
                const auto report=mscharged::launcher::BuildMatchReport(*setup);
                using mscharged::launcher::StatRow;
                static constexpr std::pair<StatRow,const char*> kRows[]={
                    {StatRow::Goals,"settings.replays.stats.rows.goals"},
                    {StatRow::Shots,"settings.replays.stats.rows.shots"},
                    {StatRow::ShotsOnGoal,"settings.replays.stats.rows.shots_on_goal"},
                    {StatRow::Possession,"settings.replays.stats.rows.possession"},
                    {StatRow::Passes,"settings.replays.stats.rows.passes"},
                    {StatRow::Hits,"settings.replays.stats.rows.hits"},
                    {StatRow::Steals,"settings.replays.stats.rows.steals"},
                    {StatRow::Items,"settings.replays.stats.rows.items"},
                };
                if(report.has_stats)
                    for(const auto& [row,id]:kRows) {
                        const auto& values=report.rows[std::size_t(row)];
                        between.rows.push_back({texts::T(id),values[0],values[1],row==StatRow::Possession});
                    }
            }
#else
            (void)status;
#endif
            players.want=between.game;
            players.wantSince=std::chrono::steady_clock::now();
            mscharged::platform::SessionLogLine("Watching: game "+std::to_string(between.game)+" ended "
                +std::to_string(between.goals[0])+"-"+std::to_string(between.goals[1])
                +(between.rows.empty() ? ", no stats" : ""));
        };
        // Who plays a side of a replay file's match, as far as it says.
        const auto watchedName=[&]([[maybe_unused]] int side)->std::string {
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            return replayNames[std::size_t(side)];
#else
            return {};
#endif
        };
        bool switchedToFile=false; // this window went on with a replay file, whose release this image plays
        // A match or tournament set before its first game watched here (the
        // game waits at its title behind it): its players, the set so far and
        // the game to come; then that game loading.
        auto updateWaiting=[&](const mscharged::platform::WatchedMatch* match,bool tournamentSet) {
            using Results=mscharged::runtime::HostOverlay::Results;
            const auto wins=match ? match->WinsBefore(100) : std::pair<int,int>{0,0};
            const int bestOf=match ? match->best_of : 1;
            const int needed=bestOf/2+1;
            // (A replay file's match counts as over from the start.)
            const bool over=liveWatch->Over() && !between.handed && !(between.switching && switchedToFile);
            const bool decided=over
                || (match && (match->over || wins.first>=needed || wins.second>=needed));
            const int next=wins.first+wins.second+1;
            const std::string bestOfText=std::to_string(bestOf);
            Results results;
            results.motion=launch.settings.replays_results_motion;
            results.since=between.since;
            results.set=bestOf>1;
            results.score=false;
            const auto sideName=[&](int side) {
                return !between.sides[side].empty() ? between.sides[side] : watchedName(side);
            };
            results.home={match ? match->home.name : sideName(0),match ? match->home.country : "","",0,wins.first};
            results.away={match ? match->away.name : sideName(1),match ? match->away.country : "","",0,wins.second};
            // Another match opened in this window: nothing more is known of it yet.
            const bool comes=between.switching && !match && !between.failed && !liveWatch->Failed();
            addPartner(results.home,match ? &match->home : nullptr,0);
            addPartner(results.away,match ? &match->away : nullptr,1);
            // The tournament and the set's round ("Grand Final").
            std::string round;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            if(match && match->tournament)
                round=mscharged::runtime::RoundName(match->tournament->format,match->tournament->side,
                                                    match->tournament->round,match->tournament->last_round);
#endif
            const std::string tournament=match && match->tournament ? match->tournament->name : std::string();
            results.title=tournament.empty() ? round
                : round.empty() ? tournament
                : texts::T("menus.messages.watch_set_title",{{"tournament",tournament},{"round",round}});
            if(decided && match && wins.first!=wins.second) {
                const bool home=wins.first>wins.second;
                results.headline=texts::T("menus.messages.watch_results_set_won",
                    {{"name",home ? match->home.name : match->away.name},
                     {"wins",std::to_string(std::max(wins.first,wins.second))},
                     {"other",std::to_string(std::min(wins.first,wins.second))}});
            } else if(comes) {
                // (The first one where the running game watches, no other.)
                if(!watchingHere) results.headline=texts::T("menus.messages.watch_other_match");
            }
            else
                results.headline=texts::T("menus.messages.watch_set_best_of",{{"best_of",bestOfText}});
            if(!decided && !comes) {
                results.score_title=texts::T("menus.messages.watch_set_next");
                results.upcoming=texts::T("menus.messages.watch_results_game",{{"game",std::to_string(next)}});
            }
            // A set over before a game of it came: nothing to watch here.
            results.actions=serviceWatchEnd(over || (!between.handed && (between.failed || liveWatch->Failed())),false);
            results.selected=watchEnd.selected;
            const bool soon=between.switching && std::chrono::steady_clock::now()-between.since<std::chrono::seconds(6);
            results.status=liveWatch->Failed() && !between.handed
                ? std::string(texts::T("menus.messages.watch_broke_off"))
                : between.switching && !between.failed && (between.handed || (soon && !over))
                    ? std::string(texts::T("menus.messages.watch_other_loading"))
                : between.handed ? texts::T("menus.messages.watch_results_loading",{{"game",std::to_string(playersGame)}})
                : decided ? std::string(texts::T(tournamentSet ? "menus.messages.watch_set_over"
                                                                : "menus.messages.watch_match_off"))
                : tournamentSet ? texts::T("menus.messages.watch_set_waiting",{{"game",std::to_string(next)}})
                                : std::string(texts::T("menus.messages.watch_match_waiting"));
            // The games the set counted before this window came.
            if(match && launch.settings.replays_results_stats && !match->games.empty()) {
                results.set_title=texts::T("menus.messages.watch_results_set",{{"best_of",bestOfText}});
                for(const auto& played:match->games)
                    results.games.push_back({texts::T("menus.messages.watch_results_game_label",
                                                      {{"game",std::to_string(played.number)}}),played.home,played.away});
            }
            if(results!=between.shownResults) {
                between.shownResults=results;
                hostOverlay->SetResults(std::move(results));
            }
        };
        // The results screen as it stands: the players and the set as the
        // server knows them (the finished game added when it does not yet),
        // the finished game's score and stats, and what comes next.
        auto updateResults=[&] {
            if(!hostOverlay) return;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            if(!players.atlasMade) {
                players.atlasMade=true;
                if(const ImTextureID atlas=flagAtlasTexture())
                    hostOverlay->SetFlagAtlas(reinterpret_cast<void*>(atlas));
            }
#endif
            using Results=mscharged::runtime::HostOverlay::Results;
            // A tournament set's places as the finished game had them.
            std::optional<mscharged::platform::WatchedMatch> turned;
            if(players.known && between.turned) turned=players.known->Turned();
            const auto* match=turned ? &*turned : players.known ? &*players.known : nullptr;
            const bool tournamentSet=playersTicket && playersTicket->set;
            if(between.game==0) {
                updateWaiting(match,tournamentSet);
                return;
            }
            std::array<int,2> goals=between.goals,captains=between.captains;
            auto rows=between.rows;
            // The server's count of the game, in the match's sides: a game
            // whose home side was the match's away one has its score the
            // other way round, so its captains and stats change sides too.
            // The server's goals are the game's as both players' games
            // reported them: they stand, also when this replay played
            // differently from its recording.
            bool counted=false;
            if(match)
                for(const auto& game:match->games) {
                    if(game.number!=between.game) continue;
                    counted=true;
                    if(goals[0]!=goals[1] && game.home==goals[1] && game.away==goals[0]) {
                        std::swap(captains[0],captains[1]);
                        for(auto& row:rows) std::swap(row.home,row.away);
                    }
                    goals={game.home,game.away};
                }
            const bool set=match && match->best_of>1;
            auto wins=match ? match->WinsBefore(between.game) : std::pair<int,int>{0,0};
            if(goals[0]>goals[1]) ++wins.first;
            else if(goals[1]>goals[0]) ++wins.second;
            const int needed=match ? match->best_of/2+1 : 1;
            // Over with this game: not while another one that came follows (a
            // set's recording, or one watched again, whose end the server
            // told long ago).
            const bool more=between.handed || liveWatch->NextGame();
            const bool decided=between.again ? between.decided
                : !more && (liveWatch->Over()
                            || (match && ((match->over && !watchedRecorded) || wins.first>=needed || wins.second>=needed)));
            between.decided=decided;
            const bool broke=between.failed || (liveWatch->Failed() && !more);
            auto actions=serviceWatchEnd(!between.again && !between.handed && (broke || decided),true);
            // A set's next game: one more than those it counted (a game that
            // broke off is played again under its number).
            const int next=tournamentSet ? wins.first+wins.second+1 : between.game+1;
            const auto captainName=[](int team) {
                return team>=0 ? std::string(mscharged::platform::CaptainName(team)) : std::string();
            };
            Results results;
            results.motion=launch.settings.replays_results_motion;
            results.since=between.since;
            results.set=set;
            // Without the server's players a replay file's own names, else the
            // captains name the sides (not again under the score).
            const auto side=[&](int n,const mscharged::platform::WatchedMatch::Side* of,int sideWins) {
                const std::string captain=captainName(captains[std::size_t(n)]),name=of ? of->name : watchedName(n);
                return mscharged::runtime::HostOverlay::Results::Side{name.empty() ? captain : name,of ? of->country : "",
                    name.empty() ? "" : captain,goals[std::size_t(n)],sideWins};
            };
            results.home=side(0,match ? &match->home : nullptr,wins.first);
            results.away=side(1,match ? &match->away : nullptr,wins.second);
            if(match) {
                addPartner(results.home,&match->home,0);
                addPartner(results.away,&match->away,1);
            }
            const std::string game=std::to_string(between.game);
            const std::string bestOf=match ? std::to_string(match->best_of) : "1";
            results.title=decided ? (set ? texts::T("menus.messages.watch_results_final_set",{{"best_of",bestOf}})
                                         : std::string(texts::T("menus.messages.watch_results_final")))
                : set ? texts::T("menus.messages.watch_set_game",{{"game",game},{"best_of",bestOf}})
                      : texts::T("menus.messages.watch_results_game",{{"game",game}});
            if(decided && match && wins.first!=wins.second) {
                const bool home=wins.first>wins.second;
                const std::string& name=home ? match->home.name : match->away.name;
                // A party's: both its players.
                const std::string& partner=home ? match->home.partner : match->away.partner;
                const std::string wonWins=std::to_string(std::max(wins.first,wins.second));
                const std::string wonOther=std::to_string(std::min(wins.first,wins.second));
                if(!partner.empty())
                    results.headline=set ? texts::T("menus.messages.watch_results_set_won_team",{{"name",name},
                            {"partner",partner},{"wins",wonWins},{"other",wonOther}})
                        : texts::T("menus.messages.watch_results_won_team",{{"name",name},{"partner",partner}});
                else
                    results.headline=set ? texts::T("menus.messages.watch_results_set_won",{{"name",name},
                            {"wins",wonWins},{"other",wonOther}})
                        : texts::T("menus.messages.watch_results_won",{{"name",name}});
            }
            results.actions=std::move(actions);
            results.selected=watchEnd.selected;
            results.status=between.again ? std::string(texts::T("menus.messages.watch_again_starting"))
                : broke ? std::string(texts::T("menus.messages.watch_broke_off"))
                : more ? texts::T("menus.messages.watch_results_loading",
                                  {{"game",std::to_string(between.handed ? playersGame : next)}})
                : decided ? std::string(texts::T(tournamentSet ? "menus.messages.watch_set_over" : "menus.messages.watch_over"))
                : tournamentSet ? texts::T("menus.messages.watch_set_waiting",{{"game",std::to_string(next)}})
                : match ? texts::T("menus.messages.watch_results_waiting",{{"game",std::to_string(next)}})
                        : std::string(texts::T("menus.messages.watch_results_waiting_any"));
            results.score_title=set ? texts::T("menus.messages.watch_results_score_game",{{"game",game}})
                                    : std::string(texts::T("menus.messages.watch_results_score"));
            if(launch.settings.replays_results_stats) {
                if(!rows.empty()) {
                    results.stats_title=set ? texts::T("menus.messages.watch_results_stats_game",{{"game",game}})
                                            : std::string(texts::T("menus.messages.watch_results_stats"));
                    results.stats=std::move(rows);
                }
                // The set's games so far, once there is more than one.
                if(set) {
                    std::vector<std::pair<int,std::array<int,2>>> games;
                    for(const auto& played:match->games)
                        if(played.number<=between.game) games.push_back({played.number,{played.home,played.away}});
                    if(!counted) games.push_back({between.game,goals});
                    std::sort(games.begin(),games.end());
                    if(games.size()>1) {
                        results.set_title=texts::T("menus.messages.watch_results_set",{{"best_of",bestOf}});
                        for(const auto& [number,score]:games)
                            results.games.push_back({texts::T("menus.messages.watch_results_game_label",
                                                              {{"game",std::to_string(number)}}),score[0],score[1]});
                    }
                }
            }
            if(results!=between.shownResults) {
                between.shownResults=results;
                hostOverlay->SetResults(std::move(results));
            }
        };
#endif
#if defined(MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE) && defined(MSCHARGED_HAS_GAME_OVERLAY)
        // Another match in this window: a Watch link, a watch ticket or a
        // replay opened while this one plays (platform/open_here.h). The game
        // leaves the match it shows for its title and starts the other from
        // there, as a set's next game, behind the waiting screen; what needs
        // another image, or came from the server whole, starts anew.
        const auto leaveReplay=reinterpret_cast<ChargedLeaveReplayFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_leave_replay"));
        const auto awaitReplay=reinterpret_cast<ChargedAwaitLiveReplayFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_await_live_replay"));
        bool streams=liveWatch || liveTest.behind>=0.0; // the module plays from a live stream's buffer
        bool leavingReplay=false;
        std::filesystem::path switchedTo; // what this window went on with, until it plays
        std::vector<std::future<PlayersAnswer>> oldAsks;
        const auto closeFor=[&](const std::filesystem::path& file,const char* why) {
            mscharged::platform::SessionLogLine("Watching: "+mscharged::PathUtf8(file.filename())
                                                +" opens anew: "+why);
#if defined(MSCHARGED_WATCHES_INSIDE)
            // (Nothing opens it anew here.)
            if(watchingHere) {
                if(hostOverlay)
                    hostOverlay->ShowMessage(neededImage.empty() ? std::string(texts::T(inside.failed))
                        : texts::T("launcher.replay.no_image",{{"release",mscharged::DiscRegionName(neededImage)},
                                                               {"id",neededImage}}),
                        std::chrono::steady_clock::now(),std::chrono::seconds(8));
                replayQuit=true;
                inside.step=decltype(inside)::Step::Ending;
                return;
            }
#endif
            sWatchFollows=file;
            if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.messages.watch_other_loading"),
                                                     std::chrono::steady_clock::now());
            replayQuit=true;
            sWatchWindowAgain=false;
            SDL_Event quit{};
            quit.type=SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        };
        auto watchAnother=[&](const std::filesystem::path& file) {
            const auto now=std::chrono::steady_clock::now();
            const auto refuse=[&](const std::string& why) {
                mscharged::platform::SessionLogLine("Watching: "+mscharged::PathUtf8(file.filename())+" cannot be shown: "+why);
                if(hostOverlay)
                    hostOverlay->ShowMessage(texts::T("launcher.replay.unreadable",{{"error",why}}),now,std::chrono::seconds(6));
            };
            std::vector<std::uint8_t> bytes,stream;
            std::string error;
            mscharged::replay::WatchTicket ticket;
            mscharged::replay::FileInfo info;
            auto setup=std::make_unique<mscharged::replay::Setup>();
            std::unique_ptr<mscharged::platform::LiveWatch> next;
            const auto log=[](const std::string& text) {
                mscharged::platform::SessionLogLine(text);
                std::fprintf(stderr,"%s\n",text.c_str());
            };
            SDL_RaiseWindow(host.window);
            if(!mscharged::replay::ReadReplayFile(file,bytes,error)) return refuse(error);
            const bool live=mscharged::platform::ReadWatchTicket(bytes,ticket,error);
            if(live) {
                if(!error.empty()) return refuse(error);
                if(launch.settings.online_server.empty()) return refuse("No online server is set.");
                if(ticket.game>0) return closeFor(file,"the server kept this game");
                if(watchTicket.match==ticket.match && watchTicket.set==ticket.set && watchTicket.game==0 && liveWatch
                   && !liveWatch->Over() && !liveWatch->Failed() && !between.again && playersTicket) {
                    mscharged::platform::SessionLogLine("Watching: this window shows that match already");
                    return;
                }
            } else {
                if(!mscharged::replay::DecodeFile(bytes.data(),bytes.size(),info,stream,error)
                   || !mscharged::replay::ReadSetup(stream.data(),stream.size(),*setup,error)) return refuse(error);
                if(info.revision<0 || info.revision>255
                   || !mscharged::ReplayPlaysOn(info.game_id,std::uint8_t(info.revision),
                                                setup->online ? setup->sim_profile : 0u,discProfile))
                    return closeFor(file,"it needs another game image");
            }
            if(!leaveReplay || !awaitReplay || !nextLiveReplay || stream.size()>kMostLiveStream)
                return closeFor(file,"the game cannot go on with it");
            if(live) next=std::make_unique<mscharged::platform::LiveWatch>(launch.settings.online_server,ticket,log);
            else next=std::make_unique<mscharged::platform::LiveWatch>(std::move(stream),log);
            const std::string name=live ? (ticket.set ? "tournament set "+std::to_string(ticket.set)
                                                      : "match "+std::to_string(ticket.match))
                                        : "replay "+mscharged::PathUtf8(file.filename());
            mscharged::platform::SessionLogLine("Watching: "+name+" in this window");
            // The match before it, with what came after it: its reader ends
            // when its connection does.
            sWatchFollows.reset();
            sWatchWindowAgain=sBackToGame=false;
            serviceWatchEnd(false,false);
            if(liveWatch) {
                liveWatch->Feed(nullptr);
                std::thread([old=std::move(liveWatch)]() mutable { old.reset(); }).detach();
            }
            liveTest.feed=nullptr;
            liveWatch=std::move(next);
            watchTicket=ticket;
            playersTicket.reset();
            if(live) playersTicket=ticket;
            playersGame=0;
            playersTurned=playersRecorded=false;
            const int toggles=players.toggles;
            const bool atlas=players.atlasMade;
            oldAsks.erase(std::remove_if(oldAsks.begin(),oldAsks.end(),[](const auto& ask) {
                return ask.wait_for(std::chrono::seconds(0))==std::future_status::ready; }),oldAsks.end());
            if(players.asking.valid()) oldAsks.push_back(std::move(players.asking));
            players=decltype(players){};
            players.toggles=toggles;
            players.atlasMade=atlas;
            hudPlayers.reset();
            replayNames=live ? std::array<std::string,2>{} : namesOf(*setup);
            for(const auto& player:replayNames) mscharged::platform::NoteNameGlyphs(player);
            if(hostOverlay) hostOverlay->SetScorebug(std::nullopt);
            resetWatchedGame();
            liveBrokeShown=liveReconnecting=false;
            liveFeed=reinterpret_cast<ChargedFeedLiveReplayFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_feed_live_replay"));
            liveSkip=reinterpret_cast<ChargedFeedLiveSkipFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_feed_live_skip"));
            sReplayLive=live;
            sReplaySpeed=0;
            if(const auto setter=sReplaySpeedSetter.load()) setter(0);
            launch.replay_path=switchedTo=file;
            switchedToFile=!live;
            launch.replay_next_link.clear();
            launch.replay_match=0;
            setWatchTitle(live);
            between=decltype(between){};
            between.shown=between.switching=true;
            between.since=now;
            if(!live)
                for(int side=0;side<2;++side) {
                    const int team=side ? setup->away_team : setup->home_team;
                    between.sides[side]=!replayNames[side].empty() ? replayNames[side]
                        : team>=0 ? std::string(mscharged::platform::CaptainName(team)) : std::string();
                }
            awaitingFirstGame=leavingReplay=true;
        };
#endif
#if defined(MSCHARGED_WATCHES_INSIDE)
        const auto beginWatch=reinterpret_cast<ChargedBeginWatchFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_begin_watch"));
        const auto endWatch=reinterpret_cast<ChargedEndWatchFunction>(
            mscharged::platform::FindNativeModuleSymbol(module,"charged_end_watch"));
        using WatchStep=decltype(inside)::Step;
        // The game watches from now on: its players stand still, WATCH OPTIONS
        // takes the menus' place, and what was picked loads behind the waiting
        // screen, as another match in a PC's window.
        const auto beginInside=[&] {
            mscharged::platform::SessionLogLine("Watching: "+inside.name+" inside the running game");
            spectating=watchingHere=true;
            inside.step=WatchStep::On;
            inside.cleared=inside.asks=false;
            inside.yields=true; // its own pages still close
            inside.lit=-1;
            inside.sticks={};
            inside.holdsB={};
            inside.wayBackSaid={};
            if(livePage) livePage->Show(false,false);
            if(replayPage) replayPage->Show(false,std::nullopt);
            replaySoundHeld=true;
            applyVolume();
            sReplaySpeedSetter=reinterpret_cast<ChargedSetReplaySpeedFunction>(
                mscharged::platform::FindNativeModuleSymbol(module,"charged_set_replay_speed"));
            if(!std::exchange(inside.keys,true)) SDL_AddEventWatch(ReplaySpeedKeys,nullptr);
            sWatchBarPresses=0;
            sWatchLeaves=false;
            sWatchInPlace=true;
            makeWatchMenus();
            watchFade={};
            watchPlayback={};
            watchPlays=watchShows=watchBarShown=false;
            neededImage.clear();
            replayQuit=false;
            streams=true;
            leavingReplay=false;
            watchAnother(inside.file);
            // (Refused: the message says why.)
            if(!leavingReplay && inside.step==WatchStep::On) inside.step=WatchStep::Ending;
#if defined(__SWITCH__)
            charged_switch_stay_awake(true); // nobody presses a button for long
#endif
        };
        const auto dropTicket=[&] {
            std::error_code ignored;
            if(std::exchange(inside.ticket,false)) std::filesystem::remove(inside.file,ignored);
        };
        // The watched match's screens, its reader and its sound go; the match
        // itself is the game's to leave.
        const auto clearInside=[&] {
            inside.cleared=true;
            serviceWatchEnd(false,false);
            resetWatchedGame();
            replayQuit=true;
            watchPlays=watchShows=false;
            between=decltype(between){};
            if(hostOverlay) {
                hostOverlay->SetResults(std::nullopt);
                hostOverlay->SetScorebug(std::nullopt);
                hostOverlay->SetWatchBar(std::nullopt);
            }
            watchMenus->CloseAll();
            watchInput->ClosePages();
            if(liveWatch) {
                liveWatch->Feed(nullptr);
                std::thread([old=std::move(liveWatch)]() mutable { old.reset(); }).detach();
            }
            awaitingFirstGame=leavingReplay=false;
            liveReconnecting=liveBrokeShown=false;
            switchedTo.clear();
            replaySoundHeld=true;
            applyVolume();
        };
        // The running game is the player's own again.
        const auto leaveInside=[&] {
            namespace mp=mscharged::platform;
            mp::SessionLogLine("Watching: over; back to the player's own game");
            inside.step=WatchStep::Off;
            spectating=watchingHere=false;
#if defined(__SWITCH__)
            charged_switch_stay_awake(false);
#endif
            hostOverlay->SetMenus(hostMenus ? &*hostMenus : nullptr);
            // (A question of the player's own keeps the controllers.)
            if(!menuInput || !menuInput->PagesOpen()) mp::SetNativeWpadPanelHold(false);
            mp::SetNativeWpadWatchHold(false);
            mp::TakeNativeWpadHomePresses();
            mp::TakeNativeWpadPausePresses();
            sReplaySpeedSetter=nullptr;
            sReplaySpeed=0;
            sReplayLive=sWatchOptionsOpen=sWatchInPlace=false;
            replayMute.reset();
            replaySoundHeld=false;
            applyVolume();
            playersTicket.reset();
            hudPlayers.reset();
            replayNames={};
            watchTicket={};
            launch.replay_path.clear();
            replayQuit=false;
            SDL_SetWindowTitle(host.window,windowTitle.c_str());
        };
        auto serviceWatchInside=[&](std::chrono::steady_clock::time_point now) {
            if(inside.step==WatchStep::Starting) {
                // The pages it was picked on close first; no press of theirs
                // reaches the main menu, which starts the match.
                mscharged::platform::SetNativeWpadWatchHold(true);
                if(hostMenus) hostMenus->CloseAll();
                const bool can=beginWatch && endWatch && nextLiveReplay && leaveReplay && hostOverlay;
                if(can && freeToWatch() && beginWatch(kMostLiveStream)) {
                    beginInside();
                    dropTicket();
                } else if(!can || !freeToWatch() || now-inside.asked>=std::chrono::seconds(5)) {
                    const char* why=!can ? inside.failed : freeToWatch() ? "switch.watch.main_menu" : "switch.watch.busy";
                    mscharged::platform::SessionLogLine("Watching: "+inside.name+" did not open: "
                        +(!can ? "this build's game module cannot" : freeToWatch() ? "the main menu does not show"
                                                                                  : "the player is not free"));
                    if(hostOverlay) hostOverlay->ShowMessage(texts::T(why),now,std::chrono::seconds(6));
                    mscharged::platform::SetNativeWpadWatchHold(false);
                    dropTicket();
                    inside.step=WatchStep::Off;
                } else if(!inside.said && now-inside.asked>=std::chrono::milliseconds(500)) {
                    inside.said=true;
                    hostOverlay->ShowMessage(texts::T("menus.live.opening"),now);
                }
                return;
            }
            // A match of the player's own begins (a challenge they accepted).
            if(inside.step==WatchStep::On && (netplaySession || rankedStage!=CHARGED_SET_NONE || searchGo
                   || (competitive && (competitive->CurrentSet() || competitive->CurrentQueue())))) {
                mscharged::platform::SessionLogLine("Watching: ends, a match of the player's own begins");
                inside.step=WatchStep::Ending;
            }
            if(inside.step!=WatchStep::Ending) return;
            if(!inside.cleared) clearInside();
            if(endWatch()) leaveInside();
        };
        // The controllers over a watched match: B held for a second goes back
        // to the main menu, Left and Right light a button in the corner and A
        // presses it. The first press only shows them (nobody pauses a match
        // by accident), B puts them away.
        auto serviceInsideControls=[&](std::chrono::steady_clock::time_point now) {
            if(inside.step!=WatchStep::On || sWatchOptionsOpen || watchEnd.up || !hostOverlay) {
                inside.holdsB={};
                return;
            }
            if(sWatchLeaves.exchange(false)) return exitWatch();
            mscharged::platform::SetNativeWpadPanelHold(true);
            const auto buttons=mscharged::platform::TakeNativeWpadPanelButtons();
            bool any=false,choose=false,back=false;
            int step=0;
            for(std::size_t n=0;n<buttons.pressed.size();++n) {
                const unsigned pressed=buttons.pressed[n];
                const int x=buttons.stick_x[n];
                const int lean=x<=-50 ? -1 : x>=50 ? 1 : std::abs(x)<30 ? 0 : inside.sticks[n];
                if((pressed&WPAD_BUTTON_LEFT) || (lean<0 && inside.sticks[n]>=0)) step=-1;
                if((pressed&WPAD_BUTTON_RIGHT) || (lean>0 && inside.sticks[n]<=0)) step=1;
                inside.sticks[n]=lean;
                any=any || pressed;
                choose=choose || (pressed&WPAD_BUTTON_A);
                back=back || (pressed&WPAD_BUTTON_B);
                if(!(buttons.down[n]&WPAD_BUTTON_B)) inside.holdsB[n].reset();
                else if(!inside.holdsB[n]) inside.holdsB[n]=now;
                else if(now-*inside.holdsB[n]>=std::chrono::seconds(1)) return exitWatch();
            }
            const int first=watchPlays ? int(mscharged::runtime::kWatchPause) : int(mscharged::runtime::kWatchOptions);
            if(back) {
                if(inside.lit>=0) watchFade.Hide();
                inside.lit=-1;
            } else if((any || step) && inside.lit<0) {
                inside.lit=first;
                watchFade.Wake(now);
            } else if(step || choose) {
                watchFade.Wake(now);
                inside.lit=std::clamp(inside.lit+step,first,int(mscharged::runtime::kWatchOptions));
                if(choose) sWatchBarPresses.fetch_or(1u<<inside.lit);
            }
            // Said as the match begins, and with a press.
            const bool begins=inside.wayBackSaid==std::chrono::steady_clock::time_point{} && replayStepsSeen && !between.shown;
            if(begins || ((any || step) && now-inside.wayBackSaid>=std::chrono::seconds(6))) {
                inside.wayBackSaid=now;
                hostOverlay->ShowMessage(texts::T("menus.live.go_back"),now,std::chrono::seconds(5));
            }
        };
#endif
        auto observeReplays=[&] {
            takeReplays();
            if(!spectating || !replayStatus)return;
#if defined(MSCHARGED_WATCHES_INSIDE)
            if(watchingHere && inside.step!=decltype(inside)::Step::On) return;
#endif
            // The test's live stream grows as the match goes on (RECHARGED_TEST_LIVE_BEHIND).
            if(liveTest.feed && liveTest.fed+1<liveTest.ends.size()) {
                const double played=std::chrono::duration<double>(std::chrono::steady_clock::now()-liveTest.start).count();
                const std::size_t to=std::min(liveTest.ends.size()-1,liveTest.first+std::size_t(played*10.0));
                if(to>liveTest.fed) {
                    liveTest.feed(replayStream.data()+liveTest.ends[liveTest.fed],
                                  unsigned(liveTest.ends[to]-liveTest.ends[liveTest.fed]),to+1==liveTest.ends.size());
                    liveTest.fed=to;
                }
            }
            ChargedReplayStatus status{};
            if(!replayStatus(&status,sizeof status))return;
            const auto now=std::chrono::steady_clock::now();
            // The game playing's (between games and after the last, the last's;
            // not those of a match this window is leaving for another).
            if(!awaitingFirstGame && status.side_players[0]+status.side_players[1]>0)
                for(std::size_t side=0;side<2;++side)
                    players.guests[side]=status.side_players[side]==2 && status.side_computers[side]==1;
            // M: the sound off, or on again; a message says which.
            if(const int toggles=sSoundToggles.load(); toggles!=replaySoundToggles) {
                const bool flip=((toggles-replaySoundToggles)&1)!=0;
                replaySoundToggles=toggles;
                if(flip) {
                    replayMute=!muted();
                    applyVolume();
                    if(hostOverlay)
                        hostOverlay->ShowMessage(texts::T(muted() ? "menus.messages.replay_sound_off"
                                                                  : "menus.messages.replay_sound_on"),now);
                    mscharged::platform::SessionLogLine(std::string("Replay: the sound ")
                                                        +(muted() ? "is off" : "is on again")+" (M)");
                }
            }
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            observePlayers(now,status.started && status.steps>=50);
#endif
            // Live, more than 4 s behind the stream: catching up (faster, or
            // turbo), until back within 3 s (it keeps about 1.5 s in hand,
            // to follow the stream evenly: match_replay.cpp).
            // A recorded game plays at its own pace: all that is left of it is
            // `behind`.
            const bool catchingUp=status.live && !watchedRecorded && (status.behind>200 || (liveCatchingUp && status.behind>150));
            // One that began with its kickoff plays from it, a little faster
            // than the match but with its sound (kFromKickoff).
            const bool rushing=catchingUp && !status.from_kickoff;
            // The sound is off while the replay plays faster than real time:
            // catching up (from before its first step when the spectator came
            // late), or at the viewer's 2x or 4x. In turbo the hint counts
            // down how far behind the match it still is.
            const bool turbo=status.live && status.turbo;
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            const bool resultsUp=between.shown;
#else
            const bool resultsUp=false;
#endif
            // Also while the results of a watched set's game show, and while no
            // match is on the screen (the title and the loading before it).
            ChargedPresenceSnapshot shown{};
            const bool matchShown=!presenceSnapshot || !presenceSnapshot(&shown,sizeof shown) || ChargedMatchOnScreen(shown);
            const bool held=(!status.finished && (status.speed>0 || turbo || rushing)) || resultsUp || !matchShown;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            // A match watched live has no pause and no speeds.
            watchShows=status.started && matchShown && !resultsUp && !status.catch_up;
            watchPlays=watchShows && (!status.finished || status.winners) && !sReplayLive.load();
#endif
            if(held!=replaySoundHeld) {
                replaySoundHeld=held;
                applyVolume();
            }
            if(!turbo) liveCatchUp={};
            else if(liveCatchUp.at==std::chrono::steady_clock::time_point{} || now-liveCatchUp.at>=std::chrono::milliseconds(500)) {
                // Twice a second: how far behind, and how soon live at the
                // pace of the last looks (the stream grows by 50 steps a second).
                if(liveCatchUp.at!=std::chrono::steady_clock::time_point{}) {
                    const double seconds=std::chrono::duration<double>(now-liveCatchUp.at).count();
                    const double gain=double(status.steps-liveCatchUp.steps)/seconds-50.0;
                    liveCatchUp.gain=liveCatchUp.gain>0.0 ? 0.6*liveCatchUp.gain+0.4*gain : gain;
                }
                liveCatchUp.at=now;
                liveCatchUp.steps=status.steps;
                const std::string behind=mscharged::replay::MatchLength(status.behind);
                liveCatchUp.text=liveCatchUp.gain>1.0
                    ? texts::T("menus.messages.watch_turbo_eta",{{"behind",behind},
                          {"seconds",std::to_string(int(double(status.behind)/liveCatchUp.gain+0.5))}})
                    : texts::T("menus.messages.watch_turbo",{{"behind",behind}});
            }
            // Behind the catch-up screen the match draws nothing: the screen
            // says how far it got (ten times a second).
            if(hostOverlay && status.catch_up && (!catchUpShown || now-catchUpAt>=std::chrono::milliseconds(100))) {
                catchUpAt=now;
                mscharged::runtime::HostOverlay::CatchUp screen;
                screen.title=texts::T("menus.messages.watch_catch_up_title");
                ChargedPresenceSnapshot game{};
                if(presenceSnapshot && presenceSnapshot(&game,sizeof game) && game.in_match && game.teams[0]>=0
                   && game.teams[1]>=0)
                    screen.score=texts::T("menus.messages.watch_catch_up_score",
                        {{"home",mscharged::platform::CaptainName(game.teams[0])},
                         {"home_goals",std::to_string(game.scores[0])},{"away_goals",std::to_string(game.scores[1])},
                         {"away",mscharged::platform::CaptainName(game.teams[1])}});
                const std::string played=mscharged::replay::MatchLength(status.steps);
                const std::string live=mscharged::replay::MatchLength(status.steps+status.behind);
                screen.progress=liveCatchUp.gain>1.0
                    ? texts::T("menus.messages.watch_catch_up_eta",{{"played",played},{"live",live},
                          {"seconds",std::to_string(int(double(status.behind)/liveCatchUp.gain+0.5))}})
                    : texts::T("menus.messages.watch_catch_up_progress",{{"played",played},{"live",live}});
                const double all=double(status.steps)+double(status.behind);
                screen.percent=all>0.0 ? int(100.0*double(status.steps)/all) : 0;
                hostOverlay->SetCatchUp(std::move(screen));
                catchUpShown=true;
                catchUpHeld=false;
            } else if(hostOverlay && catchUpShown && !status.catch_up) {
                if(!catchUpHeld) catchUpHeld=true;
                else {
                    hostOverlay->SetCatchUp(std::nullopt);
                    catchUpShown=catchUpHeld=false;
                }
            }
            if(status.speed!=replaySpeedShown || (status.steps && !replayStepsSeen) || catchingUp!=liveCatchingUp
               || liveCatchUp.text!=liveBehindShown) {
                replayStepsSeen=status.steps!=0;
                replaySpeedShown=status.speed;
                liveCatchingUp=catchingUp;
                liveBehindShown=liveCatchUp.text;
                // No keycaps: the speed keys are not shown (ReplaySpeedKeys).
                replayHint=mscharged::runtime::HostOverlay::Hint{{},status.speed<0
                    ? std::string(texts::T("menus.messages.replay_paused"))
                    : turbo ? liveCatchUp.text
                    : catchingUp ? std::string(texts::T("menus.messages.watch_catching_up"))
                    : status.live && !watchedRecorded && status.speed==0 ? std::string(texts::T("menus.messages.watch_live"))
                    : status.speed==0 ? std::string(texts::T("menus.messages.replay_normal"))
                    : texts::T("menus.messages.replay_fast",{{"factor",status.speed==1?"2":"4"}})};
                replayHintUntil=now+std::chrono::seconds(5);
                if(hostOverlay)hostOverlay->SetHint(replayHint);
            } else if(replayHint && replayHintUntil && now>=*replayHintUntil && status.speed>=0 && !turbo) {
                // Paused, the hint stays; catching up too, as it counts down.
                replayHint.reset();
                if(hostOverlay)hostOverlay->SetHint(std::nullopt);
            }
            if(status.differences && !replayDiffersShown) {
                replayDiffersShown=true;
                if(hostOverlay)hostOverlay->ShowMessage(texts::T("menus.messages.replay_differs"),now);
            }
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            if(liveWatch) {
                // How far the picture is behind the stream that arrived, now and then.
                if(status.started && !status.finished && now-liveLoggedAt>=std::chrono::seconds(30)) {
                    liveLoggedAt=now;
                    char line[120];
                    if(watchedRecorded)
                        std::snprintf(line,sizeof line,"Watching: step %u of the recorded game",status.steps);
                    else
                        std::snprintf(line,sizeof line,"Watching: step %u, the picture %.2f s behind the stream, at %.2fx",
                                      status.steps,status.behind/50.0,double(status.rate));
                    mscharged::platform::SessionLogLine(line);
                    std::fprintf(stderr,"%s\n",line);
                }
                // The stream broke off: what came plays, then the game closes
                // (or, in a set's window, its results stay).
                if(liveWatch->Failed() && !liveBrokeShown) {
                    liveBrokeShown=true;
                    if(hostOverlay)hostOverlay->ShowMessage(texts::T("menus.messages.watch_broke_off"),now);
                }
                // The connection broke: the reader connects again by itself
                // (the game waits for the stream meanwhile), and says so.
                if(liveWatch->Failed())
                    liveReconnecting=false;
                else if(liveWatch->Reconnecting()!=liveReconnecting) {
                    liveReconnecting=!liveReconnecting;
                    liveReconnectingShown=now;
                    if(hostOverlay)
                        hostOverlay->ShowMessage(texts::T(liveReconnecting ? "menus.messages.watch_reconnecting"
                                                                           : "menus.messages.watch_reconnected"),now);
                } else if(liveReconnecting && hostOverlay
                          && now-liveReconnectingShown>=std::chrono::seconds(2)) {
                    liveReconnectingShown=now;
                    hostOverlay->ShowMessage(texts::T("menus.messages.watch_reconnecting"),now);
                }
                // A set's games one after the other in this window: a game
                // that ended shows its results (after a moment, for its last
                // goal), the next one starts behind them once it came, and
                // they go as its match loads. After the last they stay until
                // the window closes.
                if(nextLiveReplay && liveFeed && awaitingFirstGame) {
                    // A match or set before its first game: the waiting screen over the
                    // title, until the game's start comes; the title starts it.
                    if(!between.shown) {
                        between=decltype(between){};
                        between.shown=true;
                        between.since=now;
                    }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                    // (The match before it in this window is left first; one
                    // that loads, once it has.)
                    if(leavingReplay) {
                        if(leaveReplay()) {
                            leavingReplay=false;
                            if(!streams) streams=awaitReplay(kMostLiveStream)!=0;
                            if(!streams) return closeFor(switchedTo,"the game cannot go on with it");
                        }
                        updateResults();
                        return;
                    }
#endif
                    int game=0;
                    bool turned=false,recorded=false;
                    std::vector<std::uint8_t> start;
                    std::string error;
                    if(!between.failed
                       && liveWatch->WaitForGame(std::chrono::milliseconds(0),game,start,error,&turned,&recorded)) {
                        auto setup=std::make_unique<mscharged::replay::Setup>();
                        if(liveRecorded) liveRecorded(!recorded ? 0 : switchedToFile ? 2 : 1);
                        if(mscharged::replay::ReadSetup(start.data(),start.size(),*setup,error)
                           && watchable(*setup,switchedToFile || watchTicket.release==std::string(release->game_id,4),error)
                           && nextLiveReplay(start.data(),unsigned(start.size()))) {
                            liveWatch->Feed(liveFeed,liveSkip);
                            watchedRecorded=recorded;
                            watchedSetup=std::move(setup);
                            playersGame=game;
                            playersTurned=turned;
                            awaitingFirstGame=false;
                            between.handed=true;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                            switchedTo.clear();
#endif
                            resetWatchedGame();
                            mscharged::platform::SessionLogLine("Watching: game "+std::to_string(game)
                                                                +" begins in this window");
                        } else {
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                            // The launcher finds the image it needs.
                            if(!switchedTo.empty()) return closeFor(switchedTo,error.c_str());
#endif
                            between.failed=true;
                            mscharged::platform::SessionLogLine("Watching: game "+std::to_string(game)
                                +" cannot be played: "+(error.empty() ? "the game module refused it" : error));
                        }
                    }
                    updateResults();
                    return;
                }
                if(nextLiveReplay && liveFeed) {
                    const bool ended=status.finished
                        || (liveBrokeShown && !watchedRecorded && status.started && status.behind==0);
                    // The module is not done with the game before it
                    // (its stream broke off in a way it cannot end).
                    if(between.again && !between.handed && !status.finished
                       && now-between.againAt>=std::chrono::seconds(30)) {
                        between.again=false;
                        between.failed=true;
                        mscharged::platform::SessionLogLine("Watching: the last game did not end; nothing plays again");
                    }
                    // The game's end in the game itself: its results wait for
                    // the winners' animation (status.winners), not for the
                    // players' screens after it.
                    if(!ended && !between.handed && status.started && status.steps
                       && between.over==std::chrono::steady_clock::time_point{}) {
                        ChargedPresenceSnapshot game{};
                        if(presenceSnapshot && presenceSnapshot(&game,sizeof game) && game.in_match
                           && game.game_state==3 /* GS_END_GAME */)
                            between.over=now;
                    }
                    if(!ended && !between.handed && between.over!=std::chrono::steady_clock::time_point{}) {
                        if(!between.noted) {
                            between.noted=true;
                            noteFinishedGame(status);
                        }
                        if(!between.shown && !status.winners && now-between.over>=std::chrono::seconds(3)) {
                            between.shown=true;
                            between.since=now;
                        }
                        if(between.shown) updateResults();
                        return;
                    }
                    if(ended) {
                        if(!replayEnded) {
                            replayEnded=now;
                            logReplayEnd(status);
                            // (Results still up from the game before: theirs go.)
                            if(between.handed) between=decltype(between){};
                            // All of the game's stats now (those so far came at its end).
                            // One left before its kickoff has none: the waiting screen.
                            if(status.steps) noteFinishedGame(status);
                            else between.game=0;
                            between.noted=true;
                        }
                        if(!between.shown && !status.winners && now-*replayEnded>=std::chrono::seconds(3)) {
                            between.shown=true;
                            between.since=now;
                        }
                        // The next game, once the results have shown a while;
                        // watched again, at once.
                        if(between.shown && !between.handed && !between.failed
                           && (between.again ? status.finished : now-between.since>=std::chrono::seconds(8))) {
                            int game=0;
                            bool turned=false,recorded=false;
                            std::vector<std::uint8_t> start;
                            if(liveWatch->TakeNextGame(game,start,&turned,&recorded)) {
                                auto setup=std::make_unique<mscharged::replay::Setup>();
                                std::string error;
                                if(liveRecorded) liveRecorded(!recorded ? 0 : switchedToFile ? 2 : 1);
                                if(mscharged::replay::ReadSetup(start.data(),start.size(),*setup,error)
                                   && watchable(*setup,switchedToFile || watchTicket.release==std::string(release->game_id,4),error)
                                   && nextLiveReplay(start.data(),unsigned(start.size()))) {
                                    liveWatch->Feed(liveFeed,liveSkip);
                                    watchedRecorded=recorded;
                                    watchedSetup=std::move(setup);
                                    playersGame=game;
                                    playersTurned=turned;
                                    between.handed=true;
                                    resetWatchedGame();
                                    mscharged::platform::SessionLogLine("Watching: game "+std::to_string(game)
                                                                        +" follows in this window");
                                } else {
                                    between.failed=true;
                                    mscharged::platform::SessionLogLine("Watching: game "+std::to_string(game)
                                        +" cannot be played: "+(error.empty() ? "the game module refused it" : error));
                                }
                            }
                        }
                        if(between.shown) updateResults();
                        return;
                    }
                    if(between.handed) {
                        // The next game's match loads behind the results: they
                        // go a moment after its loading began (from the title,
                        // once the game has left it).
                        ChargedPresenceSnapshot game{};
                        // TASK_FRONTEND, TASK_GAME_TO_FE (Game/Task/GameTaskState.h)
                        const bool atTitle=presenceSnapshot && presenceSnapshot(&game,sizeof game)
                            && (game.task_state & (0x4u | 0x400000u));
                        if(status.started && !atTitle && between.loading==std::chrono::steady_clock::time_point{})
                            between.loading=now;
                        if(between.loading!=std::chrono::steady_clock::time_point{}
                           && now-between.loading>=std::chrono::milliseconds(1500)) {
                            if(hostOverlay) hostOverlay->SetResults(std::nullopt);
                            between=decltype(between){};
                        } else
                            updateResults();
                    }
                } else if(status.finished && !liveWatch->NextGame() && !liveWatch->Over() && !liveWatch->Failed()) {
                    // The game ended: the match's next one, or its end, comes.
                    if(!liveWaitingShown) {
                        liveWaitingShown=true;
                        if(hostOverlay)hostOverlay->ShowMessage(texts::T("menus.messages.watch_waiting"),now);
                    }
                    return;
                }
                if(liveBrokeShown && !status.finished && status.behind==0 && !replayEnded && !(nextLiveReplay && liveFeed))
                    replayEnded=now;
            }
#endif
            // (The winners' animation plays on after the replay's last step.)
            if(status.finished && !status.winners && !replayEnded) {
                replayEnded=now;
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
                // The match's next game: this program starts again with the
                // ticket and watches it from its start.
                if(liveWatch && liveWatch->NextGame()) {
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                    sWatchWindowAgain=sWatchWindow && mscharged::platform::WatchOpenerRuns();
#endif
                    if(!sWatchWindowAgain) sWatchFollows=launch.replay_path;
                    if(hostOverlay)hostOverlay->ShowMessage(texts::T("menus.messages.watch_next_game"),now);
                } else if(liveWatch && hostOverlay)
                    hostOverlay->ShowMessage(texts::T("menus.messages.watch_over"),now);
                // A kept game of a finished match (the dashboard's Replay):
                // the match's next kept one, with its ticket, the same way.
                if(!liveWatch && !launch.replay_next_link.empty()) {
                    std::string error;
                    const auto next=mscharged::WriteWatchLinkTicket(launch.replay_next_link,
                                                                     std::filesystem::temp_directory_path(),error);
                    if(!next.empty()) {
                        sWatchFollows=next;
                        if(hostOverlay)hostOverlay->ShowMessage(texts::T("menus.messages.watch_next_game"),now);
                    } else
                        mscharged::platform::SessionLogLine("Replay: the match's next game cannot be opened: "+error);
                }
#endif
                logReplayEnd(status);
                if(hostOverlay)hostOverlay->ShowMessage(texts::T("menus.messages.replay_finished"),now);
            }
            // Not under the viewer's hands: a moment after WATCH OPTIONS closes.
            if(sWatchOptionsOpen.load()) replayOptionsAt=now;
            if(replayEnded && !replayQuit && now-std::max(*replayEnded,replayOptionsAt)>=std::chrono::seconds(3)) {
#if defined(MSCHARGED_WATCHES_INSIDE)
                if(watchingHere) return exitWatch();
#endif
                replayQuit=true;
                sBackToGame=true;
                SDL_Event quit{};
                quit.type=SDL_EVENT_QUIT;
                SDL_PushEvent(&quit);
            }
        };
        wgpu::Texture retainedEFB;
        Check(!resizeCheck || nativeSend, "Resize qualification requires source-native send");
        while(!exit && (interactive || !snapshot)) {
            for(const auto* event=aurora_update();event->type!=AURORA_NONE;++event) {
                if(event->type!=AURORA_EXIT)continue;
                // Closing: the game's own shutdown may end the process.
                if(windowMemory) windowMemory->Flush();
#if defined(MSCHARGED_HAS_ORIGINAL_FRONTEND_RESET)
                if(terminalVerifier) {
                    // The native input watch has retained the genuine power
                    // event. Keep source tasks/owners alive for ResetTask.
                    continue;
                }
#endif
                exit=true;
            }
            if(exit)break;
            // The fullscreen hotkey (Alt+Return unless set otherwise): fullscreen or a window, for this run (issue #77).
            switch(mscharged::platform::ServiceFullscreenHotkey()) {
            case mscharged::platform::FullscreenSwitch::Fullscreen:
                mscharged::platform::SessionLogLine("Display: fullscreen (fullscreen hotkey)");
                mscharged::runtime::PlaceFullscreenWindow(host.window);
                mscharged::runtime::LockWindowShape(host.window,false,aspectWidth,aspectHeight); break;
            case mscharged::platform::FullscreenSwitch::Windowed:
                mscharged::platform::SessionLogLine("Display: windowed (fullscreen hotkey)");
                mscharged::runtime::LockWindowShape(host.window,!stretch && !widerOn,aspectWidth,aspectHeight); break;
            case mscharged::platform::FullscreenSwitch::Failed:
                mscharged::platform::SessionLogLine(std::string("Display: the fullscreen hotkey could not switch: ")
                    +SDL_GetError()); break;
            case mscharged::platform::FullscreenSwitch::None: break;
            }
            // The display hotkeys (issue #91), for this run.
            if(nativeSend) {
                const auto presses=mscharged::platform::TakeDisplayHotkeyPresses();
                const auto clock=std::chrono::steady_clock::now();
                if(presses.stretch_toggles%2) {
                    // With the wider view set up, F switches it; else stretching.
                    if(widerView) widerOn=!widerOn;
                    else stretch=!stretch;
                    const bool windowed=!(SDL_GetWindowFlags(host.window)&SDL_WINDOW_FULLSCREEN);
                    mscharged::runtime::LockWindowShape(host.window,windowed && !stretch && !widerOn,
                        aspectWidth,aspectHeight);
                    const std::string shape=widescreen?"16:9":"4:3";
                    const std::string text=widerOn?"Wider view: more of the stadium in matches"
                        :stretch?"Picture stretched to fill the window":"Picture keeps its "+shape+" shape";
                    mscharged::platform::SessionLogLine("Display: "+text+" (stretch hotkey)");
                    // The same in the player's language.
                    if(hostOverlay)
                        hostOverlay->ShowMessage(widerOn ? std::string(texts::T("menus.messages.wider_view"))
                            : stretch ? std::string(texts::T("menus.messages.stretched"))
                            : texts::T("menus.messages.keeps_shape",{{"shape",shape}}),clock);
                }
                // The picture fills the window stretched, or with the wider view
                // while the match's stadium is drawn (and a few frames after, so
                // one frame without it does not switch the picture).
                if(takeMatchView && takeMatchView()) matchViewFrame=frames+1;
                const bool wantFill=stretch || (widerOn && matchViewFrame && frames<matchViewFrame+3);
                if(wantFill!=fill) {
                    fill=wantFill;
                    aurora_set_video_output_stretch(fill);
                }
                if(presses.resolution_steps) {
                    // Steps by the heights each 3D resolution draws at on this window's picture.
                    const auto size=aurora_get_window_size();
                    const auto picture=mscharged::PictureSize(int(size.native_fb_width),int(size.native_fb_height),
                        int(aspectWidth),int(aspectHeight),fill);
                    const std::string next(mscharged::StepRenderResolution(renderResolution,presses.resolution_steps,
                        picture.height));
                    // For the log, and in the player's language.
                    std::string text, message;
                    const std::string label(mscharged::RenderResolutionLabel(next)),name=ResolutionName(next);
                    if(next==renderResolution) {
                        text="3D resolution: "+label+(presses.resolution_steps>0?" (the highest)":" (the lowest)");
                        message=presses.resolution_steps>0
                            ? texts::T("menus.messages.resolution_highest",{{"resolution",name}})
                            : texts::T("menus.messages.resolution_lowest",{{"resolution",name}});
                    } else {
                        renderResolution=next;
                        VISetFrameBufferScale(mscharged::RenderScale(renderResolution));
                        const std::string width=std::to_string(mscharged::RenderWidth(renderResolution,
                            picture.width));
                        const std::string height=std::to_string(mscharged::RenderHeight(renderResolution,
                            picture.height));
                        text="3D resolution: "+label+" ("+width+" \xC3\x97 "+height+")";
                        message=texts::T("menus.messages.resolution_size",
                            {{"resolution",name},{"width",width},{"height",height}});
                    }
                    mscharged::platform::SessionLogLine("Display: "+text+" (3D resolution hotkeys)");
                    if(hostOverlay) hostOverlay->ShowMessage(message,clock);
                }
                // Wider view: the window's picture shape against 16:9, while it fills the window.
                if(setViewShape) {
                    const auto size=aurora_get_window_size();
                    float shape=1.0f;
                    if(fill && size.native_fb_width && size.native_fb_height)
                        shape=float(size.native_fb_width)*9.0f/(float(size.native_fb_height)*16.0f);
                    if(std::abs(shape-1.0f)<0.002f) shape=1.0f;
                    if(shape!=viewShape) {
                        viewShape=shape;
                        setViewShape(shape);
                        mscharged::platform::SetPresentedPointerShape(shape);
                    }
                }
            }
            mscharged::diagnostic::ServiceMovieHardware();
            if(requestSH) {
                const auto status=requestSH();
                if(status!=lastRequest) {
                    mscharged::platform::Trace("Original Options selection status%u (7 waits for the original audio context owner).\n",status);
                    std::fflush(stdout);lastRequest=status;
                }
            }
            const auto now=std::chrono::steady_clock::now();
            if(framePacing) framePacing->Update(now);
            serviceChallengeCard(now);
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            serviceWatchWindow(now);
#if defined(MSCHARGED_WATCHES_INSIDE)
            serviceWatchInside(now);
#endif
            if(spectating && !watchingHere) {
                // (Also while the match before leaves: the last one counts.)
                openHere.Accept(!replayQuit);
                auto file=openHere.Take();
                if(!file) file=takeDropped();
                if(file) watchAnother(*file);
            }
#endif
            serviceLive(now);
            // (Its HOME and pause wait while the watched match's window has
            // the controllers.)
            if(menuInput && !liveHolds && ownMenus()) menuInput->Service(now);
            serviceWatchMenus(now);
#if defined(MSCHARGED_WATCHES_INSIDE)
            serviceInsideControls(now);
#endif
#else
            if(menuInput) menuInput->Service(now);
#endif
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            if(hostMenus && ownMenus()) {
                ChargedMenuSnapshot menu{};
                const bool known=menuSnapshot(&menu,sizeof menu);
                // The game went to one of its closed online scenes (issue #219,
                // tweak patch 0123; the module logged which and showed Recharged's
                // ONLINE): a development build stops there, so no way left to
                // them goes unnoticed.
                static unsigned legacyRefused=0;
                if(known && menu.legacy_refused!=legacyRefused) {
                    legacyRefused=menu.legacy_refused;
                    if(std::string_view(mscharged::build::channel)=="dev") {
                        mscharged::platform::SessionLogLine("Online: stopping, a development build ends where the game "
                                                            "opens a closed online scene (see the line before)");
                        mscharged::platform::FlushSessionLog();
                        mscharged::platform::TerminateProcessNow(3);
                    }
                }
                if(known && menuSamples.match) {
                    menu.network_match=CHARGED_NETWORK_ONLINE;
                    menu.match=1;
                }
                hostMenus->Service(known ? &menu : nullptr,now);
                if(livePage) livePage->Show(hostMenus->HasPage(mscharged::ui::PageId::Live),onMainMenu);
                if(replayPage)
                    replayPage->Show(hostMenus->HasPage(mscharged::ui::PageId::Replays),
                                     hostMenus->TopPageKey(mscharged::ui::PageId::Replay));
                // The BLUETOOTH page scans while it shows (Windows).
                mscharged::platform::SetWiimoteHidBluetoothPage(hostMenus->IsShown()
                    && hostMenus->HasPage(mscharged::ui::PageId::Bluetooth));
                // A key of the KEYS pages waits while they show; the key
                // pressed takes its place.
                if(keyWaitAction>=0) {
                    if(!hostMenus->IsShown() || !hostMenus->HasPage(mscharged::ui::PageId::Key)) stopKeyWait();
                    else if(const auto pressed=mscharged::platform::TakeKeyCapture()) keyPressed(pressed->input);
                }
                // A hotkey of the HOTKEYS page waits while it shows; the keys
                // pressed become it.
                if(hotkeyWait>=0) {
                    if(!hostMenus->IsShown() || !hostMenus->HasPage(mscharged::ui::PageId::Hotkeys)) stopHotkeyWait();
                    else if(const auto pressed=mscharged::platform::TakeKeyCapture()) hotkeyPressed(*pressed);
                }
                // Their LAST CHANGE goes with them, as a GAMEPAD page's note.
                if(!keysResult.empty()
                   && (!hostMenus->IsShown() || !hostMenus->HasPage(mscharged::ui::PageId::Keys)))
                    keysResult.clear();
                if(!hotkeysResult.empty()
                   && (!hostMenus->IsShown() || !hostMenus->HasPage(mscharged::ui::PageId::Hotkeys)))
                    hotkeysResult.clear();
                // CONTROLS' help: the GameCube adapters looked at while
                // SETTINGS shows, its note forgotten once it closes.
                const bool settingsShown=hostMenus->IsShown() && hostMenus->HasPage(mscharged::ui::PageId::Settings);
                pollAdapters(settingsShown,now);
                if(!settingsShown) devicesResult.clear();
                if(!padsResult.empty()
                   && (!hostMenus->IsShown() || !hostMenus->HasPage(mscharged::ui::PageId::Gamepad)))
                    padsResult.clear();
                // An input of the BUTTONS pages waits for a press on its
                // gamepad while its page shows, ten seconds at most; a pad
                // that goes away ends the wait.
                if(padWait>=0) {
                    namespace mp=mscharged::platform;
                    if(!hostMenus->IsShown() || !hostMenus->HasPage(mscharged::ui::PageId::PadAction)) stopPadWait();
                    else if(const auto pressed=mp::TakeDesktopGamepadCapture()) padPressed(*pressed);
                    else if(mp::DesktopGamepadCaptureSlot()!=padWait) {
                        padsResult=texts::T("menus.pad_buttons.not_connected",
                            {{"gamepad",texts::GamepadName(std::size_t(padWait))}});
                        stopPadWait();
                    } else if(now-padWaitSince>std::chrono::seconds(10)) {
                        padsResult=texts::T("menus.pad_buttons.timed_out",
                            {{"action",texts::PadActionName(std::size_t(padWaitAction))}});
                        stopPadWait();
                    }
                }
                {
                    // The sticks of the gamepad on the GAMEPAD or STICK
                    // CALIBRATION page only move its picture there.
                    int tested=-1;
                    if(hostMenus->IsShown())
                        for(const auto page:{mscharged::ui::PageId::Gamepad,mscharged::ui::PageId::PadCalibration})
                            if(const auto key=hostMenus->TopPageKey(page);
                               key && key->size()==1 && (*key)[0]>='0'
                               && std::size_t((*key)[0]-'0')<mscharged::kGamepadSlots)
                                tested=(*key)[0]-'0';
                    // The STICK CALIBRATION page measures while it shows.
                    const auto path=tested>=0 ? mscharged::platform::TakeDesktopStickPath()
                                              : std::vector<std::array<mscharged::platform::StickTilt,2>>{};
                    if(calibrating>=0) {
                        if(tested!=calibrating || !hostMenus->TopPageKey(mscharged::ui::PageId::PadCalibration))
                            stopCalibrating();
                        else if(mscharged::platform::DesktopGamepads()[std::size_t(calibrating)].calibration.id
                                    !=calibratingController)
                            stopCalibrating(); // it left
                        else if(calibratingStep==1) {
                            bool measured=false;
                            for(const auto& sticks:path) measured=measured || centerMeasure->Add(sticks,now);
                            if(measured) centersMeasured();
                        } else
                            for(const auto& sticks:path)
                                for(std::size_t n=0;n<rangeTraces.size();++n) rangeTraces[n].Add(sticks[n]);
                    }
                    if(!calibrationResult.empty()
                       && (!hostMenus->IsShown() || !hostMenus->HasPage(mscharged::ui::PageId::PadCalibration)))
                        calibrationResult.clear();
                    if(tested!=padTested) mscharged::platform::SetDesktopGamepadTest(padTested=tested);
                }
                // The game's LEADERBOARD and online menu: the leaderboards
                // fetched while one shows; mariostrikers.gg's ladder sent to
                // the LEADERBOARD as it changes (none: the game's own
                // boards), the player's standing and the season's end to the
                // online menu.
                if((menuLadder || menuHub) && panelFeed) {
                    const bool board=known && menu.leaderboard && menuLadder;
                    const bool hub=known && menu.online_hub && menuHub;
                    const bool shown=board || hub;
                    if(shown!=gameLadder.shown) {
                        gameLadder.shown=shown;
                        panelFeed->WantLeaderboard(shown);
                    }
                    if(shown && now>=gameLadder.next) {
                        gameLadder.next=now+std::chrono::milliseconds(500);
                        const auto snapshot=panelFeed->Latest();
                        const auto* ladder=snapshot.leaderboard && snapshot.leaderboard->mariostrikers
                            ? &*snapshot.leaderboard->mariostrikers : nullptr;
                        if(board) {
                            std::optional<std::vector<ChargedLadderRow>> rows;
                            int you=-1;
                            if(ladder) {
                                rows.emplace();
                                for(const auto& row:ladder->rows) {
                                    ChargedLadderRow out{};
                                    out.place=row.position;
                                    std::snprintf(out.name,sizeof out.name,"%s",row.name.c_str());
                                    out.rating=row.elo;
                                    out.wins=row.wins;
                                    out.losses=row.losses;
                                    if(row.you) you=int(rows->size());
                                    rows->push_back(out);
                                }
                            }
                            // (Before the first answer, the game's rows stay.)
                            const bool answered=snapshot.leaderboard || snapshot.leaderboard_missing;
                            const auto same=[](const auto& a,const auto& b) {
                                return a.size()==b.size()
                                    && (a.empty() || std::memcmp(a.data(),b.data(),a.size()*sizeof a[0])==0);
                            };
                            const bool changed=!gameLadder.given || rows.has_value()!=gameLadder.sent.has_value()
                                || (rows && (!same(*gameLadder.sent,*rows) || you!=gameLadder.you));
                            if(answered && changed
                               && menuLadder(rows ? rows->data() : nullptr,rows ? int(rows->size()) : -1,you,
                                             sizeof(ChargedLadderRow))) {
                                gameLadder.given=true;
                                gameLadder.sent=std::move(rows);
                                gameLadder.you=you;
                            }
                        }
                        if(hub) {
                            // The player's rank and rating as the site has
                            // them; on a server with the site, a player
                            // without them (no profile there yet, no
                            // Discord) says so rather than show the game's
                            // points (without the site: the game's own
                            // lines). The season's end from its ladder (none
                            // between two seasons).
                            ChargedHubStanding standing{};
                            const auto& mine=snapshot.me.mariostrikers;
                            const auto line=[](char* out,std::size_t size,const std::string& text) {
                                std::snprintf(out,size,"%s",text.c_str());
                            };
                            namespace tx=mscharged::texts;
                            if(!mine.rank.empty() && mine.elo) {
                                line(standing.rank,sizeof standing.rank,tx::T("menus.online_hub.rank",{{"rank",mine.RankShown()}}));
                                line(standing.rating,sizeof standing.rating,
                                     tx::T("menus.online_hub.elo",{{"elo",std::to_string(*mine.elo)}}));
                            } else if(ladder) {
                                line(standing.rank,sizeof standing.rank,
                                     snapshot.me.account=="discord" ? tx::T("menus.online_hub.rank_none")
                                                                    : tx::T("menus.online_hub.rank_needs_discord"));
                                line(standing.rating,sizeof standing.rating,tx::T("menus.online_hub.elo_none"));
                            }
                            if(ladder && !ladder->season.empty())
                                standing.season_end=mscharged::launcher::ParseRfc3339(ladder->ends_at).value_or(0);
                            // RANKED outside a set meets only Discord players
                            // there (a test player counts): its button says so
                            // (tweak patch 0103), as Recharged's RANKED MATCH.
                            if(snapshot.ranked_needs_discord && snapshot.me.account!="discord"
                               && snapshot.me.account!="test")
                                line(standing.ranked_blocked,sizeof standing.ranked_blocked,
                                     tx::T("menus.online_hub.ranked_needs_discord"));
                            // Nor without the player's mariostrikers.gg
                            // profile, nor while the server's ticket hasn't come.
                            else if(competitive && competitive->RankedNeedsSiteProfile())
                                line(standing.ranked_blocked,sizeof standing.ranked_blocked,
                                     tx::T("menus.online_hub.ranked_needs_mariostrikers"));
                            else if(competitive && competitive->RankedTicketMissing())
                                line(standing.ranked_blocked,sizeof standing.ranked_blocked,
                                     tx::T("menus.online_hub.ranked_no_ticket"));
                            const bool same=gameLadder.hub
                                && std::memcmp(&*gameLadder.hub,&standing,sizeof standing)==0;
                            if(!same && menuHub(&standing,sizeof standing)) gameLadder.hub=standing;
                        }
                    }
                } else if(menuHub && !competitive && known && menu.online_hub) {
                    // Without competitive play (the launcher signed out as
                    // the game started) no RANKED draft can go: the online
                    // menu's RANKED MATCH says so in its popup (tweak patch
                    // 0103), as Play RANKED is grey.
                    ChargedHubStanding standing{};
                    std::snprintf(standing.ranked_blocked,sizeof standing.ranked_blocked,"%s",
                                  mscharged::texts::T("menus.online_hub.ranked_signed_out"));
                    const bool same=gameLadder.hub
                        && std::memcmp(&*gameLadder.hub,&standing,sizeof standing)==0;
                    if(!same && menuHub(&standing,sizeof standing)) gameLadder.hub=standing;
                }
                if(forfeitWaits && (competitive->ForfeitAnswered() || now-forfeitAsked>std::chrono::seconds(2))) {
                    forfeitWaits=false;
                    hostMenus->LeaveMatch();
                }
            }
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
            // An online match the opponent forfeited (no set's: its prompt says so).
            if(onlineReports && hostOverlay)
                if(const auto by=onlineReports->TakeOpponentForfeit())
                    hostOverlay->ShowMessage(mscharged::texts::T("menus.messages.opponent_forfeited",
                        {{"name",by->empty() ? std::string(mscharged::texts::T("menus.messages.your_opponent")) : *by}}),now);
#endif
            // The party (2v2): P2's hold of + or - on the party bar, what the
            // server answered about P2, and P2 the server still has after this
            // game lost them (a restart, a refusal): out there too.
            if(hostMenus) {
                if(const auto taken=hostMenus->TakePartyGuest()) setPartyGuest(*taken,now);
                hostMenus->SetPartyGuest(partyGuestPad);
            }
            if(panelFeed) {
                if(const auto answer=panelFeed->TakeGuestAnswer(); answer && !*answer && partyGuestPad>=0)
                    setPartyGuest(-1,now,false);
                if(partyNow && partyNow->guest && partyGuestPad<0 && now-partyGuestSentAt>std::chrono::seconds(5)) {
                    panelFeed->SetPartyGuest(false);
                    partyGuestSentAt=now;
                }
            }
            // A party invite to answer (when no challenge asks): the newest not
            // answered here yet.
            std::optional<mscharged::platform::PartyInvite> partyInvite;
            if(partyNow)
                for(const auto& invite:partyNow->invites)
                    if(std::find(partyInvitesAnswered.begin(),partyInvitesAnswered.end(),invite.player.id)
                       ==partyInvitesAnswered.end()) {
                        partyInvite=invite;
                        break;
                    }
            // TAKE IT of someone in the game's own RANKED search: out of
            // an offline match first (as its pause menu's QUIT, which needs
            // the menus), then the game's way to RANKED, where the two
            // meet; nothing to wait for, they are searching.
            if(searchGo) {
                if(inMatch()) {
                    if(hostMenus && now>=searchQuitNext && hostMenus->QuitMatch()) searchQuitNext=now+std::chrono::seconds(3);
                } else {
                    searchGo=false;
                    if(rankedStage!=CHARGED_SET_NONE || inRanked.On() || queueWalk.On())
                        mscharged::platform::SessionLogLine("Ranked: on the way to RANKED (or there) already");
                    else if(startRanked && startRanked(ownMii ? launch.competitive_mii.data() : nullptr,
                                                       ownMii ? unsigned(launch.competitive_mii.size()) : 0u)) {
                        mscharged::platform::SessionLogLine(std::string("Ranked: the game goes to RANKED, where someone searches")
                            +(ownMii ? " (the player's own Mii)" : " (the Mii online last in the game)"));
                        rankedStage=CHARGED_SET_BOOT;
                        rankedSince=now;
                        if(onlineLanding) onlineLanding(true);
                        // Off to another match: what the player waits for is called off.
                        if(competitive) competitive->CallOffRequest();
                        if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.messages.off_to_ranked"),now);
                    } else {
                        mscharged::platform::SessionLogLine("Ranked: the way to RANKED did not start");
                        if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.notices.ranked_cannot_start"),now);
                    }
                }
            }
            // A challenge or the last set again: the menus' prompt page, over
            // whatever shows; B or BACK is its second answer.
            if(hostMenus) {
                // The RANKED queue's offer both accepted: out of an offline
                // match first (as its pause menu's QUIT, once the card paused
                // it), then the walk to RANKED from the menus. A match its
                // card paused goes on once the card is gone.
                // (A way of an earlier offer ends first, below.)
                const auto queueNotArrived=[&](const char* line) {
                    mscharged::platform::SessionLogLine(line);
                    if(competitive) competitive->LeaveQueue();
                    if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.messages.queue_not_arrived"),now);
                };
                if(queueGo) {
                    if(inMatch()) {
                        if(now>=queueQuitNext && hostMenus->QuitMatch()) queueQuitNext=now+std::chrono::seconds(3);
                    } else if(!queueWalk.On()) {
                        queueGo=false;
                        // (On its way there already: that way it is.)
                        bool walks=rankedStage!=CHARGED_SET_NONE;
                        if(!walks && startRanked) {
                            walks=startRanked(ownMii ? launch.competitive_mii.data() : nullptr,
                                              ownMii ? unsigned(launch.competitive_mii.size()) : 0u);
                            if(walks) {
                                rankedStage=CHARGED_SET_BOOT;
                                rankedSince=now;
                            }
                        }
                        if(walks) {
                            mscharged::platform::SessionLogLine("Ranked queue: the game goes to RANKED for the offer");
                            queueWalk.Start();
                            queueFailure=0;
                            queueOpponent=0;
                            if(configureQueueMatch) configureQueueMatch(true,0,!queueTook);
                            if(onlineLanding) onlineLanding(true);
                            if(hostOverlay) hostOverlay->ShowMessage(texts::T("menus.messages.off_to_ranked"),now);
                        } else queueNotArrived("Ranked queue: the way to RANKED did not start; out of the queue");
                    }
                }
                // Until its match kicks off: when it falls through on the way
                // (the opponent gone, a REJECT, no connection, the player's
                // own BACK), the server hears it and the player is asked
                // whether they stay in the queue; the game doesn't wait on
                // the search, it goes back to the main menu.
                if(queueWalk.On()) {
                    using QueueState=mscharged::platform::CompetitiveHost::QueueStatus::State;
                    using Do=mscharged::runtime::QueueWalk::Do;
                    const auto queue=competitive ? competitive->CurrentQueue() : std::nullopt;
                    mscharged::runtime::QueueWalk::Seen seen;
                    seen.going=queue && queue->state==QueueState::Going && !queueGo;
                    seen.walking=rankedStage!=CHARGED_SET_NONE;
                    seen.can_stop=rankedStage==CHARGED_SET_BOOT && stopRanked;
                    seen.flow=rankedFlow;
                    seen.connected=netplaySession;
                    seen.in_match=inMatch();
                    seen.failure=std::exchange(queueFailure,0);
                    // The opponent's profile, once both are on their way:
                    // somebody else on the search isn't them.
                    if(seen.going && queue->opponent!=queueOpponent) {
                        queueOpponent=queue->opponent;
                        if(configureQueueMatch) configureQueueMatch(true,queueOpponent,!queueTook);
                    }
                    switch(queueWalk.Step(seen,now)) {
                    case Do::Failed: {
                        const char* why=queueWalk.Why()==CHARGED_QUEUE_DECLINED ? "declined"
                            : queueWalk.Why()==CHARGED_QUEUE_OPPONENT_DECLINED   ? "opponent_declined"
                            : queueWalk.Why()==CHARGED_QUEUE_UNANSWERED          ? "unanswered"
                            : queueWalk.Why()==CHARGED_QUEUE_OPPONENT_UNANSWERED ? "opponent_unanswered"
                                                                                 : "lost";
                        mscharged::platform::SessionLogLine(std::string("Ranked queue: the match fell through (")+why+")");
                        competitive->QueueFailed(why);
                        break;
                    }
                    case Do::NotArrived:
                        queueNotArrived("Ranked queue: the game did not reach RANKED; out of the queue");
                        break;
                    case Do::StopWalk:
                        stopRanked();
                        rankedStage=CHARGED_SET_NONE;
                        mscharged::platform::SessionLogLine("Ranked queue: the way to RANKED stopped");
                        break;
                    case Do::LeaveSearch: hostMenus->LeaveDraftForQueue(); break;
                    case Do::Over:
                        mscharged::platform::SessionLogLine(seen.in_match ? "Ranked queue: the match begins"
                            : "Ranked queue: the game is back from RANKED");
                        break;
                    case Do::Nothing: break;
                    }
                    // (Who looks elsewhere hears that it begins: the
                    // connection's screen asks who didn't take the match.)
                    if(competitive && queueWalk.Met()) {
                        if(!queueMet) alert();
                        competitive->QueueMet();
                    }
                    queueMet=queueWalk.Met();
                    if(!queueWalk.On() && configureQueueMatch) configureQueueMatch(false,0,false);
                }
                if(queueResume) {
                    queueResume=false;
                    hostMenus->ResumeMatch();
                }
                // Queued (not yet on the way to RANKED): the main menu's cup
                // and Striker Challenges ask first; the one the player starts
                // anyway goes on once the queue is left.
                {
                    using QueueState=mscharged::platform::CompetitiveHost::QueueStatus::State;
                    const auto queue=competitive ? competitive->CurrentQueue() : std::nullopt;
                    const bool queued=queue && queue->state!=QueueState::Going;
                    hostMenus->SetQueueAsks(queued);
                    if(const auto item=hostMenus->TakeStartQuestion()) {
                        if(queued) queueStart=*item;
                        else hostMenus->PressMainItem(*item);
                    }
                    if(queuePress) {
                        hostMenus->PressMainItem(*queuePress);
                        queuePress.reset();
                    }
                    // A match of players on both teams at this PC: the server
                    // offers nothing during it, which the card says once.
                    ChargedPresenceSnapshot game{};
                    const char* kind=presenceSnapshot && presenceSnapshot(&game,sizeof game)
                        ? mscharged::platform::MatchKindOf(game) : nullptr;
                    const bool couch=kind && std::string_view(kind)=="local";
                    if(couch && !queueCouchSeen && queued && !queueStart) {
                        queueStart=4;
                        mscharged::platform::SessionLogLine("Ranked queue: a match at one PC; offers wait until after it");
                    }
                    queueCouchSeen=couch;
                }
                // A ready check (a party's set) comes first; once it went,
                // how it ended as a message.
                const auto readyCheck=competitive ? competitive->CurrentReadyCheck() : std::nullopt;
                if(readyLast && (!readyCheck || readyCheck->match!=readyLast->match)) {
                    if(const std::string said=readyEndMessage(*readyLast); hostOverlay && !said.empty())
                        hostOverlay->ShowMessage(said,now);
                    readyLast.reset();
                }
                if(readyCheck) {
                    if(readyCheck->match!=readyAlerted) {
                        readyAlerted=readyCheck->match;
                        mscharged::platform::SessionLogLine("Competitive: a ready check (match "
                            +std::to_string(readyCheck->match)+") started by "
                            +(readyCheck->you_started ? std::string("this player") : readyName(readyCheck->starter)));
                        // It takes the place of the card that offers the last set again.
                        if(!readyCheck->you_started) {
                            afterSet.reset();
                            if(readyCheck->ended.empty()) alert();
                        }
                    }
                    readyLast=readyCheck;
                }
                if(readyStadiumOf && (!readyCheck || readyCheck->match!=readyStadiumOf)) {
                    readyStadium.clear();
                    readyStadiumOf=0;
                }
                const bool readyAsk=readyCheck && readyCheck->match!=readyHidden;
                const std::string readyKey=readyAsk ? readyPromptKey(*readyCheck,now) : std::string();
                const bool want=!readyAsk && cardPrompt.shown;
                const bool partyAsk=!readyAsk && !want && partyInvite && !inMatch();
#if defined(MSCHARGED_WATCHES_INSIDE)
                inside.asks=readyAsk || want || partyAsk;
#endif
                // The prompt as it is now: built again only when it changes
                // (or the update lock does).
                const int promptKey=readyAsk ? std::numeric_limits<int>::min()
                    : want ? cardPromptVersion*2+int(onlineLocked())
                    : partyAsk ? -2-int(partyInvite->player.id%1000000000)
                    : menuSamples.prompt ? -1 : 0;
                if(promptKey!=shownPromptKey || readyKey!=readyShownKey) {
                    partyPromptFrom=partyAsk ? partyInvite->player.id : 0;
                    readyShownKey=readyKey;
                    if(readyAsk) {
                        mscharged::overlay::OverlayPrompt prompt;
                        buildReadyPrompt(*readyCheck,now,prompt);
                        hostMenus->SetPrompt(std::move(prompt));
                    } else if(want) {
                        mscharged::overlay::OverlayPrompt prompt;
                        buildPrompt(prompt);
                        // The RANKED queue's cards pause an offline match.
                        hostMenus->SetPrompt(std::move(prompt),cardKind>=CardKind::QueueAccepted);
                    } else if(partyAsk) {
                        namespace ov=mscharged::overlay;
                        const auto& from=partyInvite->player;
                        const std::string name=from.name.empty() ? from.discord : from.name;
                        ov::OverlayPrompt prompt;
                        prompt.kind=ov::OverlayPrompt::Kind::PartyInvite;
                        prompt.kicker=texts::T("menus.party.prompt.kicker");
                        prompt.title=texts::T("menus.party.prompt.title",{{"name",name}});
                        prompt.detail=texts::T("menus.party.prompt.detail",{{"name",name}});
                        prompt.opponent.name=name;
                        prompt.opponent.image=ov::PictureKey(from.avatar_url,from.mii_data);
                        prompt.opponent.initials=ov::Initials(name);
                        prompt.opponent.tint_seed=from.id;
                        prompt.opponent.country=from.country;
                        prompt.primary=texts::T("menus.party.prompt.accept");
                        prompt.secondary=texts::T("menus.party.prompt.decline");
                        hostMenus->SetPrompt(std::move(prompt));
                    } else if(menuSamples.prompt) {
                        mscharged::overlay::OverlayPrompt prompt;
                        prompt.kind=mscharged::overlay::OverlayPrompt::Kind::Challenge;
                        prompt.kicker=texts::T("menus.prompt.challenge");
                        prompt.title=texts::T("menus.prompt.challenges_you",{{"name","Mario"}});
                        prompt.detail="Competitive: 3 minutes, best of 3, random stadium";
                        prompt.primary=texts::T("menus.prompt.accept");
                        prompt.secondary=texts::T("menus.prompt.decline");
                        prompt.note=texts::T("menus.prompt.note");
                        if(std::string(std::getenv("RECHARGED_CAPTURE_PROMPT"))=="viewable") {
                            prompt.watch=texts::T("menus.watchable.asks",{{"name","Mario"}});
                            prompt.viewable=letWatch;
                            prompt.viewable_about=texts::T("menus.watchable.answer_about");
                        }
                        prompt.opponent.name="Mario";
                        prompt.opponent.initials="M";
                        prompt.opponent.tint_seed=3;
                        hostMenus->SetPrompt(std::move(prompt));
                    } else hostMenus->SetPrompt(std::nullopt);
                    shownPromptKey=promptKey;
                }
                if(const auto stadium=hostMenus->TakePromptStadium()) {
                    if(readyAsk && readyCheck->pick) {
                        readyStadium=*stadium;
                        readyStadiumOf=readyCheck->match;
                    } else if(want && cardPrompt.pick) cardPrompt.stadium=*stadium;
                }
                if(const auto answer=hostMenus->TakePromptAnswer()) {
                    if(readyAsk) answerReadyCheck(*readyCheck,*answer);
                    else if(want && !cardPrompt.answer) cardPrompt.answer=*answer;
                    else if(!want && partyPromptFrom) {
                        // The party invite: joined (its leader starts the
                        // matches) or declined; not asked again.
                        partyInvitesAnswered.push_back(partyPromptFrom);
                        const bool join=*answer==1 && !onlineLocked();
                        if(panelFeed) panelFeed->AnswerPartyInvite(partyPromptFrom,join);
                        // Joined: ONLINE shows, the party in its bar.
                        if(join) hostMenus->ShowParty();
                        mscharged::platform::SessionLogLine(std::string("Party: the invite ")
                            +(*answer==1 ? "accepted" : "declined"));
                        partyPromptFrom=0;
                    } else if(!want) menuSamples.prompt=false;
                }
            }
            // The online pages' data comes while the menus show.
            const bool menusShown=hostMenus && hostMenus->IsShown();
            if(menusShown!=overlayOpen) {
                overlayOpen=menusShown;
                if(overlayOpen) {
                    overlayNotice.clear();
                    // The player's presets as they are now (the launcher may have changed them).
                    myPresets.clear();
                    for(const auto& preset:mscharged::launcher::LoadMatchPresets(
                            launch.config.path.parent_path()/"match-presets").presets)
                        if(!preset.built_in)
                            myPresets.push_back({preset.name,mscharged::launcher::ChallengeRules(preset),0});
                }
                if(panelFeed) panelFeed->SetOpen(overlayOpen);
            }
            if(const auto error=overlayPictures.Statistics().last_error; error!=overlayPicturesError) {
                overlayPicturesError=error;
                if(!error.empty()) mscharged::platform::SessionLogLine("Menus: a picture failed ("+error+")");
            }
            // A few times a second: what the game does, for the feed's asks
            // (the lists' too while the menus are closed), and the corner's
            // box about friends, from each new answer of the lists: seen once
            // FRIEND LIST shows, only on the main menu (issue #218: on
            // other screens it stood in the way, and there only the mouse
            // could press its SHOW).
            if(panelFeed && now-feedActivityAt>=std::chrono::milliseconds(250)) {
                feedActivityAt=now;
                ChargedPresenceSnapshot game{};
                const char* kind=presenceSnapshot && presenceSnapshot(&game,sizeof game)
                    ? mscharged::platform::MatchKindOf(game) : nullptr;
                const bool playing=inMatch();
                panelFeed->SetActivity(playing && !watchingHere ? "match" : "game",kind && !watchingHere ? kind : "");
                if(const auto version=panelFeed->Version(); version!=friendNewsVersion) {
                    friendNewsVersion=version;
                    const auto snapshot=panelFeed->Latest();
                    if(snapshot.loaded) friendNews.Update(snapshot.lists);
                    // The party's news: a partner in or out, a new leader.
                    const auto& party=snapshot.party;
                    const auto partnerOf=[&](const std::optional<mscharged::platform::ProfileParty>& of)
                        -> const mscharged::platform::ProfilePlayer* {
                        if(of) for(const auto& member:of->members) if(member.id!=snapshot.me.id) return &member;
                        return nullptr;
                    };
                    const auto nameOf=[](const mscharged::platform::ProfilePlayer& player) {
                        return player.name.empty() ? player.discord : player.name;
                    };
                    const auto* before=partnerOf(partyNow);
                    const auto* after=partnerOf(party);
                    std::string news;
                    if(after && (!before || before->id!=after->id))
                        news=party->leader==snapshot.me.id
                            ? texts::T("menus.party.messages.joined",{{"name",nameOf(*after)}})
                            : texts::T("menus.party.messages.you_joined",{{"name",nameOf(*after)}});
                    else if(before && !after && party && party->ended) {
                        const auto& ended=*party->ended;
                        const std::string by=nameOf(ended.by);
                        if(ended.by.id!=snapshot.me.id)
                            news=ended.why=="kicked" ? texts::T("menus.party.messages.kicked",{{"name",by}})
                                : ended.why=="offline" ? texts::T("menus.party.messages.offline",{{"name",by}})
                                : texts::T("menus.party.messages.left",{{"name",by}});
                    } else if(before && after && partyNow->leader!=party->leader)
                        news=party->leader==snapshot.me.id ? texts::T("menus.party.messages.you_leader")
                            : texts::T("menus.party.messages.leader",{{"name",nameOf(*after)}});
                    if(!news.empty()) {
                        mscharged::platform::SessionLogLine("Party: "+news);
                        if(hostOverlay) hostOverlay->ShowMessage(news,now);
                    }
                    partyNow=party;
                    // Answered invites the server no longer lists are forgotten.
                    std::erase_if(partyInvitesAnswered,[&](std::int64_t id) {
                        return !party || std::none_of(party->invites.begin(),party->invites.end(),
                            [&](const auto& invite) { return invite.player.id==id; });
                    });
                }
                if(hostMenus && hostMenus->HasPage(mscharged::ui::PageId::Friends)) friendNews.Seen();
                const auto news=friendNews.Shown();
                if(news && news->text!=friendNewsLogged)
                    mscharged::platform::SessionLogLine("Online: "+news->title+" ("+news->text+")");
                friendNewsLogged=news ? news->text : std::string();
                std::optional<mscharged::runtime::HostOverlay::Status> box;
                if(news && !playing && onMainMenu && hostMenus) {
                    std::string hint;
                    if(menuInput) {
                        const std::string key=mscharged::platform::HotkeyLabel(hotkeys[mscharged::HotkeyPanel]);
                        hint=texts::T("menus.status.friends_hint",{{"keys",mscharged::platform::GameMenuKeysText(key)}});
                    }
                    box=mscharged::runtime::HostOverlay::Status{news->title,news->text,
                        texts::T("menus.status.show"),hint,
                        "friends:"+news->title+"\n"+news->text};
                }
                friendBox=std::move(box);
            }
            // The panel opened from its keys: the corner's hint has done its
            // job, from now on (issue #191).
            if(launch.settings.panel_hint && hostMenus && hostMenus->KeyOpened()) {
                launch.settings.panel_hint=false;
                try {
                    mscharged::SaveSettings(launch.config.path,[](mscharged::Settings& s) { s.panel_hint=false; });
                    mscharged::platform::SessionLogLine("Menus: the menu's keys show no more in the corner"
                                                        " (it was opened; hotkeys.panel_hint = false)");
                } catch(const std::exception& error) {
                    mscharged::platform::SessionLogLine(
                        std::string("Menus: that the menu was opened is not saved: ")+error.what());
                }
                if(panelHint) {
                    panelHint.reset();
                    if(hostOverlay) hostOverlay->SetHint(replayHint);
                }
            }
            // A controller in a GameCube adapter plays only once it is chosen
            // for a player (#243): pressing a button on it says so.
            if(hostOverlay && !spectating)
                if(const auto port=mscharged::platform::TakeDesktopIdleGameCubePress()) {
                    const std::size_t slot=mscharged::GameCubePortSlot(std::size_t(*port));
                    mscharged::platform::SessionLogLine(mscharged::GamepadSlotText(slot)
                        +": a button was pressed, but it plays for nobody (OPTIONS > SETTINGS > CONTROLS chooses its player)");
                    hostOverlay->ShowMessage(texts::T("menus.messages.gamecube_not_playing",
                        {{"gamepad",texts::GamepadName(slot)}}),now,std::chrono::seconds(8));
                }
            // The panel's keys in the corner while the game is in its menus
            // (the title's demo matches count as menus), a few times a second:
            // for a few seconds from the first menu past the start's screens
            // (logos, legal text, the intro movie, loading), then fading out.
            if(hostOverlay && panelHint && now-panelHintChecked>=std::chrono::milliseconds(250)) {
                panelHintChecked=now;
                ChargedPresenceSnapshot game{};
                const bool menus=presenceSnapshot && presenceSnapshot(&game,sizeof game) && game.scene_count>0
                    && !(game.in_match && game.mode!=2);
                if(!panelHint->until && pastStart()) panelHint->until=now+std::chrono::seconds(5);
                if(panelHint->until && now>=*panelHint->until+std::chrono::seconds(2)) {
                    // Faded out (HostOverlay): it shows no more in this run.
                    panelHint.reset();
                    hostOverlay->SetHint(replayHint);
                }
                else hostOverlay->SetHint(menus && panelHint->until ? panelHint : replayHint);
            }
            // WATCH LIVE, REPLAYS and COMMUNITY while the main menu is the game's
            // screen (nothing over it: no popup, no other menu), a few times a
            // second; the overlay hides it while Recharged's menus show.
            if(hostOverlay && now-communityChecked>=std::chrono::milliseconds(250)) {
                communityChecked=now;
                constexpr int kMainMenu=1; // SceneList's SCENE_MAIN_MENU
                ChargedPresenceSnapshot game{};
                onMainMenu=presenceSnapshot && presenceSnapshot(&game,sizeof game) && !game.in_match
                    && game.scene_count>0 && game.scenes[0]==kMainMenu;
                if(onMainMenu && !wasOnMainMenu) hostOverlay->RenewNews(now);
                wasOnMainMenu=onMainMenu;
                std::optional<mscharged::runtime::HostOverlay::SideButtons> buttons;
                if(onMainMenu) {
                    buttons.emplace();
                    // (A console has no browser for it.)
                    if(!mscharged::platform::kConsole) buttons->community=mscharged::texts::T("menus.community.label");
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                    if(livePage) {
                        buttons->watch=mscharged::texts::T("menus.community.watch_live");
                        buttons->live=livePage->Playing();
                    }
                    if(replayPage) buttons->replays=mscharged::texts::T("menus.community.replays");
#endif
                }
                hostOverlay->SetSideButtons(std::move(buttons),now);
                // A tip under the main menu while the player waits in the
                // RANKED queue (not once an opponent is found): they can
                // practise meanwhile.
                std::vector<std::string> tips;
                if(onMainMenu)
                    if(const auto queue=competitive ? competitive->CurrentQueue() : std::nullopt;
                       queue && queue->state==mscharged::platform::CompetitiveHost::QueueStatus::State::Waiting)
                        tips.push_back(mscharged::texts::T("menus.tips.queue_practice"));
                hostOverlay->SetTips(mscharged::texts::T("menus.tips.label"),std::move(tips),now);
                // The game's hands over the buttons and the status, not under
                // them: the host draws them there.
                if(hostMenus) hostMenus->SetCursorsOnTop(onMainMenu);
            }
#if defined(MSCHARGED_CONSOLE_MENUS)
            // ACCOUNT signed in or out: the online parts start again with the
            // new session, or stop (the menus' feed starts with their next frame).
            if(consoleProfile) {
                using News=mscharged::runtime::ConsoleProfile::News;
                const auto news=consoleProfile->Service(hostMenus && hostMenus->IsShown()
                    && hostMenus->HasPage(mscharged::ui::PageId::Account),now);
                if(news!=News::None) {
                    panelFeed.reset();
                    competitive.reset();
                    if(configureCompetitive) configureCompetitive(nullptr,sizeof(ChargedCompetitiveRules));
                    std::string off="signed out";
                    if(news==News::Start && wfcSnapshot && configureCompetitive) competitive=startCompetitive(off);
                    if(competitive) competitive->LetWatch(letWatch);
                    panelFeedLate=!competitive;
                    friendNewsVersion=0;
                    mscharged::platform::SessionLogLine(competitive ? "Competitive: on, signed in as "
                        +competitive->PlayerName() : "Competitive: off ("+off+")");
                }
            }
#endif
            // Changed game options reach the game between matches.
            if(pendingTweaks && setTweaks && !inMatch() && !watchingHere) {
                setTweaks(*pendingTweaks);
                pendingTweaks.reset();
                mscharged::platform::SessionLogLine("Game options: changed in the overlay");
            }
#endif
            // The corner's cards. What the player asked for and waits for (a
            // rematch, a challenge, a search): for whom, and the seconds until
            // the game calls it off (a search: how long it runs); CANCEL under
            // it, and where else. Or someone who waits for RANKED (TAKE IT).
            // These stay until done. News above them, which fade out after a
            // while: the friend news (SHOW opens FRIEND LIST).
            if(hostOverlay && now-rematchShown>=std::chrono::milliseconds(250)) {
                rematchShown=now;
                std::vector<mscharged::runtime::HostOverlay::Status> cards;
                if(const auto asked=competitive ? competitive->PendingRequest() : std::nullopt) {
                    const auto words=describeRequest(*asked,now);
                    std::string hint;
                    if(menuInput) {
                        const std::string key=mscharged::platform::HotkeyLabel(hotkeys[mscharged::HotkeyPanel]);
                        hint=mscharged::texts::T("menus.status.cancel_hint",
                            {{"keys",mscharged::platform::GameMenuKeysText(key)}});
                    }
                    cards.push_back({words.title,words.text,mscharged::texts::T("menus.status.cancel"),hint,
                                     "request",true});
                }
                // The RANKED queue: how long the player waits, LEAVE under it.
                // None once both games met in RANKED's search (its draft).
                else if(const auto queue=competitive ? competitive->CurrentQueue() : std::nullopt;
                        queue && !queue->paired) {
                    const auto words=describeQueue(*queue,now);
                    std::string hint;
                    if(menuInput) {
                        const std::string key=mscharged::platform::HotkeyLabel(hotkeys[mscharged::HotkeyPanel]);
                        hint=mscharged::texts::T("menus.status.queue_hint",
                            {{"keys",mscharged::platform::GameMenuKeysText(key)}});
                    }
                    cards.push_back({words.title,words.text,mscharged::texts::T("menus.status.leave"),hint,
                                     "queue",true});
                }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                // RECHARGED_CAPTURE_ONLINE=request without competitive play:
                // the box of a challenge waiting a minute, until its CANCEL.
                else if(!competitive && menuSamples.variant=="request") {
                    if(sampleRequestSince==std::chrono::steady_clock::time_point{}) sampleRequestSince=now;
                    const auto left=std::max<long long>(0,60-std::chrono::floor<std::chrono::seconds>(now-sampleRequestSince).count());
                    if(!sampleRequestCancelled && left)
                        cards.push_back({mscharged::texts::T("menus.status.challenge_title"),
                            mscharged::texts::T("menus.status.challenge_waiting",{{"name","Luigi"},{"seconds",std::to_string(left)}}),
                            mscharged::texts::T("menus.status.cancel"),
                            mscharged::texts::T("menus.status.cancel_hint",{{"keys","F1 / HOME"}}),"request",true});
                }
#endif
                // Someone who wants to play RANKED: TAKE IT, alone or above
                // the queue's card. It stays while they wait (owner's choice:
                // no chance to play them missed).
                const bool queueCardOnly=cards.size()==1 && cards.front().key=="queue";
                if(cards.empty() || queueCardOnly)
                    if(const auto other=rankedToTake()) {
                        const auto words=describeToTake(*other,now);
                        // In a match: it ends once the game of the one who
                        // waits accepted too (in a moment), or at once for
                        // RANKED's search.
                        std::string hint;
                        if(inMatch())
                            hint=mscharged::texts::T(other->searching ? "menus.status.take_it_search_match"
                                                                      : "menus.status.take_it_match_soon");
                        cards.push_back({words.title,words.text,mscharged::texts::T("menus.status.take_it"),hint,
                            (other->searching ? "searching:" : "waiting:")+std::to_string(other->who.started),true});
                    }
                if(friendBox) cards.push_back(*friendBox);
                if(watchingHere) cards.clear(); // the picture is the match's
                hostOverlay->SetStatuses(std::move(cards));
            }
            // A click on its CANCEL (taken from the game).
            if(sStatusCancels.exchange(0)>0) {
                if(competitive && competitive->PendingRequest()) competitive->CancelRequest();
                // (The queue's LEAVE.)
                else if(competitive && competitive->CurrentQueue()) {
                    competitive->LeaveQueue();
                    mscharged::platform::SessionLogLine("Ranked queue: left with the box's LEAVE");
                    if(hostOverlay) hostOverlay->ShowMessage(mscharged::texts::T("menus.messages.queue_left"),now);
                }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                else if(menuSamples.variant=="request") {
                    sampleRequestCancelled=true;
                    hostOverlay->ShowMessage(mscharged::texts::T("menus.messages.your_challenge_cancelled",{{"name","Luigi"}}),now);
                    mscharged::platform::SessionLogLine("Menus: the sample challenge's CANCEL was clicked");
                }
#endif
            }
            // A click on TAKE IT: into the RANKED queue, where the one who
            // waits is, with this player's yes to their match.
            if(sStatusTakeIt.exchange(0)>0 && competitive && !competitive->CurrentQueue() && !cupUnderWay()) {
                competitive->JoinQueue(std::string(release->game_id,4),"notice");
                queueTook=true;
                mscharged::platform::SessionLogLine("Ranked queue: TAKE IT joins the RANKED queue and accepts");
                if(hostOverlay) hostOverlay->ShowMessage(mscharged::texts::T("menus.messages.queue_taken"),now);
            }
            // A click on TAKE IT of someone in the game's own RANKED search:
            // out of the queue (the server hears what for), and the game
            // goes to RANKED (searchGo). Not once the queue found the
            // player's own match meanwhile.
            if(sStatusTakeSearch.exchange(0)>0 && competitive && startRanked && !cupUnderWay()
               && rankedStage==CHARGED_SET_NONE && !inRanked.On()) {
                using QueueState=mscharged::platform::CompetitiveHost::QueueStatus::State;
                const auto queue=competitive->CurrentQueue();
                if(queue && (queue->state==QueueState::Offered || queue->state==QueueState::Going))
                    mscharged::platform::SessionLogLine("Ranked: TAKE IT came after the queue's own offer; nothing done");
                else {
                    if(queue) competitive->LeaveQueue("ranked");
                    searchGo=true;
                    mscharged::platform::SessionLogLine(std::string("Ranked: TAKE IT goes to the game's own RANKED search")
                        +(queue ? " (out of the RANKED queue)" : ""));
                    if(hostOverlay) hostOverlay->ShowMessage(mscharged::texts::T("menus.messages.queue_taken"),now);
                }
            }
            // A click on the friend news's SHOW: FRIEND LIST.
            if(sStatusFriends.exchange(0)>0) {
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                if(hostMenus) hostMenus->OpenFriends();
#endif
            }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
            if(std::exchange(liveClicked,false) && hostMenus) hostMenus->OpenLive();
            if(std::exchange(replaysClicked,false) && hostMenus) hostMenus->OpenReplays();
            // A click on COMMUNITY: its Discord's invite in the browser.
            if(std::exchange(communityClicked,false)) {
                const bool opened=SDL_OpenURL(mscharged::platform::kCommunityInvite);
                mscharged::platform::SessionLogLine(opened ? "Menus: the community's Discord invite opened"
                    : std::string("Menus: the community's Discord invite did not open (")+SDL_GetError()+")");
                // Without a browser: the link to type (without its https://).
                std::string link=mscharged::platform::kCommunityInvite;
                if(link.rfind("https://",0)==0) link.erase(0,8);
                if(hostOverlay)
                    hostOverlay->ShowMessage(opened ? std::string(mscharged::texts::T("menus.community.opening"))
                        : mscharged::texts::T("menus.community.failed",{{"link",link}}),now);
            }
#endif
            if(hostOverlay) {
#if defined(__SWITCH__)
                {
                    mscharged::g_dkPerfMode.store(launch.settings.performance_mode,std::memory_order_relaxed);
                    mscharged::g_switchFrameLogging.store(launch.settings.frame_logging,std::memory_order_relaxed);
                    static bool s_fpsComboWasDown=false;
                    bool comboDown=false;
                    int padCount=0;
                    if(SDL_JoystickID* ids=SDL_GetGamepads(&padCount)) {
                        for(int i=0; i<padCount; ++i) {
                            if(SDL_Gamepad* pad=SDL_GetGamepadFromID(ids[i])) {
                                if(SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) &&
                                   SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) &&
                                   SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_DOWN)) {
                                    comboDown=true;
                                    break;
                                }
                            }
                        }
                        SDL_free(ids);
                    }
                    if(comboDown && !s_fpsComboWasDown) {
                        const bool on=!launch.settings.fps_overlay;
                        launch.settings.fps_overlay=on;
                        hostOverlay->SetPerformance(on ? std::optional(mscharged::runtime::ParseOverlayCorner(
                            launch.settings.fps_overlay_corner).value_or(mscharged::runtime::OverlayCorner::TopRight))
                            : std::nullopt);
                    }
                    s_fpsComboWasDown=comboDown;
                }
#endif
                if(const auto rate=frameRate.Sample(frames,now)) hostOverlay->SetRate(*rate);
                const auto size=aurora_get_window_size();
                // The cards' buttons, in the window's coordinates (the mouse's):
                // lit under the mouse, and their clicks the host's.
                int windowWidth=0,windowHeight=0;
                SDL_GetWindowSize(host.window,&windowWidth,&windowHeight);
                const float toWindowX=size.native_fb_width ? float(windowWidth)/float(size.native_fb_width) : 1.0f;
                const float toWindowY=size.native_fb_height ? float(windowHeight)/float(size.native_fb_height) : 1.0f;
                const auto inWindow=[&](const std::optional<std::array<float,4>>& area)->std::optional<std::array<float,4>> {
                    if(!area) return std::nullopt;
                    return std::array<float,4>{(*area)[0]*toWindowX,(*area)[1]*toWindowY,(*area)[2]*toWindowX,
                                               (*area)[3]*toWindowY};
                };
                // A card's button: what its click does (by the card's key).
                const auto statusAction=[](const std::string& key) -> void(*)() {
                    if(key.rfind("waiting:",0)==0) return +[] { sStatusTakeIt.fetch_add(1); };
                    if(key.rfind("searching:",0)==0) return +[] { sStatusTakeSearch.fetch_add(1); };
                    if(key.rfind("friends:",0)==0) return +[] { sStatusFriends.fetch_add(1); };
                    return +[] { sStatusCancels.fetch_add(1); };
                };
                [[maybe_unused]] const auto& statusButtons=hostOverlay->StatusButtons();
                std::string hover;
                int sideHover=-1;
#if !defined(__SWITCH__) // no mouse there (and sdl3on2 has no SDL_GetMouseFocus)
                if(!statusButtons.empty() && SDL_GetMouseFocus()==host.window) {
                    float mouseX=0,mouseY=0;
                    SDL_GetMouseState(&mouseX,&mouseY);
                    for(const auto& button:statusButtons)
                        if(const auto area=*inWindow(button.area); mouseX>=area[0] && mouseX<area[2]
                           && mouseY>=area[1] && mouseY<area[3])
                            hover=button.key;
                }
#endif
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                // The side buttons take the main menu's player as the
                // game's buttons there do (issue #189): their hand over it
                // (a Wii Remote, a gamepad's pointer, the mouse only where it
                // is their pointer) lights one, their A on it presses it. The
                // cards' buttons too (SHOW, CANCEL, LEAVE, TAKE IT), which the
                // mouse alone pressed before: the system's cursor is hidden
                // over the window (issue #218). Both in surface pixels, as the
                // hand.
                if(hostMenus) {
                    const auto within=[](const std::optional<std::array<float,4>>& area,
                                         const std::optional<ImVec2>& at) {
                        return area && at && at->x>=(*area)[0] && at->x<(*area)[2] && at->y>=(*area)[1]
                            && at->y<(*area)[3];
                    };
                    const float surfaceWidth=float(size.native_fb_width),surfaceHeight=float(size.native_fb_height);
                    const auto side=hostOverlay->SideButtonAreas();
                    const auto pointer=hostMenus->MainMenuPointer(surfaceWidth,surfaceHeight);
                    const auto press=hostMenus->TakeMainMenuPress(surfaceWidth,surfaceHeight);
                    using Overlay=mscharged::runtime::HostOverlay;
                    for(std::size_t n=0;n<side.size();++n)
                        if(within(side[n],pointer)) sideHover=int(n);
                    for(const auto& button:statusButtons)
                        if(within(button.area,pointer)) hover=button.key;
                    if(within(side[Overlay::kWatchLive],press)) liveClicked=true;
                    else if(within(side[Overlay::kReplays],press)) replaysClicked=true;
                    else if(within(side[Overlay::kCommunity],press)) communityClicked=true;
                    else
                        for(const auto& button:statusButtons)
                            if(within(button.area,press)) {
                                // (A card that just came or moved under the hand takes no press.)
                                if(button.ready) statusAction(button.key)();
                                break;
                            }
                }
#endif
#if defined(MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE) && !defined(__SWITCH__)
                // WATCH AGAIN and EXIT light up as the mouse moves over them
                // (the arrows and the controllers light them too).
                if(watchEnd.up && !sWatchOptionsOpen && SDL_GetMouseFocus()==host.window) {
                    float mouseX=0,mouseY=0;
                    SDL_GetMouseState(&mouseX,&mouseY);
                    if(mouseX!=watchEnd.mouseX || mouseY!=watchEnd.mouseY) {
                        const auto& areas=hostOverlay->ResultsActionAreas();
                        for(std::size_t n=0;n<areas.size();++n)
                            if(const auto area=*inWindow(areas[n]); mouseX>=area[0] && mouseX<area[2]
                               && mouseY>=area[1] && mouseY<area[3])
                                watchEnd.selected=int(n);
                        // (Not before they are drawn.)
                        if(!areas.empty()) watchEnd.mouseX=mouseX,watchEnd.mouseY=mouseY;
                    }
                }
#endif
                hostOverlay->SetStatusHover(std::move(hover));
                hostOverlay->SetSideButtonHover(sideHover);
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                if((hostMenus || watchedTextures) && hudSnapshot) updateHud(now);
                updateWatchBar(now,inWindow);
#endif
                hostOverlay->Update(size.native_fb_width,size.native_fb_height,now);
                // The mouse's clicks on the cards' buttons (taken from the
                // game; one on a card that just came or moved does nothing).
                for(int n=0;n<=mscharged::platform::HostClickStatusLast-mscharged::platform::HostClickStatus;++n) {
                    const auto which=mscharged::platform::HostClickArea(mscharged::platform::HostClickStatus+n);
                    const auto& buttons=hostOverlay->StatusButtons();
                    if(std::size_t(n)<buttons.size()) {
                        const auto area=*inWindow(buttons[n].area);
                        mscharged::platform::SetHotkeyClickArea(which,area[0],area[1],area[2],area[3],
                            buttons[n].ready ? statusAction(buttons[n].key) : +[] {});
                    } else mscharged::platform::SetHotkeyClickArea(which,0,0,0,0,nullptr);
                }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
                // A watched match's buttons in the corner.
                if(watchMenus) {
                    const auto& areas=hostOverlay->WatchBarAreas();
                    for(std::size_t n=0;n<areas.size();++n) {
                        const auto which=mscharged::platform::HostClickArea(mscharged::platform::HostClickWatch+int(n));
                        if(const auto area=inWindow(areas[n]))
                            mscharged::platform::SetHotkeyClickArea(which,(*area)[0],(*area)[1],(*area)[2],(*area)[3],
                                                                    kWatchButtonPresses[n]);
                        else mscharged::platform::SetHotkeyClickArea(which,0,0,0,0,nullptr);
                    }
                }
#endif
#ifdef MSCHARGED_HAS_ONLINE_SERVER_OVERRIDE
                // The last of them is EXIT, before it WATCH AGAIN.
                if(spectating) {
                    const auto& areas=hostOverlay->ResultsActionAreas();
                    const auto place=[&](mscharged::platform::HostClickArea which,std::size_t fromEnd,void(*action)()) {
                        if(watchEnd.up && !sWatchOptionsOpen && areas.size()>fromEnd) {
                            const auto area=*inWindow(areas[areas.size()-1-fromEnd]);
                            mscharged::platform::SetHotkeyClickArea(which,area[0],area[1],area[2],area[3],action);
                        } else mscharged::platform::SetHotkeyClickArea(which,0,0,0,0,nullptr);
                    };
                    place(mscharged::platform::HostClickExit,0,+[] { sWatchEndPresses.fetch_or(kWatchEndExit); });
                    place(mscharged::platform::HostClickAgain,1,+[] { sWatchEndPresses.fetch_or(kWatchEndAgain); });
                }
#endif
            }
            if(windowMemory) windowMemory->Service(now);
#if defined(MSCHARGED_HAS_OWN_MUSIC)
            // The player's songs follow what the game's music did last frame,
            // at its volume.
            if(ownMusic) {
                std::optional<std::string> page;
                if(hostMenus && hostMenus->IsShown()) page=hostMenus->TopPageKey(mscharged::ui::PageId::MusicSong);
                const int level=launch.settings.sound_volumes[std::size_t(mscharged::SoundGroup::Music)];
                ownMusic->Frame(outputGain()*float(level)/100.0f,page);
                if(const auto save=ownMusic->TakeSave()) {
                    try {
                        mscharged::SaveSettings(launch.config.path,save);
                    } catch(const std::exception& error) {
                        overlayNotice=texts::T("menus.notices.setting_not_saved",{{"error",error.what()}});
                    }
                }
                if(const auto message=ownMusic->TakeMessage(); message && hostOverlay)
                    hostOverlay->ShowMessage(*message,now);
            }
#endif
            // Whether a match is played, a few times a second: keyboard & mouse
            // move to player 1 when player 1's controller leaves only outside one.
            if(now-matchChecked>=std::chrono::milliseconds(250)) {
                matchChecked=now;
                mscharged::platform::SetNativeMatchRunning(inMatch());
            }
            // Whose hand the mouse moves while keyboard & mouse play beside
            // player 1's controller: what the game's screen takes.
            if(presenceSnapshot && mscharged::platform::NativeMouseHandOpen()) {
                ChargedPresenceSnapshot game{};
                if(presenceSnapshot(&game,sizeof game)) {
                    mscharged::platform::MouseHand hand;
                    hand.match=game.in_match && game.mode!=2;
                    hand.match_menu=game.match_menu!=0;
                    hand.choosing_sides=game.choosing_sides!=0;
                    std::copy(std::begin(game.pad_sides),std::end(game.pad_sides),hand.sides.begin());
                    hand.waiting=game.hands_waiting;
                    mscharged::platform::SetNativeMouseHand(hand);
                }
            }
#if defined(__SWITCH__)
            // The CPU's boost clock while the game only loads (nx_init.cpp).
            if(presenceSnapshot && now-loadingChecked>=std::chrono::milliseconds(250)) {
                loadingChecked=now;
                ChargedPresenceSnapshot game{};
                if(presenceSnapshot(&game,sizeof game)) charged_switch_follow_loading(game.task_state);
            }
#endif
            Check(interactive || now-start<std::chrono::seconds(sourceBoot?90:40),"Original source scene diagnostic timed out");
            if(nativeSend) {
                {
                    // Host cadence observation: VI fields spent per source frame.
                    AuroraVIHardwareState vi{};
                    if(aurora_get_video_hardware_state(&vi)) {
                        if(retraceKnown) ++fieldSlots[std::min(vi.retrace_count-lastRetrace,3u)];
                        lastRetrace=vi.retrace_count; retraceKnown=true;
                    }
                }
                const auto receipt=AuroraGXBeginDrawReceipt();
                Check(receipt,"Native source draw receipt unavailable");
                const float delta=std::chrono::duration<float>(now-previous).count(); previous=now;
                // Keep the GX FIFO buffer at about one frame when the processor has
                // caught up, instead of growing it to the full-drain limit below.
                aurora::gx::fifo::rebase_if_caught_up();
                if(frameTiming)frameTiming->BeginFrame();
                frame(delta);
                observeOptions(); observeBoot(); observePresence(); observeCompetitive(); observeDraft(); observeRanked(); observeNetplay(); observeOnlineMatch(); observeReplays(); AuroraGXEndDrawReceipt(); ++frames;
                mscharged::platform::FrameFinished(); // the freeze watch (#121)
                if(frameTiming){ if(takeStadium)frameTiming->SetArena(takeStadium()); frameTiming->EndFrame(ReadFrameTimingCounters()); }
                // Nothing else drains once no host observation is due: without
                // this the buffer grows every frame until Aurora aborts on its
                // 4 GiB size limit. Draining waits only for the queued backlog.
                if(aurora::gx::fifo::get_buffer_size()>=kFifoDrainBytes) AuroraGXSync();
                // The original frame performs every GX/VI wait it needs. Join the
                // FIFO/render workers only for a pending, usable host observation.
                const bool logoDue=(!interactive || resizeCheck) && sourceBoot && lastBootPhase==3 && !bootLogoCaptured &&
                    now-bootLogoStart>=std::chrono::milliseconds(600);
                const bool stageDue=(!interactive || resizeCheck) && !stageAnnounced && now-stageStart>=std::chrono::milliseconds(500);
                const bool captureDue=(!interactive || resizeCheck) && !snapshot &&
                    now-stageStart>=std::chrono::seconds(resizeStage?8:3) &&
                    (!optionsScene || optionsReady) && bootReady;
                if(!logoDue && !stageDue && !captureDue) {
#if !defined(__SWITCH__)
                    std::this_thread::yield();
#endif
                    continue;
                }
                // This mutex-protected completion is only an eligibility probe.
                // Keep both joins and the retained snapshot query below before
                // reading worker-owned draw statistics/EFB storage or pixels.
                AuroraVIPresentedState observed{};
                if(!aurora_get_presented_video_output_state(&observed) ||
                   !observed.framebuffer || observed.black || !observed.copy_revision ||
                   observed.presentation_sequence<3) {
                    std::this_thread::yield(); continue;
                }
                AuroraGXSync(); aurora::gfx::synchronize();
                encoded=encoded || AuroraGXWasDrawEncoded(receipt);
                draws+=aurora_get_stats()->drawCallCount;
                AuroraVIPresentedState output{};
                const auto presentedCopy=aurora::gfx::scanout::presented_snapshot(output);
                nativePresented=output.framebuffer && !output.black &&
                    output.copy_revision && output.presentation_sequence>=3;
                if(sourceBoot && lastBootPhase==3 && nativePresented && encoded && !bootLogoCaptured &&
                        now-bootLogoStart>=std::chrono::milliseconds(600)) {
                    ReadSelectedXFB(output,presentedCopy,dataDirectory/"original-boot-logo-xfb.ppm");
                    bootLogoCaptured=true;
                }
                if(!stageAnnounced && nativePresented && encoded && now-stageStart>=std::chrono::milliseconds(500)) {
                    const auto size=aurora_get_window_size();
                    const auto& efb=aurora::webgpu::g_frameBuffer;
                    const unsigned expectedWidth=resizeStage==1?1280:resizeStage==2?600:windowWidth;
                    const unsigned expectedHeight=resizeStage==1?720:resizeStage==2?900:windowHeight;
                    // Only the controlled --resize-check run owns the window size;
                    // in play the player may resize or maximize it at any time.
                    Check(!resizeCheck || (size.width==expectedWidth && size.height==expectedHeight),
                          "Controlled native window resize did not reach its requested actual size");
                    // A fixed resolution keeps one EFB through resizes; "window"
                    // follows the window, at least the Wii's 640x448.
                    const auto efbWidth=efbScale>0.0f?unsigned(std::lround(640.0f*efbScale)):size.fb_width;
                    const auto efbHeight=efbScale>0.0f?unsigned(std::lround(448.0f*efbScale)):size.fb_height;
                    Check(!resizeCheck || (size.fb_width==efbWidth && size.fb_height==efbHeight && efbWidth>=640 &&
                          efbHeight>=448 && efb.size.width==efbWidth && efb.size.height==efbHeight),
                          "Window resize changed original source EFB geometry");
                    if(resizeCheck && efbScale>0.0f) {
                        if(retainedEFB) Check(efb.texture.Get()==retainedEFB.Get(),
                                             "Output resize replaced the original source EFB texture");
                        else retainedEFB=efb.texture;
                    }
                    const auto viewport=aurora::webgpu::calculate_present_viewport(
                        size.native_fb_width,size.native_fb_height,aspectWidth,aspectHeight);
                    mscharged::platform::Trace("Native resize stage%u: surface%ux%u EFB%ux%u same-storage, SC%u:%u viewport %.0f,%.0f %.0fx%.0f.\n",
                        resizeStage,size.native_fb_width,size.native_fb_height,efb.size.width,efb.size.height,
                        aspectWidth,aspectHeight,
                        viewport.left,viewport.top,viewport.width,viewport.height);
                    std::fflush(stdout); stageAnnounced=true;
                }
                if(captureDue && nativePresented && encoded) {
                    if(!snapshot) {
                        const auto filename=resizeCheck?
                            "original-main-native-xfb-stage"+std::to_string(resizeStage)+".ppm":
                            std::string("original-main-native-xfb.ppm");
                        ReadSelectedXFB(output,presentedCopy,dataDirectory/filename);
                    }
                    if(resizeCheck && resizeStage<2) {
                        ++resizeStage; stageStart=now; stageAnnounced=false;
                        const int w=resizeStage==1?1280:600;
                        const int h=resizeStage==1?720:900;
                        Check(SDL_SetWindowSize(host.window,w,h), "Controlled output resize rejected");
                    } else {
                        snapshot=true; // Original selected XFB plus actual source/output geometry.
                        if(!interactive)break;
                    }
                }
                std::this_thread::yield(); continue;
            }
            if(!aurora_begin_frame()){std::this_thread::yield();continue;}
            const auto receipt=AuroraGXBeginDrawReceipt();Check(receipt,"Real source frame draw receipt unavailable");
            const float delta=std::chrono::duration<float>(now-previous).count(); previous=now;
            frame(delta); observeOptions(); observeBoot(); observePresence(); observeCompetitive(); observeRanked(); observeNetplay(); observeOnlineMatch(); observeReplays(); AuroraGXEndDrawReceipt();
            mscharged::platform::FrameFinished(); // the freeze watch (#121)
            const bool sample=!snapshot && now-start>=std::chrono::seconds(3) && quiet>=2 &&
                (!optionsScene || optionsReady) && bootReady;
            if(sample){EndWithSnapshot(dataDirectory/"original-main-efb.ppm");snapshot=true;}
            else aurora_end_frame();
            aurora::gfx::synchronize();
            encoded=encoded || AuroraGXWasDrawEncoded(receipt);
            draws+=aurora_get_stats()->drawCallCount;++frames;
            quiet=mscharged::platform::GetQueuedPipelineCount()?0:quiet+1;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        mscharged::platform::StopFreezeWatch(); // no frames follow
        // Explicit terminal join: no queued GX or presentation work outlives the loop.
        if(nativeSend){AuroraGXSync(); aurora::gfx::synchronize();}
        Check(snapshot && encoded && draws &&
              (nativeSend ? nativePresented : aurora_get_last_presentation().sequence != 0),
              "Original main real source draw/presentation incomplete");
        if(nativeSend) {
            mscharged::platform::Trace("Original main selected %s: %u native source-send frames, draw receipt+chosen-XFB VI presentation. Full startup/AX/world/reset/CRT remain incomplete.\n",
                sourceBoot ? "authored Boot script0" : optionsScene ? "Options tasks" : "Boot/Intro tasks",frames);
        } else {
        mscharged::platform::Trace("Original main live: %u actual source frames, %u encoded draws; one initialized game/SDK, native owner elapsed time. Actual original THP/movie/mode0 audio; digital input endpoints selected; full task/automatic swap reset/AX/motion/CRT scopes remain held.\n",frames,draws);
        }
        const auto audio=mscharged::platform::GetNativeAIStatus();
        const auto audioClock=mscharged::platform::GetNativeAIClockStatus();
        Check(audio.initialized && audio.consumed_blocks && audio.dispatched_callbacks,
              "Original-main movie audio did not reach the actual host device");
        mscharged::platform::Trace("Original-main native AI: submitted%llu consumed%llu callbacks%llu, rate%d; coalesced%llu, maximum DMA service gap%lluns.\n",
                    static_cast<unsigned long long>(audio.submitted_blocks),
                    static_cast<unsigned long long>(audio.consumed_blocks),
                    static_cast<unsigned long long>(audio.dispatched_callbacks),audio.input_frequency,
                    static_cast<unsigned long long>(audioClock.coalesced_edges),
                    static_cast<unsigned long long>(audioClock.maximum_service_gap_ns));
        mscharged::platform::Trace("Native audio device: rate%d, period%d frames, queued%d source bytes.\n",
                    audio.device_frequency,audio.device_frames,audio.queued_input_bytes);
        mscharged::platform::EndNativeAIObservations();
        const auto delivery=mscharged::platform::GetNativeAIDeliveryStatus();
        mscharged::platform::Trace("Native AI delivery: latched%llu replayed%llu coalesced%llu held%llu (max%lluns) skipped%llu cells, "
                    "callback latency max%lluns; source silent blocks%llu zero-tail blocks%llu/frames%llu; device short pulls%llu.\n",
                    static_cast<unsigned long long>(delivery.latched_blocks),
                    static_cast<unsigned long long>(delivery.replayed_latches),
                    static_cast<unsigned long long>(delivery.coalesced_causes),
                    static_cast<unsigned long long>(delivery.held_boundaries),
                    static_cast<unsigned long long>(delivery.maximum_hold_ns),
                    static_cast<unsigned long long>(delivery.skipped_cells),
                    static_cast<unsigned long long>(delivery.maximum_dispatch_latency_ns),
                    static_cast<unsigned long long>(delivery.silent_blocks),
                    static_cast<unsigned long long>(delivery.zero_tail_blocks),
                    static_cast<unsigned long long>(delivery.zero_tail_frames),
                    static_cast<unsigned long long>(delivery.sdl_short_pulls));
        AuroraVIHardwareState videoClock{};
        Check(aurora_get_video_hardware_state(&videoClock), "Original VI clock observation unavailable");
        const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        mscharged::platform::Trace("Playback observation: %.3fs, %.2f rendered frames/s; VI retraces%u, elapsed fields%llu.\n",
                    elapsed,frames/elapsed,videoClock.retrace_count,
                    static_cast<unsigned long long>(videoClock.elapsed_fields));
        if(nativeSend)
            mscharged::platform::Trace("Source frame cadence: %u/%u/%u/%u frames spanned 0/1/2/3+ VI fields.\n",
                        fieldSlots[0],fieldSlots[1],fieldSlots[2],fieldSlots[3]);
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
        if(sourceAudio) {
            const auto status=gameAudioHardware->Status();
            mscharged::platform::Trace("Actual native AX state: initialized%u phase%u processed%llu completed%llu SYNC%llu YIELD%llu.\n",
                status.native_initialized, static_cast<unsigned>(status.protocol.phase),
                static_cast<unsigned long long>(status.frames.processed_frames),
                static_cast<unsigned long long>(status.frames.completed_frames),
                static_cast<unsigned long long>(status.frames.sync_interrupts),
                static_cast<unsigned long long>(status.frames.yield_interrupts));
            Check(status.native_initialized && status.frames.processed_frames &&
                  status.frames.completed_frames && status.frames.sync_interrupts &&
                  status.frames.yield_interrupts,
                  "Original audio requests have no actual native AX frame completion");
            mscharged::platform::Trace("Original main AX: processed%llu completed%llu SYNC%llu YIELD%llu; native ROM-free coefficient policy.\n",
                static_cast<unsigned long long>(status.frames.processed_frames),
                static_cast<unsigned long long>(status.frames.completed_frames),
                static_cast<unsigned long long>(status.frames.sync_interrupts),
                static_cast<unsigned long long>(status.frames.yield_interrupts));
        }
#endif
        stopMovie();
        if(sourceAudio) {
            Check(idleAudio(),"Active original sounds must retire through original game flow before host detachment");
            Check(idleBankReads(),"Pending original bank callbacks must complete before host detachment");
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
            Check(gameAudioHardware->Status().last_active_voices==0,
                  "Original stopped voices have not completed a real native AX frame");
#endif
        }
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
        if(sourceAudio)gameAudioHardware->UnbindOwnerService();
#endif
        mscharged::diagnostic::ShutdownMovieHardware();
#if defined(MSCHARGED_HAS_ORIGINAL_GAME_AUDIO_INITIALIZE)
        if(sourceAudio) {
            gameAudioHardware->CloseAfterAIStop(retireAudioPin,unloadIdleBanks,shutdownAudio);
            gameAudioHardware.reset();
            Check(observeAudio()==7u,"Original source shutdown flags unexpectedly changed");
            mscharged::platform::Trace("Original audio stopped: AI drained, native AX halted/closed, original idle banks/source retired before device pins; original shutdown flags preserved.\n");
        }
#endif
        mscharged::platform::ShutdownNativeHardwareInput();
        mscharged::platform::ShutdownNativeFilesystem();
        if(axModuleMemory) {
            // Actual source audio retirement already released its module pins.
            // The constructor-only mode retains the earlier stopped device gate.
            if(!sourceAudio)axModuleMemory->ReleaseAfterDeviceDrain();
            axModuleMemory.reset();
        }
        Check(!mscharged::platform::GetNativeAIStatus().initialized,
              "Original-main movie owner did not drain the actual host audio device");
        // No source frame/callback follows this terminal diagnostic retirement.
        // The endpoint refuses borrowed EXI state; it never clears source Scb.
        mscharged::platform::ShutdownNativeRTC();
        mscharged::runtime::LogGraphicsPipelineStats();
        if(resizeCheck) {
            // Retire the actual native hardware/window for the resize gate.
            // Original game tasks/CRT destruction remain explicitly omitted;
            // TerminateProcessNow prevents surviving source statics touching released arenas.
            aurora_dvd_close();
            aurora_shutdown();
            mscharged::platform::ShutdownNativeInterruptController();
            mscharged::platform::Trace("Native resize qualification retired real VI/GX/window hardware.\n");
        }
        if(priorBoot)
            mscharged::platform::Trace("Prior Boot diagnostic retains original effects/NPC resources and game arenas at terminal exit; full source cleanup remains pending.\n");
        mscharged::runtime::FrameTimingLog::FinishForProcessExit();
        replayExit();
        const int watchExit=sEndWatch ? sEndWatch() : 0;
        mscharged::platform::SessionLogLine("=== Session ended ===");
        std::fflush(nullptr);
        mscharged::platform::TerminateProcessNow(watchExit);
        } catch(const std::exception& e) {
            // The player's box shows only the reason; the log keeps the context.
            mscharged::platform::SessionLogLine("The game stopped with its source owners still live.");
            mscharged::platform::ReportFatalError(e.what());
            mscharged::platform::TerminateProcessNow(1);
        }
    }catch(const CannotShow& e){
        // The game that opened this window tells the player.
        if(sWatchWindow) {
            std::fprintf(stderr,"%s\n",e.what());
            mscharged::platform::SessionLogLine(std::string("Watching: ")+e.what());
            mscharged::platform::FlushSessionLog();
            mscharged::platform::TerminateProcessNow(1);
        }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        // The game that made room for it comes back and tells the player.
        if(gameReturn) {
            std::fprintf(stderr,"%s\n",e.what());
            gameReturn->notice=e.notice;
            mscharged::platform::ReopenAs(gameReturn->arguments);
            mscharged::platform::LeaveGameReturn(*gameReturn);
            if(mscharged::platform::ReopenLauncher("nothing to show, back to the game"))
                mscharged::platform::TerminateProcessNow(0);
        }
#endif
        if(mscharged::platform::LauncherReopenKnown()) std::fprintf(stderr,"%s\n",e.what()); // the console and the log
        mscharged::platform::ReopenWithNotice(e.notice);
        if(mscharged::platform::ReopenLauncher("nothing to show, reopening the launcher"))
            mscharged::platform::TerminateProcessNow(0);
        // Started without the launcher, or it is gone.
        mscharged::platform::ReportRefusal(e.what());
        mscharged::platform::TerminateProcessNow(1);
    }catch(const std::exception& e){
        mscharged::platform::ReportFatalError(e.what());
        mscharged::platform::TerminateProcessNow(1);
    }
}
