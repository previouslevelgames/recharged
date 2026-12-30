#include "runtime/achievements_host.h"

#include "bootstrap/table_texts.h"
#include "bootstrap/texts.h"
#include "platform/name_glyphs.h"

#include <utility>

namespace mscharged::runtime
{
namespace
{
using Verdict = platform::AchievementRule::Verdict;
using News = platform::RetroClient::News;

// The options of `tweaks` that pause the achievements, by their names.
std::string PausingOptions(unsigned tweaks, bool english)
{
    std::string names;
    for (const auto& info : kGameTweaks) {
        if (!(tweaks & platform::kTweaksPausingAchievements & GameTweakBit(info.tweak))) continue;
        if (!names.empty()) names += ", ";
        names += english ? info.name : texts::TweakName(info);
    }
    return names;
}
}

AchievementsHost::AchievementsHost(platform::RetroAccount account, std::filesystem::path disc,
                                   const std::string& version, ChargedAchievementValuesFunction values, Log log)
    : values_(values), log_(std::move(log))
{
    platform::RetroClient::Options options;
    options.account = std::move(account);
    options.user_agent = platform::RetroUserAgent(version);
    options.disc_hash = [disc = std::move(disc)] { return platform::RetroDiscHash(disc); };
    options.log = log_;
    client_ = std::make_unique<platform::RetroClient>(std::move(options));
}

void AchievementsHost::Frame(unsigned tweaks, bool helped, Clock::time_point now)
{
    ChargedAchievementValues values{};
    const bool there = values_(&values, sizeof values);
    if (there) {
        const Verdict verdict = rule_.Judge(values.offline != 0, values.in_match != 0, tweaks, helped);
        if (verdict != verdict_ && ready_) {
            switch (verdict) {
            case Verdict::Counts: log_("RetroAchievements: they count"); break;
            case Verdict::Elsewhere: log_("RetroAchievements: paused (not offline play)"); break;
            case Verdict::Helped: log_("RetroAchievements: paused for this match"); break;
            case Verdict::Options: break; // TellPause
            }
            // Back from the options' pause: how far the player is.
            if (verdict == Verdict::Counts && pausing_) {
                News news{News::Kind::Ready};
                for (const auto& achievement : client_->Achievements()) {
                    ++news.total;
                    news.unlocked += achievement.unlocked;
                }
                Tell(news, now);
            }
        }
        verdict_ = verdict;
        if (verdict == Verdict::Counts) pausing_ = 0, pause_told_in_match_ = false;
    }
    client_->Frame(there ? &values : nullptr, there && verdict_ == Verdict::Counts, now);
    while (const auto news = client_->TakeNews()) {
        if (news->kind == News::Kind::Ready) {
            ready_ = true;
            if (verdict_ == Verdict::Options) continue; // the pause's note instead
        }
        Tell(*news, now);
    }
    if (ready_ && verdict_ == Verdict::Options) TellPause(tweaks, values.in_match != 0, now);
}

// Which options pause them: once until others do, and again in the first match
// with them.
void AchievementsHost::TellPause(unsigned tweaks, bool in_match, Clock::time_point now)
{
    const unsigned pausing = tweaks & platform::kTweaksPausingAchievements;
    // Switched off during the match: it still does not count to its end.
    if (!pausing || (pausing == pausing_ && (!in_match || pause_told_in_match_))) return;
    if (pausing != pausing_) log_("RetroAchievements: paused by " + PausingOptions(tweaks, true));
    pausing_ = pausing;
    pause_told_in_match_ = in_match;
    Say(texts::T("menus.achievements.paused"), texts::T("menus.achievements.paused_by", {{"options", PausingOptions(tweaks, false)}}),
        texts::T("menus.achievements.paused_hint"), now);
}

void AchievementsHost::Tell(const News& news, Clock::time_point now)
{
    switch (news.kind) {
    case News::Kind::Ready:
        Say(texts::T("menus.achievements.title"),
            texts::T("menus.achievements.count", {{"unlocked", std::to_string(news.unlocked)},
                                                  {"total", std::to_string(news.total)}}), {}, now);
        break;
    case News::Kind::Unlocked:
        platform::NoteNameGlyphs(news.achievement.title);
        platform::NoteNameGlyphs(news.achievement.description);
        Say(texts::T("menus.achievements.unlocked"), news.achievement.title, news.achievement.description, now,
            news.achievement.badge);
        break;
    case News::Kind::Completed:
        Say(texts::T("menus.achievements.title"), texts::T("menus.achievements.all"), {}, now);
        break;
    case News::Kind::SignedOut:
        Say(texts::T("menus.achievements.title"), texts::T("menus.achievements.signed_out"),
            texts::T("menus.achievements.signed_out_hint"), now);
        break;
    case News::Kind::Offline:
        Say(texts::T("menus.achievements.title"), texts::T("menus.achievements.offline"),
            texts::T("menus.achievements.offline_hint"), now);
        break;
    case News::Kind::Online:
        Say(texts::T("menus.achievements.title"), texts::T("menus.achievements.online"), {}, now);
        break;
    case News::Kind::NoSet: break; // the launcher's page says it, not every start
    }
}

void AchievementsHost::Say(std::string title, std::string text, std::string hint, Clock::time_point now,
                           std::string picture, Clock::duration time)
{
    Card card;
    card.status.title = std::move(title);
    card.status.text = std::move(text);
    card.status.hint = std::move(hint);
    card.status.key = "achievement" + std::to_string(++told_);
    card.status.time = time;
    card.picture = std::move(picture);
    card.since = now;
    cards_.push_back(std::move(card));
}

std::vector<HostOverlay::Status> AchievementsHost::Cards(const Pictures& pictures, Clock::time_point now)
{
    // Longer than a card shows: its time waits while the menus hide it.
    while (!cards_.empty() && now - cards_.front().since > std::chrono::minutes(1)) cards_.pop_front();
    std::vector<HostOverlay::Status> cards;
    for (auto& card : cards_) {
        if (!card.picture.empty() && !card.status.picture && pictures) card.status.picture = pictures(card.picture);
        cards.push_back(card.status);
    }
    return cards;
}
}
