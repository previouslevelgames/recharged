// Match replays inside the original game module (tweak patch 0071,
// include/mscharged_replay.h). The game's own input recorder hands each
// offline match to these hooks; a network match's steps come from the
// rollback instead (match_replay_network.h), which takes every step's inputs
// from the router. The stream (match_replay_stream.h) waits here until the
// host takes it and keeps it in a .msc file. A replay the host hands over
// plays back through the same recorder: the title goes straight into its
// match with the recorded setup, and the router takes each step's inputs from
// it while the port compares the recorded checksums with the game's own.
//
// Everything here runs on the game's thread except charged_set_replay_speed
// (the host's key watch). Memory comes from malloc (MallocAllocator), not the
// game's heap.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE) || !defined(MSCHARGED_TWEAKS)
#error Match replays belong to the isolated original game module built with MSCHARGED_TWEAKS
#endif
#include "mscharged_replay.h"
#include "mscharged_rollback.h"
#include "mscharged_sim_profile.h"
#include "mscharged_tweaks.h"
#include "platform/cup_series.h"
#include "platform/game_allocation_ownership.h"
#include "platform/game_tweak_state.h"
#include "platform/live_ring.h"
#include "platform/match_replay_network.h"
#include "platform/match_replay_status.h"
#include "platform/match_replay_stream.h"
#include "platform/match_stats.h"
#include "platform/menu_rest.h"
#include "platform/parallel_pose.h"
#include "platform/party_numbers.h"
#include "platform/online_match_snapshot.h"

#include "Game/AI/AvoidableObject.h"
#include "Game/Audio/AudioBankTable.h"
#include "Game/Audio/AudioGlobals.h"
#include "Game/Audio/AudioResourceLoader.h"
#include "Game/Audio/AudioResourceRuntime.h"
#include "Game/Audio/AudioSource.h"
#include "Game/Audio/AudioSystem.h"
#include "Game/Audio/XSoundCueHandle.h"
#include "Game/DB/SaveLoad.h"
#include "Game/DB/StatsTracker.h"
#include "Game/DB/UserOptions.h"
#include "Game/FE/feManager.h"
#include "Game/FE/feMusic.h"
#include "Game/Game.h"
#include "Game/GameInfo.h"
#include "Game/GameSceneManager.h"
#include "Game/InputManager.h"
#include "Game/InputRouter.h"
#include "Game/NetworkDebug.h"
#include "Game/NetworkGameConfig.h"
#include "Game/NetworkInputRecording.h"
#include "Game/NetworkRandomSeed.h"
#include "Game/NetworkSession.h"
#include "Game/NetworkSync.h"
#include "Game/NisPlayer.h"
#include "Game/Physics/PhysicsFakeBall.h"
#include "Game/Render/ChainChomp.h"
#include "Game/Render/NPCManager.h"
#include "Game/Render/Nis.h"
#include "Game/Render/NumberDisplay.h"
#include "Game/Render/Presentation.h"
#include "Game/Task/FixedUpdateTask.h"
#include "Game/Task/GameTaskState.h"
#include "Game/Team.h"
#include "NL/glx/glxSwap.h"
#include "NL/nlString.h"
#include "NL/nlTask.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

extern "C" bool mscharged_rollback_predicting(void);
extern "C" int mscharged_rollback_unconfirmed_steps(void);
// The match by the server's rules (a set's or the official RANKED ones) and
// its tweaks (competitive_match.cpp).
extern "C" unsigned int mscharged_competitive_match_tweaks(void);
extern "C" void mscharged_competitive_replay(bool replaying, unsigned int tweaks);
extern "C" bool mscharged_competitive_game_start(int* scores, float* seconds);
extern "C" void mscharged_competitive_game_resume(const int* scores, float seconds);

