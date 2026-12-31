#include "ui/replay_stats.h"

#include "bootstrap/texts.h"
#include "platform/utf8.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace mscharged::ui
{
namespace
{
using launcher::MatchReport;
using texts::T;

// Home in the menus' orange, away in their blue.
ImU32 SideColour(const Painter& p, int side, int alpha = 255)
{
    return side == 0 ? p.Col(255, 186, 24, alpha) : p.Col(110, 190, 255, alpha);
}
ImU32 White(const Painter& p) { return p.Col(250, 250, 250); }
ImU32 Grey(const Painter& p) { return p.Col(196, 204, 208); }

// `text`, smaller where it is longer than `room`.
void Fitted(const Painter& p, ImFont* font, float size, float x, float y, float room, const std::string& text,
            ImU32 fill, float align)
{
    const float wide = p.TextWidth(font, size, text.c_str());
    p.Text(font, wide > room && wide > 0.0f ? size * room / wide : size, x, y, text.c_str(), fill, align);
}

// A panel's thin line between two of its rows.
void Rule(const List::Panel& panel, float y)
{
    panel.p.Rect(panel.x0 + 16.0f, y - 1.0f, panel.x1 - 16.0f, y, panel.p.Col(255, 255, 255, 22));
}

// A player's head: the captain's, a sidekick's (the upper middle of its 1:2
// picture), the goalie's initial on the side's colour (as without a picture).
void Head(const List::Panel& panel, const ReplayStats& stats, int side, int player, float x, float y, float r)
{
    const Painter& p = panel.p;
    const ImTextureID head = player >= 0 && player < 4 ? stats.heads[std::size_t(side)][std::size_t(player)] : ImTextureID(0);
    if (head && player == 0)
    {
        p.draw->AddImage(head, p.At(x - r * 1.15f, y - r * 1.15f), p.At(x + r * 1.15f, y + r * 1.15f), {0, 0}, {1, 1},
                         p.Col(255, 255, 255));
        return;
    }
    p.draw->AddCircleFilled(p.At(x, y), (r + 1.5f) * p.s, p.Col(10, 12, 14, 230), 28);
    if (head)
    {
        p.draw->AddImageRounded(head, p.At(x - r, y - r), p.At(x + r, y + r), {0.0f, 0.10f}, {1.0f, 0.60f},
                                p.Col(255, 255, 255), r * p.s);
        return;
    }
    p.draw->AddCircleFilled(p.At(x, y), r * p.s, SideColour(p, side, 90), 28);
    const std::string name = launcher::PlayerName(stats.match->report.sides[std::size_t(side)], player);
    std::size_t initial = 0; // the whole first letter's bytes
    platform::NextCodepoint(name, initial);
    p.Text(panel.fonts.small, r * 1.2f, x, y, name.substr(0, initial).c_str(), White(p));
}

// The totals side by side: each side's number outside, the leader's in its
// colour, and a bar towards it from the row's name in the middle.
void Summary(const MatchReport& report, const std::array<std::string, 2>& sides, List& list)
{
    constexpr float kHead = 46.0f, kLine = 42.0f, kFoot = 10.0f, kEdge = 24.0f, kNumber = 88.0f;
    const auto lines = launcher::StatLines(report);
    list.Caption(T("settings.replays.stats.summary"));
    const auto panel = list.Block(kHead + kLine * float(lines.size()) + kFoot);
    if (!panel.shown) return;
    const Painter& p = panel.p;
    ImFont* const small = panel.fonts.small;
    const float middle = (panel.x0 + panel.x1) * 0.5f, x[2] = {panel.x0 + kEdge, panel.x1 - kEdge};
    float names = 0.0f;
    for (const auto& line : lines) names = std::max(names, p.TextWidth(small, kSmallSize, line.label));
    for (int side = 0; side < 2; ++side)
        Fitted(p, panel.fonts.row, kRowSize * 0.86f, x[side], panel.top + kHead * 0.5f + 4.0f,
               (panel.x1 - panel.x0) * 0.42f, sides[std::size_t(side)], SideColour(p, side), float(side));
    const float inner = names * 0.5f + 26.0f, longest = middle - inner - x[0] - kNumber;
    float y = panel.top + kHead + kLine * 0.5f;
    for (const auto& line : lines)
    {
        Rule(panel, y - kLine * 0.5f);
        p.Text(small, kSmallSize, middle, y, line.label, Grey(p));
        const int most = std::max(line.values[0], line.values[1]);
        for (int side = 0; side < 2; ++side)
        {
            const int value = line.values[std::size_t(side)];
            const bool leads = value == most && line.values[0] != line.values[1];
            const std::string number = std::to_string(value) + (line.percent ? "%" : "");
            p.Text(panel.fonts.row, kRowSize * 0.86f, x[side], y, number.c_str(), leads ? SideColour(p, side) : White(p),
                   float(side));
            const float out = side == 0 ? -1.0f : 1.0f, from = middle + out * inner, to = from + out * longest;
            p.Rect(std::min(from, to), y - 5.0f, std::max(from, to), y + 5.0f, p.Col(255, 255, 255, 20));
            const float end = from + out * longest * (most > 0 ? float(value) / float(most) : 0.0f);
            if (value > 0)
                p.Rect(std::min(from, end), y - 5.0f, std::max(from, end), y + 5.0f, SideColour(p, side, leads ? 255 : 130));
        }
        y += kLine;
    }
}

// The goals in order: when, who scored and how, and the score after it.
void Goals(const ReplayStats& stats, List& list)
{
    // (As many to a panel as the screen shows with room to spare.)
    constexpr std::size_t kPanel = 10;
    constexpr float kLine = 52.0f;
    const MatchReport& report = stats.match->report;
    list.Caption(T("settings.replays.stats.goals.title"));
    if (report.goals.empty()) list.Note(T("settings.replays.stats.goals.none"));
    for (std::size_t first = 0; first < report.goals.size(); first += kPanel)
    {
        const std::size_t count = std::min(kPanel, report.goals.size() - first);
        const auto panel = list.Block(kLine * float(count) + 8.0f);
        if (!panel.shown) continue;
        const Painter& p = panel.p;
        const float text = kRowSize * 0.82f;
        for (std::size_t n = 0; n < count; ++n)
        {
            const auto& goal = report.goals[first + n];
            const float y = panel.top + 4.0f + kLine * (float(n) + 0.5f);
            if (n > 0) Rule(panel, y - kLine * 0.5f);
            p.Text(panel.fonts.small, kSmallSize, panel.x0 + 24.0f, y, launcher::ClockText(goal.seconds).c_str(), Grey(p),
                   0.0f);
            p.Rect(panel.x0 + 104.0f, y - 17.0f, panel.x0 + 109.0f, y + 17.0f, SideColour(p, goal.side));
            float x = panel.x0 + 128.0f;
            if (!goal.own_goal)
            {
                Head(panel, stats, goal.side, std::max(goal.player, 0), x + 18.0f, y, 18.0f);
                x += 50.0f;
            }
            // The score, the scoring side's number in its colour.
            float right = panel.x1 - 24.0f;
            const auto score = [&](const std::string& part, ImU32 colour) {
                p.Text(panel.fonts.row, text, right, y, part.c_str(), colour, 1.0f);
                right -= p.TextWidth(panel.fonts.row, text, part.c_str());
            };
            score(std::to_string(goal.score[1]), goal.side == 1 ? SideColour(p, 1) : White(p));
            score("  \xE2\x80\x93  ", Grey(p));
            score(std::to_string(goal.score[0]), goal.side == 0 ? SideColour(p, 0) : White(p));
            const std::string who = launcher::GoalScorer(report, goal), note = launcher::GoalNote(report, goal);
            p.Text(panel.fonts.row, text, x, y, who.c_str(), White(p), 0.0f);
            x += p.TextWidth(panel.fonts.row, text, who.c_str()) + 20.0f;
            if (!note.empty())
                Fitted(p, panel.fonts.small, kSmallSize * 0.92f, x, y + 1.0f, std::max(40.0f, right - 24.0f - x), note,
                       Grey(p), 0.0f);
        }
    }
}

// The marks of the timeline, and of its key.
void GoalMark(const Painter& p, float x, float y, ImU32 colour)
{
    p.draw->AddCircleFilled(p.At(x, y), 11.0f * p.s, White(p), 24);
    p.draw->AddCircleFilled(p.At(x, y), 8.0f * p.s, colour, 24);
}
void ItemMark(const Painter& p, float x, float y, ImU32 colour) { p.Rect(x - 5.0f, y - 5.0f, x + 5.0f, y + 5.0f, colour, 1.5f); }
void DuelMark(const Painter& p, float x, float y, ImU32 colour) { p.Rect(x - 1.5f, y - 6.0f, x + 1.5f, y + 6.0f, colour); }
void FoulMark(const Painter& p, float x, float y)
{
    p.Rect(x - 4.0f, y - 6.0f, x + 4.0f, y + 6.0f, p.Col(255, 226, 60), 1.0f); // a yellow card
}

// The match from kickoff to its end: home's moments above the line, away's below.
void Timeline(const MatchReport& report, List& list)
{
    list.Caption(T("settings.replays.stats.timeline.title"));
    const auto panel = list.Block(212.0f);
    if (!panel.shown) return;
    const Painter& p = panel.p;
    ImFont* const small = panel.fonts.small;
    const float axis = panel.top + 78.0f, x0 = panel.x0 + 44.0f, x1 = panel.x1 - 44.0f;
    const float length = std::max(report.length, 1.0f);
    const auto at = [&](float seconds) { return x0 + (x1 - x0) * std::clamp(seconds / length, 0.0f, 1.0f); };
    const auto lane = [&](int side, float level) { return axis + (side == 0 ? -level : level); };
    p.Rect(x0, axis - 1.5f, x1, axis + 1.5f, p.Col(255, 255, 255, 90));
    // Its minutes (each fifth past ten).
    const int step = length > 600.0f ? 300 : 60;
    for (int second = 0; second <= int(length); second += step)
    {
        p.Rect(at(float(second)) - 1.0f, axis - 5.0f, at(float(second)) + 1.0f, axis + 5.0f, p.Col(255, 255, 255, 140));
        p.Text(small, kSmallSize * 0.8f, at(float(second)), axis + 82.0f, launcher::ClockText(float(second)).c_str(), Grey(p));
    }
    for (const auto& moment : report.moments)
    {
        if (moment.kind == launcher::Moment::Hit || moment.kind == launcher::Moment::Steal)
            DuelMark(p, at(moment.seconds), lane(moment.side, 13.0f), SideColour(p, moment.side, 170));
        else if (moment.kind == launcher::Moment::Foul) FoulMark(p, at(moment.seconds), lane(moment.side, 13.0f));
    }
    for (const auto& item : report.items)
        ItemMark(p, at(item.seconds), lane(item.side, 31.0f), SideColour(p, item.side, 230));
    for (const auto& goal : report.goals)
    {
        const float x = at(goal.seconds), y = lane(goal.side, 55.0f);
        p.Rect(x - 1.0f, std::min(axis, y), x + 1.0f, std::max(axis, y), SideColour(p, goal.side, 150));
        GoalMark(p, x, y, SideColour(p, goal.side));
    }
    // What the marks are (those there are).
    const auto any = [&](launcher::Moment::Kind kind) {
        return std::any_of(report.moments.begin(), report.moments.end(),
                           [kind](const launcher::Moment& moment) { return moment.kind == kind; });
    };
    std::string names[4];
    if (!report.goals.empty()) names[0] = T("settings.replays.stats.timeline.goal");
    if (!report.items.empty()) names[1] = T("settings.replays.stats.timeline.item");
    if (any(launcher::Moment::Hit) || any(launcher::Moment::Steal))
        names[2] = std::string(T("settings.replays.stats.timeline.hit")) + " / " + T("settings.replays.stats.timeline.steal");
    if (any(launcher::Moment::Foul)) names[3] = T("settings.replays.stats.timeline.foul");
    constexpr float kMark = 20.0f, kApart = 46.0f, kText = kSmallSize * 0.8f;
    float width = -kApart;
    for (const std::string& name : names)
        if (!name.empty()) width += kMark + p.TextWidth(small, kText, name.c_str()) + kApart;
    float x = (panel.x0 + panel.x1 - width) * 0.5f;
    const float y = panel.bottom - 22.0f;
    for (int n = 0; n < 4; ++n)
    {
        if (names[n].empty()) continue;
        if (n == 0) GoalMark(p, x, y, Grey(p));
        else if (n == 1) ItemMark(p, x, y, Grey(p));
        else if (n == 2) DuelMark(p, x, y, Grey(p));
        else FoulMark(p, x, y);
        p.Text(small, kText, x + kMark, y, names[n].c_str(), Grey(p), 0.0f);
        x += kMark + p.TextWidth(small, kText, names[n].c_str()) + kApart;
    }
}

// Where each shot was taken, on the field to scale: a filled dot for one that
// scored; beside it how many each side took and had on goal.
void Shots(const MatchReport& report, const std::array<std::string, 2>& sides, List& list)
{
    list.Caption(T("settings.replays.stats.shots.title"));
    if (report.shots.empty() || report.field_x <= 0.0f || report.field_y <= 0.0f)
    {
        list.Note(T("settings.replays.stats.shots.none"));
        return;
    }
    constexpr float kTall = 330.0f;
    const auto panel = list.Block(kTall + 72.0f);
    if (!panel.shown) return;
    const Painter& p = panel.p;
    const float middle = (panel.x0 + panel.x1) * 0.5f, ratio = report.field_y / report.field_x;
    const float half = std::min((panel.x1 - panel.x0) * 0.29f, kTall * 0.5f / ratio), high = half * ratio;
    const float centre = panel.top + 22.0f + kTall * 0.5f, k = half / report.field_x;
    const auto point = [&](float x, float y) {
        return p.At(middle + std::clamp(x, -report.field_x, report.field_x) * k,
                    centre - std::clamp(y, -report.field_y, report.field_y) * k);
    };
    const ImU32 lines = p.Col(255, 255, 255, 90);
    const float corner = std::clamp(report.corner * k, 0.0f, high);
    p.Rect(middle - half, centre - high, middle + half, centre + high, p.Col(40, 92, 58, 150), corner);
    p.Frame(middle - half, centre - high, middle + half, centre + high, lines, corner, 2.0f);
    p.Rect(middle - 1.0f, centre - high, middle + 1.0f, centre + high, lines);
    p.draw->AddCircle(p.At(middle, centre), high * 0.34f * p.s, lines, 48, 2.0f * p.s);
    if (report.box_x > 0.0f && report.box_x < report.field_x && report.box_y > 0.0f && report.box_y < report.field_y)
        for (const float end : {-1.0f, 1.0f})
        {
            const float a = middle + end * half, b = middle + end * report.box_x * k;
            p.Frame(std::min(a, b), centre - report.box_y * k, std::max(a, b), centre + report.box_y * k, lines, 0.0f, 2.0f);
        }
    // The goals over the missed ones.
    for (const bool scored : {false, true})
        for (const auto& shot : report.shots)
        {
            if (shot.scored != scored) continue;
            const float r = shot.kind == launcher::ShotKind::MegaStrike ? 11.0f : 8.0f;
            const ImVec2 spot = point(shot.x, shot.y);
            if (scored)
            {
                p.draw->AddCircleFilled(spot, (r + 3.0f) * p.s, White(p), 24);
                p.draw->AddCircleFilled(spot, r * p.s, SideColour(p, shot.side), 24);
            }
            else p.draw->AddCircle(spot, (r - 1.0f) * p.s, SideColour(p, shot.side, 225), 24, 3.0f * p.s);
        }
    const auto total = [&](launcher::StatRow row, int side) {
        return std::to_string(report.rows[std::size_t(row)][std::size_t(side)]);
    };
    for (int side = 0; side < 2; ++side)
    {
        const float edge = side == 0 ? panel.x0 : panel.x1, x = (edge + middle + (side == 0 ? -half : half)) * 0.5f;
        const float room = std::fabs(x - edge) * 2.0f - 32.0f;
        Fitted(p, panel.fonts.row, kRowSize * 0.86f, x, centre - 118.0f, room, sides[std::size_t(side)], SideColour(p, side), 0.5f);
        p.Text(panel.fonts.name, kNameSize * 1.1f, x, centre - 52.0f, total(launcher::StatRow::Shots, side).c_str(), White(p));
        Fitted(p, panel.fonts.small, kSmallSize * 0.88f, x, centre - 14.0f, room, T("settings.replays.stats.rows.shots"), Grey(p), 0.5f);
        p.Text(panel.fonts.name, kNameSize * 1.1f, x, centre + 52.0f, total(launcher::StatRow::ShotsOnGoal, side).c_str(), White(p));
        Fitted(p, panel.fonts.small, kSmallSize * 0.88f, x, centre + 90.0f, room, T("settings.replays.stats.rows.shots_on_goal"), Grey(p), 0.5f);
    }
    Fitted(p, panel.fonts.small, kSmallSize * 0.8f, middle, panel.bottom - 22.0f, panel.x1 - panel.x0 - 48.0f,
           T("settings.replays.stats.shots.about"), Grey(p), 0.5f);
}

// Each side's items, the most used first.
void Items(const MatchReport& report, const std::array<std::string, 2>& sides, List& list)
{
    if (report.item_counts[0].empty() && report.item_counts[1].empty()) return;
    constexpr float kHead = 46.0f, kLine = 40.0f;
    // (No more kinds than the screen shows.)
    const std::size_t lines = std::min<std::size_t>(
        14, std::max({report.item_counts[0].size(), report.item_counts[1].size(), std::size_t(1)}));
    list.Caption(T("settings.replays.stats.items.title"));
    const auto panel = list.Block(kHead + kLine * float(lines) + 10.0f);
    if (!panel.shown) return;
    const Painter& p = panel.p;
    const float middle = (panel.x0 + panel.x1) * 0.5f;
    p.Rect(middle - 1.0f, panel.top + 14.0f, middle, panel.bottom - 14.0f, p.Col(255, 255, 255, 30));
    for (int side = 0; side < 2; ++side)
    {
        const float x0 = side == 0 ? panel.x0 + 24.0f : middle + 24.0f, x1 = side == 0 ? middle - 24.0f : panel.x1 - 24.0f;
        Fitted(p, panel.fonts.row, kRowSize * 0.86f, x0, panel.top + kHead * 0.5f + 4.0f, x1 - x0, sides[std::size_t(side)],
               SideColour(p, side), 0.0f);
        const auto& counts = report.item_counts[std::size_t(side)];
        float y = panel.top + kHead + kLine * 0.5f;
        if (counts.empty()) p.Text(panel.fonts.small, kSmallSize, x0, y, T("settings.replays.stats.items.none"), Grey(p), 0.0f);
        for (std::size_t n = 0; n < std::min(counts.size(), lines); ++n, y += kLine)
        {
            const std::string uses = texts::Count("settings.replays.stats.items.uses", counts[n].uses);
            p.Text(panel.fonts.small, kSmallSize, x1, y, uses.c_str(), Grey(p), 1.0f);
            Fitted(p, panel.fonts.small, kSmallSize, x0, y, x1 - x0 - p.TextWidth(panel.fonts.small, kSmallSize, uses.c_str()) - 20.0f,
                   launcher::ItemName(counts[n].type, counts[n].count), White(p), 0.0f);
        }
    }
}

// Each player's numbers, a panel for each side.
void Players(const ReplayStats& stats, const std::array<std::string, 2>& sides, List& list)
{
    constexpr float kHead = 48.0f, kLine = 46.0f;
    const MatchReport& report = stats.match->report;
    const auto columns = launcher::PlayerColumnNames();
    list.Caption(T("settings.replays.stats.players.title"));
    for (int side = 0; side < 2; ++side)
    {
        const auto panel = list.Block(kHead + 5.0f * kLine + 8.0f);
        if (!panel.shown) continue;
        const Painter& p = panel.p;
        const float names = (panel.x1 - panel.x0) * 0.30f, first = panel.x0 + names;
        const float wide = (panel.x1 - 12.0f - first) / float(columns.size());
        const auto column = [&](std::size_t c) { return first + wide * (float(c) + 0.5f); };
        Fitted(p, panel.fonts.row, kRowSize * 0.86f, panel.x0 + 24.0f, panel.top + kHead * 0.5f + 2.0f, names - 40.0f,
               sides[std::size_t(side)], SideColour(p, side), 0.0f);
        for (std::size_t c = 0; c < columns.size(); ++c)
            Fitted(p, panel.fonts.small, kSmallSize * 0.8f, column(c), panel.top + kHead * 0.5f + 2.0f, wide - 12.0f, columns[c],
                   Grey(p), 0.5f);
        for (int player = 0; player < 5; ++player)
        {
            const float y = panel.top + kHead + kLine * (float(player) + 0.5f);
            Rule(panel, y - kLine * 0.5f);
            Head(panel, stats, side, player, panel.x0 + 42.0f, y, 17.0f);
            Fitted(p, panel.fonts.small, kSmallSize, panel.x0 + 74.0f, y, names - 86.0f,
                   launcher::PlayerName(report.sides[std::size_t(side)], player), White(p), 0.0f);
            for (std::size_t c = 0; c < columns.size(); ++c)
            {
                const int value = report.players[std::size_t(side)][std::size_t(player)][c];
                p.Text(panel.fonts.small, kSmallSize, column(c), y, std::to_string(value).c_str(),
                       value > 0 ? White(p) : p.Col(130, 138, 144));
            }
        }
    }
}
} // namespace

void ReplayStats::Take(std::shared_ptr<const launcher::ReplayMatch> read)
{
    match = std::move(read);
    facts.clear();
    if (match && match->error.empty())
        for (const std::string& fact : launcher::MatchFacts(*match)) facts += (facts.empty() ? "" : "  \xC2\xB7  ") + fact;
}

void AddSidekicks(const ReplayStats& stats, List::LiveGame& row)
{
    for (int side = 0; side < 2; ++side)
    {
        const auto& heads = stats.heads[std::size_t(side)];
        if (heads[1]) (side == 0 ? row.home : row.away).sidekicks.assign(heads.begin() + 1, heads.end());
    }
}

void DrawReplayStats(const ReplayStats& stats, const std::array<std::string, 2>& sides, List& list)
{
    if (!stats.match) list.Note(T("settings.replays.stats.loading"));
    else if (!stats.match->error.empty())
    {
        const std::string why = T("settings.replays.stats.unreadable", {{"error", stats.match->error}});
        list.Note(why.c_str());
    }
    else if (!stats.match->report.has_stats) list.Note(T("settings.replays.stats.older"));
    else
    {
        const MatchReport& report = stats.match->report;
        Summary(report, sides, list);
        Goals(stats, list);
        Timeline(report, list);
        Shots(report, sides, list);
        Items(report, sides, list);
        Players(stats, sides, list);
    }
}
} // namespace mscharged::ui
