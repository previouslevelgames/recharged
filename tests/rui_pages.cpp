// The Recharged menu (src/ui/rui_pages): ONLINE, OPTIONS and QUIT RECHARGED,
// and in a match only what it can use, SETTINGS and QUIT RECHARGED (issue
// #259); and SETTINGS' menu language. Its plates and rows are pressed as a
// player does, in an ImGui frame that nothing draws.

#include "ui/rui_pages.h"

#include <cstdio>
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
} // namespace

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

    ImGui::DestroyContext();
    if (failures) return 1;
    std::puts("rui_pages: ok");
    return 0;
}
