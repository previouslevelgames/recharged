// RECHARGED_ROLLBACK: network matches that predict. The network router's
// queues hold each machine's input messages in the order it sent them, one
// per step after the input delay; a step whose message has not arrived runs
// with that machine's last inputs that did, and when its message arrives (at
// the start of a frame) and says otherwise, the match goes back before the
// first step it got wrong and runs again with what arrived.
// RECHARGED_ROLLBACK_TEST_DESYNC=<n> (a test aid) has this machine's
// checksums say otherwise from step n of each match: every machine shows
// the game's sync error.
#include "platform/rollback_state.h"
#include "platform/match_replay_network.h"
#include "platform/rollback_time_sync.h"
#include "platform/fp_environment.h"
#include "Game/PackedDetInput.h"
#include "NL/plat/TransportConnection.h"

#include <atomic>
#include <cmath>
#include <cstdio>

namespace mscharged::rollback
{
namespace
{
// The input delay (ChooseDelay), in steps of how far ahead of need the others
// get this machine's inputs, as they report it.
constexpr float kLengthenBelow = -2.5f;  // predicted for longer than two steps and a half: a step more
constexpr float kShortenAbove = 1.0f;   // early by more than a step: a step less
constexpr unsigned kDelayEvery = 150;    // steps between changes of the input delay
// The time sync (SyncTime, rollback_time_sync.h).
constexpr float kAheadSmoothing = 0.05f; // weight of each new measure of how far ahead inputs come
// A step that waits for another machine's inputs.
constexpr float kMostTimeKept = 1.5f;    // steps due at once when they arrive
constexpr int kRepeatWhileWaitingMs = 12; // less than a frame: what may be lost goes out again every frame
constexpr std::uint64_t kStillWaitsNs = 250'000'000; // tried within this; else the match paused, or it is over

// Match replays: what the router read before each step's run (its frame is
// the step's less one), by step, and the next step the recording takes (0:
// the next step the router prepares). While the rollback follows the match,
// the checksum and seed its step before left behind as it ran last are
// recorded instead: the router computes its checksum once per game frame, so
// after a rollback that redid the frame's state without moving to another
// frame it still holds the one from before (a replay then found a few
// recorded checkpoints that the match never had).
struct Before
{
    unsigned frame = ~0u;
    unsigned checksum = 0;
    unsigned seed = 0;
};
Before sBefore[kInputRing];
unsigned sRecordNext = 0;
bool sRecordStopped = false; // a step was gone before the recording took it
// The steps the match runs ahead of the inputs that have arrived (predicted),
// after each frame: the live stream's sender (another thread) waits while the
// connection is in trouble.
std::atomic<int> sUnconfirmedSteps{0};
} // namespace

StepInputs& InputsFor(unsigned frame)
{
    return sState->net.inputs[frame % kInputRing];
}

bool AnyPredicted(const StepInputs& inputs)
{
    for (int machine = 0; machine < inputs.machineCount; ++machine)
        if (inputs.predicted[machine]) return true;
    return false;
}

// RECHARGED_ROLLBACK: a replayed step changed the match's phase (the inputs
// that arrived made a goal, say): the replay ends with it, and the steps after
// it run again when their inputs have all arrived. A step with inputs still
// predicted does not change the phase either, and is undone as well, unless a
// disc read was in flight at the save before it or started since: a restore
// would take back the read's reservation (its completion then fails) or what
// it wrote, so the step is kept, and a misprediction in it can no longer be
// corrected.
void StopReplayAt(unsigned frame)
{
    State& s = *sState;
    if (!AnyPredicted(InputsFor(frame)))
    {
        s.replayEnd = frame;
        ++s.net.truncated;
        return;
    }
    const Step& before = s.steps[(frame - 1) % kRing];
    const Step& step = s.steps[frame % kRing];
    if (before.reading || step.readsStarted != before.readsStarted)
    {
        s.replayEnd = frame;
        ++s.net.truncated;
        ++s.net.keptPredicted;
        NoteLoss(before.reading ? kDossierLossKeptReadInFlight : kDossierLossKeptReadStarted, frame, 0);
        Log("KEPT PREDICTED FRAME %u: a disc read %s; a misprediction now desyncs\n",
                frame, before.reading ? "in flight" : "started");
        return;
    }
    if (!mscharged::platform::RestoreRollbackSnapshot(before.snapshot))
    {
        ++s.stats.failedRestores;
        NoteLoss(kDossierLossUndoFailed, frame, 0);
        Log("ROLLBACK IMPOSSIBLE: the save after frame %u was gone\n", frame - 1);
        s.replayEnd = frame;
        return;
    }
    s.stats.lossyFrees += mscharged::platform::RollbackGameAllocationCheckpointTo(before.mark, Excluded);
    s.replayEnd = frame - 1;
    ++s.net.undone;
}

namespace
{
NetworkInputRouter* Router()
{
    return gNetworkInputRouter;
}

int MachineCount()
{
    return std::min<int>(g_pNetworkSessionBase->GetNumMachines(), kMachines);
}

// The fixed update's frame: the last step that ran.
unsigned CurrentStep()
{
    return static_cast<unsigned>(GetFixedUpdateTask()->GetFrame());
}

// A machine's inputs as the router holds them (before any arrived, and while
// the router repeats them for the input delay).
MachineInput FromRouter(int machine)
{
    NetworkInputRouter* router = Router();
    MachineInput input{};
    input.players = static_cast<unsigned char>(
        std::min<int>(g_pNetworkSessionBase->GetPeer(static_cast<s8>(machine))->mPlayerCount, 4));
    input.remap = router->mRemapAngles[machine];
    for (int player = 0; player < input.players; ++player)
    {
        const s8 id = GetNetworkPlayerId(static_cast<s8>(player), static_cast<s8>(machine));
        std::memcpy(input.records[player], &router->mInputRecords[id], sizeof(PackedDetInput));
        input.states[player] = router->mInputStates[id];
    }
    return input;
}

// A machine's inputs from its message: what changed since `previous`, its
// previous message's.
MachineInput FromMessage(NetMessageInput& message, const MachineInput& previous)
{
    MachineInput input = previous;
    message.GetNetworkInputMessageRemapAngle(&input.remap);
    for (int player = 0; player < input.players; ++player)
    {
        PackedDetInput record;
        std::memcpy(&record, input.records[player], sizeof(record));
        message.ApplyNetworkInputMessageRecord(static_cast<s8>(player), &record);
        std::memcpy(input.records[player], &record, sizeof(record));
        input.states[player] = message.GetNetworkInputMessagePlayerState(static_cast<s8>(player));
    }
    input.eventCount = std::min<int>(message.mEventCount, kMachineEvents);
    for (int event = 0; event < input.eventCount; ++event)
        std::memcpy(input.events[event], message.GetNetworkInputMessageEvent(event), sizeof(input.events[event]));
    return input;
}

MachineInput Predicted(int machine)
{
    MachineInput input = sState->net.lastReal[machine];
    input.eventCount = 0;
    return input;
}

bool Same(const MachineInput& a, const MachineInput& b)
{
    if (a.players != b.players || a.remap != b.remap || a.eventCount != b.eventCount) return false;
    for (int player = 0; player < a.players; ++player)
        if (std::memcmp(a.records[player], b.records[player], sizeof(a.records[player]))
            || a.states[player] != b.states[player])
            return false;
    return !std::memcmp(a.events, b.events, sizeof(a.events[0]) * static_cast<std::size_t>(a.eventCount));
}

// What a misprediction got wrong, one bit per InputPart: the summary counts
// them, to tell a pad's noise (accelerometers, pointer) from real presses.
unsigned MispredictedParts(const MachineInput& a, const MachineInput& b)
{
    constexpr struct
    {
        InputPart part;
        std::size_t from, to; // bytes of PackedDetInput
    } kFields[] = {{kButtons, 0x0, 0x2},     {kTriggers, 0x2, 0x3},       {kRemoteAccel, 0x3, 0x6},
                   {kNunchukAccel, 0x6, 0x9}, {kPointerTargets, 0x9, 0xA}, {kPointer, 0xA, 0xC},
                   {kSticks, 0xC, 0x10}};
    unsigned parts = 0;
    if (a.players != b.players || a.remap != b.remap) parts |= 1u << kOtherInput;
    for (int player = 0; player < std::min(a.players, b.players); ++player)
    {
        for (const auto& field : kFields)
            if (std::memcmp(a.records[player] + field.from, b.records[player] + field.from, field.to - field.from))
                parts |= 1u << field.part;
        if (a.states[player] != b.states[player]) parts |= 1u << kPlayerState;
    }
    if (a.eventCount != b.eventCount
        || std::memcmp(a.events, b.events,
                       sizeof(a.events[0]) * static_cast<std::size_t>(std::min(a.eventCount, b.eventCount))))
        parts |= 1u << kEvents;
    return parts;
}

// What the router applies, in its order: machine by machine, its events, then
// its players' inputs.
void Compose(const StepInputs& step, MschargedRollbackInputs& out)
{
    out = {};
    out.machineCount = step.machineCount;
    for (int machine = 0; machine < step.machineCount; ++machine)
    {
        const MachineInput& input = step.machines[machine];
        out.machines[machine] = static_cast<signed char>(machine);
        out.players[machine] = input.players;
        out.remapAngles[machine] = input.remap;
        for (int player = 0; player < input.players; ++player)
        {
            const s8 id = GetNetworkPlayerId(static_cast<s8>(player), static_cast<s8>(machine));
            std::memcpy(out.records[id], input.records[player], sizeof(out.records[id]));
            out.states[id] = input.states[player];
        }
        for (int event = 0; event < input.eventCount; ++event)
        {
            if (out.eventCount == MSCHARGED_ROLLBACK_MAX_EVENTS)
            {
                out.overflowed = 1;
                break;
            }
            out.eventMachines[out.eventCount] = static_cast<signed char>(machine);
            std::memcpy(out.events[out.eventCount++], input.events[event], sizeof(out.events[0]));
        }
    }
}

// The router's records follow the inputs that arrived: the next message
// changes them, and the original router reads them.
void Mirror(int machine, const MachineInput& input)
{
    NetworkInputRouter* router = Router();
    router->mRemapAngles[machine] = input.remap;
    for (int player = 0; player < input.players; ++player)
    {
        const s8 id = GetNetworkPlayerId(static_cast<s8>(player), static_cast<s8>(machine));
        std::memcpy(&router->mInputRecords[id], input.records[player], sizeof(PackedDetInput));
        router->mInputStates[id] = input.states[player];
    }
}

// The checksum another machine sends: that of the last step whose inputs had
// all arrived there, compared when ours are in too.
void NoteSync(int machine, const NetMessageInput& message)
{
    State& s = *sState;
    if (machine == g_pNetworkSessionBase->GetLocalMachineId()) return;
    if ((message.mFlags & 6) == 2)
    {
        // The input delay in the top byte, the measure in 256ths below it.
        const std::int32_t measure = static_cast<std::int32_t>(message.mFrame << 8) >> 8;
        s.net.reportedAhead[machine] = static_cast<float>(measure) / 256.0f;
        s.net.reportedDelay[machine] = static_cast<int>(message.mFrame >> 24);
        s.net.haveReported[machine] = true;
        return;
    }
    if (!(message.mFlags & 4)) return;
    if (s.net.remoteCount == kRemoteChecks)
    {
        std::memmove(s.net.remote, s.net.remote + 1, sizeof(s.net.remote[0]) * (kRemoteChecks - 1));
        --s.net.remoteCount;
    }
    s.net.remote[s.net.remoteCount++] = {message.mFrame, message.mChecksum, message.mRandomSeed, machine};
}

MachineInput Hysteresis(MachineInput const& rawInput, MachineInput const& lastReal)
{
    MachineInput res = rawInput;
    if (rawInput.players != lastReal.players)
        return res;

    for (int player=0; player<rawInput.players; player++)
    {
        PackedDetInput* resInput = (PackedDetInput*)&res.records[player];
        PackedDetInput* packedInput = (PackedDetInput*)&rawInput.records[player];
        PackedDetInput* lastPackedInput = (PackedDetInput*)&lastReal.records[player];
        std::memcpy(resInput->mRemoteAccel, lastPackedInput->mRemoteAccel, sizeof(s8[3]));
        std::memcpy(resInput->mFreeStyleAccel, lastPackedInput->mFreeStyleAccel, sizeof(s8[3]));
        for (int axis=0; axis<3; axis++)
        {
            if (std::abs(packedInput->mRemoteAccel[axis]-lastPackedInput->mRemoteAccel[axis])>kAccelHysteresis)
            {
                resInput->mRemoteAccel[0] = packedInput->mRemoteAccel[0];
                resInput->mRemoteAccel[1] = packedInput->mRemoteAccel[1];
                resInput->mRemoteAccel[2] = packedInput->mRemoteAccel[2];
                break;
            }
        }
        for (int axis=0; axis<3; axis++)
        {
            if (std::abs(packedInput->mFreeStyleAccel[axis]-lastPackedInput->mFreeStyleAccel[axis])>kAccelHysteresis)
            {
                resInput->mFreeStyleAccel[0] = packedInput->mFreeStyleAccel[0];
                resInput->mFreeStyleAccel[1] = packedInput->mFreeStyleAccel[1];
                resInput->mFreeStyleAccel[2] = packedInput->mFreeStyleAccel[2];
                break;
            }
        }
    }
    

    return res;
}

MachineInput Arrived(int machine, NetMessageInput& message)
{
    State& s = *sState;
    NoteSync(machine, message);
    MachineInput rawInput = FromMessage(message, s.net.lastRaw[machine]);
    s.net.lastRaw[machine] = rawInput;
    MachineInput input = Hysteresis(rawInput, s.net.lastReal[machine]);
    s.net.lastReal[machine] = input;
    Mirror(machine, input);
    return input;
}

// The phases a step may predict in: the match being played, nothing paused.
bool PredictablePhases(const Phases& phases)
{
    return (phases.game == GS_KICKOFF || phases.game == GS_GAMEPLAY || phases.game == GS_OVERTIME)
        && phases.current == TASK_GAMEPLAY && phases.pending == TASK_GAMEPLAY
        && !phases.megaStrike && !g_pNetworkSession->GetPausedMachineMask();
}
} // namespace

// Whether a step with the phases `later` may follow one with `earlier` on
// predicted inputs, and a replay go on through it: the same phases, or the
// kickoff's end. The kickoff ends on a timer, half a second after
// cGame::ResetForKickOff (PostResetCallback, then the Kickoff event's
// OnCharactersKickoff), whatever the inputs, and what it changes is the
// match's memory, which a restore takes back (the HUD, the clock, the
// weather's sand patches, the goal's effects), and sounds the audio
// reconciles (the stadium's tracked music, the whistle's one-shot).
bool PhasesContinue(const Phases& earlier, const Phases& later)
{
    if (earlier == later) return true;
    Phases kickoffEnd = earlier;
    kickoffEnd.game = GS_GAMEPLAY;
    return earlier.game == GS_KICKOFF && later == kickoffEnd;
}

unsigned OldestPredicted()
{
    const State& s = *sState;
    unsigned oldest = 0;
    for (const unsigned first : s.net.firstPredicted)
        if (first && (!oldest || first < oldest)) oldest = first;
    return oldest;
}

namespace
{
// Whether step `frame` is past the settling that follows the start of
// tracking and each disc read: the game starts its reads in bursts (as play
// starts after a goal, a NIS or a pause, and as a file opens), and a step
// that starts one on predicted inputs could not be rolled back if they
// turned out wrong. A few steps in lockstep let a burst pass; a read that
// starts later on predicted inputs is logged and counted.
bool Settled(unsigned frame)
{
    const State& s = *sState;
    return frame > s.trackingFrom + kSettleSteps && frame > s.net.readStartedAt + kQuietSteps;
}

// Whether step `frame` may run with predicted inputs: the rollback follows the
// match and could go back before the oldest step predicted, through as many
// frames as it keeps and without a disc read in between, and no disc read
// waits for the steps predicted to get their inputs.
// Why not (CanPredict), as the log says it; null: it may.
const char* NoPrediction(unsigned frame)
{
    State& s = *sState;
    if (!s.active) return "not tracking";
    if (s.latest + 1 != frame) return "not the next step";
    if (frame <= s.net.waitThrough) return "steps undone run again";
    if (s.net.readWaiting && s.hostFrame <= s.net.readWaitFrame + 1) return "a disc read waits";
    if (frame <= s.trackingFrom + kSettleSteps) return "settling after tracking starts";
    if (frame <= s.net.readStartedAt + kQuietSteps) return "quiet after a disc read";
    const Phases phases = CurrentPhases();
    if (!PredictablePhases(phases)) return "a phase without prediction";
    if (!PhasesContinue(s.steps[s.latest % kRing].phases, phases)) return "a phase change";
    const unsigned oldest = OldestPredicted();
    const unsigned target = oldest ? oldest - 1 : s.latest;
    if (frame - target > static_cast<unsigned>(kMaxDepth)) return "deeper than a rollback goes";
    const Step& from = s.steps[target % kRing];
    if (from.frame != target || s.hostFrame - from.hostFrame >= kFrameRing - 2) return "frames kept run out";
    const auto producers = mscharged::platform::CurrentGameByteProducers();
    if (producers.pending || producers.started != from.readsStarted) return "a disc read in flight";
    return nullptr;
}

bool CanPredict(unsigned frame)
{
    return !NoPrediction(frame);
}
} // namespace

// Every step whose inputs, and every earlier step's, have all arrived goes to
// the recording, in order: no rollback runs it again. While the rollback does
// not track the match, its steps wait for their inputs (lockstep): each is
// final as it gets them.
void RecordFinalSteps()
{
    if (!mscharged::replay::RecordingNetworkMatch() || sRecordStopped || !sRecordNext) return;
    State& s = *sState;
    const unsigned oldest = OldestPredicted();
    const unsigned through = oldest ? oldest - 1 : s.net.lastInputFrame;
    mscharged::replay::NetworkStepMachine machines[kMachines];
    for (; sRecordNext <= through; ++sRecordNext)
    {
        const unsigned frame = sRecordNext;
        const StepInputs& inputs = InputsFor(frame);
        const Before& before = sBefore[frame % kInputRing];
        if (inputs.frame != frame || before.frame != frame || AnyPredicted(inputs))
        {
            Log("REPLAY RECORDING STOPS at frame %u: its inputs were gone before the recording took them\n", frame);
            sRecordStopped = true;
            return;
        }
        unsigned checksum = before.checksum, seed = before.seed;
        // The rollback's own save of the step before, while it still vouches
        // for it: saved by the tracking now running (before any tracking the
        // ring is zero, which reads as frame 0; a set's next game starts its
        // frames again) and not undone since (beyond latest: it runs again).
        const Step& previous = s.steps[(frame - 1) % kRing];
        if (s.active && previous.frame == frame - 1 && frame - 1 >= s.trackingFrom && frame - 1 <= s.latest
            && !s.options.poses)
        {
            checksum = previous.checksum;
            seed = previous.seed;
        }
        for (int machine = 0; machine < inputs.machineCount; ++machine)
        {
            const MachineInput& input = inputs.machines[machine];
            machines[machine].players = input.players;
            machines[machine].remap = input.remap;
            machines[machine].records = input.records;
            machines[machine].states = input.states;
            machines[machine].events = input.eventCount;
            machines[machine].event_data = input.events;
        }
        mscharged::replay::RecordNetworkStep(frame - 1, checksum, seed, inputs.machineCount, machines);
    }
}

// The steps whose inputs have all arrived: their checksums are the match's,
// sent to the other machines and compared with theirs.
void UpdateConfirmed()
{
    State& s = *sState;
    if (!s.active) return;
    unsigned through = std::min(s.net.lastInputFrame, s.latest);
    if (const unsigned oldest = OldestPredicted()) through = std::min(through, oldest - 1);
    const unsigned from = s.net.haveConfirmed && s.net.confirmed < through ? s.net.confirmed + 1 : through;
    for (unsigned f = from; f <= through && f + kRing > s.latest; ++f)
    {
        const Step& step = s.steps[f % kRing];
        if (step.frame == f)
        {
            s.net.history[f % kConfirmedRing] = {f, step.checksum ^ (s.options.fakeDesyncFrom && f >= s.options.fakeDesyncFrom), step.seed, -1};
            ConfirmFields(f);
            if (f >= s.options.logFieldsFrom && f <= s.options.logFieldsTo && (!s.net.haveConfirmed || f > s.net.confirmed))
                LogConfirmedStep(f, step.checksum, step.seed);
        }
    }
    if (!s.net.haveConfirmed || through > s.net.confirmed)
    {
        s.net.confirmed = through;
        s.net.haveConfirmed = true;
    }
    int kept = 0;
    for (int i = 0; i < s.net.remoteCount; ++i)
    {
        const SyncPoint& remote = s.net.remote[i];
        if (remote.frame > s.net.confirmed && remote.frame < s.net.confirmed + kConfirmedRing)
        {
            s.net.remote[kept++] = remote; // ours is not in yet
            continue;
        }
        const SyncPoint& ours = s.net.history[remote.frame % kConfirmedRing];
        if (ours.frame != remote.frame) continue; // not kept (or a step the hook did not see)
        ++s.net.remoteChecks;
        if (ours.checksum == remote.checksum && ours.seed == remote.seed)
        {
            if (!s.net.haveMatched || remote.frame > s.net.matchedFrame) s.net.matchedFrame = remote.frame;
            s.net.haveMatched = true;
        }
        else
        {
            if (!s.net.desyncs) s.net.firstDesyncFrame = remote.frame;
            const bool first = !s.net.matchDesync;
            if (first)
            {
                s.net.matchDesync = true;
                s.net.matchDesyncFrame = remote.frame;
                s.net.seedDesync = ours.checksum == remote.checksum;
            }
            if (s.net.desyncs++ < kListedMismatches)
                Log("DESYNC at frame %u: checksum %08x seed %08x here, %08x %08x on machine %d\n",
                             remote.frame, ours.checksum, ours.seed, remote.checksum, remote.seed, remote.machine);
            // The step before as well: checksums are sent every other step,
            // so the machines may have diverged a step earlier.
            if (first)
            {
                LogFields(remote.frame - 1);
                LogFields(remote.frame);
                KeepDossier(ours, remote);
            }
            FlushLog();
        }
    }
    s.net.remoteCount = kept;
}

namespace
{
// At the start of a frame: the messages that arrived for the steps predicted.
// Each one replaces its prediction, the steps still predicted are predicted
// again from the last that arrived, and when any changed the match goes back
// before the first.
void Resolve()
{
    State& s = *sState;
    NetworkInputRouter* router = Router();
    unsigned earliest = 0;
    const auto changed = [&](unsigned frame) { earliest = earliest ? std::min(earliest, frame) : frame; };
    for (int machine = 0; machine < MachineCount(); ++machine)
    {
        unsigned frame = s.net.firstPredicted[machine];
        if (!frame) continue;
        NetworkInputMessageQueue& queue = router->m_InputQueue[machine];
        for (; frame <= s.net.lastInputFrame && queue.GetCount() > 0; ++frame)
        {
            StepInputs& step = InputsFor(frame);
            const MachineInput input = Arrived(machine, queue.Pop());
            if (!Same(step.machines[machine], input))
            {
                changed(frame);
                step.mispredicted[machine] = true;
                ++s.net.mispredictions[machine];
                const unsigned parts = MispredictedParts(step.machines[machine], input);
                for (int part = 0; part < kInputParts; ++part)
                    if (parts & (1u << part)) ++s.net.mispredictedParts[part];
            }
            step.machines[machine] = input;
            step.predicted[machine] = false;
        }
        for (unsigned later = frame; later <= s.net.lastInputFrame; ++later)
        {
            const MachineInput input = Predicted(machine);
            if (!Same(InputsFor(later).machines[machine], input)) changed(later);
            InputsFor(later).machines[machine] = input;
        }
        s.net.firstPredicted[machine] = frame <= s.net.lastInputFrame ? frame : 0;
    }
    if (!earliest || earliest > s.latest) return;
    for (unsigned f = earliest; f <= s.latest; ++f) Compose(InputsFor(f), s.steps[f % kRing].inputs);
    // A later rollback goes back at most to the last step whose inputs, and
    // those of every step before, have all arrived.
    const unsigned oldest = OldestPredicted();
    s.saveFrom = oldest ? oldest - 1 : s.net.lastInputFrame;
    ++s.net.correctionRollbacks;
    RollBack(earliest - 1, s.latest, s.replay, s.checksum);
}

// How far ahead of need this machine's inputs reach the machine they reach
// the latest, as the others report it (negative: predicted for that many
// steps); false while none has reported yet.
bool WorstReportedAhead(float& worst)
{
    const State& s = *sState;
    bool any = false;
    worst = 1e9f;
    for (int machine = 0; machine < MachineCount(); ++machine)
        if (machine != g_pNetworkSessionBase->GetLocalMachineId() && s.net.haveReported[machine])
        {
            worst = std::min(worst, s.net.reportedAhead[machine]);
            any = true;
        }
    return any;
}

// The input delay: how far ahead of need the others get this machine's
// inputs (as they report it) tells whether they predict them for long. More
// than two steps and a half: a step more of delay; more than a quarter of a
// step early: a step less, down to the starting delay (a step's change moves
// the measure by a step: it cannot cross back). So the others predict this
// machine's inputs for one or two steps, which a rollback replays within a
// 60 FPS frame. A change at most every three seconds, which the measures need
// to follow it.
void ChooseDelay()
{
    State& s = *sState;
    if (s.net.delayChange || CurrentStep() < s.net.delayChangedAt + kDelayEvery) return;
    float worst;
    if (!WorstReportedAhead(worst)) return;
    if (worst < kLengthenBelow && s.net.delay < kMaxInputDelay)
        s.net.delayChange = 1;
    else if (worst > kShortenAbove && s.net.delay > s.options.inputDelay)
        s.net.delayChange = -1;
}

// The time sync. A machine that runs ahead predicts the others' inputs for
// longer, and rolls back further, than one behind it, which gets their inputs
// early. Each machine measures how far ahead of it each other machine's
// inputs come (messages waiting less steps predicted: that machine's input
// delay less the latency less how far this one runs ahead), and sends what
// it measures with its own delay; half the difference between the two
// measures, the delays taken out, is how far it runs ahead, the latency
// cancelled. The one ahead then runs its steps a little slower and the one
// behind a little faster until they meet (KeepTogether).
void SyncTime()
{
    State& s = *sState;
    NetworkInputRouter* router = Router();
    const int local = g_pNetworkSessionBase->GetLocalMachineId();
    // Over more than two machines, how far this one is ahead of the furthest
    // behind; behind all the others, of the nearest.
    float lead = 0;
    bool measured = false;
    for (int machine = 0; machine < MachineCount(); ++machine)
    {
        if (machine == local) continue;
        const unsigned first = s.net.firstPredicted[machine];
        const float ahead = first ? -static_cast<float>(s.net.lastInputFrame - first + 1)
                                  : static_cast<float>(router->m_InputQueue[machine].GetCount());
        s.net.queuedAhead[machine] += (ahead - s.net.queuedAhead[machine]) * kAheadSmoothing;
        if (!s.net.haveReported[machine]) continue;
        const float ofIt = (s.net.reportedAhead[machine] - s.net.queuedAhead[machine]
                            - static_cast<float>(s.net.delay - s.net.reportedDelay[machine])) / 2;
        lead = measured ? std::max(lead, ofIt) : ofIt;
        measured = true;
    }
    const float pace = KeepTogether(s.net.lead, lead, Frame(s.hostFrame).dt[fixedIndexOf()]);
    bool isCurrentPredictable = PredictablePhases(CurrentPhases());
    // A phase without prediction waits for the inputs instead: on its way in, the
    // input delay takes the steps the others predicted this machine's inputs for
    // (and one for the jitter), since the measure stops seeing them there; on its
    // way out, it gives them back. Up to kMaxLockstepDelay, above the delay a
    // predicting phase may take: a steady delay there beats waiting on every step
    // when the machines are far apart.
    if (s.net.isPrevFramePhasePredictable && !isCurrentPredictable)
    {
        // Steps of the last lockstep not given back yet (can_capture spreads
        // them) are in the delay still, and go back with the new ones.
        const int notGivenBack = s.net.delayChange < 0 ? -s.net.delayChange : 0;
        float worst;
        int added = 0;
        if (WorstReportedAhead(worst)) added = static_cast<int>(std::ceil(-worst)) + 1;
        added = std::clamp(added, 0, kMaxLockstepDelay - s.net.delay);
        s.net.addedStepsInLockstep = notGivenBack + added;
        s.net.delayChange = added;
    }
    else if (!s.net.isPrevFramePhasePredictable && isCurrentPredictable)
    {
        s.net.delayChange = -s.net.addedStepsInLockstep;
        s.net.addedStepsInLockstep = 0;
    }
    s.net.isPrevFramePhasePredictable = isCurrentPredictable;
    if (!s.active || !isCurrentPredictable) return;
    ChooseDelay();
    s.net.leadSum += std::fabs(s.net.lead);
    s.net.maxLead = std::max(s.net.maxLead, static_cast<double>(std::fabs(s.net.lead)));
    ++s.net.leadSamples;
    static_cast<FixedUpdateTask*>(s.tasks.list[fixedIndexOf()])->mAccumulatedDeltaT += pace;
    (pace < 0 ? s.net.slowedSeconds : s.net.hurriedSeconds) += std::fabs(pace);
}

bool StillWaits(std::uint64_t now)
{
    const Waits& waits = sState->net.waits;
    return waits.sinceNs && now - waits.triedNs < kStillWaitsNs;
}

// A step waits for another machine's inputs: from its first frame until it
// runs (EndWait). `window`: with as many steps predicted as may be; `why`:
// why it could not predict (NoPrediction).
bool Wait(bool window, const char* why)
{
    Waits& waits = sState->net.waits;
    const std::uint64_t now = NowNs();
    if (!StillWaits(now))
    {
        waits.sinceNs = now;
        waits.window = window;
        waits.why = why;
        waits.frame = CurrentStep() + 1;
        ++(window ? sState->net.windowWaits : sState->net.lockstepWaits);
    }
    waits.triedNs = now;
    return false;
}

void EndWait()
{
    State& s = *sState;
    Waits& waits = s.net.waits;
    if (!waits.sinceNs) return;
    const std::uint64_t now = NowNs(), ns = (StillWaits(now) ? now : waits.triedNs) - waits.sinceNs;
    waits.sinceNs = 0;
    (waits.window ? waits.windowNs : waits.lockstepNs) += ns;
    waits.longestNs = std::max(waits.longestNs, ns);
    if (ns < kSeenWaitNs) return;
    ++waits.seen;
    waits.seenNs += ns;
    if (ns >= kLongWaitNs)
    {
        ++waits.longOnes;
        waits.lastLongNs = ns;
    }
    // Each wait players see: why its step waited, and where the match was.
    char tracking[64];
    if (s.active)
        std::snprintf(tracking, sizeof tracking, "%u steps after tracking from %u", waits.frame - s.trackingFrom,
                      s.trackingFrom);
    else
        std::snprintf(tracking, sizeof tracking, "not tracking");
    Log("WAITED %.0f ms for inputs before frame %u (%s: %s; %s; input delay %d; time sync lead %.2f steps)\n", ns / 1e6,
        waits.frame, waits.window ? "prediction window full" : "a phase without prediction",
        waits.why ? waits.why : "-", tracking, s.net.delay, s.net.lead);
}

// The steps after tracking starts (AfterStart): followed at each frame start,
// logged as they end or when tracking starts again first.
void LogAfterStart()
{
    State& s = *sState;
    AfterStart& a = s.net.afterStart;
    if (!a.from) return;
    const Waits& w = s.net.waits;
    const auto count = [](std::uint64_t now, std::uint64_t then) { return static_cast<unsigned long long>(now - then); };
    Log("AFTER TRACKING FROM %u, %u steps: %llu corrections (%llu steps replayed), deepest prediction %u steps; "
        "waits: %llu with the window full (%.0f ms), %llu without prediction (%.0f ms), %llu of %.0f ms or more; "
        "time sync lead %.2f -> %.2f steps (farthest %.2f), slowed %.0f ms, hurried %.0f ms; input delay %d -> %d\n",
        a.from, a.lastStep - a.from, count(s.net.correctionRollbacks, a.corrections), count(s.stats.replayed, a.replayed),
        a.deepest, count(s.net.windowWaits, a.windowWaits), (w.windowNs - a.windowNs) / 1e6,
        count(s.net.lockstepWaits, a.lockstepWaits), (w.lockstepNs - a.lockstepNs) / 1e6, count(w.seen, a.seen),
        kSeenWaitNs / 1e6, a.leadAtStart, s.net.lead, a.farthestLead, (s.net.slowedSeconds - a.slowed) * 1e3,
        (s.net.hurriedSeconds - a.hurried) * 1e3, a.delayAtStart, s.net.delay);
    a.logged = a.from;
    a.from = 0;
}

void FollowAfterStart()
{
    State& s = *sState;
    AfterStart& a = s.net.afterStart;
    if (a.from != s.trackingFrom && a.logged != s.trackingFrom)
    {
        LogAfterStart(); // the last one's, cut short
        const Waits& w = s.net.waits;
        a.from = s.trackingFrom;
        a.corrections = s.net.correctionRollbacks;
        a.replayed = s.stats.replayed;
        a.windowWaits = s.net.windowWaits;
        a.lockstepWaits = s.net.lockstepWaits;
        a.windowNs = w.windowNs;
        a.lockstepNs = w.lockstepNs;
        a.seen = w.seen;
        a.slowed = s.net.slowedSeconds;
        a.hurried = s.net.hurriedSeconds;
        a.leadAtStart = a.farthestLead = s.net.lead;
        a.deepest = 0;
        a.delayAtStart = s.net.delay;
        // The time sync's measures as tracking starts: how far ahead each
        // other machine's inputs come here, and ours there (with its delay).
        char measures[192] = "";
        int length = 0;
        const int local = g_pNetworkSessionBase->GetLocalMachineId();
        for (int machine = 0; machine < MachineCount() && length < int(sizeof measures); ++machine)
            if (machine != local)
                length += std::snprintf(measures + length, sizeof measures - length,
                                        "%s machine %d %.2f here, %.2f there (delay %d)", length ? "," : "", machine,
                                        s.net.queuedAhead[machine], s.net.reportedAhead[machine],
                                        s.net.reportedDelay[machine]);
        Log("time sync as tracking starts from %u: lead %.2f steps, input delay %d (%d to give back);%s\n", a.from,
            s.net.lead, s.net.delay, s.net.delayChange < 0 ? -s.net.delayChange : s.net.addedStepsInLockstep, measures);
    }
    if (a.from != s.trackingFrom) return;
    a.lastStep = s.latest;
    const unsigned oldest = OldestPredicted();
    if (oldest && s.latest >= oldest) a.deepest = std::max(a.deepest, s.latest - oldest + 1);
    if (std::fabs(s.net.lead) > std::fabs(a.farthestLead)) a.farthestLead = s.net.lead;
    if (s.latest >= a.from + kAfterStartSteps) LogAfterStart();
}
} // namespace

// RECHARGED_ROLLBACK, at the start of a frame, before any task sets up its
// cameras and views.
void NetplayFrameStart()
{
    State& s = *sState;
    // Steps the hook between steps did not see (one whose presentation stopped
    // the simulation): undone when they predicted, the match goes on without
    // the rollback otherwise.
    const unsigned now = CurrentStep();
    if (now != s.latest)
    {
        bool predicted = false;
        for (unsigned f = s.latest + 1; f <= now; ++f)
            predicted = predicted || (InputsFor(f).frame == f && AnyPredicted(InputsFor(f)));
        if (!predicted || now < s.latest)
        {
            Stop("a step the rollback did not see");
            return;
        }
        ++s.net.undone;
        RollBack(s.latest, s.latest, s.replay, s.checksum);
    }
    // A step that predicted and changed the match's phase: it runs again when
    // its inputs have all arrived.
    if (s.net.undoFrom)
    {
        const unsigned from = s.net.undoFrom;
        s.net.undoFrom = 0;
        if (from <= s.latest && from > 0)
        {
            ++s.net.undone;
            RollBack(from - 1, from - 1, s.replay, s.checksum);
        }
    }
    Resolve();
    UpdateConfirmed();
    RecordFinalSteps();
    {
        const unsigned oldest = OldestPredicted();
        sUnconfirmedSteps.store(oldest && s.latest >= oldest ? int(s.latest - oldest + 1) : 0,
                                std::memory_order_relaxed);
    }
    SyncTime();
    FollowAfterStart();
    // A divergence ends the match as the game's own check did (which the
    // prediction bypasses): the network error, kept by objects no rollback
    // restores.
    if (s.net.matchDesync && !s.net.desyncShown)
    {
        s.net.desyncShown = true;
        if (s.net.seedDesync)
            gNetworkSyncState->OnRandomSeedMismatch(static_cast<int>(s.net.matchDesyncFrame));
        else
            gNetworkSyncState->OnChecksumMismatch(static_cast<int>(s.net.matchDesyncFrame));
    }
}

// A misprediction the rollback can no longer correct at step `frame`, or a
// disc read that started on predicted inputs: kept for a desync's dossier,
// which says why it desynced. `replayEnd`: a refused rollback's, else 0.
void NoteLoss(DesyncDossierLossKind kind, unsigned frame, unsigned replayEnd)
{
    State& s = *sState;
    if (s.net.lossCount < kDesyncDossierLosses)
        s.net.losses[s.net.lossCount] = {frame, s.latest, kind, replayEnd};
    ++s.net.lossCount;
}

// The performance overlay (netplay_snapshot.cpp): this machine's input delay,
// in steps, and the most steps predicted at once since the last call. False
// outside a network match with rollback.
bool OverlayNumbers(int& delay, int& predicted)
{
    if (!mscharged_rollback_predicting() || !g_pGame) return false;
    std::lock_guard lock(sMutex);
    State& s = *sState;
    delay = s.net.delay;
    predicted = static_cast<int>(s.net.shownDepth);
    s.net.shownDepth = 0;
    return true;
}

void SnapshotCounts(ChargedNetplaySnapshot& snapshot)
{
    std::lock_guard lock(sMutex);
    if (!sState || !sState->options.netplay) return;
    const Netplay& n = sState->net;
    snapshot.playing = snapshot.rollback && sState->active && PredictablePhases(CurrentPhases()) ? 1 : 0;
    const auto ms = [](std::uint64_t ns) { return static_cast<unsigned>(ns / 1'000'000); };
    snapshot.waits = static_cast<unsigned>(n.waits.seen);
    snapshot.waited_ms = ms(n.waits.seenNs);
    snapshot.long_waits = static_cast<unsigned>(n.waits.longOnes);
    snapshot.last_long_wait_ms = ms(n.waits.lastLongNs);
    snapshot.rollbacks = static_cast<unsigned>(sState->stats.rollbacks);
    snapshot.rollback_ms = ms(sState->stats.rollbackNs);
    snapshot.slowed_ms = static_cast<unsigned>(n.slowedSeconds * 1000);
    snapshot.hurried_ms = static_cast<unsigned>(n.hurriedSeconds * 1000);
    snapshot.desyncs = static_cast<unsigned>(n.desyncs);
}

NetCounts NetCountsNow()
{
    const Netplay& n = sState->net;
    NetCounts counts{};
    std::copy(std::begin(n.mispredictions), std::end(n.mispredictions), counts.mispredictions);
    counts.predictedSteps = n.predictedSteps;
    counts.correctionRollbacks = n.correctionRollbacks;
    counts.undone = n.undone;
    counts.truncated = n.truncated;
    counts.keptPredicted = n.keptPredicted;
    counts.impossible = n.impossible;
    counts.stoppedPredicted = n.stoppedPredicted;
    counts.lockstepWaits = n.lockstepWaits;
    counts.windowWaits = n.windowWaits;
    counts.delayLonger = n.delayLonger;
    counts.delayShorter = n.delayShorter;
    return counts;
}

} // namespace mscharged::rollback

