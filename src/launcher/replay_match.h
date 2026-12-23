#pragma once

#include "launcher/match_report.h"
#include "platform/match_replay_file.h"

#include <filesystem>
#include <string>
#include <vector>

// A replay's match in words and numbers, the same on the launcher's Replays
// page and the game's REPLAYS: who played it, by which rules, its match stats
// (match_report.h) and the names they use, in the menus' language.
namespace mscharged::launcher
{
// A side's players by name, a party's two as "Leader & Partner" (a local
// player 2 a guest), "?" for none.
std::string TeamNames(const std::string& name, int name_kind, const std::string& partner, int partner_kind);
std::string ReplaySideNames(const replay::FileInfo& info, int side);

struct ReplayMatch
{
    replay::FileInfo info;
    int stadium = -1;
    int limit_type = 0, game_time = 0, goal_limit = 0, skill = -1;
    bool online = false;
    MatchReport report;
    std::string error; // why the replay cannot be read; empty when it was
};
// Reads and works it out (a worker's: a long match takes a moment).
ReplayMatch ReadReplayMatch(const std::filesystem::path& path);
// Where, how long and by which rules it was played.
std::vector<std::string> MatchFacts(const ReplayMatch& match);

// A captain by name ("?" for none).
const char* CaptainText(int team);
// A player of a side by name: the captain, a sidekick, the goalie.
std::string PlayerName(const SideReport& side, int player);
// Who played a side: their names online (the captain in replays from before
// names), else the controllers (Player 1) or the CPU.
std::string SideLabel(const ReplayMatch& match, int side);
// An item as the game names it: its kind and how many (Banana ×3), a
// captain's ability by the captain.
std::string ItemName(int type, int count);
// Who scored a goal, and how ("assist Toad  ·  One-timer"; empty: nothing special).
std::string GoalScorer(const MatchReport& report, const GoalLine& goal);
std::string GoalNote(const MatchReport& report, const GoalLine& goal);

// The totals in the order shown, without those neither side has (goals, shots
// and possession always).
struct StatLine
{
    const char* label;
    std::array<int, 2> values;
    bool percent;
};
std::vector<StatLine> StatLines(const MatchReport& report);
// The players' columns in the order shown, by name.
inline constexpr std::size_t kPlayerColumns = std::size_t(PlayerColumn::Count);
std::array<const char*, kPlayerColumns> PlayerColumnNames();
} // namespace mscharged::launcher
