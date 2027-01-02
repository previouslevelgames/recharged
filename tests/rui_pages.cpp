// The Recharged menu (src/ui/rui_pages): ONLINE, OPTIONS and QUIT RECHARGED,
// and in a match only what it can use, SETTINGS and QUIT RECHARGED (issue
// #259); SETTINGS' menu language; and REPLAYS with a replay's match stats. Its plates and rows are pressed as a
// player does, in an ImGui frame that nothing draws.

#include "ui/rui_pages.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace mscharged;
using ui::PageId;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "rui_pages.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

// One frame of a page with a wide screen to draw on; what the player did.
ui::PageActions Frame(PageId id, const ui::PageModel& model, ui::ListState& list, const ui::Input& input,
                      int category = 0)
{
    ImGui::NewFrame();
    ImFont* font = ImGui::GetFont();
    const ui::Fonts fonts{font, font, font, font, font};
    ui::Painter painter;
    painter.draw = ImGui::GetBackgroundDrawList();
    painter.c = {960.0f, 540.0f};
    ui::PageState state;
    ui::PageActions actions;
    {
        ui::List items(painter, fonts, input, list, nullptr, ui::Area{-400.0f, 400.0f, -350.0f, 350.0f});
        ui::DrawPage(id, category, {}, model, state, items, actions);
    }
    ImGui::EndFrame();
    return actions;
}

// The pages a page's plates open, from its first one down.
std::vector<PageId> Opens(PageId id, const ui::PageModel& model)
{
    ui::ListState list;
    Frame(id, model, list, {}); // counts the items
    const int count = list.count;
    std::vector<PageId> pages;
    for (int n = 0; n < count; ++n)
    {
        list.lit = n;
        ui::Input press;
        press.accept = true;
        const ui::PageActions actions = Frame(id, model, list, press);
        if (actions.open) pages.push_back(*actions.open);
    }
    CHECK(int(pages.size()) == count); // each of them opens a page
    return pages;
}

// What pressing each of a page's items does, from its first one down (a
// page that keeps its state between presses: BLOCK PLAYER asks twice).
std::vector<ui::PageActions> Presses(PageId id, const std::string& key, const ui::PageModel& model, int twice = -1)
{
    ImFont* font = ImGui::GetFont();
    const ui::Fonts fonts{font, font, font, font, font};
    const auto frame = [&](ui::ListState& list, ui::PageState& state, bool accept) {
        ImGui::NewFrame();
        ui::Painter painter;
        painter.draw = ImGui::GetBackgroundDrawList();
        painter.c = {960.0f, 540.0f};
        ui::Input input;
        input.accept = accept;
        ui::PageActions actions;
        {
            ui::List items(painter, fonts, input, list, nullptr, ui::Area{-400.0f, 400.0f, -350.0f, 350.0f});
            ui::DrawPage(id, 0, key, model, state, items, actions);
        }
        ImGui::EndFrame();
        return actions;
    };
    ui::ListState counted;
    ui::PageState unused;
    frame(counted, unused, false);
    std::vector<ui::PageActions> presses;
    for (int n = 0; n < counted.count; ++n)
    {
        ui::ListState list;
        ui::PageState state;
        frame(list, state, false);
        list.lit = n;
        auto actions = frame(list, state, true);
        if (n == twice)
        {
            frame(list, state, false);
            list.lit = n;
            actions = frame(list, state, true);
        }
        presses.push_back(std::move(actions));
    }
    return presses;
}

overlay::OnlinePanelRow Friend(std::int64_t id, const char* name, bool free)
{
    overlay::OnlinePanelRow row;
    row.player_id = id;
    row.key = "p" + std::to_string(id);
    row.name = name;
    row.presence = free ? overlay::Presence::Free : overlay::Presence::Busy;
    row.is_friend = row.can_befriend = row.can_block = true;
    row.can_challenge = free;
    if (!free) row.blocked = "In a match";
    return row;
}