namespace
{
using namespace mscharged::replay;

// The tweaks that only change how the menus and HUD look or how fast the
// title is passed: a replay keeps the viewer's own instead of the recorded.
constexpr unsigned kViewerTweaks = (1u << MSCHARGED_TWEAK_SKIP_INTRO) | (1u << MSCHARGED_TWEAK_FAST_MENUS)
    | (1u << MSCHARGED_TWEAK_NO_HUD) | (1u << MSCHARGED_TWEAK_OVERRIDE_RETAIL_MENUS)
    | (1u << MSCHARGED_TWEAK_STATS_FIRST);
// Online, the players' own gameplay tweaks are off (their hooks test
// IsOnline). A recording of an online match keeps the tweaks as they acted,
// so its replay, which plays offline, acts the same; a set's tweaks come
// apart, as the set's (Setup::set_tweaks).
constexpr unsigned kOffOnline = (1u << MSCHARGED_TWEAK_NO_MEGA_STRIKES) | (1u << MSCHARGED_TWEAK_UNLOCK_ALL)
    | (1u << MSCHARGED_TWEAK_CPU_VS_CPU) | (1u << MSCHARGED_TWEAK_FAST_TERRAIN) | (1u << MSCHARGED_TWEAK_MIRROR_MATCH)
    | (1u << MSCHARGED_TWEAK_THUNDER_ISLAND_WALLS) | (1u << MSCHARGED_TWEAK_SUPER_TEAM)
    | (1u << MSCHARGED_TWEAK_SECURE_STADIUMS);
// Defence priority ("Feder's fair ball contests"), in recordings until 1.2.8:
// offline a tweak on by default, and in every online match but a set's or
// official RANKED by rules without it. No match plays with it any more (issue
// #256), but a replay recorded with it still does, or it goes out of sync
// (mscharged_tweak_replay_fair_ball_contests, tweak patch 0023).
constexpr unsigned kDefencePriority = 1u << MSCHARGED_TWEAK_FAIR_BALL_CONTESTS;
// Every match's: Secure Stadiums keeps a player who comes back from starting
// the wind (issue #283). A recording from before that fix does not have it,
// and its replay starts the wind as its match did (mscharged_tweak_secure_wind,
// tweak patch 0147).
constexpr unsigned kSecureWind = 1u << MSCHARGED_TWEAK_SECURE_WIND;
// A recording shorter than a second (a match left at once) is not kept.
constexpr std::uint32_t kShortestSteps = 50;
// The memory a recording reserves when its match begins, so that the match
// allocates none: an hour of a network match with changing inputs fits.
constexpr std::size_t kReservedStreamBytes = 4u << 20;
// Finished recordings the host has not taken yet; the oldest go past this.
constexpr std::size_t kMostWaiting = 8;
// A replay whose match takes no step for this many seconds while it has steps
// left has stopped: its match ended before the recording did (it played
// differently), or waits for screens a replay does not have.
constexpr double kStalled = 20.0;
constexpr double kStalledInScene = 45.0; // a goal's celebration and its replay take none either
// A set's later game from before recordings said what the games before it left
// (Setup::left): a replay that first differs within this many steps (30 s)
// starts again with something else left, at most this many tries.
constexpr std::uint32_t kAgainWithin = 1500;
constexpr int kMostTries = 4;
// A replay waits at most this many steps' time (10 s) for what this computer
// still loads (StillLoading) before it goes on anyway, then at its own pace,
// one step a tick, never faster, until the load is done.
constexpr int kMostLoadWait = 500;
// The steps each speed adds to the router's one per step: paused (-1: none),
// normal, twice and four times as fast.
constexpr int kExtraSteps[4] = {-1, 0, 1, 3};
// The live stream's ring (live_ring.h): minutes of a match even when the host
// takes nothing for a while.
constexpr std::size_t kLiveRingBytes = 1u << 18;
// A live replay plays a moment behind the stream, which comes unevenly: the
// players' games send their steps once both have them (every 100 ms, later
// when an input came late: up to a second or more), a little slower than 50
// a second on the whole, and none while a cutscene plays. So the replay keeps
// about kLiveCushion steps in hand and follows the stream's pace by how fast
// its steps run (the fixed update's clock, mscharged_tweak_replay_rate):
// down to kLiveSlowest with less in hand, up to kLiveFastest with more, eased,
// never by holding or doubling steps. After it ran out it waits until
// kLiveRefill have arrived (it never reads a step that has not arrived
// whole). From kTurboFrom on (a spectator who came late, or a stream that
// stood still) it catches up as fast as this computer can (turbo), until it
// is less than kTurboUntil behind.
constexpr int kLiveCushion = 100;     // 2 s
constexpr int kLiveRefill = 50;       // 1 s
constexpr float kLiveSlowest = 0.8f;
constexpr float kLiveFastest = 1.25f;
constexpr int kTurboFrom = 250;       // 5 s: turbo
constexpr int kTurboUntil = 150;      // 3 s
// A spectator who comes to a game that kicked off at most kFromKickoff steps
// ago sees it from its kickoff on, with its sound: no turbo, up to kLiveFastest
// times as fast, until it has caught up (issue #287: a spectator's game loads
// after the players' did, and turbo rushed past their first plays).
constexpr int kFromKickoff = 2250;    // 45 s
// Turbo: a fixed update's tick takes steps until they have taken their share
// of the time, kTurboShare, measured as they run: three times what the rest
// (the picture, the program) took since the last step, so a slower computer
// takes fewer and still draws, and a tick that follows another at once (the
// update catching up with its clock after a slow frame) takes one step, as a
// match does; at most kTurboMostBurst in one tick. It leaves kLiveCushion
// steps ahead.
constexpr double kTurboShare = 0.75;
constexpr double kTurboMostBurst = 0.1; // seconds
// A turbo that begins more than kCatchUpFrom behind (a spectator who joined a
// match under way for longer than kFromKickoff) hides the match behind the
// host's catch-up screen: the frames draw nothing
// (mscharged_tweak_draws_nothing), so the steps take kCatchUpShare of the
// time, and they record the frames of the goal replays only from kRecordFrom
// behind on (the game keeps the last 8 s or so of them).
constexpr int kCatchUpFrom = 1500;  // 30 s
constexpr int kRecordFrom = 500;    // 10 s
constexpr double kCatchUpShare = 0.95;
constexpr int kTurboMostSteps = 4000;   // in one tick (80 s of a match)
// Meanwhile the parts of cutscenes a player may skip are skipped, and the
// wipes before and after them (the match stands still) run this many times
// faster.
constexpr float kTurboWipeSpeed = 8.0f;
// The effects (particles) age with the match's time in a replay faster than
// it, at most this much in a frame (in updates of 0.1 s).
constexpr float kMostEffectsTime = 10.0f; // seconds
// What a frame's tasks get while the replay is paused (tweak patch 0155), in
// seconds: too little to see, but speeds are worked out by dividing by it.
constexpr float kPausedTime = 1e-6f;
// A blend's time that ends every blend of the sound's effects (the game's take
// a second at most).
constexpr float kSoundBlended = 60.0f; // seconds
// The whole steps of a live stream are counted as they arrive, at most this
// many at a look (a spectator who came late has them counted in a few).
constexpr int kMostCounted = 8192;
using SteadyClock = std::chrono::steady_clock;

// [replays] record (the host, before original main).
bool sRecordEnabled = true;
// Online matches are recorded for the server whatever this PC keeps
// (charged_configure_online_replays).
bool sRecordOnline = false;
// The match being recorded, and the machine of the packet being written.
StreamWriter sWriter;
int sWriteMachine = 0;
bool sDifficultyPending = false;
// The match recorded is a network match: the rollback hands its steps over.
bool sNetwork = false;
std::vector<Bytes, MallocAllocator<Bytes>> sFinished;

// The live stream of an online match being recorded ([replays] record, while
// online.server is set): each step goes to the ring as it is written, for the
// host's sender. Nothing waits: a step that does not fit stops the live stream
// of that match (sLiveBroken), never the match or its recording.
bool sLiveEnabled = false;
LiveRing<kLiveRingBytes> sLive;
std::uint32_t sLiveStream = 0;      // the network matches recorded so far
bool sLiveBegun = false;            // the match's kLiveBegin is in the ring
std::size_t sLiveSent = 0;          // its steps' bytes in the ring
Bytes sLiveStart;                   // its start in the ring, when that went before the kickoff
std::atomic<std::uint32_t> sLiveBroken{0}; // the stream that stopped (its number), 0 none
// The host's numbers of the module's online series (charged_name_online_series):
// a recording names its series as the reports do.
struct SeriesName
{
    unsigned module_series = 0;
    std::uint64_t number = 0;
};
SeriesName sSeriesNames[4];
unsigned sSeriesOfRecording = 0; // the module's series of the match recorded, 0 not known

// The replay to play: its stream, read in place.
Bytes sReplay;
StreamReader sReader;
bool sPlaying = false;   // a replay was handed over
bool sStartTaken = false; // the title took it
bool sStarted = false;   // its match began loading
bool sFinishedPlaying = false;
int sReadMachine = 0;
std::atomic<int> sSpeed{0}; // -1 paused, 0 normal, 1 twice, 2 four times as fast
ChargedReplayStatus sStatus{};
// A replay set the match's simulation profile and the set's tweaks: put the
// module's own back at its end.
bool sReplayRules = false;
bool sReplayDefencePriority = false; // the replay was recorded with it (kDefencePriority)
bool sReplayRespawnWind = false;     // the replay was recorded before kSecureWind
// What the game counted in the replay's match (tweak patch 0085), once it
// finished; `kept` 0 before.
MatchStats sPlayedStats;
// A watched set's next game was handed over (charged_next_live_replay): the
// game leaves the finished one for its title, which starts the next.
bool sBackToTitle = false;
// A live replay whose first game has not begun (a tournament set watched
// before it, charged_await_live_replay): the game waits at its title.
bool sAwaitingFirst = false;
// Watching inside the running game (charged_begin_watch: a program without a
// second window, the Switch's): matches start from the main menu and go back
// to it instead of the title, and what they set in the player's own game is
// put back each time.
struct OwnGame
{
    GameplaySettings gameplay, current;
    CheatSettings cheats;
    BasicGameInfo teams;
    GameInfoSlotEntry stats[4];
    int difficulty[2] = {};
    bool saves = false;
    unsigned tweaks = 0;
    mscharged::platform::TrainingTweakState training;
};
struct
{
    bool on = false;
    bool leaving = false; // on the way from a match to the main menu
    bool ending = false;  // the watching ends there (charged_end_watch)
    std::optional<OwnGame> own;
} sWatch;
// The recording noted what its match carried from its set's games before it
// (the series' games won, what they left) at its first step; the replay set it
// as its first step began.
bool sCarriedNoted = false;
bool sCarriedSet = false;
// A recording that does not say what they left: the try this is (LeftOnTry),
// the step each try first differed at, and whether the last try's answer
// stands. Another try starts the replay again (wanted: at the host's next
// look) in its match, which must be one loaded for it.
int sTry = 0;
std::uint32_t sTryDiffers[kMostTries] = {};
bool sTried = false;
bool sAgainWanted = false;
bool sAgain = false;
bool sOwnMatch = false;
// The game's post-game wanted to go on from the replay's match (logged once).
bool sHeldAtEnd = false;
// The winners' animation at the match's end (WinnersPlay): whether it began,
// whether it is over, and since when the match is at its end.
struct
{
    bool noticed = false, began = false, seen = false, over = false;
    std::uint32_t step = 0;    // the match's when it ended (or another scene did)
    double waited = 0.0;       // seconds since then,
    double finished = 0.0;     // those of them since the replay's last step,
    double all = 0.0;          // and since the match ended, but for the viewer's pauses
} sWinners;
// A replay's match is loaded (from its start until the game leaves it for the
// front end); its post-game reached ContinuePostGame; a watched set's next
// game goes on in it, as its players' game did (RematchGame), and the host's
// looks it has waited for that. A replay copies the setup before the next.
bool sReplayMatch = false;
bool sAtPostGame = false;
bool sNextInMatch = false;
double sNextWait = 0.0;
// For the log: when the replay's match ended, and when its post-game went on.
SteadyClock::time_point sPlayEnded{}, sPostGameAt{};
constexpr double kMostNextWait = 30.0; // seconds
Setup sPreviousSetup;
// A live replay: its stream arrives while it plays (the host's reader thread
// writes past sLiveSize, then publishes it), in a buffer that never moves.
bool sLiveReplay = false;
// The live replay's game is one of a tournament set's recording (it came whole
// from its kept replay): it plays at its own pace, as a replay file does, not
// the stream's, and with its players' cutscene skips from its setup.
bool sLiveRecorded = false;
bool sLiveFile = false; // it came from a replay file the player opened
std::uint8_t* sLiveBuffer = nullptr;
std::size_t sLiveCapacity = 0;
std::atomic<std::size_t> sLiveSize{0};
std::atomic<bool> sLiveComplete{false};
bool sLiveBuffering = true; // waiting for kLiveRefill (at its start, after it ran out)
float sLiveRate = 1.0f;     // how fast its steps run now (mscharged_tweak_replay_rate)
// The steps the replay had read at the host's last look, and its looks since.
std::uint32_t sProgressStep = 0;
double sStalled = 0.0; // seconds
// The steps the replay has waited for this computer's loading (StillLoading).
int sLoadWait = 0;
// Live: a reader of its own at the end of the whole steps that have arrived
// (its Step() counts them), and whether the replay catches up in turbo.
StreamReader sArrived;
bool sTurbo = false;
// It plays from the kickoff at its own pace, behind the stream (kFromKickoff).
bool sFromKickoff = false;
// It hides the match behind the catch-up screen (kCatchUpFrom): from a turbo
// that began that far behind, or from before its first step when the match
// it joined was that far ahead; sHidesMatch while the screen shows.
bool sCatchUp = false;
bool sHidesMatch = false;
// The steps behind at the start of the current tick, and the step it began at.
std::uint32_t sTickBehind = 0, sTickFrom = 0;
// Turbo: the time its steps may still take (seconds, below 0 after a long
// step), when its last step ended (or its tick began), and whether a tick of
// it runs; its start and how far the replay had read then.
double sTurboTime = 0.0;
SteadyClock::time_point sStepEnded{};
bool sTurboTick = false;
SteadyClock::time_point sTurboBegan{};
std::uint32_t sTurboFromStep = 0;
// For its log: the time its steps took, how many, and the ticks it waited
// for this computer's loading.
double sTurboStepSeconds = 0.0;
double sTurboStillSeconds = 0.0; // between its ticks for longer than a frame: cutscenes, loading
std::uint32_t sTurboSteps = 0;
std::uint32_t sTurboHeldTicks = 0;
// The effects (tweak patch 0089): how far the replay had read at their last
// update, and how many times faster than its match it plays now (0 while it
// catches up: their time is then its steps').
std::uint32_t sEffectsStep = 0;
float sEffectsSpeed = 1.0f;

// The cutscenes' streams wait for a paused replay (HoldCutsceneSounds).
bool sCutsceneSoundsHeld = false;

// Cutscenes (tweak patch 0072): the part of one a player may skip now (-1
// none), how long it has played, whether the test or the replay pressed in it,
// and whether its press was noted.
int sPart = -1;
float sPartTime = 0.0f;
bool sPartPressed = false;
bool sPartNoted = false;
// A replay: the parts of cutscenes its players skipped, by number, each as
// when (hundredths of a second into it) plus one; 0 not skipped. The live
// replay's reader thread adds those the server passes on.
constexpr int kMostParts = 512;
std::atomic<std::uint32_t> sSkipAt[kMostParts];

GameInfoManager* Info()
{
    return GameInfoManager::Instance();
}

// What this computer still loads that the recorded match had loaded by then:
// a disc read into the game's memory, or a cutscene's animations. A network
// match's replay starts a cutscene once the recorded machines said theirs was
// loaded (Presentation::PlayNis), with whatever has arrived here: running
// faster than the disc reads, it started one before its animations had, and
// crashed on them (cPN_SAnimController without its cSAnim).
bool StillLoading()
{
    if (mscharged::platform::CurrentGameByteProducers().pending) return true;
    if (!g_pGame) return false;
    for (Nis* nis : NisPlayer::Instance()->mLoaded)
        if (nis && nis->mScriptStarted && nis->IsLoading()) return true;
    return false;
}

// RECHARGED_TEST_CUTSCENE_SKIP: the seconds after which the local player
// skips every part of a cutscene, as if pressed (tests of the players' side);
// below 0 off.
float TestSkipAfter()
{
    static const float after = [] {
        const char* value = std::getenv("RECHARGED_TEST_CUTSCENE_SKIP");
        if (!value || !*value) return -1.0f;
        char* end = nullptr;
        const float seconds = std::strtof(value, &end);
        return end != value && seconds >= 0.0f && seconds < 600.0f ? seconds : -1.0f;
    }();
    return after;
}

void ClearSkips()
{
    for (auto& at : sSkipAt) at.store(0, std::memory_order_relaxed);
}

// A part a replay's players skipped `after` hundredths of a second into it;
// the first word on it stays.
void NoteSkip(unsigned part, unsigned after)
{
    if (part >= unsigned(kMostParts)) return;
    std::uint32_t none = 0;
    sSkipAt[part].compare_exchange_strong(none, std::min(after, 65535u) + 1, std::memory_order_relaxed);
}

// A recorded game's skips are in its setup (its kept replay's, written at
// its end), not beside its stream.
void NoteRecordedSkips()
{
    if (!sLiveRecorded) return;
    const Setup& setup = sReader.GetSetup();
    for (unsigned n = 0; n < setup.skip_count; ++n) NoteSkip(setup.skips[n].section, setup.skips[n].after);
}

void Log(const char* text)
{
    std::fprintf(stderr, "Replay: %s\n", text);
}

void SetError(const std::string& error)
{
    std::snprintf(sStatus.error, sizeof sStatus.error, "%s", error.c_str());
}

// A replay is to play from its start: nothing of it has played yet.
void ResetPlay()
{
    sPlaying = true;
    sStartTaken = sStarted = sFinishedPlaying = false;
    sReadMachine = 0;
    sStatus = ChargedReplayStatus{};
    sStatus.playing = 1;
    sPlayedStats = MatchStats{};
    sLiveBuffering = true;
    sLiveRate = 1.0f;
    sProgressStep = 0;
    sStalled = 0.0;
    sLoadWait = 0;
    sTurbo = sCatchUp = sHidesMatch = sFromKickoff = false;
    sTickBehind = sTickFrom = 0;
    sTurboTime = 0.0;
    sStepEnded = {};
    sTurboTick = false;
    sEffectsStep = 0;
    sEffectsSpeed = 1.0f;
    sPart = -1;
    sPartTime = 0.0f;
    sPartPressed = sPartNoted = false;
    sCarriedSet = false;
    sAgainWanted = false;
    sHeldAtEnd = false;
    sWinners = {};
}

// A replay was handed over (sReader holds it).
void BeginPlay()
{
    ResetPlay();
    sTry = 0;
    sTried = sAgain = false;
    ClearSkips();
}

// The module's own rules again, after a replay's.
void EndRules()
{
    if (!sReplayRules) return;
    mscharged_sim_reset_profile();
    mscharged_competitive_replay(false, 0);
    mscharged_competitive_game_resume(nullptr, 0.0f);
    sReplayRules = sReplayDefencePriority = sReplayRespawnWind = false;
}

// The rules a replay's match plays by: the recorded tweaks (the viewer's own
// for the look), a network match's simulation profile and a set's tweaks
// until it ends, where a game that went on from one that broke off started
// (tweak patch 0080; any other from 0-0), and Training's settings.
void ApplyRules(const Setup& setup)
{
    mscharged::platform::SetEnabledTweaks((setup.tweaks & ~kViewerTweaks)
                                          | (mscharged::platform::EnabledTweaks() & kViewerTweaks));
    if (setup.sim_profile) mscharged_sim_set_profile(setup.sim_profile);
    mscharged_competitive_replay(true, setup.set_tweaks);
    sReplayDefencePriority = ((setup.tweaks | setup.set_tweaks) & kDefencePriority) != 0;
    sReplayRespawnWind = (setup.tweaks & kSecureWind) == 0;
    const int scores[2] = {setup.start_score[0], setup.start_score[1]};
    mscharged_competitive_game_resume(setup.resumes ? scores : nullptr, setup.start_seconds);
    sReplayRules = true;
    mscharged::platform::TrainingTweakState training;
    training.item = setup.training_item;
    training.item_count = setup.training_item_count;
    training.item_giant = setup.training_item_giant != 0;
    training.away_fielders = setup.training_away_fielders;
    training.away_goalie = setup.training_away_goalie != 0;
    training.away_skill = setup.training_away_skill;
    training.play_away = setup.training_play_away != 0;
    training.skip_goal = setup.training_skip_goal != 0;
    mscharged::platform::SetTrainingTweakState(training);
}

// Whether `next` is the game after `previous` of one set in one match: the
// game's players play it on in the same match (RematchGame), with what the
// match kept from the games before (only the seed and the inputs are new).
bool NextInMatch(const Setup& previous, const Setup& next)
{
    if (next.series_game != previous.series_game + 1 || previous.series_game < 1) return false;
    if (next.stadium != previous.stadium || next.home_team != previous.home_team
        || next.away_team != previous.away_team || next.mode != previous.mode)
        return false;
    for (int slot = 0; slot < 3; ++slot)
        if (next.home_sidekicks[slot] != previous.home_sidekicks[slot]
            || next.away_sidekicks[slot] != previous.away_sidekicks[slot])
            return false;
    return std::memcmp(next.settings, previous.settings, sizeof next.settings) == 0
        && std::memcmp(next.settings_flags, previous.settings_flags, sizeof next.settings_flags) == 0
        && std::memcmp(next.cheats, previous.cheats, sizeof next.cheats) == 0;
}

// A game that ended (or was left) during a slow motion leaves its sound's low
// pitch and filter on: only the slow motion's own end takes them off, and the
// next game (cGame::BeginGame) starts at full speed without it.
void EndSlowMotionSound()
{
    // (0 until the first game set it.)
    const float speed = FixedUpdateTask::GetTargetTimeScale();
    if (speed <= 0.0f || speed >= 1.0f) return;
    FixedUpdateTask::SetTimeScale(1.0f);
    const u32 slowMotion = nlStringLowerHash("Slow-mo_Captain_Hit");
    ApplyAudioTransition(&slowMotion, true, nullptr);
    Log("the game before this one ended in a slow motion: its sound is back to normal");
}

// The replay sReader holds starts in the match that is loaded, with the
// resets of NetworkSession::RematchGame and the recording's seed and setup
// (PlaybackRecordedGame) in place of a new seed.
void BeginInMatch()
{
    EndSlowMotionSound();
    glxSwapSetBlack(true);
    GetFixedUpdateTask()->Reset();
    OnInputSessionReset();
    gNetworkInputRecording->Reset(0);
    gNetworkSyncState->Reset(0);
    GetInputRouter()->Reset(0);
    gInputManager->Reset();
    ApplyRules(sReader.GetSetup());
    gNetworkInputRecording->mPlaybackEnabled = true;
    sStarted = true;
    sStatus.started = 1;
    PlaybackRecordedGame();
    mscharged_tweak_replay_difficulty();
    FEMusic::StopStream();
    g_pGame->BeginGame(true, false);
}

// The set's next game goes on in the replay's match where its post-game goes
// on (ContinuePostGame): as the players' game did, but from its recording.
void GoOnInMatch()
{
    char line[160];
    const SteadyClock::time_point now = SteadyClock::now();
    std::snprintf(line, sizeof line,
                  "the set's next game goes on in this match, as its players' did (the post-game went on %.1f s "
                  "after the last game's end, the next game %.1f s after that)",
                  std::chrono::duration<double>(sPostGameAt - sPlayEnded).count(),
                  std::chrono::duration<double>(now - sPostGameAt).count());
    sNextInMatch = sAtPostGame = false;
    sNextWait = 0;
    sOwnMatch = false;
    StatsTracker::Instance()->ResetCurrentStats();
    FrontEnd::ExitWinnerScreen();
    BeginInMatch();
    FrontEnd::m_bGameOver = false;
    Log(line);
}

bool InMatch()
{
    const nlTaskManager* tasks = nlTaskManager::m_pInstance;
    return tasks && (tasks->mCurrentState & (TASK_PAUSED | TASK_GAMEPLAY | TASK_REPLAY | TASK_NIS));
}

// The replay's match is left for the title, where the next replay starts
// (tweak patch 0106); for the main menu while watching inside the running game.
void LeaveForTitle()
{
    sReplayMatch = sAtPostGame = sNextInMatch = false;
    if (!sWatch.on) sBackToTitle = true;
    if (!InMatch() || (sWatch.on && sWatch.leaving)) return;
    sWatch.leaving = sWatch.on;
    // (From a match with its own way back: that is the captains' choice.)
    if (sWatch.on) Info()->mFrontEndReturnMode = 0;
    FrontEnd::ReturnToFE();
}

// What a replay's match sets in the player's own game: kept as the watching
// begins, put back as the game returns to the main menu.
void KeepOwnGame()
{
    const GameInfoManager* info = Info();
    OwnGame& own = sWatch.own.emplace();
    own.gameplay = info->mUserInfo.mGameplayOptions;
    own.cheats = info->mUserInfo.mCheatOptions;
    own.current = info->mCurGameGameplayOptions;
    own.teams = *info->mGameInfo[GameInfoManager::GM_FRIENDLY];
    std::copy(std::begin(info->mUserStats), std::end(info->mUserStats), own.stats);
    std::copy(std::begin(info->mCurrentDifficulty), std::end(info->mCurrentDifficulty), own.difficulty);
    own.saves = SaveEnabled;
    own.tweaks = mscharged::platform::EnabledTweaks();
    own.training = mscharged::platform::GetTrainingTweakState();
}

void PutOwnGameBack()
{
    if (!sWatch.own) return;
    const OwnGame& own = *sWatch.own;
    GameInfoManager* info = Info();
    info->mUserInfo.mGameplayOptions = own.gameplay;
    info->mUserInfo.mCheatOptions = own.cheats;
    info->mCurGameGameplayOptions = own.current;
    *info->mGameInfo[GameInfoManager::GM_FRIENDLY] = own.teams;
    std::copy(std::begin(own.stats), std::end(own.stats), info->mUserStats);
    std::copy(std::begin(own.difficulty), std::end(own.difficulty), info->mCurrentDifficulty);
    SaveEnabled = own.saves;
    g_bTrainingMatch = false;
    // (The viewer's own may have changed meanwhile.)
    mscharged::platform::SetEnabledTweaks((own.tweaks & ~kViewerTweaks)
                                          | (mscharged::platform::EnabledTweaks() & kViewerTweaks));
    mscharged::platform::SetTrainingTweakState(own.training);
}

// The running game is the player's own again.
void StopWatching()
{
    sPlaying = sStartTaken = sStarted = sFinishedPlaying = sAgainWanted = false;
    sLiveReplay = sLiveRecorded = sLiveFile = sAwaitingFirst = false;
    sLiveComplete.store(true, std::memory_order_release); // no more of its stream
    sTurbo = sTurboTick = sCatchUp = sHidesMatch = false;
    sStatus = ChargedReplayStatus{};
    sWatch.on = sWatch.leaving = sWatch.ending = false;
    sWatch.own.reset();
    Log("the watching is over");
}

// What the loaded match has left of the games before (kLeft's bits), -1
// before it has loaded; and the same put into it.
int LeftInMatch()
{
    const ChainChomp* chomp = gNPCManager ? gNPCManager->mpChainChomp : nullptr;
    const FakeBallWorld* ball = FakeBallWorld::mpPredictWorld;
    if (!chomp || !ball) return -1;
    return (chomp->mpAvoidable ? kLeftChomp : 0) | (ball->mbCacheReachedGoalLine ? kLeftGoalLine : 0);
}

void LeaveInMatch(int left)
{
    const int has = LeftInMatch();
    if (has < 0 || left < 0) return;
    ChainChomp* chomp = gNPCManager->mpChainChomp;
    if ((left & kLeftChomp) && !(has & kLeftChomp))
        chomp->mpAvoidable = new (8, false) AvoidablePowerup(chomp);
    else if (!(left & kLeftChomp) && (has & kLeftChomp))
    {
        delete chomp->mpAvoidable;
        chomp->mpAvoidable = nullptr;
    }
    FakeBallWorld::mpPredictWorld->mbCacheReachedGoalLine = (left & kLeftGoalLine) != 0;
    if (!left) return;
    char line[160];
    std::snprintf(line, sizeof line, "the set's games before this one left%s%s%s",
                  left & kLeftChomp ? " a Chain Chomp's obstacle" : "", left == kLeftAll ? " and" : "",
                  left & kLeftGoalLine ? " the predicted ball at the goal line" : "");
    Log(line);
}

// A set's later game; and whether a recording may be one (the first
// recordings of offline matches do not say).
bool LaterGame(const Setup& setup)
{
    return setup.series_game > 1 || setup.series_won[0] > 0 || setup.series_won[1] > 0;
}

bool MayBeLaterGame(const Setup& setup)
{
    return LaterGame(setup) || (!setup.series_game && setup.series_won[0] < 0);
}

bool European(const Setup& setup)
{
    return ((setup.sim_profile ? setup.sim_profile : MSCHARGED_SIM_NATIVE) & MSCHARGED_SIM_EUROPE) != 0;
}

// A recording that does not say what its match had left: how many tries there
// are, and what each plays with. The goal line's, in Europe, stays true from
// a game's first ball that went there, so a later game has it as a rule.
int Tries(const Setup& setup)
{
    return setup.left >= 0 || !MayBeLaterGame(setup) ? 1 : European(setup) ? kMostTries : 2;
}

int LeftOnTry(const Setup& setup, int number)
{
    if (setup.left >= 0) return setup.left;
    int left = LaterGame(setup) && European(setup) ? kLeftGoalLine : 0;
    if (number & 1) left ^= kLeftChomp;
    if (number & 2) left ^= kLeftGoalLine;
    return left;
}

// A replay differs from its recording for the first time: early in a match
// that may have had something else left, the next try starts it again; after
// the last try, the one that went furthest.
void TryAgain()
{
    const Setup& setup = sReader.GetSetup();
    const int tries = Tries(setup);
    if (sTried || !sOwnMatch || tries < 2 || sReader.Step() > kAgainWithin) return;
    sTryDiffers[sTry] = sReader.Step();
    int next = sTry + 1;
    if (next == tries)
    {
        sTried = true;
        next = int(std::max_element(sTryDiffers, sTryDiffers + tries) - sTryDiffers);
    }
    sAgainWanted = next != sTry;
    sTry = next;
}

// A recording's first step: what its match carries from its set's games
// before it. What they left; and the games each side had won in the series so
// far (a set's games are one series of the game's), which its replay starts
// from: the match's loading counts from 0-0
// (StatsTracker::SetBasicGameInfoPointer), after the recording began.
void NoteCarried()
{
    if (sCarriedNoted) return;
    sCarriedNoted = true;
    sWriter.EditSetup().left = std::int16_t(LeftInMatch());
    const StatsTracker* tracker = StatsTracker::Instance();
    mscharged::platform::CupSeries cup;
    const bool inCup = Info()->IsInCupMode() && mscharged::platform::ReadCupSeries(cup);
    if (inCup) sWriter.EditSetup().series_game = cup.game;
    for (int side = 0; side < 2; ++side)
    {
        const int won = inCup ? cup.wins[side] : tracker ? tracker->GetNumGamesWon(side) : -1;
        sWriter.EditSetup().series_won[side] = std::int8_t(won >= 0 && won <= 9 ? won : -1);
    }
}

// The games of a replay's series, `recorded` in its setup. A cup's match has
// its settings' best of 3, which only the championship plays (series_game says
// so); replays before that said it too are a single game.
int SeriesGames(const Setup& setup, int recorded)
{
    return setup.mode == GameInfoManager::GM_CUP && !setup.series_game ? 1 : recorded;
}

// A replay's first step: the same in its match. One that went on from the
// game before has what its players' had; the series as its players had it, so
// that the game's own screens (a goal's, the winner's) count the games as they
// did.
void SetCarried()
{
    if (sCarriedSet) return;
    sCarriedSet = true;
    const Setup& setup = sReader.GetSetup();
    if (sOwnMatch || setup.left >= 0) LeaveInMatch(LeftOnTry(setup, sTry));
    StatsTracker* tracker = StatsTracker::Instance();
    if (!tracker || setup.series_won[0] < 0 || setup.series_won[1] < 0) return;
    tracker->mNumGamesWon[0] = setup.series_won[0];
    tracker->mNumGamesWon[1] = setup.series_won[1];
    if (setup.series_won[0] || setup.series_won[1])
    {
        char line[96];
        std::snprintf(line, sizeof line, "the series stood at %d-%d as the match began", setup.series_won[0],
                      setup.series_won[1]);
        Log(line);
    }
}

std::uint64_t SeriesNumber(unsigned moduleSeries)
{
    for (const SeriesName& name : sSeriesNames)
        if (moduleSeries && name.module_series == moduleSeries) return name.number;
    return 0;
}

// Bytes of the match's stream into the ring, in messages of at most
// kLiveMostData; false when one does not fit.
bool LiveData(const std::uint8_t* data, std::size_t size)
{
    for (std::size_t at = 0; at < size;)
    {
        const std::size_t part = size - at < kLiveMostData ? size - at : kLiveMostData;
        if (!sLive.Put(kLiveData, sLiveStream, data + at, std::uint32_t(part))) return false;
        at += part;
    }
    return true;
}

void StopLive()
{
    if (sLiveBroken.load(std::memory_order_relaxed) == sLiveStream) return;
    sLiveBroken.store(sLiveStream, std::memory_order_release);
    Log("the live stream of this match stopped: the program did not take it in time");
}

// The stream's start, once a match: its setup as it is now, without its steps
// and score. Before the kickoff (`before`), so that a spectator's game loads
// and shows the players' introduction while theirs do: for a match that loads,
// once its loading chose its rules (it carries nothing from another game); for
// a set's next game in the same match, once that began again (what it carries
// is there then). It waits for the reports' number of its series, which a
// spectator's server knows it by. Otherwise at the first step, once the match
// knows its series and game (online, from its kickoff on).
void BeginLive(bool before)
{
    if (!sLiveEnabled || !sNetwork || sLiveBegun || !sWriter.Active()
        || sLiveBroken.load(std::memory_order_relaxed) == sLiveStream)
        return;
    LiveBegin begin;
    int game = 0;
    bool again = false;
    if (before ? !ChargedOnlineComingGame(begin.module_series, game, begin.profile_id, again)
               : !ChargedOnlineRecordingGame(begin.module_series, game, begin.profile_id))
        return;
    const std::uint64_t series = SeriesNumber(begin.module_series);
    if (before && (!series || (!again && sDifficultyPending))) return;
    begin.game = std::uint32_t(game);
    Setup& setup = sWriter.EditSetup();
    sSeriesOfRecording = begin.module_series;
    setup.series_game = game;
    setup.series = std::int64_t(series);
    if (before && !again)
    {
        setup.left = 0;
        setup.series_won[0] = setup.series_won[1] = 0;
    }
    else if (before)
    {
        // Noted again at the first step.
        NoteCarried();
        sCarriedNoted = false;
    }
    Bytes start;
    sWriter.StartBytes(start, true);
    if (!sLive.Put(kLiveBegin, sLiveStream, &begin, sizeof begin) || !LiveData(start.data(), start.size()))
        return StopLive();
    sLiveBegun = true;
    sLiveSent = 0;
    sLiveStart.clear();
    if (!before) return;
    sLiveStart = std::move(start);
    Log(again ? "the live stream of the set's next game begins before its kickoff"
              : "the live stream of this match begins before its kickoff");
}

// After a network step (whole in the writer): the steps not in the ring yet.
void LiveStep()
{
    if (!sLiveEnabled || !sNetwork || sLiveBroken.load(std::memory_order_relaxed) == sLiveStream) return;
    BeginLive(false);
    if (!sLiveBegun) return;
    if (!sLiveStart.empty())
    {
        // What went before the kickoff is what the match kicked off with.
        Bytes start;
        sWriter.StartBytes(start, true);
        if (start != sLiveStart) Log("the live stream's start differs from the match's kickoff");
        sLiveStart.clear();
    }
    const Bytes& steps = sWriter.StepBytes();
    if (steps.size() <= sLiveSent) return;
    if (!LiveData(steps.data() + sLiveSent, steps.size() - sLiveSent)) return StopLive();
    sLiveSent = steps.size();
}

double Seconds(SteadyClock::duration duration)
{
    return std::chrono::duration<double>(duration).count();
}

// Live: the steps that have arrived whole since the last look, counted, and
// how many of them are ahead of the game's.
int LiveAhead()
{
    const std::size_t size = sLiveSize.load(std::memory_order_acquire);
    sReader.Grow(size);
    sArrived.Grow(size);
    sArrived.SkipWholeSteps(kMostCounted);
    const std::uint32_t read = sReader.Step();
    const int ahead = sArrived.Step() > read ? int(std::min(sArrived.Step() - read, std::uint32_t(1) << 30)) : 0;
    sStatus.behind = unsigned(ahead);
    return ahead;
}

// Whether the catch-up screen hides the match: while turbo runs for it, or
// before the first step of a match it joined far behind.
void UpdateHidesMatch()
{
    sHidesMatch = sCatchUp && sLiveReplay && !sLiveRecorded && sPlaying && !sFinishedPlaying && (sTurbo || !sReader.Step());
    sStatus.catch_up = sHidesMatch ? 1 : 0;
}

// The score's numbers (NumberDisplay, which the scoreboard follows) count a
// goal up a while after it, in real time, and one goal after the other: after
// a catch-up they show the match's score at once.
void ShowScoreNow()
{
    if (gpNumberDisplay && g_pTeams[0] && g_pTeams[1])
        gpNumberDisplay->SetScores(g_pTeams[0]->m_nScore, g_pTeams[1]->m_nScore);
}

// Whether the winners' animation at the match's end is still to play, or
// plays: the presentation's GameEnd... functions, which its goal replay
// (PlayHighlight) and the screens after the match follow. A match that ends
// without one waits a moment for it, in the match's own time, which the
// viewer's pauses and a stream that is late hold; one that broke off there
// may leave it waiting for its players. `passed`: seconds since the last call.
bool WinnersPlay(double passed)
{
    constexpr std::uint32_t kMostSteps = 150; // 3 s
    constexpr double kMostFinished = 3.0, kMostWaited = 15.0, kMostUnseen = 10.0, kMost = 45.0;
    if (sWinners.over) return false;
    if (!g_pGame || g_pGame->m_eGameState != GS_END_GAME) return false;
    const std::uint32_t step = sReader.Step();
    if (!sWinners.noticed) sWinners.noticed = true, sWinners.step = step;
    const char* function = GetPresentation()->mCurrentFunction;
    const bool plays = std::strncmp(function, "GameEnd", 7) == 0;
    if (plays) sWinners.began = true;
    if (plays && (nlTaskManager::m_pInstance->mCurrentState & TASK_NIS)) sWinners.seen = true;
    if (sSpeed.load(std::memory_order_relaxed) >= 0)
    {
        sWinners.all += passed;
        sWinners.waited += passed;
        if (sFinishedPlaying) sWinners.finished += passed;
    }
    // (Another scene of the match, a Mega Strike's, may end first.)
    if (!sWinners.began && function[0] && std::strcmp(function, "Idle") != 0)
    {
        sWinners.step = step;
        sWinners.waited = sWinners.finished = 0.0;
    }
    const bool comes = plays ? sWinners.seen || sWinners.finished < kMostUnseen
                             : !sWinners.began && step - sWinners.step < kMostSteps
                                   && sWinners.finished < kMostFinished && sWinners.waited < kMostWaited;
    if (comes && sWinners.all < kMost) return true;
    sWinners.over = true;
    char line[96];
    std::snprintf(line, sizeof line, "the match's end: %s %.1f s after it",
                  sWinners.seen ? "the winners' animation is over" : "no winners' animation", sWinners.all);
    Log(line);
    return false;
}

// Whether the viewer paused the replay and its match is on the screen, its
// winners' animation included: nothing in it moves on then (tweak patch 0155).
// One watched live has no pause.
bool StandsStill()
{
    return sPlaying && sStarted && (!sLiveReplay || sLiveRecorded) && sSpeed.load(std::memory_order_relaxed) < 0
        && (nlTaskManager::m_pInstance->mCurrentState & (TASK_GAMEPLAY | TASK_REPLAY | TASK_NIS)) != 0;
}

// Pauses the cutscenes' streams (their own music and voices, which would end
// before the scene does), at each update of the sound until the replay goes
// on, then lets them play on. The match's music, the crowd and everything else
// sounds meanwhile: a viewer sets their levels.
void HoldCutsceneSounds(bool hold)
{
    sCutsceneSoundsHeld = hold;
    if (!g_pAudioSystem) return;
    nlDLListIterator<XSoundHandle*> sounds;
    for (sounds = g_pAudioSystem->m_ActiveSoundList.Begin(); sounds.hasNext(); sounds.Step())
    {
        XSoundHandle* sound = *sounds;
        const auto* resource = reinterpret_cast<const AudioResourceLoadOwner*>(sound->m_Slot);
        const char* bank = resource && resource->m_Source && resource->m_Source->resource
            ? resource->m_Source->resource->name : nullptr;
        if (!bank || std::strcmp(bank, "STREAM_GEN_NIS") != 0) continue;
        if (!hold)
        {
            if (sound->m_State == SOUND_HANDLE_PAUSED) sound->Resume();
            continue;
        }
        if (sound->m_State != SOUND_HANDLE_PLAYING) continue;
        // One that is about to play cannot pause yet: at the next update.
        AudioSource* sources[16] = {};
        unsigned int count = 0;
        GetSoundSources(sound, sources, &count);
        bool plays = count > 0;
        for (unsigned int n = 0; n < count && n < 16; ++n)
            plays = plays && sources[n]->m_InternalState == AUDIO_SOURCE_PLAYING;
        if (plays) sound->Pause();
    }
}

// Why turbo ends.
enum class TurboEnd
{
    CaughtUp,
    Paused,
    Loading, // a load this computer waited kMostLoadWait for still runs
};

// Turbo begins, or ends.
void SetTurbo(bool on, TurboEnd why = TurboEnd::CaughtUp)
{
    if (on == sTurbo) return;
    sTurbo = on;
    sStatus.turbo = on ? 1 : 0;
    // The catch-up screen: for a turbo that begins far behind (or that the
    // screen already hid the match for, before its first step).
    sCatchUp = on && (sCatchUp || sStatus.behind > unsigned(kCatchUpFrom));
    UpdateHidesMatch();
    sTurboTime = 0.0;
    sStepEnded = {};
    sTurboTick = false;
    const SteadyClock::time_point now = SteadyClock::now();
    char line[256];
    if (on)
    {
        sTurboBegan = now;
        sTurboFromStep = sReader.Step();
        sTurboStepSeconds = sTurboStillSeconds = 0.0;
        sTurboSteps = sTurboHeldTicks = 0;
        std::snprintf(line, sizeof line, "catching up with the live match as fast as this computer can, %.1f s behind%s",
                      double(sStatus.behind) / 50.0, sCatchUp ? ", behind the catch-up screen" : "");
    }
    else if (why == TurboEnd::Paused)
        std::snprintf(line, sizeof line, "paused while catching up, %.1f s behind", double(sStatus.behind) / 50.0);
    else if (why == TurboEnd::Loading)
        std::snprintf(line, sizeof line, "stops catching up until this computer has loaded, %.1f s behind",
                      double(sStatus.behind) / 50.0);
    else
    {
        const double took = Seconds(now - sTurboBegan);
        const double played = double(sReader.Step() - sTurboFromStep) / 50.0;
        std::snprintf(line, sizeof line,
                      "caught up: %.1f s of the match in %.1f s (%.1f times as fast), %.1f s behind; %u fast steps took "
                      "%.1f s (%.2f ms each), %.1f s without steps (cutscenes, %.1f s of it loading)",
                      played, took, took > 0.0 ? played / took : 0.0, double(sStatus.behind) / 50.0, sTurboSteps,
                      sTurboStepSeconds, sTurboSteps ? 1000.0 * sTurboStepSeconds / sTurboSteps : 0.0,
                      sTurboStillSeconds, 0.02 * sTurboHeldTicks);
    }
    Log(line);
    if (!on) ShowScoreNow();
}

// A tick of turbo: its share of the time the rest took since the last step,
// and the steps it may take; mscharged_tweak_replay_tick_over ends it once
// they took that share.
int TurboTick(int ahead)
{
    const SteadyClock::time_point now = SteadyClock::now();
    if (sStepEnded != SteadyClock::time_point{})
    {
        const double rest = Seconds(now - sStepEnded);
        const double share = sCatchUp ? kCatchUpShare : kTurboShare;
        sTurboTime = std::min(sTurboTime + share / (1.0 - share) * rest, kTurboMostBurst);
        if (rest > 0.1) sTurboStillSeconds += rest;
    }
    sStepEnded = now;
    sTurboTick = true;
    sTickBehind = std::uint32_t(ahead);
    sTickFrom = sReader.Step();
    return std::clamp(ahead - kLiveCushion, 1, kTurboMostSteps);
}

// The replay ends: at its end, or once its last step played.
void FinishPlaying()
{
    if (sFinishedPlaying) return;
    sFinishedPlaying = true;
    sPlayEnded = SteadyClock::now();
    if (sTurbo) ShowScoreNow();
    sTurbo = sTurboTick = false;
    sStatus.turbo = 0;
    sCatchUp = false;
    UpdateHidesMatch();
    if (StatsPlayback()) sPlayedStats = StatsFinish();
    mscharged::platform::ReportParallelPosing();
    char line[200];
    std::snprintf(line, sizeof line, "played %u steps, %u of %u checksums matched%s%s", sReader.Step(),
                  sStatus.checked - sStatus.differences, sStatus.checked, sStatus.error[0] ? ": " : "",
                  sStatus.error);
    Log(line);
}

// The replay starts again in its match, on its next try (TryAgain).
void PlayAgain()
{
    const bool live = sLiveReplay;
    const std::uint32_t total = sStatus.total;
    std::string error;
    EndRules();
    if (!(live ? sReader.Open(sLiveBuffer, sLiveSize.load(std::memory_order_acquire), error)
               : sReader.Open(sReplay.data(), sReplay.size(), error)))
    {
        SetError(error);
        FinishPlaying();
        return;
    }
    ResetPlay();
    sAgain = true;
    sStatus.live = live ? 1 : 0;
    sStatus.total = total;
    StatsTracker::Instance()->ResetCurrentStats();
    BeginInMatch();
    Log("starts again: the set's games before this one may have left something in its match that it does not say");
}

// The match recorded ends: its stream waits for the host.
void FinishRecording()
{
    // The match's stats (none when nothing was recorded): the file keeps them.
    // Those of a replay that plays are its own (FinishPlaying).
    MatchStats stats = StatsPlayback() ? MatchStats{} : StatsFinish();
    if (sNetwork && sLiveBegun)
    {
        sWriter.Settle();
        LiveStep();
        if (sLiveBroken.load(std::memory_order_relaxed) != sLiveStream && !sLive.Put(kLiveEnd, sLiveStream, nullptr, 0))
            StopLive();
    }
    if (sNetwork && sSeriesOfRecording && !sWriter.EditSetup().series)
        sWriter.EditSetup().series = std::int64_t(SeriesNumber(sSeriesOfRecording));
    sNetwork = false;
    sLiveBegun = false;
    sSeriesOfRecording = 0;
    if (!sWriter.Active() && !sWriter.Broken())
    {
        sWriter.Clear();
        return;
    }
    char line[120];
    if (sWriter.Steps() < kShortestSteps)
    {
        std::snprintf(line, sizeof line, "the match was shorter than a second (%u steps), not kept", sWriter.Steps());
        Log(line);
        sWriter.Clear();
        return;
    }
    const bool broken = sWriter.Broken();
    if (stats.kept) sWriter.EditSetup().stats = stats;
    Bytes stream = sWriter.Finish();
    Setup setup;
    std::string error;
    ReadSetup(stream.data(), stream.size(), setup, error);
    std::snprintf(line, sizeof line, "recorded %u steps%s", setup.steps,
                  broken ? " (the recording stopped early: a step came out of order)" : "");
    Log(line);
    if (sFinished.size() >= kMostWaiting) sFinished.erase(sFinished.begin());
    sFinished.push_back(std::move(stream));
}

// The rules the match plays by, as the game holds them now: the gameplay
// settings and cheats, the mode, the tweaks as they act (online, the players'
// own are off: kOffOnline), a set's tweaks, the simulation profile and where a
// game that goes on from one that broke off starts.
void RefreshRules(Setup& setup)
{
    GameInfoManager* info = Info();
    const GameplaySettings& settings = info->mCurGameGameplayOptions;
    setup.settings[0] = settings.SkillLevel;
    setup.settings[1] = settings.GameLimitType;
    setup.settings[2] = settings.GameTime;
    setup.settings[3] = settings.GoalLimit;
    setup.settings[4] = settings.NumGames;
    const bool flags[7] = {settings.mHomePowerupsEnabled,  settings.mAwayPowerupsEnabled,
                           settings.mHomeMegastrikeEnabled, settings.mAwayMegastrikeEnabled,
                           settings.mHomeSkillshotEnabled,  settings.mAwaySkillshotEnabled,
                           settings.m_unk1A};
    for (int n = 0; n < 7; ++n) setup.settings_flags[n] = flags[n] ? 1 : 0;
    const CheatSettings* cheats = info->GetActiveRules();
    setup.cheats[0] = cheats->mCustomPowerups;
    setup.cheats[1] = cheats->mEnvironmentCheat;
    setup.cheats[2] = cheats->mPlayerCheat;
    setup.mode = info->mCurrentMode;
    setup.training = g_bTrainingMatch ? 1 : 0;
    setup.tweaks = (mscharged::platform::EnabledTweaks() & ~kDefencePriority) | kSecureWind;
    setup.online = info->IsOnline() ? 1 : 0;
    if (setup.online) setup.tweaks &= ~kOffOnline;
    setup.set_tweaks = mscharged_competitive_match_tweaks();
    setup.sim_profile = mscharged_sim_profile();
    int scores[2] = {0, 0};
    float seconds = 0.0f;
    setup.resumes = mscharged_competitive_game_start(scores, &seconds) ? 1 : 0;
    setup.start_score[0] = scores[0];
    setup.start_score[1] = scores[1];
    setup.start_seconds = seconds;
    // A set with a party numbers its players by party (tweak patch 0133).
    unsigned leaders = 0;
    const bool numbered = setup.online && ChargedPartyLeaders(leaders);
    setup.party_numbers = numbered ? 1 : 0;
    setup.party_leaders = numbered ? std::uint8_t(leaders) : 0;
}

// The match's setup as the game holds it once the loading chose it.
bool CaptureSetup(int localMachine, int machineCount, unsigned seed, const RecordedGameConfig& game, Setup& setup)
{
    setup.stadium = game.mStadium;
    setup.home_team = game.mHomeTeam;
    setup.away_team = game.mAwayTeam;
    for (int slot = 0; slot < 3; ++slot)
    {
        setup.home_sidekicks[slot] = game.mHomeSidekicks[slot];
        setup.away_sidekicks[slot] = game.mAwaySidekicks[slot];
    }
    setup.skill = game.mSkillLevel;
    setup.win_by = game.mWinBy;
    setup.game_time = game.mGameTime;
    setup.game_goals = game.mGameGoals;
    setup.best_series = game.mBestSeries;
    for (int pad = 0; pad < 16; ++pad) setup.playing_sides[pad] = game.mPlayingSides[pad];

    RefreshRules(setup);
    // The difficulty in effect now: a set's next game starts again in place
    // (NetworkSession::RematchGame), without the loading that chooses one
    // (mscharged_tweak_replay_difficulty, which notes it for a loaded match).
    setup.difficulty[0] = Info()->mCurrentDifficulty[0];
    setup.difficulty[1] = Info()->mCurrentDifficulty[1];
    const auto training = mscharged::platform::GetTrainingTweakState();
    setup.training_item = training.item;
    setup.training_item_count = training.item_count;
    setup.training_item_giant = training.item_giant;
    setup.training_away_fielders = training.away_fielders;
    setup.training_away_goalie = training.away_goalie;
    setup.training_away_skill = training.away_skill;
    setup.training_play_away = training.play_away;
    setup.training_skip_goal = training.skip_goal;
    setup.seed = seed;
    setup.local_machine = localMachine;
    setup.machine_count = machineCount;
    for (int machine = 0; machine < machineCount && machine < kMaxMachines; ++machine)
    {
        const auto* peer = g_pNetworkSessionBase ? g_pNetworkSessionBase->GetPeer((s8)machine) : nullptr;
        if (!peer) return false;
        setup.player_counts[machine] = int(peer->mPlayerCount);
    }
    return true;
}
} // namespace