using namespace mscharged::rollback;

extern "C" bool mscharged_rollback_predicting(void)
{
    if (!Running() || !sState->options.netplay || !g_pNetworkSessionBase || !gNetworkInputRouter) return false;
    return g_pNetworkSessionBase->GetSessionMode() != NET_MODE_LOCAL && !gNetworkInputRecording->mPlaybackReady;
}

// Any thread: the steps the match ran ahead of its inputs at the last frame.
extern "C" int mscharged_rollback_unconfirmed_steps(void)
{
    return sUnconfirmedSteps.load(std::memory_order_relaxed);
}

// Before the front end reads an image into the match's memory (a captain's
// super ability picture): no rollback could go back past the read, so a
// replay starts none (it runs under the hooks' lock already), nor does a
// frame while steps have inputs still predicted. The read waits, and with it
// the prediction (CanPredict), until those steps have their inputs.
extern "C" bool mscharged_rollback_read_waits(void)
{
    if (!Running()) return false;
    if (sState->resimulating) return true;
    std::lock_guard lock(sMutex);
    State& s = *sState;
    const bool waited = s.net.readWaiting && s.hostFrame <= s.net.readWaitFrame + 1;
    s.net.readWaiting = s.active && s.options.netplay && OldestPredicted();
    if (!s.net.readWaiting) return false;
    if (!waited) Log("DISC READ WAITS from frame %u: steps from %u still predicted\n", s.latest, OldestPredicted());
    s.net.readWaitFrame = s.hostFrame;
    ++s.net.readWaitFrames;
    return true;
}

