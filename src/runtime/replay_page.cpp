#include "runtime/replay_page.h"

#include "bootstrap/texts.h"
#include "launcher/replay_match.h"
#include "platform/game_presence.h"
#include "platform/path.h"
#include "platform/replay_image.h"

#include <SDL3/SDL_time.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cstdio>

namespace mscharged::runtime
{
namespace
{
// As many as the launcher's page lists.
constexpr std::size_t kListed = 1000;

std::string KeyOf(const replay::Listing& listing)
{
    return std::string(ui::kReplayKey) + PathUtf8(listing.path.filename());
}

std::string LocalTime(std::int64_t seconds)
{
    SDL_DateTime time{};
    if (!SDL_TimeToDateTime(SDL_SECONDS_TO_NS(seconds), &time, true)) return {};
    char text[48];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d", time.year, time.month, time.day, time.hour,
                  time.minute);
    return text;
}

// The replay is read whole (a damaged one opens no window), then an image it
// plays on is looked for: the game's own, else one of the game folder.
ReplayPage::Ready Prepared(const std::filesystem::path& path, const std::filesystem::path& disc,
                           const launcher::LibraryFolder& library, const ReplayPage::Log& log)
{
    using texts::T;
    ReplayPage::Ready ready;
    ready.replay = path;
    std::vector<std::uint8_t> bytes, stream;
    std::string error;
    replay::FileInfo info;
    replay::Setup setup;
    if (!replay::ReadReplayFile(path, bytes, error)
        || !replay::DecodeFile(bytes.data(), bytes.size(), info, stream, error)
        || !replay::ReadSetup(stream.data(), stream.size(), setup, error))
    {
        ready.why = T("launcher.replay.unreadable", {{"error", error}});
        return ready;
    }
    const std::uint32_t rules = setup.online ? setup.sim_profile : 0u;
    std::vector<platform::ReplayImage> images;
    if (const auto probe = ProbeDisc(disc); probe.kind == DiscProbe::Kind::Charged)
        images.push_back({disc, probe.info});
    ready.image = platform::BestReplayImage(images, info.game_id, info.revision, rules);
    if (ready.image.empty() && !library.path.empty())
    {
        launcher::ScanProgress progress;
        const auto scan = launcher::ScanLibrary({library}, {}, {}, {}, progress);
        for (const auto& image : scan.images)
            if (image.probe.kind == DiscProbe::Kind::Charged) images.push_back({image.path, image.probe.info});
        ready.image = platform::BestReplayImage(images, info.game_id, info.revision, rules);
    }
    if (ready.image.empty())
        ready.why = T("launcher.replay.no_image", {{"release", DiscRegionName(info.game_id)}, {"id", info.game_id}});
    log("Replays: " + PathUtf8(path) + " (" + info.game_id + " revision " + std::to_string(info.revision) + ") plays on "
        + (ready.image.empty() ? std::string("no image of the game folder") : PathUtf8(ready.image)));
    return ready;
}
} // namespace

ReplayPage::ReplayPage(std::filesystem::path folder, std::filesystem::path disc, launcher::LibraryFolder library,
                       TeamPictures& pictures, Log log)
    : folder_(std::move(folder)), disc_(std::move(disc)), library_(std::move(library)), pictures_(pictures),
      log_(std::move(log))
{
}

ReplayPage::~ReplayPage() = default;

