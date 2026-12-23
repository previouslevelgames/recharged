#pragma once

#include "launcher/image_library.h"
#include "platform/match_replay_file.h"
#include "runtime/team_pictures.h"
#include "ui/rui_pages.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace mscharged::runtime
{
// The player's replays for the main menu's REPLAYS page: the launcher's list,
// read when the page opens, a replay's match stats when its own opens, and the
// game image one plays on. On the host loop's thread; the files are read on
// others.
class ReplayPage
{
public:
    using Log = std::function<void(const std::string& line)>;

    // `folder`: the replays; `disc`: the image the game runs, and `library`
    // the player's game folder, for replays of another release.
    ReplayPage(std::filesystem::path folder, std::filesystem::path disc, launcher::LibraryFolder library,
               TeamPictures& pictures, Log log);
    ~ReplayPage();
    ReplayPage(const ReplayPage&) = delete;
    ReplayPage& operator=(const ReplayPage&) = delete;

    // The list is read as the page opens, the replay `key` as its own does.
    void Show(bool page, const std::optional<std::string>& key);
    // The page's rows, or why there are none.
    const ui::LiveModel& Model() const { return model_; }
    // The match stats of the replay last opened.
    const ui::ReplayStats& Stats() const { return stats_; }

    // What it takes to watch the replay of a row's key: looked for beside the
    // game, then told by Take, once.
    struct Ready
    {
        std::filesystem::path replay;
        std::filesystem::path image; // empty: it cannot be watched
        std::string why;             // then: what to tell the player
    };
    bool Prepare(const std::string& key); // false: no such replay, or one is being prepared
    std::optional<Ready> Take();

private:
    template <class Result> struct Job
    {
        std::thread thread;
        std::atomic<bool> done{false};
        Result result;
        ~Job()
        {
            if (thread.joinable()) thread.join();
        }
    };
    void MakeRows();
    void ShowStats(const std::string& key);
    const replay::Listing* Find(const std::string& key) const;

    const std::filesystem::path folder_, disc_;
    const launcher::LibraryFolder library_;
    TeamPictures& pictures_;
    const Log log_;
    std::vector<replay::Listing> listings_;
    ui::LiveModel model_;
    bool shown_ = false, listed_ = false, pictured_ = false;
    std::unique_ptr<Job<std::vector<replay::Listing>>> reading_;
    std::unique_ptr<Job<Ready>> preparing_;
    ui::ReplayStats stats_;
    // The replay being read, and whose it is.
    std::unique_ptr<Job<std::shared_ptr<const launcher::ReplayMatch>>> opening_;
    std::string opening_key_;
};
} // namespace mscharged::runtime