// FRIEND LIST and PRIVATE MATCH (issue #264): the friends, the party and the
// blocked players on the one, challenges alone on the other.
void FriendPages()
{
    using Id = overlay::OnlinePanelSection::Id;
    ui::PageModel model;
    model.front_end = true;
    auto& online = model.overlay.online;
    online.signed_out = false;
    online.presets.resize(1);
    const auto section = [&](Id id, std::vector<overlay::OnlinePanelRow> rows) {
        overlay::OnlinePanelSection made;
        made.id = id;
        made.rows = std::move(rows);
        online.sections.push_back(std::move(made));
    };
    auto stranger = Friend(4, "Boo", true);
    stranger.is_friend = stranger.can_challenge = false;
    stranger.stranger = true;
    stranger.blocked = "Friends only";
    auto blocked = Friend(5, "Wario", false);
    blocked.is_friend = blocked.can_befriend = blocked.can_block = false;
    blocked.is_blocked = true;
    overlay::OnlinePanelRow mii; // no Recharged player: no sets
    mii.kind = overlay::OnlinePanelRow::Kind::Mii;
    mii.key = "m9";
    mii.name = "Wah";
    section(Id::Online, {Friend(1, "Luigi", true), Friend(2, "Peach", false), mii});
    section(Id::Requests, {Friend(3, "Toad", true)});
    section(Id::Friends, {Friend(1, "Luigi", true), Friend(2, "Peach", false), mii});
    section(Id::Recent, {stranger});
    section(Id::Blocked, {blocked});

    // PRIVATE MATCH: Luigi and Peach online, each to the setup; Boo among the
    // last opponents, no friend, to their page; then FRIEND LIST.
    auto presses = Presses(PageId::PrivateMatch, {}, model);
    CHECK(presses.size() == 4);
    if (presses.size() == 4)
    {
        CHECK(presses[0].open == PageId::Setup && presses[0].open_key == "p1");
        CHECK(presses[1].open == PageId::Setup && presses[1].open_key == "p2");
        CHECK(presses[2].open == PageId::Player && presses[2].open_key == "p4");
        CHECK(presses[3].open == PageId::Friends);
    }
    // Boo's page: SEND FRIEND REQUEST first, no CHALLENGE.
    presses = Presses(PageId::Player, "p4", model);
    CHECK(!presses.empty() && presses[0].online.add_friend == 4);
    for (const auto& press : presses) CHECK(press.open != PageId::Setup);
    // A challenge to answer comes first.
    online.set.stage = overlay::OnlinePanelSet::Stage::Challenged;
    online.set.can_accept = online.set.can_decline = true;
    presses = Presses(PageId::PrivateMatch, {}, model);
    CHECK(presses.size() == 6 && presses[0].online.accept && presses[1].online.decline);
    online.set = {};

    // FRIEND LIST: Toad's request, the friends, ADD FRIEND, Boo, Wario: each
    // player to their page, none to a setup.
    const auto opens = [](const std::vector<ui::PageActions>& actions) {
        std::vector<std::string> keys;
        for (const auto& action : actions)
            keys.push_back(action.open == PageId::Player       ? action.open_key
                           : action.open == PageId::Party      ? "party " + action.open_key
                           : action.open == PageId::FindPlayer ? std::string("find")
                           : action.online.party_leave         ? std::string("leave")
                                                               : std::string("?"));
        return keys;
    };
    CHECK((opens(Presses(PageId::Friends, {}, model))
           == std::vector<std::string>{"p3", "p1", "p2", "m9", "find", "p4", "p5"}));
    // In a party with Luigi, invited by Peach: both first, and LEAVE PARTY.
    online.party.known = true;
    overlay::OnlinePanelParty::Member you, luigi;
    you.you = you.leader = true;
    you.row.key = "me";
    luigi.row = Friend(1, "Luigi", true);
    online.party.members = {you, luigi};
    online.party.invites = {Friend(2, "Peach", false)};
    CHECK((opens(Presses(PageId::Friends, {}, model))
           == std::vector<std::string>{"p2", "party p1", "leave", "p3", "p1", "p2", "m9", "find", "p4", "p5"}));
    online.party = {};

    // ONLINE leads to FRIEND LIST, with or without parties on the server.
    const auto hub = Presses(PageId::Online, {}, model);
    CHECK(!hub.empty() && hub.back().open == PageId::Friends);

    // Luigi's page: CHALLENGE, REMOVE FRIEND, BLOCK PLAYER; the block only
    // with the second press, back to FRIEND LIST.
    presses = Presses(PageId::Player, "p1", model);
    CHECK(presses.size() == 3 && !presses[2].online.block && !presses[2].back_to);
    presses = Presses(PageId::Player, "p1", model, 2);
    CHECK(presses.size() == 3 && presses[0].open == PageId::Setup && presses[1].online.remove_friend == 1
          && presses[2].online.block == 1 && presses[2].back_to == PageId::Friends);
    // Wario's: only UNBLOCK PLAYER.
    presses = Presses(PageId::Player, "p5", model);
    CHECK(presses.size() == 1 && presses[0].online.unblock == 5 && presses[0].back_to == PageId::Friends);
}