void ReplayPage::Show(bool page, const std::optional<std::string>& key)
{
    if (page && !shown_)
    {
        pictures_.Read();
        if (!reading_)
        {
            reading_ = std::make_unique<Job<std::vector<replay::Listing>>>();
            reading_->thread = std::thread([job = reading_.get(), folder = folder_] {
                job->result = replay::ListReplays(folder, kListed);
                job->done = true;
            });
        }
        if (!listed_) model_.note = texts::T("menus.replays.loading");
    }
    shown_ = page;
    if (reading_ && reading_->done)
    {
        reading_->thread.join();
        listings_ = std::move(reading_->result);
        reading_.reset();
        listed_ = true;
        MakeRows();
    }
    else if (listed_ && !pictured_ && pictures_.Ready()) MakeRows();
    if (key && *key != stats_.key) ShowStats(*key);
    if (opening_ && opening_->done)
    {
        opening_->thread.join();
        if (opening_key_ == stats_.key) stats_.Take(std::move(opening_->result));
        opening_.reset();
    }
    // (One at a time: the replay of a page left again is read to its end first.)
    if (!opening_ && !stats_.key.empty() && !stats_.match)
        if (const auto* listing = Find(stats_.key))
        {
            opening_key_ = stats_.key;
            opening_ = std::make_unique<Job<std::shared_ptr<const launcher::ReplayMatch>>>();
            opening_->thread = std::thread([job = opening_.get(), path = listing->path] {
                job->result = std::make_shared<launcher::ReplayMatch>(launcher::ReadReplayMatch(path));
                job->done = true;
            });
        }
    if (stats_.match && pictures_.Ready())
        for (std::size_t side = 0; side < 2; ++side)
        {
            const auto& team = stats_.match->report.sides[side];
            stats_.heads[side][0] = pictures_.Captain(team.captain);
            for (std::size_t n = 0; n < team.sidekicks.size(); ++n)
                stats_.heads[side][n + 1] = pictures_.Sidekick(team.captain, team.sidekicks[n]);
        }
}

void ReplayPage::ShowStats(const std::string& key)
{
    stats_ = {};
    stats_.key = key;
}

const replay::Listing* ReplayPage::Find(const std::string& key) const
{
    const auto found = std::find_if(listings_.begin(), listings_.end(),
                                    [&](const replay::Listing& listing) { return KeyOf(listing) == key; });
    return found == listings_.end() ? nullptr : &*found;
}

void ReplayPage::MakeRows()
{
    using texts::T;
    pictured_ = pictures_.Ready();
    model_ = {};
    if (listings_.empty()) model_.note = T("settings.replays.none");
    model_.games.reserve(listings_.size());
    for (const auto& listing : listings_)
    {
        const auto& info = listing.info;
        ui::LiveModel::Game game;
        game.key = KeyOf(listing);
        auto& row = game.row;
        row.kind = LocalTime(info.created);
        if (!listing.error.empty() || info.home_team < 0)
        {
            row.kind = PathUtf8(listing.path.filename());
            row.watching = T("settings.replays.unreadable");
            row.full = true;
            model_.games.push_back(std::move(game));
            continue;
        }
        if (info.training) row.watching = T("settings.replays.training");
        row.score = std::to_string(info.score[0]) + "  \xE2\x80\x93  " + std::to_string(info.score[1]);
        row.under = replay::MatchLength(info.steps);
        // Their names, or the captains of a match without any.
        const bool named = !info.names[0].empty() || !info.names[1].empty();
        const auto side = [&](ui::List::LiveSide& shown, int which, int team) {
            const char* captain = platform::CaptainName(team);
            shown.name = named ? launcher::ReplaySideNames(info, which) : captain ? captain : "?";
            shown.captain = pictures_.Captain(team);
        };
        side(row.home, 0, info.home_team);
        side(row.away, 1, info.away_team);
        model_.games.push_back(std::move(game));
    }
}

bool ReplayPage::Prepare(const std::string& key)
{
    if (preparing_) return false;
    const auto* found = Find(key);
    if (!found) return false;
    preparing_ = std::make_unique<Job<Ready>>();
    preparing_->thread = std::thread([job = preparing_.get(), path = found->path, disc = disc_, library = library_,
                                      log = log_] {
        job->result = Prepared(path, disc, library, log);
        job->done = true;
    });
    return true;
}

std::optional<ReplayPage::Ready> ReplayPage::Take()
{
    if (!preparing_ || !preparing_->done) return std::nullopt;
    preparing_->thread.join();
    std::optional<Ready> ready = std::move(preparing_->result);
    preparing_.reset();
    return ready;
}
} // namespace mscharged::runtime