extern "C" int mscharged_rollback_network_reset(void)
{
    std::lock_guard lock(sMutex);
    State& s = *sState;
    if (s.active) Stop("a new match");
    s.net.matchDesync = s.net.desyncShown = false;
    for (StepInputs& inputs : s.net.inputs) inputs.frame = ~0u;
    s.net.lastInputFrame = 0;
    std::fill(std::begin(s.net.firstPredicted), std::end(s.net.firstPredicted), 0u);
    s.net.haveLastReal = false;
    s.net.waitThrough = s.net.undoFrom = s.net.audioAfter = 0;
    s.net.captured = s.net.haveConfirmed = false;
    s.net.remoteCount = 0;
    s.net.sentCount = 0;
    s.net.haveMatched = false;
    // No step's checksum yet: an empty slot must not pass for step 0's (or for
    // the last match's steps) when another machine's arrives.
    for (SyncPoint& point : s.net.history) point.frame = ~0u;
    ForgetConfirmed();
    std::fill(std::begin(s.net.queuedAhead), std::end(s.net.queuedAhead), 0.0f);
    std::fill(std::begin(s.net.haveReported), std::end(s.net.haveReported), false);
    s.net.delay = s.options.inputDelay;
    s.net.shownDepth = 0;
    s.net.delayChange = 0;
    s.net.delayChangedAt = 0;
    s.net.lead = 0;
    s.net.waits.sinceNs = 0;
    s.net.afterStart = AfterStart{};
    s.net.addedStepsInLockstep = 0;
    s.net.isPrevFramePhasePredictable = true;
    s.net.readWaiting = false;
    s.net.readStartedAt = 0;
    s.net.lossCount = 0;
    s.net.atGameStart = NetCountsNow();
    // The router resets on the thread that runs the steps: they all run with
    // IEEE rounding and denormals, whatever a library left on the thread.
    const std::uint64_t fp = mscharged::platform::StandardFpEnvironment();
    s.net.fp = {static_cast<std::uint32_t>(fp), static_cast<std::uint32_t>(mscharged::platform::FpControl())};
    if (fp & mscharged::platform::kFpNonStandard)
        Log("FP CONTROL %#llx at the match start, now %#llx\n", static_cast<unsigned long long>(fp),
            static_cast<unsigned long long>(mscharged::platform::FpControl()));
    for (Before& before : sBefore) before = Before{};
    sRecordNext = 0;
    sRecordStopped = false;
    sUnconfirmedSteps.store(0, std::memory_order_relaxed);
    Log("network match: input delay %d steps\n", s.options.inputDelay);
    FlushLog();
    return s.options.inputDelay;
}

