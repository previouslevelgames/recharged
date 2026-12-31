#include "launcher/replay_match.h"

#include "bootstrap/game_tweaks.h"
#include "bootstrap/texts.h"
#include "platform/name_glyphs.h"

#include <iterator>
#include <memory>
#include <utility>

namespace mscharged::launcher
{
namespace
{
using texts::T;

// The text of `index` in a table of text IDs; none outside it.
template <std::size_t Size> const char* Named(const char* const (&ids)[Size], int index)
{
    return index >= 0 && std::size_t(index) < Size ? T(ids[index]) : nullptr;
}

// By eTeamID, eSidekickID, eStadiumID and the game's skill levels; the items
// in the order of kTrainingItemKinds.
constexpr const char* kCaptains[] = {
    "launcher.names.captains.mario",     "launcher.names.captains.bowser",     "launcher.names.captains.daisy",
    "launcher.names.captains.donkey_kong", "launcher.names.captains.luigi",    "launcher.names.captains.peach",
    "launcher.names.captains.waluigi",   "launcher.names.captains.wario",      "launcher.names.captains.yoshi",
    "launcher.names.captains.bowser_jr", "launcher.names.captains.diddy_kong", "launcher.names.captains.petey_piranha"};
constexpr const char* kSidekicks[] = {
    "launcher.names.sidekicks.toad",       "launcher.names.sidekicks.koopa", "launcher.names.sidekicks.hammer_bro",
    "launcher.names.sidekicks.birdo",      "launcher.names.sidekicks.boo",   "launcher.names.sidekicks.dry_bones",
    "launcher.names.sidekicks.monty_mole", "launcher.names.sidekicks.shy_guy"};
constexpr const char* kStadiums[] = {
    "launcher.names.stadiums.battle_dome",      "launcher.names.stadiums.bowser_stadium",
    "launcher.names.stadiums.crater_field",     "launcher.names.stadiums.crystal_canyon",
    "launcher.names.stadiums.the_dump",         "launcher.names.stadiums.galactic_stadium",
    "launcher.names.stadiums.konga_coliseum",   "launcher.names.stadiums.the_lava_pit",
    "launcher.names.stadiums.pipeline_central", "launcher.names.stadiums.stormship_stadium",
    "launcher.names.stadiums.the_palace",       "launcher.names.stadiums.thunder_island",
    "launcher.names.stadiums.the_underground",  "launcher.names.stadiums.the_vice",
    "launcher.names.stadiums.the_wastelands",   "launcher.names.stadiums.the_sand_tomb",
    "launcher.names.stadiums.the_classroom"};
constexpr const char* kSkills[] = {
    "launcher.names.skills.training",  "launcher.names.skills.rookie", "launcher.names.skills.professional",
    "launcher.names.skills.superstar", "launcher.names.skills.legend", "launcher.names.skills.megastriker"};
constexpr const char* kItems[] = {
    "launcher.names.items.none",           "launcher.names.items.green_shell",
    "launcher.names.items.green_shell_3",  "launcher.names.items.green_shell_5",
    "launcher.names.items.green_shell_giant", "launcher.names.items.red_shell",
    "launcher.names.items.red_shell_3",    "launcher.names.items.red_shell_giant",
    "launcher.names.items.spiny_shell",    "launcher.names.items.spiny_shell_3",
    "launcher.names.items.spiny_shell_5",  "launcher.names.items.spiny_shell_giant",
    "launcher.names.items.freeze_shell",   "launcher.names.items.freeze_shell_3",
    "launcher.names.items.freeze_shell_5", "launcher.names.items.freeze_shell_giant",
    "launcher.names.items.banana",         "launcher.names.items.banana_3",
    "launcher.names.items.banana_5",       "launcher.names.items.banana_giant",
    "launcher.names.items.bob_omb",        "launcher.names.items.bob_omb_3",
    "launcher.names.items.bob_omb_5",      "launcher.names.items.bob_omb_giant",
    "launcher.names.items.chain_chomp",    "launcher.names.items.mushroom",
    "launcher.names.items.star",           "launcher.names.items.captains_ability"};
static_assert(std::size(kCaptains) == kTrainingCaptains.size() && std::size(kStadiums) == kTrainingStadiums.size()
              && std::size(kSkills) == kTrainingSkills.size() && std::size(kItems) == kTrainingItemKinds.size());
} // namespace

std::string TeamNames(const std::string& name, int name_kind, const std::string& partner, int partner_kind)
{
    std::string names = name_kind == replay::kNameCpu ? std::string(T("settings.replays.stats.cpu"))
                      : name.empty()                  ? std::string("?")
                                                      : platform::PlainName(name);
    if (partner_kind == replay::kNameGuest) names += std::string(" & ") + T("settings.replays.stats.guest");
    else if (!partner.empty()) names += " & " + platform::PlainName(partner);
    platform::NoteNameGlyphs(names);
    return names;
}

std::string ReplaySideNames(const replay::FileInfo& info, int side)
{
    return TeamNames(info.names[side], info.name_kinds[side], info.partners[side], info.partner_kinds[side]);
}

ReplayMatch ReadReplayMatch(const std::filesystem::path& path)
{
    ReplayMatch match;
    std::vector<std::uint8_t> bytes, stream;
    const auto setup = std::make_unique<replay::Setup>();
    if (replay::ReadReplayFile(path, bytes, match.error)
        && replay::DecodeFile(bytes.data(), bytes.size(), match.info, stream, match.error)
        && replay::ReadSetup(stream.data(), stream.size(), *setup, match.error))
    {
        match.stadium = setup->stadium;
        match.skill = setup->settings[0];
        match.limit_type = setup->settings[1];
        match.game_time = setup->settings[2];
        match.goal_limit = setup->settings[3];
        match.online = setup->online != 0;
        match.report = BuildMatchReport(*setup);
        match.error.clear();
    }
    else if (match.error.empty()) match.error = "?";
    return match;
}

std::vector<std::string> MatchFacts(const ReplayMatch& match)
{
    const MatchReport& report = match.report;
    std::vector<std::string> facts;
    if (const char* stadium = Named(kStadiums, match.stadium)) facts.push_back(stadium);
    facts.push_back(T("settings.replays.stats.played", {{"time", ClockText(report.length)}}));
    if (match.info.training) facts.push_back(T("settings.replays.training"));
    else if (match.limit_type == 1 && match.goal_limit > 0)
        facts.push_back(T("settings.replays.stats.goal_limit", {{"goals", std::to_string(match.goal_limit)}}));
    else if (match.game_time > 0 && match.game_time < 3600)
        facts.push_back(T("settings.replays.stats.time_limit", {{"time", ClockText(float(match.game_time))}}));
    if (match.online) facts.push_back(T("settings.replays.stats.online"));
    else if (match.info.network) facts.push_back(T("settings.replays.stats.lan"));
    const bool cpu = !match.info.network && (report.sides[0].pads.empty() || report.sides[1].pads.empty());
    if (const char* skill = cpu ? Named(kSkills, match.skill) : nullptr) facts.push_back(skill);
    return facts;
}

const char* CaptainText(int team)
{
    const char* name = Named(kCaptains, team);
    return name ? name : "?";
}

std::string PlayerName(const SideReport& side, int player)
{
    if (player == 0) return CaptainText(side.captain);
    if (player >= 1 && player <= 3)
    {
        const char* name = Named(kSidekicks, side.sidekicks[std::size_t(player - 1)]);
        return name ? name : "?";
    }
    return T("settings.replays.stats.players.goalie");
}

std::string SideLabel(const ReplayMatch& match, int side)
{
    const SideReport& report = match.report.sides[std::size_t(side)];
    if (!report.name.empty() || report.name_kind == replay::kNameCpu)
        return TeamNames(report.name, report.name_kind, report.partner, report.partner_kind);
    if (match.online) return CaptainText(report.captain);
    if (report.pads.empty()) return T("settings.replays.stats.cpu");
    std::string label;
    for (const int pad : report.pads)
        label += (label.empty() ? "" : ", ")
            + T("settings.replays.stats.player", {{"number", std::to_string(pad + 1)}});
    return label;
}

std::string ItemName(int type, int count)
{
    // The captains' abilities (ePowerUpType 9 to 20) in eTeamID.
    static constexpr int kAbilityCaptains[] = {0, 5, 3, 1, 4, 2, 7, 6, 9, 10, 8, 11};
    if (type >= 9 && type <= 20)
        return T("settings.replays.stats.items.captains_ability", {{"captain", CaptainText(kAbilityCaptains[type - 9])}});
    for (std::size_t n = 0; n < kTrainingItemKinds.size(); ++n)
        if (kTrainingItemKinds[n].type == type && kTrainingItemKinds[n].count == count && !kTrainingItemKinds[n].giant)
            return T(kItems[n]);
    for (std::size_t n = 0; n < kTrainingItemKinds.size(); ++n)
        if (kTrainingItemKinds[n].type == type && kTrainingItemKinds[n].count == 1)
            return count > 1 ? T("settings.replays.stats.items.count",
                                 {{"item", T(kItems[n])}, {"count", std::to_string(count)}})
                             : std::string(T(kItems[n]));
    return T("settings.replays.stats.items.unknown");
}

std::string GoalScorer(const MatchReport& report, const GoalLine& goal)
{
    const SideReport& team = report.sides[std::size_t(goal.side)];
    if (goal.own_goal) return T("settings.replays.stats.goals.own_goal");
    return goal.player >= 0 ? PlayerName(team, goal.player) : CaptainText(team.captain);
}

std::string GoalNote(const MatchReport& report, const GoalLine& goal)
{
    std::string note;
    const auto add = [&](const std::string& part) { note += (note.empty() ? "" : "  \xC2\xB7  ") + part; };
    if (goal.assist >= 0)
        add(T("settings.replays.stats.goals.assist",
              {{"name", PlayerName(report.sides[std::size_t(goal.side)], goal.assist)}}));
    if (goal.kind == 6) add(texts::Count("settings.replays.stats.goals.mega_strike", goal.count));
    else if (goal.kind == 1) add(T("settings.replays.stats.goals.one_timer"));
    else if (goal.kind == 2) add(T("settings.replays.stats.goals.skillshot"));
    else if (goal.kind == 3) add(T("settings.replays.stats.goals.deflection"));
    return note;
}

std::vector<StatLine> StatLines(const MatchReport& report)
{
    static constexpr std::pair<StatRow, const char*> kRows[] = {
        {StatRow::Goals, "settings.replays.stats.rows.goals"},
        {StatRow::Shots, "settings.replays.stats.rows.shots"},
        {StatRow::ShotsOnGoal, "settings.replays.stats.rows.shots_on_goal"},
        {StatRow::Possession, "settings.replays.stats.rows.possession"},
        {StatRow::Passes, "settings.replays.stats.rows.passes"},
        {StatRow::PerfectPasses, "settings.replays.stats.rows.perfect_passes"},
        {StatRow::Interceptions, "settings.replays.stats.rows.interceptions"},
        {StatRow::Hits, "settings.replays.stats.rows.hits"},
        {StatRow::Steals, "settings.replays.stats.rows.steals"},
        {StatRow::Dekes, "settings.replays.stats.rows.dekes"},
        {StatRow::Items, "settings.replays.stats.rows.items"},
        {StatRow::Skillshots, "settings.replays.stats.rows.skillshots"},
        {StatRow::MegaStrikes, "settings.replays.stats.rows.mega_strikes"},
        {StatRow::Fouls, "settings.replays.stats.rows.fouls"},
    };
    static_assert(std::size(kRows) == std::size_t(StatRow::Count));
    std::vector<StatLine> lines;
    for (const auto& [row, id] : kRows)
    {
        const auto& values = report.rows[std::size_t(row)];
        const bool always = row == StatRow::Goals || row == StatRow::Shots || row == StatRow::Possession;
        if (always || values[0] != 0 || values[1] != 0) lines.push_back({T(id), values, row == StatRow::Possession});
    }
    return lines;
}

std::array<const char*, kPlayerColumns> PlayerColumnNames()
{
    // In PlayerColumn's order.
    return {T("settings.replays.stats.players.goals"),  T("settings.replays.stats.players.assists"),
            T("settings.replays.stats.players.shots"),  T("settings.replays.stats.players.passes"),
            T("settings.replays.stats.players.hits"),   T("settings.replays.stats.players.steals"),
            T("settings.replays.stats.players.items")};
}
} // namespace mscharged::launcher