// Someone wants to play RANKED: TAKE IT on QUICK PLAY and the RANKED page,
// which hide the corner's; ONLINE only says so, as it says the player's wait.
void RankedToTake()
{
    ui::PageModel model;
    model.overlay.ranked.can_play = true;
    const auto play = Presses(PageId::Play, {}, model), ranked = Presses(PageId::Ranked, {}, model);
    const auto online = Presses(PageId::Online, {}, model);
    CHECK(!play.empty() && play[0].ranked.play && !play[0].ranked.take);
    model.overlay.ranked.take = "Someone wants to play RANKED";
    for (const bool queued : {false, true})
    {
        model.overlay.ranked.queued = queued;
        model.overlay.ranked.can_play = !queued;
        for (const auto& [page, before] : {std::pair(PageId::Play, play.size()), std::pair(PageId::Ranked, ranked.size())})
        {
            const auto presses = Presses(page, {}, model);
            CHECK(presses.size() == before + 1 && presses[0].ranked.take && !presses[0].ranked.play);
        }
        CHECK(Presses(PageId::Online, {}, model).size() == online.size());
    }
}

// REPLAYS: a match opens its page, which has WATCH and its match stats.
void ReplayPages()
{
    const std::string key = std::string(ui::kReplayKey) + "replay_1.msc";
    ui::LiveModel replays;
    replays.games.resize(2);
    replays.games[0].key = std::string(ui::kReplayKey) + "damaged.msc";
    replays.games[0].row.full = true;
    replays.games[1].key = key;
    replays.games[1].row.home.name = "Mario";
    replays.games[1].row.away.name = "Wario";
    ui::PageModel model;
    model.front_end = true;
    model.replays = &replays;
    auto presses = Presses(PageId::Replays, {}, model);
    CHECK(presses.size() == 2 && !presses[0].open && presses[1].open == PageId::Replay && presses[1].open_key == key);
    // A live match asks first, a full one too (the question says so).
    model.live.games.resize(1);
    model.live.games[0].key = "game";
    model.live.games[0].row.full = true;
    presses = Presses(PageId::Live, {}, model);
    CHECK(presses.size() == 1 && presses[0].open == PageId::TuneIn && presses[0].open_key == "game");

    // TUNE IN?: WATCH, NEW WINDOW and BACK; a full one only BACK.
    CHECK(Presses(PageId::TuneIn, "game", model).size() == 1);
    model.live.games[0].row.full = false;
    for (const bool window : {true, false})
    {
        model.overlay.settings.watch_new_window = window;
        presses = Presses(PageId::TuneIn, "game", model);
        CHECK(presses.size() == 3 && presses[0].watch == "game" && presses[2].back);
        CHECK(presses[1].setting && presses[1].setting->setting == overlay::GameSetting::WatchNewWindow
              && presses[1].setting->value == !window);
    }

    // While its stats are read, or without any: only WATCH and NEW WINDOW.
    ui::ReplayStats stats;
    stats.key = key;
    model.replay = &stats;
    const auto only_watch = [&] {
        presses = Presses(PageId::Replay, key, model);
        return presses.size() == 2 && presses[0].watch == key && presses[1].setting
            && presses[1].setting->setting == overlay::GameSetting::WatchNewWindow;
    };
    CHECK(only_watch());
    auto match = std::make_shared<launcher::ReplayMatch>();
    match->stadium = 7;
    match->limit_type = 1;
    match->goal_limit = 5;
    match->online = true;
    stats.Take(match);
    CHECK(only_watch() && stats.facts.find("The Lava Pit") == 0 && stats.facts.find("First to 5") != std::string::npos);
    match->error = "damaged";
    stats.Take(match);
    CHECK(only_watch() && stats.facts.empty());
    // With them: panels to scroll to, nothing to press on them. The goals are
    // on as many as they need, the items on one when there were any.
    match->error.clear();
    auto& report = match->report;
    report.has_stats = true;
    report.length = 754.0f;
    report.field_x = 25.0f;
    report.field_y = 15.0f;
    report.sides[0].captain = 0;
    report.sides[0].sidekicks = {0, 1, 2};
    report.shots.resize(3);
    report.shots[1].side = 1;
    report.shots[1].scored = true;
    for (const auto kind : {launcher::Moment::Hit, launcher::Moment::Foul}) report.moments.push_back({kind, 100.0f, 1});
    stats.Take(match);
    const auto panels = [&] {
        presses = Presses(PageId::Replay, key, model);
        CHECK(presses.size() > 1 && presses[0].watch == key && presses[1].setting);
        for (std::size_t n = 2; n < presses.size(); ++n)
            CHECK(!presses[n].open && !presses[n].back && !presses[n].watch && !presses[n].setting);
        return int(presses.size()) - 2;
    };
    CHECK(panels() == 5); // the summary, the timeline, the shots, each side's players
    report.goals.resize(11);
    report.goals[3].own_goal = true;
    report.goals[4].side = 1;
    report.goals[4].player = 4;
    CHECK(panels() == 7);
    report.item_counts[1] = {{4, 3, 2}, {9, 1, 1}};
    report.items = {{12.0f, 1, 0, 4, 3}};
    CHECK(panels() == 8);
    // Another replay's: none of them.
    stats.key = "replay:other.msc";
    CHECK(only_watch());
    // No longer in the list.
    CHECK(Presses(PageId::Replay, "replay:gone.msc", model).empty());
}
// STADIUM PREFERENCES (issue #278): five across, a press each, RESET ALL.
void StadiumPages()
{
    ui::PageModel model;
    auto& ranked = model.overlay.ranked;
    CHECK(Presses(PageId::Stadiums, {}, model).empty()); // not known yet
    ranked.stadiums = platform::StadiumPreferences{};
    auto presses = Presses(PageId::Stadiums, {}, model);
    CHECK(presses.size() == 18);
    if (presses.size() != 18) return;
    // Each has its picture, a tile's shape (width and height in the PNG's header).
    for (const auto& stadium : platform::PreferenceStadiums())
    {
        std::ifstream file(MSCHARGED_TEST_ASSETS "/stadiums/" + std::string(stadium.key) + ".png", std::ios::binary);
        std::string head(24, '\0');
        CHECK(file.read(head.data(), 24) && head.compare(1, 3, "PNG") == 0
              && head.substr(16) == std::string("\0\0\x02\x0C\0\0\x01\x12", 8)); // 524 x 274
    }
    using List = std::vector<std::string>;
    CHECK(presses[4].ranked.stadiums && presses[4].ranked.stadiums->liked == List{"lava_pit"});
    CHECK(presses[3].ranked.stadiums && presses[3].ranked.stadiums->liked == List{"the_classroom"});
    CHECK(!presses[17].ranked.stadiums); // nothing to reset
    ranked.stadiums = platform::StadiumPreferences{{"lava_pit", "the_vice", "the_dump"}, {"the_palace"}};
    presses = Presses(PageId::Stadiums, {}, model);
    CHECK(presses[4].ranked.stadiums && presses[4].ranked.stadiums->disliked == (List{"the_palace", "lava_pit"}));
    CHECK(presses[14].ranked.stadiums && presses[14].ranked.stadiums->disliked.empty());
    CHECK(presses[17].ranked.stadiums && *presses[17].ranked.stadiums == platform::StadiumPreferences{});
    ranked.stadiums->disliked = {"the_palace", "crater_field", "storm_ship"};
    presses = Presses(PageId::Stadiums, {}, model);
    CHECK(!presses[1].ranked.stadiums && presses[4].ranked.stadiums); // both full

    // The D-pad: round a row, down a column, past the short last row to RESET
    // ALL, and from there back up to where it came from.
    ui::ListState list;
    Frame(PageId::Stadiums, model, list, {});
    const auto go = [&](bool ui::Input::*way) {
        ui::Input input;
        input.*way = true;
        Frame(PageId::Stadiums, model, list, input);
        return list.lit;
    };
    CHECK(list.lit == 0 && go(&ui::Input::left) == 4 && go(&ui::Input::right) == 0);
    CHECK(go(&ui::Input::right) == 1 && go(&ui::Input::right) == 2 && go(&ui::Input::down) == 7);
    CHECK(go(&ui::Input::down) == 12 && go(&ui::Input::down) == 17 && list.plate && list.plate->lit);
    CHECK(go(&ui::Input::up) == 12 && go(&ui::Input::up) == 7 && go(&ui::Input::up) == 2);
    CHECK(go(&ui::Input::up) == 17 && go(&ui::Input::down) == 2 && go(&ui::Input::left) == 1);
    CHECK(go(&ui::Input::down) == 6 && go(&ui::Input::down) == 11 && go(&ui::Input::down) == 16);
    CHECK(go(&ui::Input::right) == 15 && go(&ui::Input::down) == 17);

    // The way in, from RANKED; none on a server without them.
    const auto opens = [&] {
        for (const auto& press : Presses(PageId::Ranked, {}, model))
            if (press.open == PageId::Stadiums) return true;
        return false;
    };
    CHECK(opens());
    ranked.stadiums.reset();
    ranked.stadiums_missing = true;
    CHECK(!opens() && Presses(PageId::Stadiums, {}, model).empty());
}