extern "C" bool mscharged_rollback_has_input(void)
{
    std::lock_guard lock(sMutex);
    State& s = *sState;
    NetworkInputRouter* router = Router();
    if (router->mQueueCursor < router->mQueueLimit) return true; // the input delay's first steps
    const unsigned frame = CurrentStep() + 1;
    if (!CanPredict(frame))
    {
        // As the original router: every machine's inputs for the step, and
        // none still predicted before it.
        bool ready = !OldestPredicted();
        for (int machine = 0; ready && machine < MachineCount(); ++machine)
        {
            const StepInputs& kept = InputsFor(frame);
            ready = (kept.frame == frame && !kept.predicted[machine]) || router->m_InputQueue[machine].GetCount() > 0;
        }
        return ready || Wait(false, NoPrediction(frame));
    }
    if (const unsigned oldest = OldestPredicted(); oldest && frame - oldest + 1 >= static_cast<unsigned>(kMaxDepth))
        return Wait(true, "as many steps predicted as a rollback goes back");
    return true;
}

// After a capture, before its step runs: the message leaves now, not at the
// frame's end, which comes after the drawing and the wait for the next frame.
// The other machines get it up to a frame earlier.
extern "C" void mscharged_rollback_send_inputs(void)
{
    NetworkSocket* socket = g_pNetworkSessionBase->GetDirectSocket();
    if (!socket || !socket->mReliableSocket.mInitialized) return;
    ReliableSocket& transport = socket->mReliableSocket;
    for (int n = 0; n < std::min<int>(transport.mConnectionCount, std::size(transport.mConnections)); ++n)
        if (TransportConnection* connection = transport.mConnections[n];
            connection && connection->GetState() == TransportConnection::STATE_6)
            connection->UpdateConnected();
}

