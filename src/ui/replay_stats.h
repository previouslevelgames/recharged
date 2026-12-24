#pragma once

#include "launcher/replay_match.h"
#include "ui/rui_kit.h"

#include <array>
#include <memory>
#include <string>

// A replay's match stats on its page of REPLAYS, under WATCH: the totals side
// by side, the goals, the match from kickoff to its end, where the shots were
// taken, the items and each player's numbers, as the launcher's Replays page
// has them (launcher/replay_match.h).
namespace mscharged::ui
{
struct ReplayStats
{
    std::string key; // the replay's (LiveModel::Game::key); empty: none opened
    std::shared_ptr<const launcher::ReplayMatch> match; // none while it is read
    std::string facts; // where, how long and by which rules it was played
    // Each side's captain and sidekicks, from the player's disc; 0: none yet.
    std::array<std::array<ImTextureID, 4>, 2> heads{};

    void Take(std::shared_ptr<const launcher::ReplayMatch> read);
};

// The sidekicks beside the captains of the replay's row.
void AddSidekicks(const ReplayStats& stats, List::LiveGame& row);
// `sides`: their names, as the page's top has them.
void DrawReplayStats(const ReplayStats& stats, const std::array<std::string, 2>& sides, List& list);
} // namespace mscharged::ui