// STICK CALIBRATION (issue #284): on a connected gamepad's page, and what its
// plates ask for while nothing, the centre and the range is measured.
void CalibrationPage()
{
    using overlay::GameSetting;
    ui::PageModel model;
    auto& pad = model.overlay.settings.gamepads[2];
    const auto opens = [&] {
        for (const auto& press : Presses(PageId::Gamepad, "2", model))
            if (press.open == PageId::PadCalibration) return press.open_key == "2";
        return false;
    };
    CHECK(!opens()); // not connected
    auto presses = Presses(PageId::PadCalibration, "2", model);
    CHECK(presses.size() == 1 && presses[0].back);
    pad.connected = true;
    CHECK(opens());
    const auto asks = [&](std::size_t plate, GameSetting setting, int value) {
        const auto pressed = Presses(PageId::PadCalibration, "2", model);
        return plate < pressed.size() && pressed[plate].setting && pressed[plate].setting->setting == setting
            && pressed[plate].setting->value == value && pressed[plate].setting->group == 2;
    };
    const auto nothing = [&](std::size_t plate) {
        const auto pressed = Presses(PageId::PadCalibration, "2", model);
        return plate >= pressed.size() || !pressed[plate].setting;
    };
    CHECK(asks(0, GameSetting::PadCalibrateCenter, 0) && asks(1, GameSetting::PadCalibrateRange, 1) && nothing(2));
    pad.calibrated = pad.shared_calibration = true;
    CHECK(asks(2, GameSetting::PadCalibrateReset, 0));
    // The plates stay where they are while one of them measures.
    pad.calibrating = 1;
    CHECK(asks(0, GameSetting::PadCalibrateCenter, 0) && asks(1, GameSetting::PadCalibrateRange, 1));
    pad.calibrating = 2;
    for (auto& stick : pad.raw_sticks) stick.edge.fill(0.9f);
    pad.raw_sticks[1].edge[5] = 0.0f; // not known yet
    CHECK(asks(0, GameSetting::PadCalibrateCenter, 0) && asks(1, GameSetting::PadCalibrateRange, 0)
          && asks(2, GameSetting::PadCalibrateReset, 0));
}

