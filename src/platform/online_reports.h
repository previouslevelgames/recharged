#pragma once

#include "platform/http_client.h"
#include "platform/online_match_snapshot.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// The WFC server's match reports: the host turns the game module's online
// series (online_match_snapshot.h) into the events the server pairs between
// both players' games: a series began, a game ended, the series ended. They
// go to the server the game logs in to, http://<online.server>/api/v1/wfc/reports,
// from a thread of their own. The server trusts them by the game's WFC login:
// its GPCM ticket in an X-Login-Ticket header (OnlineLogin), or else the
// address the login came from. The error
// codes the game shows its player go to /api/v1/wfc/errors the same way. A
// report that does not get through is tried again a few times, then dropped.
// A desync dossier (desync_dossier.h) is written to its folder first and goes
// to /api/v1/wfc/desyncs; it stays there until the server answers it, sent
// again with the next series its profile plays.
namespace mscharged::platform {
// The report bodies (JSON) of what `now` adds to `last` (null: nothing seen
// yet) for the game `release` (R4QE, R4QP...), the program `build` (its
// version) and the computer's `os` (HostOsName; left out when empty). A new
// series number begins a series: its start, then any game and end it already
// has. `series` is the number the reports give it (unique among this
// player's series). With `replays` the reports say that this game sends its
// games' replays when the server asks (and streams them as they are played).
std::vector<std::string> OnlineMatchEvents(const ChargedOnlineMatchSnapshot* last,
                                           const ChargedOnlineMatchSnapshot& now, const std::string& release,
                                           const std::string& build, const std::string& os,
                                           std::uint64_t series, bool replays = false);

// The report body (JSON) of the goals of the game `now` plays, when they are
// news to `last`: a `score` report (servers from 1.3.6 take it, for their
// Matches page). Empty when no game is played or nothing changed.
std::string OnlineScoreEvent(const ChargedOnlineMatchSnapshot* last, const ChargedOnlineMatchSnapshot& now,
                             const std::string& release, const std::string& build, const std::string& os,
                             std::uint64_t series, bool replays = false);

// The body (JSON) that tells the server of a series that comes (`phase`,
// ChargedOnlineComing), as its start will, so that spectators find it from the
// captains' choice on; or, with `phase` CHARGED_COMING_NONE, that it does not
// come after all. Empty without a profile.
std::string OnlineComingEvent(const ChargedOnlineMatchSnapshot& coming, int phase, const std::string& release,
                              const std::string& build, const std::string& os, std::uint64_t series);

// Whether a server of `version` ("1.3.6") takes `score` reports.
bool OnlineServerTakesScores(const std::string& version);

// What the server answered to the reports it stored that concerns replays
// (HttpSend's `answered`): the series whose games stream to it as they are
// played (its answer to their start, or to their coming), and the games whose replay it asked for
// (its answer to their game report); and the reports' numbers of the game
// module's series (OnlineReports::Observe). Any thread.
// The game's WFC login as the host saw it last (charged_wfc_snapshot): the
// reports, replays and streams carry its GPCM login ticket, which the server
// knows, so they count from whatever address the network sends them out by.
// The host sets it after a frame; the senders' threads read it.
class OnlineLogin {
public:
    // Logged out: an empty ticket.
    void Set(std::string ticket)
    {
        std::lock_guard lock(mutex_);
        ticket_ = std::move(ticket);
    }
    // The request header line without its line end, empty when logged out.
    std::string Header() const
    {
        std::lock_guard lock(mutex_);
        return ticket_.empty() ? std::string() : "X-Login-Ticket: " + ticket_;
    }

private:
    mutable std::mutex mutex_;
    std::string ticket_;
};

class OnlineReplayAnswers {
public:
    struct Wanted
    {
        std::uint64_t series = 0;
        int game = 0;
        std::uint32_t profile_id = 0;
    };
    // A report the server stored (its JSON body) and the server's answer.
    void Note(const std::string& report, const std::string& answer);
    bool Streamed(std::uint64_t series) const;
    // The games asked for since the last call.
    std::vector<Wanted> TakeWanted();
    // The RANKED match that ended since the last call: its number on the
    // server, by which the player's XP for it is asked (XpAsks).
    std::optional<std::int64_t> TakeRankedEnded();
    // The module's series `module_series` (ChargedOnlineMatchSnapshot::series)
    // is the reports' `number`; SeriesNumber gives it back, 0 for one not seen.
    void NameSeries(unsigned module_series, std::uint64_t number);
    std::uint64_t SeriesNumber(unsigned module_series) const;

private:
    mutable std::mutex mutex_;
    std::vector<std::uint64_t> streamed_; // the newest last
    std::vector<Wanted> wanted_;
    std::optional<std::int64_t> ranked_ended_;
    std::vector<std::pair<unsigned, std::uint64_t>> names_; // the newest last
};

// The body (JSON) of an error code the game showed; empty for a code the
// server takes none of (only popups' codes, 1 to 999999).
std::string OnlineErrorReport(const ChargedOnlineError& error, const std::string& release, const std::string& build);

class OnlineReports {
public:
    // Delivers one body to `path` on the server (/api/v1/wfc/reports,
    // /api/v1/wfc/streams/coming, /api/v1/wfc/errors or
    // /api/v1/wfc/desyncs): true when the server
    // answered (accepted it or refused it for good), false when it should be
    // tried again (a dossier: kept for later). `cancel` stops the request
    // when the reports end.
    using Send = std::function<bool(const std::string& path, const std::string& body,
                                    const std::shared_ptr<HttpCancel>& cancel)>;
    // A report the server stored and its answer (HTTP 200).
    using Answered = std::function<void(const std::string& body, const std::string& answer)>;
    using Log = std::function<void(const std::string& line)>;
    // One HTTP request (HttpGet; a test answers for the server).
    using Request = std::function<HttpResponse(const HttpRequest& request)>;
    // A question to the server: the body of its answer to a GET of `path`
    // (HTTP 200), nothing otherwise (no answer, an older server).
    using Ask = std::function<std::optional<std::string>(const std::string& path,
                                                         const std::shared_ptr<HttpCancel>& cancel)>;