int ChargedReplayPlayerNumber(int machine, int channel)
{
    if (!mscharged_tweak_replay_playing()) return -1;
    return mscharged::replay::PartyPlayerNumber(sReader.GetSetup(), machine, channel);
}

namespace mscharged::replay
{
bool RecordingNetworkMatch()
{
    return sNetwork && sWriter.Active();
}

void NoteNetworkMatchStart()
{
    NoteCarried();
}

void RecordNetworkStep(std::uint32_t before_frame, std::uint32_t checksum, std::uint32_t seed, int machine_count,
                       const NetworkStepMachine* machines)
{
    if (!RecordingNetworkMatch()) return;
    for (int machine = 0; machine < machine_count; ++machine)
    {
        const NetworkStepMachine& step = machines[machine];
        sWriter.Header(machine, step.remap, checksum, before_frame, seed, unsigned(step.events), 0);
        for (int event = 0; event < step.events; ++event)
        {
            // DetermDataEvent: its size, three bytes of padding, its data.
            const std::uint8_t* raw = step.event_data[event];
            sWriter.Event(raw + 4, raw[0] <= kNetworkEventSize - 4 ? raw[0] : kNetworkEventSize - 4);
        }
        for (int player = 0; player < step.players; ++player)
            sWriter.Record(machine, player, step.records[player], step.states[player]);
    }
    // The score as the match goes on (the teams are gone when it ends).
    if (g_pTeams[0] && g_pTeams[1])
    {
        sWriter.EditSetup().score[0] = g_pTeams[0]->GetScore();
        sWriter.EditSetup().score[1] = g_pTeams[1]->GetScore();
    }
    StatsStep();
    sWriter.Settle();
    LiveStep();
}
} // namespace mscharged::replay