// SOUND's OWN MUSIC (issue #186): only where the program has it; every place
// opens its songs, and a song picked is that place's.
void MusicPages()
{
    using overlay::GameSetting;
    using State = overlay::GameSettingsModel::OwnMusic::State;
    ui::PageModel model;
    auto& music = model.overlay.settings.own_music;
    const auto sound = [&] {
        ui::ListState list;
        Frame(PageId::Settings, model, list, {}, ui::kSettingsSound);
        list.lit = list.count - 1;
        ui::Input press;
        press.accept = true;
        return Frame(PageId::Settings, model, list, press, ui::kSettingsSound).open;
    };
    CHECK(!sound());
    music.available = true;
    CHECK(sound() == PageId::OwnMusic);

    // The switch, the folder and the places; the reset once a song is picked.
    music.on = true;
    music.folder_opens = true;
    auto presses = Presses(PageId::OwnMusic, {}, model);
    CHECK(presses.size() == 2 + kMusicPlaces.size());
    if (presses.size() == 2 + kMusicPlaces.size())
    {
        CHECK(presses[0].setting && presses[0].setting->setting == GameSetting::OwnMusic && presses[0].setting->value == 0);
        CHECK(presses[1].setting && presses[1].setting->setting == GameSetting::OwnMusicFolder);
        for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
            CHECK(presses[2 + n].open == PageId::MusicSong && presses[2 + n].open_key == kMusicPlaces[n].key);
    }
    music.folder_opens = false; // Steam's Game Mode
    CHECK(Presses(PageId::OwnMusic, {}, model).size() == 1 + kMusicPlaces.size());
    const auto vice = std::size_t(MusicPlaceIndex("the_vice"));
    music.places[vice] = {State::Missing, "Gone", -1};
    presses = Presses(PageId::OwnMusic, {}, model);
    CHECK(presses.size() == 2 + kMusicPlaces.size() && presses.back().setting
          && presses.back().setting->setting == GameSetting::ResetOwnMusic);

    // A place's songs: the game's own first, then the folder's.
    CHECK(Presses(PageId::MusicSong, "the_vice", model).size() == 1);
    music.songs = {"One", "Two"};
    presses = Presses(PageId::MusicSong, "the_vice", model);
    CHECK(presses.size() == 3);
    for (std::size_t n = 0; n < presses.size(); ++n)
        CHECK(presses[n].setting && presses[n].setting->setting == GameSetting::OwnMusicSong
              && presses[n].setting->group == int(vice) && presses[n].setting->value == int(n) - 1);
    CHECK(Presses(PageId::MusicSong, "nowhere", model).empty());
    CHECK(ui::PageTitle(PageId::MusicSong, "the_vice", model) == "THE VICE");
}
} // namespace