// While a step waits, nothing new leaves that would repeat what was lost: it
// goes out again every frame, and the wait ends as soon as the connection
// carries anything.
extern "C" int mscharged_rollback_resend_after(int ms)
{
    return Running() && StillWaits(NowNs()) ? std::min(ms, kRepeatWhileWaitingMs) : ms;
}

// The fixed update's step could not run: it stays due, and is tried again at
// the next frame, not a step's time later. The time kept is bounded (the rest
// of the wait is lost), and steps undone, which run again, keep theirs.
extern "C" bool mscharged_rollback_step_waits(float* accumulated)
{
    if (!mscharged_rollback_predicting() || !StillWaits(NowNs())) return false;
    const unsigned step = CurrentStep();
    const unsigned again = sState->net.waitThrough > step + 1 ? sState->net.waitThrough - step - 1 : 0;
    *accumulated = std::min(*accumulated + g_fFixedUpdateTick,
                            (kMostTimeKept + static_cast<float>(again)) * g_fFixedUpdateTick);
    return true;
}

extern "C" void mscharged_rollback_input_ready(void)
{
    std::lock_guard lock(sMutex);
    State& s = *sState;
    EndWait();
    NetworkInputRouter* router = Router();
    const int machines = MachineCount();
    if (!s.net.haveLastReal)
    {
        for (int machine = 0; machine < machines; ++machine)
        {
            s.net.lastRaw[machine] = FromRouter(machine);
            s.net.lastReal[machine] = FromRouter(machine);
        }
        s.net.haveLastReal = true;
    }
    const unsigned frame = CurrentStep() + 1;
    StepInputs& kept = InputsFor(frame);
    // A step undone and run again: the inputs that arrived for it then.
    const bool again = kept.frame == frame;
    // Match replays: the router's checksum and seed before this run.
    sBefore[frame % kInputRing] = {frame, router->mCurrentCRC, GetNetworkRandomSeed()};
    if (!sRecordNext && mscharged::replay::RecordingNetworkMatch())
    {
        sRecordNext = frame;
        mscharged::replay::NoteNetworkMatchStart();
    }
    StepInputs step{};
    step.frame = frame;
    step.machineCount = machines;
    if (router->mQueueCursor < router->mQueueLimit)
    {
        ++router->mQueueCursor;
        for (int machine = 0; machine < machines; ++machine) step.machines[machine] = Predicted(machine);
    }
    else
        for (int machine = 0; machine < machines; ++machine)
        {
            NetworkInputMessageQueue& queue = router->m_InputQueue[machine];
            // Run again: what the step learnt when it first ran stays.
            if (again)
            {
                step.ranPredicted[machine] = kept.ranPredicted[machine];
                step.mispredicted[machine] = kept.mispredicted[machine];
            }
            if (again && !kept.predicted[machine])
            {
                step.machines[machine] = kept.machines[machine];
                s.net.lastReal[machine] = kept.machines[machine];
                Mirror(machine, kept.machines[machine]);
            }
            else if (!s.net.firstPredicted[machine] && queue.GetCount() > 0)
                step.machines[machine] = Arrived(machine, queue.Pop());
            else
            {
                step.machines[machine] = Predicted(machine);
                step.predicted[machine] = step.ranPredicted[machine] = true;
                if (!s.net.firstPredicted[machine]) s.net.firstPredicted[machine] = frame;
            }
        }
    kept = step;
    if (AnyPredicted(step))
    {
        const unsigned depth = frame - OldestPredicted() + 1;
        ++s.net.predictedSteps;
        ++s.net.predictedDepth[std::min<unsigned>(depth, kMaxDepth)];
        s.net.shownDepth = std::max(s.net.shownDepth, depth);
    }
    Compose(step, s.pending);
    ApplyRollbackInputs(&s.pending);
    s.haveInputs = true;
    s.net.lastInputFrame = frame;
    RecordFinalSteps();
}

