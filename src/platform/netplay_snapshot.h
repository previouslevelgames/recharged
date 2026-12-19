#pragma once

// The network numbers of the performance overlay, whether another machine is
// out of reach, and the question before an online match. The game module fills
// it (charged_netplay_snapshot); the host reads it after a game frame, on the
// thread that runs the game's tasks.
struct ChargedNetplaySnapshot
{
    // Connected to another machine (LAN or online, lobby or match): 1; 0
    // otherwise, logging in and searching too.
    int network;
    // The slowest connection's round trip in ms, as the game's own transport
    // measures it (a ping every 2 s, the other end's wait taken out); -1
    // without a connection.
    int round_trip_ms;
    // How long the connection silent the longest has been: up to about 1 s as
    // long as all is well (the machines send a sign of life each second). At
    // silence_limit_ms it closes, and the match is over.
    int silence_ms;
    int silence_limit_ms;
    // A network match with rollback: 1, and the two numbers below.
    int rollback;
    int input_delay_ms;  // this machine's input delay
    int predicted_steps; // the most steps predicted at once since the last read
    int playing;         // 1 in play, not while the match loads or shows a scene
    // What the rollback matches cost so far, all counted since the game's
    // start (netplay_report.h logs a match's): the waits for another
    // machine's inputs of 40 ms or more (shorter ones don't show), how long in
    // all, and the last one of 100 ms or more with how many there were; the
    // corrections, with their time; the steps' time the machines' time sync
    // took off or added; the desyncs.
    unsigned waits, waited_ms;
    unsigned long_waits, last_long_wait_ms;
    unsigned rollbacks, rollback_ms;
    unsigned slowed_ms, hurried_ms;
    unsigned desyncs;
    // Both players accept a match before it starts (issue #249), both counted
    // since the game's start: how often this player was asked to, and how
    // often their search went on because the other one didn't answer in time.
    unsigned questions;
    unsigned searches_on;
};

#ifdef __cplusplus
extern "C" {
#endif
// Game module entry: fills `snapshot` when `size` matches this build's
// struct; false otherwise. Each call starts predicted_steps afresh.
typedef bool (*ChargedNetplaySnapshotFunction)(ChargedNetplaySnapshot* snapshot, unsigned size);
#ifdef __cplusplus
}
#endif