// What each item of WATCH OPTIONS sets, stepped to the right.
std::vector<overlay::GameSettingChange> WatchSets(const ui::PageModel& model, int category)
{
    ui::ListState list;
    Frame(PageId::Watching, model, list, {}, category); // counts the items
    std::vector<overlay::GameSettingChange> changes;
    for (int n = 0; n < list.count; ++n)
    {
        list.lit = n;
        ui::Input right;
        right.right = true;
        const auto actions = Frame(PageId::Watching, model, list, right, category);
        CHECK(!actions.open);
        if (actions.setting) changes.push_back(*actions.setting);
    }
    return changes;
}

// WATCH OPTIONS: a watched match's sound and picture, only what it can use.
void WatchOptions()
{
    using overlay::GameSetting;
    ui::PageModel model;
    CHECK(ui::PageCategories(PageId::Watching, model).size() == 2);
    auto& settings = model.overlay.settings;
    settings.master_volume = 50;
    settings.mute = true;
    settings.sound_volumes.fill(50);
    const auto sound = WatchSets(model, 0);
    CHECK(sound.size() == 2 + kSoundGroups.size()); // (and RESET LEVELS, which is pressed)
    CHECK(sound[0].setting == GameSetting::MasterVolume && sound[0].value > 50);
    CHECK(sound[1].setting == GameSetting::Mute && sound[1].value == 0);
    for (std::size_t n = 0; n + 2 < sound.size(); ++n)
        CHECK(sound[n + 2].setting == GameSetting::SoundVolume && sound[n + 2].group == int(n)
              && sound[n + 2].value > 50);
    // Without Recharged's HUD or known players: fullscreen and the numbers.
    const auto plain = WatchSets(model, 1);
    CHECK(plain.size() == 2 && plain[0].setting == GameSetting::Fullscreen
          && plain[1].setting == GameSetting::PerformanceNumbers);
    settings.hud_styles = {"Classic", "Straight", "Slanted"};
    settings.watched_players_known = true;
    settings.performance_numbers = true;
    const auto full = WatchSets(model, 1);
    CHECK(full.size() == 5);
    if (full.size() == 5)
    {
        CHECK(full[0].setting == GameSetting::HudStyle && full[0].value == 1);
        CHECK(full[1].setting == GameSetting::WatchedPlayers && full[1].value == 0);
        CHECK(full[4].setting == GameSetting::PerformanceCorner);
    }
}