extern "C" bool mscharged_rollback_can_capture(void)
{
    std::lock_guard lock(sMutex);
    State& s = *sState;
    const unsigned frame = CurrentStep();
    if (s.net.captured && frame <= s.net.capturedFrame) return false;
    s.net.captured = true;
    s.net.capturedFrame = frame;
    // A step less of input delay (of those asked): this step's capture is left
    // out, and the others wait for this machine's next inputs a step longer.
    // While the steps cannot predict yet (the settling after tracking starts)
    // each capture left out is a wait there, and several in a row show as a
    // hitch: the delay goes back once they predict, a step every
    // kGiveBackEvery, which the others' prediction covers.
    const bool givesBack = s.net.delayChange < 0
        && (!s.active || Settled(frame + 1))
        && frame >= s.net.delayChangedAt + kGiveBackEvery;
    if (givesBack)
    {
        ++s.net.delayChange;
        --s.net.delay;
        s.net.delayChangedAt = frame;
        ++s.net.delayShorter;
        Log("input delay %d steps from frame %u\n", s.net.delay, frame);
        return false;
    }
    return true;
}

extern "C" int mscharged_rollback_extra_captures(void)
{
    std::lock_guard lock(sMutex);
    State& s = *sState;
    if (s.net.delayChange <= 0) return 0;
    // Steps more: the same inputs once more for each.
    int steps = s.net.delayChange;
    s.net.delayChange = 0;
    s.net.delay += steps;
    s.net.delayChangedAt = CurrentStep();
    ++s.net.delayLonger;
    Log("input delay %d steps from frame %u\n", s.net.delay, s.net.delayChangedAt);
    return steps;
}

