#pragma once

#include "platform/achievement_rule.h"
#include "platform/achievement_values.h"
#include "platform/retro_client.h"
#include "runtime/host_overlay.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mscharged::runtime
{
// RetroAchievements in the running game: for a player who signed in on the
// launcher's page, the site's achievements judged on the game's values after
// each of its frames, and the cards that tell what was unlocked and when they
// do not count. On the host loop's thread.
class AchievementsHost
{
public:
    using Clock = std::chrono::steady_clock;
    using Log = std::function<void(const std::string& line)>;
    // The texture of the picture at `url`, 0 while there is none.
    using Pictures = std::function<std::uint64_t(const std::string& url)>;

    AchievementsHost(platform::RetroAccount account, std::filesystem::path disc, const std::string& version,
                     ChargedAchievementValuesFunction values, Log log);

    // Once a frame, after the game's own. `tweaks`: the game options the game
    // module plays with; `helped`: something else plays or changes the match.
    void Frame(unsigned tweaks, bool helped, Clock::time_point now);
    // The cards to show now.
    std::vector<HostOverlay::Status> Cards(const Pictures& pictures, Clock::time_point now);
    // The program ends: an unlock on its way still gets to the site.
    void Finish() { client_->Finish(); }

private:
    struct Card
    {
        HostOverlay::Status status;
        std::string picture; // its address
        Clock::time_point since;
    };
    void Say(std::string title, std::string text, std::string hint, Clock::time_point now,
             std::string picture = {}, Clock::duration time = std::chrono::seconds(8));
    void Tell(const platform::RetroClient::News& news, Clock::time_point now);
    void TellPause(unsigned tweaks, bool in_match, Clock::time_point now);

    ChargedAchievementValuesFunction values_;
    Log log_;
    platform::AchievementRule rule_;
    platform::AchievementRule::Verdict verdict_ = platform::AchievementRule::Verdict::Counts;
    unsigned pausing_ = 0; // the options the last note named
    bool pause_told_in_match_ = false;
    bool ready_ = false;
    std::unique_ptr<platform::RetroClient> client_;
    std::deque<Card> cards_;
    unsigned told_ = 0;
};
}