// What a page's items open and set, one after another (what a press and a
// step to the right do).
struct Touched
{
    std::vector<PageId> opened;
    std::vector<overlay::GameSetting> set;
    bool Opens(PageId id) const { return std::find(opened.begin(), opened.end(), id) != opened.end(); }
    bool Sets(overlay::GameSetting setting) const { return std::find(set.begin(), set.end(), setting) != set.end(); }
};
Touched Touch(PageId id, const ui::PageModel& model, int category)
{
    ui::ListState list;
    Frame(id, model, list, {}, category); // counts the items
    const int count = list.count;
    Touched touched;
    for (int n = 0; n < count; ++n)
        for (const bool press : {true, false})
        {
            list.lit = n;
            ui::Input input;
            (press ? input.accept : input.right) = true;
            const auto actions = Frame(id, model, list, input, category);
            if (actions.open) touched.opened.push_back(*actions.open);
            if (actions.setting) touched.set.push_back(actions.setting->setting);
        }
    return touched;
}

// A console's SETTINGS: nothing of a PC's window, keyboard, mouse or Wii
// Remotes; everything of them on a PC.
void ConsoleSettings()
{
    using overlay::GameSetting;
    ui::PageModel model;
    auto& settings = model.overlay.settings;
    settings.frame_rates = {"Original", "Display", "30", "60"};
    settings.menu_languages = {"Automatic", "English"};
    settings.pictures = {"Original", "Fill the window"};
    for (const bool console : {false, true})
    {
        settings.console = console;
        const auto display = Touch(PageId::Settings, model, ui::kSettingsDisplay);
        CHECK(display.Sets(GameSetting::Fullscreen) == !console);
        CHECK(display.Sets(GameSetting::BackgroundRate) == !console);
        CHECK(display.Sets(GameSetting::FrameRate) && display.Sets(GameSetting::VSync));
        const auto controls = Touch(PageId::Settings, model, ui::kSettingsControls);
        CHECK(controls.Opens(PageId::Keys) == !console && controls.Opens(PageId::Hotkeys) == !console);
        CHECK(controls.Sets(GameSetting::MousePointer) == !console);
        const auto advanced = Touch(PageId::Settings, model, ui::kSettingsAdvanced);
        CHECK(advanced.Sets(GameSetting::MenuLanguage) && advanced.Sets(GameSetting::LogDetail));
        CHECK(advanced.Sets(GameSetting::FrameLogging) && advanced.Sets(GameSetting::DiscordPictures));
        if (console) CHECK(advanced.set.size() <= 8);
    }
}