    // Reports to `server` (online.server: a host name or address), naming
    // this computer's operating system (HostOsName).
    static std::unique_ptr<OnlineReports> Start(const std::string& server, const std::string& release,
                                                const std::string& build, Log log);
    // How Start delivers: a POST to http://<server><path> through `request`
    // (HttpGet when empty). Any answer delivers an error code; a report is
    // tried again after a server error (5xx). A path the server has no
    // endpoint for (404, 405: another or an older server) sends no more this
    // run. A dossier is delivered once accepted (200) or refused for what it
    // is (another 4xx); not when the server could not take it then (403: not
    // logged in, 429, 5xx) or has no endpoint for it.
    // A report the server stored goes to `answered` with its answer.
    // Each request carries `login`'s ticket, when it has one.
    static Send HttpSend(const std::string& server, Log log, Request request = {}, Answered answered = {},
                         std::shared_ptr<const OnlineLogin> login = {});
    // How Start asks: a GET of http://<server><path> through `request`.
    static Ask HttpAsk(const std::string& server, Request request = {},
                       std::shared_ptr<const OnlineLogin> login = {});
    // Reports through `send`, a failed one tried again after `retry`; asks
    // through `ask` (none: no questions) every `retry` / 2.5. The goals of the
    // game being played go only to a server that takes them: `ask` tells its
    // version once (none: they are dropped), and only the latest waits.
    // `answers` keeps what the server answered about replays (one of its own
    // when none is given).
    // `login` is the one Login() gives (one of its own when none is given).
    OnlineReports(std::string release, std::string build, std::string os, Send send, Log log,
                  std::chrono::milliseconds retry = std::chrono::seconds(5), Ask ask = {},
                  std::shared_ptr<OnlineReplayAnswers> answers = {}, std::shared_ptr<OnlineLogin> login = {});
    // Stops the report under way; reports not sent yet are dropped.
    ~OnlineReports();
    OnlineReports(const OnlineReports&) = delete;
    OnlineReports& operator=(const OnlineReports&) = delete;

    // After a game frame, on the game's thread (once a second is enough).
    // Never waits for the network. Of several error codes shown between two
    // calls, only the last one is reported.
    void Observe(const ChargedOnlineMatchSnapshot& snapshot);
    // After Observe: the series that comes (charged_online_coming_match's
    // answer and what it filled). It gets the number its reports will have. A
    // game that sends no replays (SetReplays) tells the server nothing of it:
    // nobody could watch it.
    void ObserveComing(int phase, const ChargedOnlineMatchSnapshot& coming);
    // The series that comes: the module's count and the reports' number, 0
    // when none does.
    unsigned ComingModuleSeries() const { return coming_on_ ? coming_.series : 0; }
    std::uint64_t ComingSeriesNumber() const { return coming_on_ ? coming_number_ : 0; }
    // A series that ended with the connection lost: whether the opponent
    // forfeited it (the server knows from their report; servers from 1.2.21
    // on): their Mii's name, once.
    std::optional<std::string> TakeOpponentForfeit();

    // The game's WFC login, whose ticket Start's requests carry (and the
    // replays', OnlineReplays).
    const std::shared_ptr<OnlineLogin>& Login() const { return login_; }

    // The reports say this game sends replays when asked (before Observe).
    void SetReplays(bool replays) { replays_ = replays; }
    // The answers about replays (Start's HttpSend notes the server's), and
    // the reports' numbers of the module's series as Observe saw them.
    const std::shared_ptr<OnlineReplayAnswers>& ReplayAnswers() const { return answers_; }
    // The series Observe saw last: the module's count and the reports' number.
    unsigned LastModuleSeries() const { return seen_ ? last_.series : 0; }
    std::uint64_t LastSeriesNumber() const { return series_; }

    // Keeps desync dossiers in `folder` (created when needed) until the
    // server has them; without a folder, none are sent. Those left by earlier
    // runs go with their profile's next series.
    void KeepDossiers(std::filesystem::path folder);
    // A dossier the game module handed over (charged_desync_dossier), on the
    // game's thread once Observe has seen its series: stamped with the
    // series' number, this release, build and system, written at once, then
    // sent. Dropped when it is no dossier or names no series seen.
    void Dossier(const void* data, std::size_t size);

private:
    struct State;
    std::shared_ptr<State> state_;
    std::thread thread_;
    Log log_;
    std::filesystem::path folder_; // the dossiers', empty: none
    std::string release_;
    std::string build_;
    std::string os_;
    bool seen_ = false;
    ChargedOnlineMatchSnapshot last_{};
    std::uint64_t series_ = 0;
    // The series that comes, or came last: its number, what the server was told of it.
    bool coming_on_ = false;
    ChargedOnlineMatchSnapshot coming_{};
    std::uint64_t coming_number_ = 0;
    std::string coming_told_;
    bool replays_ = false;
    std::shared_ptr<OnlineReplayAnswers> answers_;
    std::shared_ptr<OnlineLogin> login_;
};
} // namespace mscharged::platform