extern "C" {
bool mscharged_tweak_replay_record_enabled(void)
{
    return (sRecordEnabled || sRecordOnline) && !sPlaying;
}

bool mscharged_tweak_replay_begin(int localMachine, int machineCount, unsigned int seed, const void* config,
                                  int configSize)
{
    FinishRecording();
    if ((!sRecordEnabled && !sRecordOnline) || sPlaying || !config || configSize < int(sizeof(RecordedGameConfig)))
        return false;
    GameInfoManager* info = Info();
    char line[120];
    // Offline matches the replay can start again: Domination and the Cup's,
    // which plays back as Domination with the recorded setup and difficulty.
    // Network matches with the rollback, which hands over their steps as all
    // their inputs arrive. The demo, the challenges and Strikers 101 have
    // state of their own, and Training is practice, kept by nobody (its
    // TRAINING OPTIONS change it as it plays, too). Training replays already
    // kept still play.
    const bool network = machineCount > 1 || info->IsOnline();
    // An online match goes to the server whether or not this PC keeps replays
    // (the host keeps no file of it then); any other only when it does.
    if (!sRecordEnabled && !(sRecordOnline && info->IsOnline())) return false;
    const bool offlineMode
        = info->mCurrentMode == GameInfoManager::GM_FRIENDLY || info->mCurrentMode == GameInfoManager::GM_CUP;
    if (network ? !mscharged_rollback_predicting() || machineCount < 2
                : machineCount != 1 || info->mIsInStrikers101Mode || !offlineMode || g_bTrainingMatch)
    {
        std::snprintf(line, sizeof line, "this match is not recorded (mode %d, %d machines%s)", info->mCurrentMode,
                      machineCount, info->IsOnline() ? ", online" : info->mIsInStrikers101Mode ? ", Strikers 101" : "");
        Log(line);
        return false;
    }
    Setup setup;
    if (!CaptureSetup(localMachine, machineCount, seed, *static_cast<const RecordedGameConfig*>(config), setup)
        || !sWriter.Begin(setup))
    {
        Log("this match is not recorded (its machines or players are out of range)");
        return false;
    }
    sWriter.Reserve(kReservedStreamBytes);
    sCarriedNoted = false;
    StatsBegin();
    std::snprintf(line, sizeof line, "recording the match (stadium %d, captains %d and %d%s)", setup.stadium,
                  setup.home_team, setup.away_team,
                  setup.training ? ", Training" : network ? ", every machine's inputs as they arrive" : "");
    Log(line);
    sWriteMachine = 0;
    sDifficultyPending = true;
    sNetwork = network;
    if (network)
    {
        ++sLiveStream;
        sLiveBegun = false;
        sLiveSent = 0;
        sLiveStart.clear();
        sSeriesOfRecording = 0;
    }
    // The rollback hands the steps over: the router's own writes of the
    // original netcode would come in between them.
    return !network;
}

void mscharged_tweak_replay_packet(int machine, unsigned short remap, unsigned int checksum, unsigned int frame,
                                   unsigned int seed, unsigned int events, unsigned int dataSize)
{
    if (!sWriter.Active()) return;
    NoteCarried();
    sWriteMachine = machine;
    sWriter.Header(machine, remap, checksum, frame, seed, events, dataSize);
    // The score as the match goes on (the teams are gone when it ends).
    if (g_pTeams[0] && g_pTeams[1])
    {
        sWriter.EditSetup().score[0] = g_pTeams[0]->GetScore();
        sWriter.EditSetup().score[1] = g_pTeams[1]->GetScore();
    }
    if (machine == 0) StatsStep();
}

void mscharged_tweak_replay_event(const void* data, int size)
{
    if (size >= 0) sWriter.Event(static_cast<const std::uint8_t*>(data), unsigned(size));
}

void mscharged_tweak_replay_data(const void* data, int size)
{
    if (size > 0) sWriter.Data(static_cast<const std::uint8_t*>(data), unsigned(size));
}

void mscharged_tweak_replay_input(int player, const void* record, unsigned char connected)
{
    sWriter.Record(sWriteMachine, player, static_cast<const std::uint8_t*>(record), connected);
}

void mscharged_tweak_replay_end(void)
{
    FinishRecording();
    if (sStarted && !sFinishedPlaying)
    {
        sFinishedPlaying = true;
        Log("the match left before the replay's end");
    }
    if (sFinishedPlaying) EndRules();
}

bool mscharged_tweak_replay_playing(void)
{
    return sPlaying && sStarted && !sFinishedPlaying;
}

bool mscharged_tweak_replay_read_start(unsigned int* seed, int* localMachine, int* machineCount, int* playerCounts,
                                       void* config, int configSize)
{
    if (!mscharged_tweak_replay_playing() || configSize < int(sizeof(RecordedGameConfig))) return false;
    const Setup& setup = sReader.GetSetup();
    RecordedGameConfig game;
    game.mStadium = setup.stadium;
    game.mHomeTeam = setup.home_team;
    game.mAwayTeam = setup.away_team;
    for (int slot = 0; slot < 3; ++slot)
    {
        game.mHomeSidekicks[slot] = setup.home_sidekicks[slot];
        game.mAwaySidekicks[slot] = setup.away_sidekicks[slot];
    }
    game.mSkillLevel = GameplaySettings::eSkillLevel(setup.skill);
    game.mWinBy = setup.win_by;
    game.mGameTime = setup.game_time;
    game.mGameGoals = setup.game_goals;
    game.mBestSeries = SeriesGames(setup, setup.best_series);
    for (int pad = 0; pad < 16; ++pad) game.mPlayingSides[pad] = setup.playing_sides[pad];
    std::memcpy(config, &game, sizeof game);
    *seed = setup.seed;
    *localMachine = setup.local_machine;
    *machineCount = setup.machine_count;
    for (int machine = 0; machine < kMaxMachines; ++machine) playerCounts[machine] = setup.player_counts[machine];
    // What the game counts in the match, for a spectator's results.
    StatsBegin(true);
    return true;
}

bool mscharged_tweak_replay_read_packet(int machine, unsigned int checksum, unsigned int frame, unsigned int seed,
                                        unsigned short* remap, unsigned int* events, unsigned int* dataSize)
{
    if (!mscharged_tweak_replay_playing()) return false;
    PacketHeader header;
    if (!sReader.Header(machine, header))
    {
        if (!sReader.Error().empty()) SetError(sReader.Error());
        FinishPlaying();
        return false;
    }
    sReadMachine = machine;
    sStatus.steps = sReader.Step();
    if (machine == 0) StatsStep();
    SetCarried();
    if (header.checkpoint || header.frame != frame)
    {
        ++sStatus.checked;
        if (header.frame != frame || header.checksum != checksum || header.seed != seed)
        {
            if (!sStatus.differences)
            {
                sStatus.first_difference = sReader.Step();
                char line[200];
                std::snprintf(line, sizeof line,
                              "step %u differs from the recording (frame %u/%u, checksum %08x/%08x, seed %08x/%08x)",
                              sReader.Step(), header.frame, frame, header.checksum, checksum, header.seed, seed);
                Log(line);
                TryAgain();
            }
            ++sStatus.differences;
        }
    }
    *remap = header.remap;
    *events = header.events;
    *dataSize = header.data_size;
    return true;
}

int mscharged_tweak_replay_extra_updates(void)
{
    sTurboTick = false;
    sEffectsSpeed = 1.0f;
    // The speed the host asked for, from this step on.
    const int speed = sSpeed.load(std::memory_order_relaxed);
    const int extra = kExtraSteps[(speed < -1 ? -1 : speed > 2 ? 2 : speed) + 1];
    // No step while this computer still loads (at most kMostLoadWait); after
    // that one step a tick until it has: a faster replay would run into what
    // it has not loaded (a cutscene's animations).
    bool loadOverdue = false;
    if (!StillLoading())
    {
        if (sLoadWait >= kMostLoadWait) Log("this computer has loaded what it waited for: the replay's pace is back");
        sLoadWait = 0;
    }
    else if (sLoadWait < kMostLoadWait)
    {
        if (++sLoadWait == kMostLoadWait)
            Log("this computer still loads after 10 s: the replay goes on at its own pace until it has");
        if (sTurbo) ++sTurboHeldTicks;
        return -1;
    }
    else
        loadOverdue = true;
    if (!sLiveReplay || sLiveRecorded)
    {
        const int steps = (loadOverdue ? std::min(extra, 0) : extra) + 1;
        sEffectsSpeed = float(std::max(steps, 1));
        return steps - 1;
    }
    // Live: the steps that have arrived whole set the pace.
    const bool complete = sLiveComplete.load(std::memory_order_acquire);
    const int ahead = LiveAhead();
    if (!ahead)
    {
        SetTurbo(false);
        if (!sLiveBuffering && !complete)
        {
            char line[96];
            std::snprintf(line, sizeof line, "the stream ran out at step %u: waits for a second of it", sReader.Step());
            Log(line);
        }
        sLiveBuffering = true;
        return complete ? 0 : -1; // its end (the router's read ends the replay), or waits
    }
    if (sLiveBuffering && ahead < kLiveRefill && !complete) return -1;
    sLiveBuffering = false;
    if (!sReader.Step())
    {
        sFromKickoff = ahead >= kTurboUntil && ahead <= kFromKickoff;
        if (sFromKickoff)
        {
            char line[120];
            std::snprintf(line, sizeof line, "plays the live match from its kickoff, %.1f s behind, until it has caught up",
                          double(ahead) / 50.0);
            Log(line);
        }
    }
    else if (sFromKickoff && (ahead < kTurboUntil || ahead > kFromKickoff + kTurboFrom))
    {
        sFromKickoff = false;
        if (ahead < kTurboUntil) Log("has caught up with the live match from its kickoff");
    }
    if (loadOverdue) SetTurbo(false, TurboEnd::Loading);
    else if (speed < 0 || ahead < kTurboUntil) SetTurbo(false, speed < 0 ? TurboEnd::Paused : TurboEnd::CaughtUp);
    else if (ahead > kTurboFrom && !sFromKickoff) SetTurbo(true);
    if (sTurbo)
    {
        sEffectsSpeed = 0.0f;
        return TurboTick(ahead) - 1;
    }
    // One step a tick (the viewer's speed keys are a file replay's): the
    // pace follows the stream through the clock (mscharged_tweak_replay_rate).
    int steps = extra + 1;
    if (loadOverdue) steps = std::min(steps, 1);
    steps = std::min(steps, ahead);
    sEffectsSpeed = float(std::max(steps, 1));
    return steps - 1;
}

float mscharged_tweak_replay_rate(void)
{
    // Only a live replay's clock: every other match runs as it always did.
    if (!sLiveReplay || sLiveRecorded) return 1.0f;
    float want = 1.0f;
    if (mscharged_tweak_replay_playing() && !sTurbo && !sLiveBuffering
        && !sLiveComplete.load(std::memory_order_relaxed))
    {
        const int ahead = int(std::min(sStatus.behind, 100000u));
        want = ahead < kLiveCushion
            ? 1.0f - (1.0f - kLiveSlowest) * float(kLiveCushion - ahead) / float(kLiveCushion)
            : std::min(kLiveFastest,
                       1.0f + (kLiveFastest - 1.0f) * float(ahead - kLiveCushion) / float(2 * kLiveCushion));
    }
    // Eased over a second or so, so that the pace changes unnoticed.
    sLiveRate += (want - sLiveRate) * 0.04f;
    return sLiveRate;
}

bool mscharged_tweak_replay_tick_over(void)
{
    if (!mscharged_tweak_replay_playing()) return false;
    // A step began a load (a cutscene's animations, a picture from the disc):
    // the steps after it wait from the next tick on (StillLoading), as they
    // would at a tick's start; a fast replay would play on into it.
    if (sLoadWait < kMostLoadWait && StillLoading())
    {
        sTurboTick = false;
        return true;
    }
    if (!sTurboTick) return false;
    // The step that just ended takes its time from the share.
    const SteadyClock::time_point now = SteadyClock::now();
    const double step = Seconds(now - sStepEnded);
    sTurboTime -= step;
    sTurboStepSeconds += step;
    ++sTurboSteps;
    sStepEnded = now;
    if (sTurboTime > 0.0) return false;
    sTurboTick = false;
    return true;
}

bool mscharged_tweak_draws_nothing(void)
{
    // A rollback's replay of a frame (rollback_engine.cpp), or a replay's
    // catch-up screen.
    return sHidesMatch || mscharged_rollback_resimulating();
}

bool mscharged_tweak_replay_skips_snapshot(void)
{
    // Its goal replays' frames from kRecordFrom behind on: the steps this
    // tick took so far count.
    return sHidesMatch && sTurbo && sTickBehind > sReader.Step() - sTickFrom + unsigned(kRecordFrom);
}

bool mscharged_tweak_spectator_camera(void)
{
    // (A replay's file plays with the viewer's own camera.)
    return sLiveReplay && !sLiveFile;
}

bool mscharged_tweak_replay_turbo(void)
{
    return sTurbo && mscharged_tweak_replay_playing();
}

float mscharged_tweak_replay_wipe_speed(void)
{
    return mscharged_tweak_replay_turbo() ? kTurboWipeSpeed : 1.0f;
}

float mscharged_tweak_replay_effects_time(float dt)
{
    const std::uint32_t step = sReader.Step();
    const std::uint32_t steps = step >= sEffectsStep ? step - sEffectsStep : 0;
    sEffectsStep = step;
    if (!mscharged_tweak_replay_playing()) return dt;
    // Catching up: the time of the steps taken since the last update (a
    // frame's tick takes at most kTurboMostBurst of steps), at most
    // kMostEffectsTime.
    if (sEffectsSpeed <= 0.0f) return std::min(float(steps) / 50.0f, kMostEffectsTime);
    return dt * sEffectsSpeed;
}

float mscharged_tweak_replay_task_time(const char* task, float seconds)
{
    const bool still = StandsStill();
    if (std::strcmp(task, "Audio") != 0) return still ? kPausedTime : seconds;
    if (still || sCutsceneSoundsHeld) HoldCutsceneSounds(still);
    return seconds;
}

float mscharged_tweak_replay_sound_time(float dt)
{
    if (!mscharged_tweak_replay_playing()) return dt;
    // Catching up, every blend is over at once: the sound is off meanwhile, and
    // is the match's own as it comes back.
    return mscharged_tweak_replay_turbo() ? kSoundBlended : dt * std::max(sEffectsSpeed, 1.0f);
}

bool mscharged_tweak_replay_read_event(unsigned char* size, void* data)
{
    unsigned length = 0;
    if (!sReader.Event(static_cast<std::uint8_t*>(data), length)) return false;
    *size = (unsigned char)length;
    return true;
}

bool mscharged_tweak_replay_read_data(int size, void* data)
{
    return size >= 0 && sReader.Data(static_cast<std::uint8_t*>(data), unsigned(size));
}

bool mscharged_tweak_replay_read_input(int player, void* record, unsigned char* connected)
{
    return sReader.Record(sReadMachine, player, static_cast<std::uint8_t*>(record), *connected);
}

bool mscharged_tweak_take_replay_start(void)
{
    if (!sPlaying || sStartTaken) return false;
    sStartTaken = true;
    return true;
}

bool mscharged_tweak_replay_start_waiting(void)
{
    return sPlaying && !sStartTaken;
}

extern "C" bool mscharged_tweak_replay_awaiting_first(void)
{
    return sAwaitingFirst;
}

bool mscharged_tweak_replay_post_game(void)
{
    if (!sReplayMatch) return false;
    if (!sAtPostGame) sPostGameAt = SteadyClock::now();
    sAtPostGame = true;
    if (sNextInMatch)
        GoOnInMatch();
    else if (!sHeldAtEnd)
    {
        sHeldAtEnd = true;
        Log("its match stays at its end until the set's next game comes (the game's post-game would go on)");
    }
    return true;
}

bool mscharged_tweak_replay_back_to_title(void)
{
    if (sWatch.on)
    {
        // A watched match is a Domination match to the game, which goes back
        // to the main menu from here.
        EndRules();
        PutOwnGameBack();
        sWatch.leaving = sReplayMatch = false;
        if (sWatch.ending) StopWatching();
        return false;
    }
    const bool back = sBackToTitle;
    sBackToTitle = false;
    if (back) sReplayMatch = false;
    return back;
}

void mscharged_tweak_replay_start_match(void)
{
    EndSlowMotionSound();
    const Setup& setup = sReader.GetSetup();
    GameInfoManager* info = Info();
    // A replay neither reads nor writes the save: the match's settings come
    // from the recording.
    SaveEnabled = false;
    GameplaySettings settings;
    settings.SkillLevel = GameplaySettings::eSkillLevel(setup.settings[0]);
    settings.GameLimitType = eGameLimitType(setup.settings[1]);
    settings.GameTime = setup.settings[2];
    settings.GoalLimit = setup.settings[3];
    settings.NumGames = SeriesGames(setup, setup.settings[4]);
    settings.mHomePowerupsEnabled = setup.settings_flags[0] != 0;
    settings.mAwayPowerupsEnabled = setup.settings_flags[1] != 0;
    settings.mHomeMegastrikeEnabled = setup.settings_flags[2] != 0;
    settings.mAwayMegastrikeEnabled = setup.settings_flags[3] != 0;
    settings.mHomeSkillshotEnabled = setup.settings_flags[4] != 0;
    settings.mAwaySkillshotEnabled = setup.settings_flags[5] != 0;
    settings.m_unk1A = setup.settings_flags[6] != 0;
    info->mUserInfo.mGameplayOptions = settings;
    info->mCurGameGameplayOptions = settings;
    info->mUserInfo.mCheatOptions.mCustomPowerups = setup.cheats[0];
    info->mUserInfo.mCheatOptions.mEnvironmentCheat = setup.cheats[1];
    info->mUserInfo.mCheatOptions.mPlayerCheat = setup.cheats[2];
    info->mUserInfo.mGameplayOptions.OnSettingsUpdated();
    info->mUserInfo.mCheatOptions.OnSettingsUpdated();
    // Every match a replay holds starts as Domination does: the Cup's plays
    // back as Domination, a network match as one on this machine alone, its
    // other machines' inputs coming from the recording too.
    info->SetMode(GameInfoManager::GM_FRIENDLY, false);
    g_bTrainingMatch = setup.training != 0;
    ApplyRules(setup);
    info->SetStadium(setup.stadium);
    info->SetTeam(0, setup.home_team);
    info->SetTeam(1, setup.away_team);
    for (int slot = 0; slot < 3; ++slot)
    {
        info->SetSidekick(0, setup.home_sidekicks[slot], slot);
        info->SetSidekick(1, setup.away_sidekicks[slot], slot);
    }
    info->ResetPlayingSides();
    for (int pad = 0; pad < 16; ++pad) info->SetPlayingSide((unsigned short)pad, setup.playing_sides[pad]);
    gNetworkInputRecording->mPlaybackEnabled = true;
    sStarted = true;
    sStatus.started = 1;
    sReplayMatch = sOwnMatch = true;
    sAtPostGame = sNextInMatch = false;
    Log("starting the recorded match");
    GameSceneManager::Instance()->PushLoadingScene(true);
}

bool mscharged_tweak_replay_fair_ball_contests(void) { return sReplayDefencePriority; }

bool mscharged_tweak_secure_wind(void) { return !sReplayRespawnWind; }

void mscharged_tweak_replay_difficulty(void)
{
    GameInfoManager* info = Info();
    ChargedOnlineComingLoads();
    if (sWriter.Active() && sDifficultyPending)
    {
        Setup& setup = sWriter.EditSetup();
        setup.difficulty[0] = info->mCurrentDifficulty[0];
        setup.difficulty[1] = info->mCurrentDifficulty[1];
        // A network match's rules come with its loading (a set's), after the
        // game handed the recorder its configuration: the settings and
        // cheats it plays by, as they are now, and the configuration's own
        // length, limits and series, which a replay's loading applies.
        if (sNetwork)
        {
            RefreshRules(setup);
            const GameplaySettings& settings = info->mCurGameGameplayOptions;
            setup.skill = settings.SkillLevel;
            setup.win_by = settings.GameLimitType;
            setup.game_time = settings.GameTime;
            setup.game_goals = settings.GoalLimit;
            setup.best_series = settings.NumGames;
        }
        sDifficultyPending = false;
        BeginLive(true);
    }
    if (mscharged_tweak_replay_playing())
    {
        info->mCurrentDifficulty[0] = sReader.GetSetup().difficulty[0];
        info->mCurrentDifficulty[1] = sReader.GetSetup().difficulty[1];
    }
}

// Each presentation update that is not paused: the part of a cutscene a player
// may skip now and how long it has played. A replay presses in a part where
// its players did, once it has played as long.
bool mscharged_tweak_presentation_skip(bool inside, int part, float deltaT)
{
    if (!sPlaying && sNetwork && !sLiveBegun && !sWriter.Steps()) BeginLive(true);
    if (!inside)
    {
        sPart = -1;
        return false;
    }
    if (part != sPart)
    {
        sPart = part;
        sPartTime = 0.0f;
        sPartPressed = sPartNoted = false;
    }
    else if (deltaT > 0.0f && deltaT < 0.5f)
        sPartTime += deltaT;
    if (!sPlaying || part < 0 || part >= kMostParts) return false;
    // Catching up in turbo (or about to, at a cutscene before its steps), a
    // live replay skips every part a player may skip: watching it would only
    // put it further behind. So does the end of a set's game whose next game
    // waits to go on in the match (the host's results cover it). A replay that
    // started again showed its kickoff cutscene already. One that plays from
    // the kickoff (kFromKickoff) shows the others as its players saw them.
    const bool shown = sAgain && !sReader.Step();
    if (shown
        || (sLiveReplay
            && (sNextInMatch || (!sLiveRecorded && !sFromKickoff && (sTurbo || LiveAhead() > kTurboFrom)))))
    {
        if (!sPartPressed)
        {
            sPartPressed = true;
            char line[96];
            std::snprintf(line, sizeof line, "skips part %d of a cutscene %s", part,
                          shown ? "it showed before it started again" : "to catch up");
            Log(line);
        }
        return true;
    }
    const std::uint32_t at = sSkipAt[part].load(std::memory_order_relaxed);
    if (!at || sPartTime * 100.0f + 0.5f < float(at - 1)) return false;
    if (!sPartPressed)
    {
        sPartPressed = true;
        char line[96];
        std::snprintf(line, sizeof line, "presses skip in part %d of a cutscene %.2f s in, as its players did", part,
                      double(sPartTime));
        Log(line);
    }
    return true;
}

// Where a press of a pad that may skip would count: the test's press, once a
// part, in a match.
bool mscharged_tweak_presentation_test_press(void)
{
    const float test = TestSkipAfter();
    if (sPlaying || test < 0.0f || sPart < 0 || sPartPressed || sPartTime < test) return false;
    sPartPressed = true;
    return true;
}

// A press counts for `part` (made here or on the other machine): a recorded
// match keeps when, once a part, and its live stream says so at once (beside
// its steps: the match stands still while the cutscene plays, and each
// machine plays it as long as it lasts there).
void mscharged_tweak_presentation_pressed(int part)
{
    if (sPlaying || part < 0 || part > 0xFFFF || part != sPart || sPartNoted) return;
    sPartNoted = true;
    const unsigned after = unsigned(std::min(sPartTime * 100.0f, 65535.0f));
    if (sWriter.Active())
    {
        Setup& setup = sWriter.EditSetup();
        bool known = false;
        for (unsigned n = 0; n < setup.skip_count && !known; ++n) known = setup.skips[n].section == part;
        if (!known && setup.skip_count < kMaxSkips)
            setup.skips[setup.skip_count++] = {std::uint16_t(part), std::uint16_t(after)};
    }
    if (sLiveEnabled && sNetwork && sLiveBegun && sLiveBroken.load(std::memory_order_relaxed) != sLiveStream)
    {
        const std::uint8_t skip[4] = {std::uint8_t(part), std::uint8_t(part >> 8), std::uint8_t(after),
                                      std::uint8_t(after >> 8)};
        // One that does not fit is lost: spectators then catch up instead.
        sLive.Put(kLiveSkip, sLiveStream, skip, sizeof skip);
    }
}

// Host entry (before original main): whether matches are recorded.
__attribute__((visibility("default"))) void charged_configure_replays(int record)
{
    sRecordEnabled = record != 0;
}

// Host entry (before original main): whether online matches are recorded for
// the server, whatever charged_configure_replays says.
__attribute__((visibility("default"))) void charged_configure_online_replays(int record)
{
    sRecordOnline = record != 0;
}

// Host entry (before original main): the replay to play. Nonzero when it can.
__attribute__((visibility("default"))) int charged_configure_replay(const void* stream, unsigned size)
{
    sReplay.assign(static_cast<const std::uint8_t*>(stream), static_cast<const std::uint8_t*>(stream) + size);
    std::string error;
    if (!sReader.Open(sReplay.data(), sReplay.size(), error))
    {
        SetError(error);
        sPlaying = false;
        return 0;
    }
    BeginPlay();
    sStatus.total = sReader.GetSetup().steps;
    const Setup& setup = sReader.GetSetup();
    for (unsigned n = 0; n < setup.skip_count; ++n) NoteSkip(setup.skips[n].section, setup.skips[n].after);
    return 1;
}

// Host entry (before original main): whether online matches stream live as
// they are recorded.
__attribute__((visibility("default"))) void charged_configure_live(int enabled)
{
    sLiveEnabled = enabled != 0;
}

// Host entry, on the sender's thread: the live stream's messages that fit in
// `capacity` (live_ring.h), the bytes copied; `stopped` gets the stream whose
// live stream stopped (0 none) and `unconfirmed` the steps the match plays
// ahead of the inputs that have arrived (a connection in trouble: the sender
// waits).
__attribute__((visibility("default"))) unsigned charged_take_live(void* out, unsigned capacity, unsigned* stopped,
                                                                  int* unconfirmed)
{
    if (stopped) *stopped = sLiveBroken.load(std::memory_order_acquire);
    if (unconfirmed) *unconfirmed = mscharged_rollback_unconfirmed_steps();
    if (!out) return 0;
    return unsigned(sLive.Take(static_cast<std::uint8_t*>(out), capacity));
}

// Host entry, after a game frame: the reports' number of the module's online
// series `moduleSeries` (ChargedOnlineMatchSnapshot::series), which the
// recordings of its games name.
__attribute__((visibility("default"))) void charged_name_online_series(unsigned moduleSeries, unsigned long long number)
{
    if (!moduleSeries || !number || SeriesNumber(moduleSeries) == number) return;
    for (int n = int(std::size(sSeriesNames)) - 1; n > 0; --n) sSeriesNames[n] = sSeriesNames[n - 1];
    sSeriesNames[0] = {moduleSeries, number};
}

// Host entry (before original main): a live replay, its stream's first bytes
// (at least its setup) and the most it may grow to.
__attribute__((visibility("default"))) int charged_configure_live_replay(const void* start, unsigned size,
                                                                         unsigned capacity)
{
    if (!start || size > capacity || sLiveBuffer) return 0;
    sLiveBuffer = static_cast<std::uint8_t*>(std::malloc(capacity));
    if (!sLiveBuffer) return 0;
    std::memcpy(sLiveBuffer, start, size);
    sLiveCapacity = capacity;
    sLiveSize.store(size, std::memory_order_release);
    std::string error;
    if (!sReader.Open(sLiveBuffer, size, error))
    {
        SetError(error);
        sPlaying = false;
        return 0;
    }
    sArrived = sReader;
    sLiveReplay = true;
    BeginPlay();
    sStatus.live = 1;
    NoteRecordedSkips();
    return 1;
}

// Host entry (before original main): a live replay whose first game has not
// begun yet (a tournament set watched before it), its stream at most
// `capacity` bytes: the game passes its intro and waits at its title until
// charged_next_live_replay hands the game over. Nonzero when it can.
__attribute__((visibility("default"))) int charged_await_live_replay(unsigned capacity)
{
    if (sLiveBuffer || !capacity) return 0;
    sLiveBuffer = static_cast<std::uint8_t*>(std::malloc(capacity));
    if (!sLiveBuffer) return 0;
    sLiveCapacity = capacity;
    sLiveSize.store(0, std::memory_order_release);
    sLiveReplay = true;
    sAwaitingFirst = true;
    // Nothing plays: the next game may come.
    sPlaying = sStartTaken = sStarted = false;
    sFinishedPlaying = true;
    sStatus = ChargedReplayStatus{};
    sStatus.live = 1;
    Log("waits at the title for the set's first game");
    return 1;
}

// Host entry, between frames: the viewer goes on to another match. The replay
// ends where it is and the game leaves its match for the title, where it waits
// as before a set's first game (charged_await_live_replay, which a replay
// file's needs next) until charged_next_live_replay hands the other one over.
// 0 until the match is left (one that loads is, once it has): ask again.
__attribute__((visibility("default"))) int charged_leave_replay(void)
{
    const nlTaskManager* tasks = nlTaskManager::m_pInstance;
    const bool inMatch =
        tasks && (tasks->mCurrentState & (TASK_PAUSED | TASK_GAMEPLAY | TASK_REPLAY | TASK_NIS));
    if (sAwaitingFirst) return inMatch ? 0 : 1;
    if (!sPlaying || (sStartTaken && !inMatch)) return 0;
    FinishPlaying();
    EndRules();
    LeaveForTitle();
    sPlaying = sStartTaken = sStarted = sAgainWanted = false;
    sFinishedPlaying = sAwaitingFirst = true;
    sStatus = ChargedReplayStatus{};
    sStatus.live = sLiveReplay ? 1 : 0;
    Log("left for another match");
    return inMatch ? 0 : 1;
}

// Host entry, between frames: matches are watched inside the running game from
// now on, its first as charged_await_live_replay's (its stream at most
// `capacity` bytes), from the main menu and back to it. 0 while the main menu
// does not rest (ask again), or when this module cannot.
__attribute__((visibility("default"))) int charged_begin_watch(unsigned capacity)
{
    if (sWatch.on) return 1;
    if (!capacity || sPlaying || sLiveReplay || sWriter.Active() || !ChargedMainMenuRests()) return 0;
    // (Kept between two watchings: a reader thread may still be at its end.)
    if (sLiveBuffer && sLiveCapacity < capacity) return 0;
    if (!sLiveBuffer) sLiveBuffer = static_cast<std::uint8_t*>(std::malloc(capacity));
    if (!sLiveBuffer) return 0;
    sLiveCapacity = std::max<std::size_t>(sLiveCapacity, capacity);
    KeepOwnGame();
    sWatch.on = true;
    sLiveSize.store(0, std::memory_order_release);
    sLiveReplay = sAwaitingFirst = sFinishedPlaying = true;
    sStartTaken = sStarted = false;
    sStatus = ChargedReplayStatus{};
    sStatus.live = 1;
    Log("watching inside the running game, from the main menu");
    return 1;
}

// Host entry, between frames: the watching ends, the match left for the main
// menu. 0 until the game is the player's own again (ask again): at once in the
// front end, else once it is back there.
__attribute__((visibility("default"))) int charged_end_watch(void)
{
    if (!sWatch.on) return 1;
    sWatch.ending = true;
    sSpeed.store(0, std::memory_order_relaxed);
    if (InMatch() && !sWatch.leaving)
    {
        if (sPlaying) FinishPlaying();
        EndRules();
        LeaveForTitle();
        sPlaying = false;
    }
    // (A match that still loads is left once it has.)
    if (sWatch.leaving || sReplayMatch || InMatch()) return 0;
    StopWatching();
    return 1;
}

// Host entry, between frames: the next game of the set a live replay watches
// (its stream's first bytes, at least its setup), once the last one finished.
// The finished game's match is left for the title (FrontEnd::ReturnToFE, as
// the demo match goes back), which starts the next as it started the first;
// the reader thread feeds it from then on. Nonzero when this module plays it.
__attribute__((visibility("default"))) int charged_next_live_replay(const void* start, unsigned size)
{
    if (!sLiveReplay || !sLiveBuffer || !sFinishedPlaying || !start || size > sLiveCapacity) return 0;
    sPreviousSetup = sReader.GetSetup();
    // The finished game's rules go now (its match is not stepped any more).
    EndRules();
    std::memcpy(sLiveBuffer, start, size);
    sLiveComplete.store(false, std::memory_order_release);
    sLiveSize.store(size, std::memory_order_release);
    std::string error;
    if (!sReader.Open(sLiveBuffer, size, error))
    {
        SetError(error);
        sPlaying = false;
        return 0;
    }
    sArrived = sReader;
    BeginPlay();
    sStatus.live = 1;
    NoteRecordedSkips();
    // The set's next game in the same match goes on in it once its post-game
    // goes on (at once when it already did); any other from the title.
    if (sReplayMatch && NextInMatch(sPreviousSetup, sReader.GetSetup()))
    {
        sNextInMatch = true;
        sNextWait = 0;
        if (sAtPostGame) GoOnInMatch();
        else Log("the set's next game waits for this match's post-game to go on");
        return 1;
    }
    LeaveForTitle();
    if (sWatch.on) Log("the main menu starts it");
    else Log(sAwaitingFirst ? "the set's first game: the title starts it" : "the set's next game: back to the title for it");
    sAwaitingFirst = false;
    return 1;
}

// Host entry, before charged_configure_live_replay or charged_next_live_replay:
// whether the game it hands over is one of a tournament set's recording (1) or
// a replay file's (2), which play at their own pace, or live (0).
__attribute__((visibility("default"))) void charged_live_recorded(int recorded)
{
    sLiveRecorded = recorded != 0;
    sLiveFile = recorded == 2;
}

// Host entry, between frames: what the game counted in the replay's match
// (MatchStats): all of it once it finished, else so far. Nonzero when filled.
__attribute__((visibility("default"))) int charged_replay_stats(void* out, unsigned size)
{
    if (!out || size != sizeof(MatchStats)) return 0;
    if (sFinishedPlaying && sPlayedStats.kept)
    {
        std::memcpy(out, &sPlayedStats, sizeof(MatchStats));
        return 1;
    }
    if (!StatsPlayback()) return 0;
    static MatchStats sSoFar;
    sSoFar = StatsSnapshot();
    std::memcpy(out, &sSoFar, sizeof(MatchStats));
    return 1;
}

// Host entry, from the live replay's reader thread: more of its stream.
__attribute__((visibility("default"))) int charged_feed_live_replay(const void* data, unsigned size, int complete)
{
    if (!sLiveBuffer || sLiveComplete.load(std::memory_order_relaxed)) return 0;
    const std::size_t at = sLiveSize.load(std::memory_order_relaxed);
    if (size > sLiveCapacity - at) return 0;
    if (size) std::memcpy(sLiveBuffer + at, data, size);
    sLiveSize.store(at + size, std::memory_order_release);
    if (complete) sLiveComplete.store(true, std::memory_order_release);
    return 1;
}

// Host entry, from the live replay's reader thread: a player skipped part
// `part` of a cutscene `after` hundredths of a second into it (the server's
// word, beside the stream).
__attribute__((visibility("default"))) void charged_feed_live_skip(unsigned part, unsigned after)
{
    if (sLiveReplay) NoteSkip(part, after);
}

__attribute__((visibility("default"))) unsigned charged_take_replay(void* out, unsigned capacity)
{
    if (sFinished.empty()) return 0;
    const Bytes& oldest = sFinished.front();
    const unsigned size = unsigned(oldest.size());
    if (out && capacity >= size)
    {
        std::memcpy(out, oldest.data(), size);
        sFinished.erase(sFinished.begin());
    }
    return size;
}

__attribute__((visibility("default"))) void charged_finish_replay(void)
{
    FinishRecording();
}

__attribute__((visibility("default"))) int charged_replay_status(ChargedReplayStatus* status, unsigned size)
{
    if (!status || size < sizeof(ChargedReplayStatus)) return 0;
    // A next game that waits for a post-game that does not go on: from the title.
    // The time since the last call; not one the program was held up for.
    static SteadyClock::time_point sAsked{};
    const SteadyClock::time_point now = SteadyClock::now();
    const double passed = std::min(Seconds(now - sAsked), 0.25);
    sAsked = now;
    if (sNextInMatch && (sNextWait += passed) >= kMostNextWait)
    {
        Log("this match's post-game did not go on: back to the title for the set's next game");
        LeaveForTitle();
    }
    if (sAgainWanted && mscharged_tweak_replay_playing()) PlayAgain();
    // Watching inside the running game: the main menu starts what the title does.
    if (sWatch.on && sPlaying && !sStartTaken && !sStarted && !sNextInMatch && ChargedMainMenuRests())
    {
        sStartTaken = true;
        mscharged_tweak_replay_start_match();
    }
    // Its last step has played (between frames, so whole): a network match
    // ends there, as its game then waits for the other machine's screens
    // after the match, which a replay does not have, and asks for no more.
    if (mscharged_tweak_replay_playing() && sStatus.total && sReader.Step() >= sStatus.total) FinishPlaying();
    // A live one: how far behind it is now (also while no step runs, in a
    // cutscene or a load), and its end once all its stream has arrived and played.
    if (mscharged_tweak_replay_playing() && sLiveReplay)
    {
        const int ahead = LiveAhead();
        if (sLiveComplete.load(std::memory_order_acquire) && sStarted && sReader.Step() && !ahead) FinishPlaying();
        // A match it joined far behind: the catch-up screen from its loading on.
        const bool loading = sStarted && !sReader.Step() && !sLiveRecorded;
        if (loading && ahead > kFromKickoff) sCatchUp = true;
        sStatus.from_kickoff = sFromKickoff || (loading && ahead <= kFromKickoff) ? 1 : 0;
        UpdateHidesMatch();
    }
    // One whose match takes no more steps while some are left (not paused,
    // not waiting for a live stream's next ones).
    if (mscharged_tweak_replay_playing() && sReader.Step())
    {
        const bool waiting = sSpeed.load(std::memory_order_relaxed) < 0 || !sReader.StepsAhead(1);
        if (sReader.Step() != sProgressStep || waiting)
        {
            sProgressStep = sReader.Step();
            sStalled = 0.0;
        }
        else if ((sStalled += passed)
                 >= (nlTaskManager::m_pInstance->mCurrentState & (TASK_NIS | TASK_REPLAY) ? kStalledInScene : kStalled))
        {
            SetError("its match took no more steps before the replay's end");
            FinishPlaying();
        }
    }
    sStatus.finished = sFinishedPlaying ? 1 : 0;
    sStatus.winners = sStarted && sReader.Step() && WinnersPlay(passed) ? 1 : 0;
    sStatus.speed = sSpeed.load(std::memory_order_relaxed);
    sStatus.rate = sLiveRate;
    for (int side = 0; side < 2; ++side) sStatus.side_players[side] = sStatus.side_computers[side] = 0;
    if (mscharged_tweak_replay_playing())
    {
        const Setup& setup = sReader.GetSetup();
        for (int machine = 0; machine < setup.machine_count && machine < kMaxMachines; ++machine)
        {
            bool on[2] = {};
            for (int channel = 0; channel < setup.player_counts[machine] && channel < kMaxPlayers; ++channel)
            {
                const int side = setup.playing_sides[machine * kMaxPlayers + channel];
                if (side != 0 && side != 1) continue;
                ++sStatus.side_players[side];
                on[side] = true;
            }
            for (int side = 0; side < 2; ++side) sStatus.side_computers[side] += on[side] ? 1 : 0;
        }
    }
    *status = sStatus;
    return 1;
}

__attribute__((visibility("default"))) void charged_set_replay_speed(int speed)
{
    sSpeed.store(speed < -1 ? -1 : speed > 2 ? 2 : speed, std::memory_order_relaxed);
}
} // extern "C"