// A machine's own pair's frame word (tweak patch 0130): over more than two
// machines each hears how far ahead of need its inputs reach this one, not the
// average over all, so each slows down to the pair it runs furthest ahead of.
extern "C" unsigned mscharged_rollback_sync_word(int machine)
{
    std::lock_guard lock(sMutex);
    const State& s = *sState;
    const float ahead = machine >= 0 && machine < kMachines ? s.net.queuedAhead[machine] : 0.0f;
    const auto measure = static_cast<std::int32_t>(std::lround(ahead * 256.0f));
    return (static_cast<unsigned>(s.net.delay) << 24) | (static_cast<unsigned>(measure) & 0xFFFFFFu);
}

extern "C" int mscharged_rollback_sync_data(unsigned* checksum, unsigned* frame, unsigned* seed)
{
    std::lock_guard lock(sMutex);
    State& s = *sState;
    // Every other step the checksum, the others the time sync's measure (the
    // other machines' average, by 256ths of a step).
    if (CurrentStep() % 2 == 0 && s.net.haveConfirmed)
    {
        const SyncPoint& point = s.net.history[s.net.confirmed % kConfirmedRing];
        if (point.frame != s.net.confirmed) return 0;
        // Kept for a desync's dossier (once: the confirmed step may stay).
        if (!s.net.sentCount || s.net.sent[(s.net.sentCount - 1) % kSentChecks] != point.frame)
            s.net.sent[s.net.sentCount++ % kSentChecks] = point.frame;
        *checksum = point.checksum;
        *frame = point.frame;
        *seed = point.seed;
        return 1;
    }
    float ahead = 0;
    int others = 0;
    for (int machine = 0; machine < MachineCount(); ++machine)
        if (machine != g_pNetworkSessionBase->GetLocalMachineId())
        {
            ahead += s.net.queuedAhead[machine];
            ++others;
        }
    const auto measure = static_cast<std::int32_t>(std::lround(ahead / std::max(others, 1) * 256.0f));
    *frame = (static_cast<unsigned>(s.net.delay) << 24) | (static_cast<unsigned>(measure) & 0xFFFFFFu);
    return 2;
}