// ACCOUNT, where the game makes the player's profile (a console): ONLINE
// leads to it there and nowhere else, and each of its stages asks for what
// its plates say.
void AccountPage()
{
    using Stage = overlay::ConsoleProfileModel::Stage;
    ui::PageModel model;
    model.front_end = true;
    model.overlay.online.signed_out = true;
    const auto leads = [&](PageId from) {
        for (const auto& press : Presses(from, {}, model))
            if (press.open == PageId::Account) return true;
        return false;
    };
    for (const auto from : {PageId::Online, PageId::Profile}) CHECK(!leads(from));
    auto& account = model.account;
    account.available = true;
    CHECK(leads(PageId::Online) || leads(PageId::Profile));
    model.overlay.online.signed_out = false;
    CHECK(leads(PageId::Profile));

    const auto pressed = [&](int twice = -1) { return Presses(PageId::Account, {}, model, twice); };
    // Waiting for the server, or in a match: nothing to press.
    for (const auto stage : {Stage::Connecting, Stage::NoAnswer})
    {
        account.stage = stage;
        CHECK(pressed().empty());
    }
    // A new profile: its name, another face, CREATE PROFILE.
    account.stage = Stage::Make;
    account.name = "Mario";
    account.face = "miidata:x";
    auto presses = pressed();
    CHECK(presses.size() == 3);
    if (presses.size() == 3)
    {
        CHECK(!presses[0].account.Any());
        CHECK(presses[1].account.face && !presses[1].account.create);
        CHECK(presses[2].account.create && !presses[2].account.face);
    }
    account.blocked = "Choose a name";
    for (const auto& press : pressed()) CHECK(!press.account.create);
    account.blocked.clear();
    account.discord_offered = true;
    presses = pressed();
    CHECK(presses.size() == 4 && presses[3].account.discord);
    account.working = true;
    for (const auto& press : pressed()) CHECK(!press.account.Any());
    account.working = false;
    // The code for the phone: back stops it.
    account.stage = Stage::Scan;
    account.code = "ABCD-1234";
    account.url = "https://example.net/a";
    auto qr = std::make_shared<overlay::QrCode>();
    qr->size = 21;
    qr->dark.assign(21 * 21, true);
    account.qr = qr;
    presses = pressed(); // (the code itself, to scroll to, and BACK)
    CHECK(presses.size() == 2 && !presses[0].account.Any() && presses[1].account.stop);
    // Two profiles: into the Discord account's, or not.
    account.stage = Stage::Choice;
    account.other = "Luigi";
    presses = pressed();
    CHECK(presses.size() == 2 && presses[0].account.merge == true && presses[1].account.merge == false);
    // Signed in: the name, the face, Discord; SIGN OUT asks twice.
    account.stage = Stage::Account;
    presses = pressed();
    CHECK(presses.size() == 3 && presses[1].account.face && presses[2].account.discord);
    account.discord_name = "mario";
    presses = pressed();
    CHECK(presses.size() == 3 && !presses[2].account.Any());
    presses = pressed(2);
    CHECK(presses.size() == 3 && presses[2].account.sign_out);
    // A profile whose Mii comes with the next start: only out.
    account.stage = Stage::Restart;
    presses = pressed();
    CHECK(presses.size() == 1 && presses[0].open == PageId::Quit);
    // (The online pages say so too, and make no second one.)
    model.overlay.online.signed_out = true;
    CHECK(!leads(PageId::Online));
    presses = Presses(PageId::Online, {}, model);
    CHECK(!presses.empty() && presses[0].open == PageId::Quit);
    model.overlay.online.signed_out = false;
    account.stage = Stage::Account;
    account.locked = true;
    CHECK(pressed().empty());

    // A name typed on the console's own keyboard.
    account.locked = false;
    model.type_text = [](const char*, std::string& text, std::size_t) {
        text = "Peach";
        return true;
    };
    for (const auto stage : {Stage::Make, Stage::Account})
    {
        account.stage = stage;
        presses = pressed();
        CHECK(!presses.empty() && presses[0].account.name == "Peach");
    }
}

int main()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1920.0f, 1080.0f};
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    const std::vector<PageId> everything{PageId::Online, PageId::Options, PageId::Quit};
    ui::PageModel model;
    model.front_end = true;
    CHECK(Opens(PageId::Menu, model) == everything);
    // The title screen's demo is no match of the player's.
    model.front_end = false;
    CHECK(Opens(PageId::Menu, model) == everything);
    // A match: straight to SETTINGS, nothing online, no gameplay options.
    model.in_match = true;
    CHECK((Opens(PageId::Menu, model) == std::vector<PageId>{PageId::Settings, PageId::Quit}));

    RankedToTake();
    FriendPages();
    ReplayPages();
    StadiumPages();
    CalibrationPage();
    WatchOptions();

    // OPTIONS outside a match: GAMEPLAY and SETTINGS.
    model = {};
    model.front_end = true;
    CHECK((Opens(PageId::Options, model) == std::vector<PageId>{PageId::Gameplay, PageId::Settings}));

    // SETTINGS, ADVANCED: the menu language first, round its choices.
    auto& settings = model.overlay.settings;
    settings.menu_languages = {"Automatic", "English", "Deutsch"};
    settings.menu_language = 2;
    ui::ListState advanced;
    Frame(PageId::Settings, model, advanced, {}, ui::kSettingsAdvanced); // counts the items
    advanced.lit = 0;
    ui::Input right, left;
    right.right = left.left = true;
    const auto next = Frame(PageId::Settings, model, advanced, right, ui::kSettingsAdvanced).setting;
    CHECK(next && next->setting == overlay::GameSetting::MenuLanguage && next->value == 0);
    const auto previous = Frame(PageId::Settings, model, advanced, left, ui::kSettingsAdvanced).setting;
    CHECK(previous && previous->setting == overlay::GameSetting::MenuLanguage && previous->value == 1);

    MusicPages();
    ConsoleSettings();
    AccountPage();

    ImGui::DestroyContext();
    if (failures) return 1;
    std::puts("rui_pages: ok");
    return 0;
}
