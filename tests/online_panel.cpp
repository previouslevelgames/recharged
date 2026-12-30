// The overlay's Online tab data (src/overlay/online_panel_model.cpp) from
// made-up lists and sets: who is online now and in which order, the last
// opponents, what their rows say, who can be challenged, and the set at each
// of its steps, what waits for the player (the tab's badge), and the rule sets
// the player's challenges can play by. Offline friends are counted, never
// listed.

#include "overlay/flags.h"
#include "overlay/online_panel_model.h"
#include "overlay/ranks.h"
#include "overlay/xp.h"
#include "platform/competitive_rules.h"
#include "platform/game_screen.h"
#include "platform/match_kind.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>

namespace platform = mscharged::platform;
using namespace mscharged::overlay;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "online_panel.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

// RECOMPLAUNCHER=1 is how RecompLauncher says it started the game.
void SetRecompLauncher(bool started)
{
#ifdef _WIN32
    _putenv_s("RECOMPLAUNCHER", started ? "1" : "");
#else
    if (started) setenv("RECOMPLAUNCHER", "1", 1);
    else unsetenv("RECOMPLAUNCHER");
#endif
}

platform::ProfilePlayer Player(std::int64_t id, const char* name)
{
    platform::ProfilePlayer player;
    player.id = id;
    player.name = name;
    player.discord = name;
    return player;
}

platform::ProfilePlayer Online(std::int64_t id, const char* name, const char* activity, bool busy = false)
{
    auto player = Player(id, name);
    player.online = true;
    player.activity = activity;
    player.busy = busy;
    return player;
}

platform::MiiProfile Mii(std::int32_t id, const char* name, bool online, const char* status, bool is_friend)
{
    platform::MiiProfile mii;
    mii.profile_id = id;
    mii.mii = name;
    mii.friend_code = "0868-9934-5920";
    mii.online = online;
    mii.status = status;
    mii.is_friend = is_friend;
    return mii;
}

OnlinePanelContext Context()
{
    OnlinePanelContext context;
    context.me = Player(1, "Anosch");
    context.me.discord = "anosch";
    context.me.avatar_url = "https://cdn.example/a.png";
    return context;
}

const OnlinePanelSection* Section(const OnlinePanelModel& model, OnlinePanelSection::Id id)
{
    for (const auto& section : model.sections)
        if (section.id == id) return &section;
    return nullptr;
}

const OnlinePanelRow* Row(const OnlinePanelSection* section, const std::string& name)
{
    if (!section) return nullptr;
    for (const auto& row : section->rows)
        if (row.name == name) return &row;
    return nullptr;
}

platform::ProfileMatch Set(const char* state, const char* side, const char* stage)
{
    platform::ProfileMatch set;
    set.id = 77;
    set.state = state;
    set.side = side;
    set.stage = stage;
    set.opponent = Online(10, "Mario", "launcher");
    set.opponent_online = true;
    set.rule_set = "Competitive";
    set.rules.skill = "rookie";
    set.rules.limit = "time";
    set.rules.time = 180;
    set.rules.games = 3;
    set.rules.stadium = "random";
    return set;
}

void TestPlayer()
{
    auto context = Context();
    context.message = "The server can't be reached.";
    context.error = true;
    const auto model = MakeOnlinePanelModel({}, std::nullopt, context);
    CHECK(model.me.name == "Anosch");
    CHECK(model.me.detail == "@anosch");
    // The player's Discord picture; without one, their Mii.
    CHECK(model.me.image == "https://cdn.example/a.png");
    CHECK(model.me.initials == "A");
    CHECK(!model.me.available);
    CHECK(model.me.can_set_available);
    CHECK(model.set.stage == OnlinePanelSet::Stage::None);
    CHECK(model.note.empty());
    CHECK(model.message == "The server can't be reached." && model.message_tone == Tone::Bad);
    // Online now, which says nobody is online (and, without friends, nothing
    // about friends offline), the friend requests, the profile's friends,
    // the last opponents, the blocked players and FIND A PLAYER's players.
    CHECK(model.sections.size() == 6);
    CHECK(model.sections[0].id == OnlinePanelSection::Id::Online);
    const auto* no_friends = Section(model, OnlinePanelSection::Id::Friends);
    CHECK(no_friends && no_friends->rows.empty()
          && no_friends->empty == "No friends yet: send a friend request from a player's page.");
    CHECK(model.sections[0].rows.empty());
    CHECK(model.sections[0].empty == "None of your friends is online");
    CHECK(model.sections[0].hint.empty() && model.sections[0].aside.empty() && model.friends_offline == 0);
    CHECK(OnlinePanelWaiting(model) == 0);
    auto with_mii = context;
    with_mii.me.mii_data = "QUJD";
    CHECK(MakeOnlinePanelModel({}, std::nullopt, with_mii).me.image == "https://cdn.example/a.png");
    with_mii.me.avatar_url.clear();
    CHECK(MakeOnlinePanelModel({}, std::nullopt, with_mii).me.image == "miidata:QUJD");

    context.loading = true;
    const auto loading = MakeOnlinePanelModel({}, std::nullopt, context);
    CHECK(loading.sections[0].empty == "Loading..." && loading.sections[0].hint.empty());

    context.loading = false;
    context.random_games = false;
    context.me.available = true;
    const auto old_server = MakeOnlinePanelModel({}, std::nullopt, context);
    CHECK(!old_server.me.can_set_available);
    CHECK(!old_server.available_count);

    CHECK(Initials("mario") == "M");
    CHECK(Initials("\xC3\xA9lodie") == "\xC3\xA9");
    CHECK(Initials("\xE2\x98\x85star") == "\xE2\x98\x85");
    CHECK(Initials("") == "?");
}

void TestOnlineNow()
{
    platform::PlayerLists lists;
    lists.friends = {Player(20, "Rosalina"), Online(10, "Mario", "launcher"), Online(11, "luigi", "game", true),
                     Online(12, "Daisy", "game"), Player(21, "Wario"), Online(13, "Toad", "match"),
                     Player(1, "Anosch")};
    for (auto& player : lists.friends) player.is_friend = true;
    lists.mii_friends = {Mii(502, "Sara", false, "", true), Mii(501, "Tommy", true, "matchmaking", true),
                         Mii(503, "Kai", true, "match", true)};
    auto context = Context();
    auto daisy = lists.friends[3];
    daisy.discord_id = "9001";
    context.discord_friends = {Player(31, "Bowser"), Online(30, "Peach", "game"), daisy, Player(20, "Rosalina")};
    const auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    CHECK(online != nullptr);
    if (!online) return;
    // Only those online: free first by name (any case), then busy; Miis among them.
    const char* order[] = {"Daisy", "Mario", "Peach", "Tommy", "Kai", "luigi", "Toad"};
    CHECK(online->rows.size() == std::size(order));
    for (std::size_t i = 0; i < std::size(order) && i < online->rows.size(); ++i)
        if (online->rows[i].name != order[i])
            std::fprintf(stderr, "row %zu: %s, wanted %s\n", i, online->rows[i].name.c_str(), order[i]), ++failures;
    CHECK(!Row(online, "Rosalina") && !Row(online, "Wario") && !Row(online, "Bowser") && !Row(online, "Sara"));

    const auto* mario = Row(online, "Mario");
    CHECK(mario && mario->status == "In the launcher" && mario->tone == Tone::Good);
    CHECK(mario && mario->presence == Presence::Free && mario->can_challenge && mario->blocked.empty());
    CHECK(mario && mario->is_friend && mario->can_befriend && !mario->discord);
    CHECK(mario && mario->key == "p10" && mario->player_id == 10 && mario->detail == "@Mario");
    const auto* luigi = Row(online, "luigi");
    CHECK(luigi && luigi->status == "In a set" && luigi->presence == Presence::Busy && !luigi->can_challenge);
    CHECK(luigi && luigi->blocked == "In a set" && luigi->initials == "L");
    const auto* toad = Row(online, "Toad");
    CHECK(toad && toad->status == "Playing a match" && toad->blocked == "In a match" && !toad->can_challenge);
    // A friend who is a Discord friend too: once, with Discord's logo, no friend button.
    const auto* daisy_row = Row(online, "Daisy");
    CHECK(daisy_row && daisy_row->discord && daisy_row->is_friend && !daisy_row->can_befriend);
    CHECK(daisy_row && daisy_row->status == "In the game");
    // A Discord friend who isn't a friend here: listed, no friend button.
    const auto* peach = Row(online, "Peach");
    CHECK(peach && peach->discord && !peach->is_friend && !peach->can_befriend && peach->can_challenge);
    // Mii friends: the game's online mode, never a set.
    const auto* tommy = Row(online, "Tommy");
    CHECK(tommy && tommy->kind == OnlinePanelRow::Kind::Mii && tommy->mii_profile == 501 && tommy->key == "m501");
    CHECK(tommy && tommy->status == "Online \xC2\xB7 looking for a match" && tommy->image.empty());
    CHECK(tommy && tommy->detail == "0868-9934-5920" && tommy->is_friend && tommy->can_befriend);
    CHECK(tommy && !tommy->can_challenge);
    const auto* kai = Row(online, "Kai");
    CHECK(kai && kai->presence == Presence::Busy && kai->status == "Playing a match");

    // A player's screen finds them by key; an offline friend is in the
    // profile's friends, not to challenge.
    CHECK(FindRow(model, "p10") == mario);
    CHECK(FindRow(model, "m501") == tommy);
    const auto* rosalina = FindRow(model, "p20");
    CHECK(rosalina && rosalina->presence == Presence::Offline && !rosalina->can_challenge && rosalina->is_friend);

    // The profile's friends: everyone once, online first (free, then busy),
    // then offline, by name; Discord friends without a friend button.
    const auto* friends = Section(model, OnlinePanelSection::Id::Friends);
    CHECK(friends != nullptr);
    if (friends)
    {
        const char* all[] = {"Daisy", "Mario", "Peach", "Tommy", "Kai", "luigi", "Toad",
                             "Bowser", "Rosalina", "Sara", "Wario"};
        CHECK(friends->rows.size() == std::size(all));
        for (std::size_t i = 0; i < std::size(all) && i < friends->rows.size(); ++i)
            if (friends->rows[i].name != all[i])
                std::fprintf(stderr, "friend %zu: %s, wanted %s\n", i, friends->rows[i].name.c_str(), all[i]),
                    ++failures;
        const auto* bowser = Row(friends, "Bowser");
        CHECK(bowser && bowser->discord && !bowser->can_befriend && bowser->presence == Presence::Offline);
        const auto* sara = Row(friends, "Sara");
        CHECK(sara && sara->kind == OnlinePanelRow::Kind::Mii && sara->presence == Presence::Offline
              && sara->status == "Offline" && sara->can_befriend);
        CHECK(!Row(friends, "Anosch"));
    }

    // Offline: Rosalina (a Discord friend too: once), Wario and Bowser; not
    // the player, nor Sara (a Mii friend: the game's online mode).
    CHECK(model.friends_offline == 3);
    CHECK(online->aside == "3 friends offline");
    CHECK(online->hint.empty());
    // One alone; while the lists load, nothing.
    platform::PlayerLists one;
    one.friends = {Player(20, "Rosalina"), Online(10, "Mario", "launcher")};
    auto alone = MakeOnlinePanelModel(one, std::nullopt, Context());
    CHECK(alone.friends_offline == 1 && alone.sections[0].aside == "1 friend offline");
    auto loading = Context();
    loading.loading = true;
    alone = MakeOnlinePanelModel(one, std::nullopt, loading);
    CHECK(alone.friends_offline == 0 && alone.sections[0].aside.empty());
    // Everyone online: nothing.
    one.friends = {Online(10, "Mario", "launcher")};
    alone = MakeOnlinePanelModel(one, std::nullopt, Context());
    CHECK(alone.friends_offline == 0 && alone.sections[0].aside.empty());
}

void TestRecent()
{
    platform::PlayerLists lists;
    lists.friends = {Online(10, "Mario", "launcher"), Online(11, "Daisy", "game")};
    for (auto& player : lists.friends) player.is_friend = true;
    // The server says Daisy takes no challenge from the player (a friend of a
    // server before 1.3.12 who didn't keep the player).
    lists.friends[1].do_not_disturb = true;
    lists.mii_friends = {Mii(501, "Tommy", true, "matchmaking", true)};
    lists.mii_friends[0].player_id = 12;
    lists.recent = {Online(10, "Mario", "launcher"), Online(40, "Shy Guy", "game"), Online(30, "Peach", "game"),
                    Player(42, "Gone"), Online(12, "Toad", "game"), Online(41, "Koopa", "match"),
                    Player(1, "Anosch"), Online(43, "Boo", "launcher"), Online(44, "Kamek", "launcher"),
                    Online(45, "Dry Bones", "launcher")};
    // Only friends challenge each other: Boo is a stranger.
    lists.recent[7].do_not_disturb = true;
    lists.available_count = 4;
    auto context = Context();
    context.discord_friends = {Online(30, "Peach", "game")};
    context.discord_friends[0].do_not_disturb = true;
    auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    CHECK(model.available_count == 4);
    const auto* recent = Section(model, OnlinePanelSection::Id::Recent);
    CHECK(recent != nullptr);
    if (!recent) return;
    // Friends of any kind (Mario, the Discord friend Peach, Toad by his Mii)
    // show among the friends only, the player never; five at most, the
    // latest first, offline ones too.
    const char* order[] = {"Shy Guy", "Gone", "Koopa", "Boo", "Kamek"};
    CHECK(recent->rows.size() == std::size(order));
    for (std::size_t i = 0; i < std::size(order) && i < recent->rows.size(); ++i)
        if (recent->rows[i].name != order[i])
            std::fprintf(stderr, "recent %zu: %s, wanted %s\n", i, recent->rows[i].name.c_str(), order[i]), ++failures;
    const auto* shy = Row(recent, "Shy Guy");
    CHECK(shy && shy->can_challenge && shy->can_befriend && !shy->is_friend && shy->status == "In the game");
    const auto* gone = Row(recent, "Gone");
    CHECK(gone && gone->presence == Presence::Offline && !gone->can_challenge && gone->blocked == "Offline");
    CHECK(gone && gone->can_befriend);
    const auto* koopa = Row(recent, "Koopa");
    CHECK(koopa && !koopa->can_challenge && koopa->blocked == "In a match");
    const auto* boo = Row(recent, "Boo");
    CHECK(boo && boo->presence == Presence::Free && boo->status == "In the launcher" && boo->tone == Tone::Good);
    CHECK(boo && boo->stranger && !boo->can_challenge && boo->blocked == "Friends only" && boo->can_befriend);
    CHECK(shy && !shy->stranger);
    CHECK(FindRow(model, "p40") == shy);

    // Among the friends: one the server says takes no challenge is greyed;
    // a Discord friend's challenge goes through anyway.
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    const auto* daisy = Row(online, "Daisy");
    CHECK(daisy && !daisy->can_challenge && daisy->blocked == "Friends only");
    const auto* peach = Row(online, "Peach");
    CHECK(peach && peach->discord && peach->can_challenge && peach->status == "In the game");

    // While the lists load: no count; nobody played yet: it says so.
    auto loading = context;
    loading.loading = true;
    CHECK(!MakeOnlinePanelModel(lists, std::nullopt, loading).available_count);
    lists.recent.clear();
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    recent = Section(model, OnlinePanelSection::Id::Recent);
    CHECK(recent && recent->rows.empty() && !recent->empty.empty());
}

void TestChallengeBlockers()
{
    platform::PlayerLists lists;
    lists.friends = {Online(10, "Mario", "launcher")};
    auto context = Context();
    context.in_match = true;
    auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && !mario->can_challenge && mario->blocked == "You're in a match");
    CHECK(!model.note.empty());

    context.in_match = false;
    context.can_challenge = false;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && !mario->can_challenge && !mario->blocked.empty());
    CHECK(!model.note.empty());

    // An open set: no other challenge. A set that ended: challenges again.
    context.can_challenge = true;
    model = MakeOnlinePanelModel(lists, Set("challenged", "challenger", "invited"), context);
    mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && !mario->can_challenge && mario->blocked == "Finish your set first");
    CHECK(model.note.empty());
    model = MakeOnlinePanelModel(lists, Set("finished", "challenger", "finished"), context);
    mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && mario->can_challenge);
    // A stopped set (a player left before the games met) keeps nobody from
    // another one; one that goes does.
    model = MakeOnlinePanelModel(lists, Set("accepted", "challenger", "open"), context);
    mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && mario->can_challenge);
    model = MakeOnlinePanelModel(lists, Set("accepted", "challenger", "go"), context);
    mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && !mario->can_challenge && mario->blocked == "Finish your set first");
}

void TestVersions()
{
    // This game is the US one: a player of the European one is tagged and
    // can be challenged (the set plays by the European version); a US one
    // isn't tagged; one whose Recharged doesn't say isn't either.
    platform::PlayerLists lists;
    auto eu = Online(10, "Birnen", "game");
    eu.game = "R4QP";
    auto us = Online(11, "Kiki", "game");
    us.game = "R4QE";
    lists.friends = {eu, us, Online(12, "Lou", "launcher")};
    auto context = Context();
    context.game = "R4QE";
    const auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    const auto* birnen = Row(online, "Birnen");
    CHECK(birnen && birnen->version == "EU" && birnen->can_challenge && birnen->blocked.empty());
    const auto* kiki = Row(online, "Kiki");
    CHECK(kiki && kiki->version.empty() && kiki->can_challenge);
    const auto* lou = Row(online, "Lou");
    CHECK(lou && lou->version.empty() && lou->can_challenge);
}

void TestSet()
{
    using Stage = OnlinePanelSet::Stage;
    auto context = Context();
    // A challenge to the player.
    auto model = MakeOnlinePanelModel({}, Set("challenged", "challenged", "invited"), context);
    CHECK(model.set.stage == Stage::Challenged && model.set.match == 77);
    CHECK(OnlinePanelWaiting(model) == 1);
    CHECK(model.set.title == "Mario challenges you");
    CHECK(model.set.can_accept && model.set.can_decline && !model.set.can_cancel);
    CHECK(model.set.games == 0);
    CHECK(model.set.rules.rfind("Competitive: 3 minutes", 0) == 0);
    CHECK(model.set.opponent.name == "Mario" && model.set.opponent.presence == Presence::Free);
    CHECK(FindRow(model, "p10") == &model.set.opponent);
    context.in_match = true;
    model = MakeOnlinePanelModel({}, Set("challenged", "challenged", "invited"), context);
    CHECK(!model.set.can_accept && model.set.can_decline);
    CHECK(OnlinePanelWaiting(model) == 1); // to decline, or to accept after the match
    context.in_match = false;
    // A rematch that is the player's turn: their accept picks its stadium.
    CHECK(!model.set.you_pick);
    auto rematch = Set("challenged", "challenged", "invited");
    rematch.rematch_of = 76;
    rematch.first_pick = "you";
    rematch.rules.stadium = "the_palace";
    model = MakeOnlinePanelModel({}, rematch, context);
    CHECK(model.set.can_accept && model.set.you_pick && model.set.stadium == "the_palace");
    rematch.first_pick = "opponent";
    model = MakeOnlinePanelModel({}, rematch, context);
    CHECK(model.set.can_accept && !model.set.you_pick);

    // The player's challenge.
    model = MakeOnlinePanelModel({}, Set("challenged", "challenger", "invited"), context);
    CHECK(model.set.stage == Stage::Waiting && model.set.status == "Waiting for Mario to accept");
    CHECK(OnlinePanelWaiting(model) == 0);
    CHECK(model.set.can_cancel && model.set.cancel_label == "Withdraw" && !model.set.can_accept);

    // A set for anyone to watch (issue #282): the challenged player is asked,
    // the challenger waits for their word, a set both agreed to says so.
    CHECK(!model.viewable && model.set.watch.empty() && model.set.viewable_about.empty());
    context.viewable = true;
    auto viewable = Set("challenged", "challenged", "invited");
    model = MakeOnlinePanelModel({}, viewable, context);
    CHECK(model.viewable == true && model.set.watch.empty() && model.set.viewable_about.empty());
    viewable.viewable = true;
    model = MakeOnlinePanelModel({}, viewable, context);
    CHECK(model.set.watch == "Mario wants to let anyone watch this set." && !model.set.viewable_about.empty());
    viewable.side = "challenger";
    model = MakeOnlinePanelModel({}, viewable, context);
    CHECK(model.set.watch == "Anyone can watch it if Mario agrees." && model.set.viewable_about.empty());
    viewable = Set("accepted", "challenger", "open");
    CHECK(MakeOnlinePanelModel({}, viewable, context).set.watch.empty());
    viewable.viewable = true;
    CHECK(MakeOnlinePanelModel({}, viewable, context).set.watch == "Anyone can watch this set.");
    context.viewable.reset();

    // A partner's view of their party's set: its leaders answer (or its ready
    // check asks every computer, on its card), so no buttons here.
    auto partner = Set("challenged", "challenged", "invited");
    partner.team.you = "partner";
    model = MakeOnlinePanelModel({}, partner, context);
    CHECK(model.set.stage == Stage::Waiting && !model.set.can_accept && !model.set.can_decline);
    CHECK(!model.set.can_cancel && model.set.status == "Your party's leader answers");
    partner.side = "challenger";
    partner.ready_check.shown = true;
    model = MakeOnlinePanelModel({}, partner, context);
    CHECK(!model.set.can_cancel && model.set.status == "Answer the ready check");
    auto coop = Set("challenged", "challenged", "invited");
    coop.coop = true;
    model = MakeOnlinePanelModel({}, coop, context);
    CHECK(!model.set.can_accept && !model.set.can_decline && model.set.title == "Co-op with Mario");

    // Accepted: Ready to play!, then waiting for the opponent.
    auto set = Set("accepted", "challenger", "open");
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Ready && model.set.can_ready && model.set.status == "Ready when you are");
    CHECK(OnlinePanelWaiting(model) == 1);
    CHECK(model.set.can_cancel && model.set.cancel_label == "Cancel set");
    set.you_ready = true;
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(!model.set.can_ready && model.set.status == "Waiting for Mario to be ready");
    CHECK(OnlinePanelWaiting(model) == 0);
    set.opponent_online = false;
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.tone == Tone::Bad && model.set.status == "Mario has closed Recharged");

    // Playing: the game's count first, else the server's report.
    set = Set("accepted", "challenger", "playing");
    set.games = {{2, 1, "mario", "bowser", "the_palace"}};
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Playing && model.set.won == 1 && model.set.lost == 0 && model.set.games == 3);
    CHECK(model.set.status == "Game 2 · best of 3");
    CHECK(!model.set.can_cancel);
    context.score = OnlinePanelContext::Score{1, 1};
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.won == 1 && model.set.lost == 1 && model.set.status == "Game 3 · best of 3");
    context.score.reset();
    set.reported = true;
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.status == "Waiting for Mario's result");

    // A server before sets.
    set = Set("accepted", "challenger", "");
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Playing && model.set.games == 0 && model.set.can_cancel);

    // Ended: the result and the rematch while the opponent is online.
    set = Set("finished", "challenged", "finished");
    set.winner = "you";
    set.games = {{3, 1, "", "", ""}, {0, 2, "", "", ""}, {2, 1, "", "", ""}};
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Ended && model.set.title == "You won the set" && model.set.tone == Tone::Good);
    CHECK(model.set.won == 2 && model.set.lost == 1 && model.set.can_rematch);
    // The rematch is the other player's turn: the player picks its stadium
    // after a set that was the opponent's (none without turns).
    CHECK(!model.set.you_pick);
    set.first_pick = "you";
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.can_rematch && !model.set.you_pick);
    CHECK(!model.set.viewable_about.empty()); // the rematch asks to let anyone watch, or not
    set.first_pick = "opponent";
    set.rules.stadium = "crater_field";
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.can_rematch && model.set.you_pick && model.set.stadium == "crater_field");
    set.opponent_online = false;
    set.opponent.online = false;
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(!model.set.can_rematch && !model.set.you_pick);
    set.state = "disputed";
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Ended && model.set.title == "The results differ" && model.set.tone == Tone::Bad);

    // A tournament set's game: the game's result and the set's score, which
    // goes on from the trophy room; no rematch. Its last game: the set's.
    set = Set("finished", "challenger", "finished");
    set.winner = "opponent";
    set.tournament.id = 4;
    set.tournament.name = "Recharged Cup";
    set.tournament.games = 3;
    set.tournament.won = 0;
    set.tournament.lost = 1;
    set.tournament.state = "ready";
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Ended && model.set.title == "You lost game 1" && model.set.tone == Tone::Bad);
    CHECK(model.set.status == "Recharged Cup: 0 - 1 in the set. The next game starts from the trophy room.");
    CHECK(!model.set.can_rematch);
    set.winner = "draw";
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.title == "Game 2 was a draw: it is played again");
    set.winner = "you";
    set.tournament.won = 2;
    set.tournament.state = "finished";
    set.tournament.winner = "you";
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.title == "You won the set" && model.set.status == "Recharged Cup: the set ended 2 - 1.");
    CHECK(!model.set.trophy_room);
    set.tournament = {};

    // A tournament set's game to play: READY is the trophy room's, where the
    // card sends the player; it is not called off from here.
    set = Set("accepted", "challenged", "open");
    set.tournament.id = 4;
    set.tournament.name = "Recharged Cup";
    set.opponent_ready = true;
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Ready && !model.set.can_ready && model.set.trophy_room);
    CHECK(!model.set.can_cancel);
    CHECK(model.set.status == "Mario is READY in the trophy room (Recharged Cup).");
    set.opponent_ready = false;
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.status == "Recharged Cup: press READY in the trophy room.");
    set.you_ready = true;
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.status == "Waiting for Mario to be ready" && model.set.trophy_room);
    set.stage = "playing";
    model = MakeOnlinePanelModel({}, set, context);
    CHECK(model.set.stage == Stage::Playing && !model.set.trophy_room && !model.set.can_cancel);
    set.tournament = {};

    // Ended without a result: nothing.
    for (const char* state : {"declined", "cancelled", "expired"})
    {
        set.state = state;
        model = MakeOnlinePanelModel({}, set, context);
        CHECK(model.set.stage == Stage::None);
    }
}
// Online play waiting for an update (enforced updates): nothing that goes
// online is offered, each says why, and the way out of a set stays.
void TestUpdateLock()
{
    using Lock = UpdateLock;
    platform::PlayerLists lists;
    lists.friends = {Online(10, "Mario", "launcher")};
    auto context = Context();
    platform::RuleSet competitive;
    competitive.id = 2;
    competitive.name = "Competitive";
    context.rule_sets = {competitive};
    context.searches = true;
    auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    CHECK(model.can_search && model.note.empty());
    const auto* mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && mario->can_challenge);

    SetRecompLauncher(false); // the checks below start as without RecompLauncher
    for (const Lock lock : {Lock::Checking, Lock::Outdated, Lock::Unchecked})
    {
        context.update_lock = lock;
        model = MakeOnlinePanelModel(lists, std::nullopt, context);
        CHECK(model.update_lock == lock); // the ONLINE hub's note and its WII ONLINE
        CHECK(!model.can_search && model.note == UpdateLockNote(lock) && !model.note.empty());
        mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
        CHECK(mario && !mario->can_challenge && mario->blocked == UpdateLockReason(lock));

        // A challenge to the player: declined, never accepted.
        model = MakeOnlinePanelModel({}, Set("challenged", "challenged", "invited"), context);
        CHECK(!model.set.can_accept && model.set.can_decline && model.set.status == UpdateLockReason(lock));
        // The player's own: withdrawn.
        model = MakeOnlinePanelModel({}, Set("challenged", "challenger", "invited"), context);
        CHECK(model.set.can_cancel);
        // Accepted: no Ready to play!, the set can be cancelled.
        model = MakeOnlinePanelModel({}, Set("accepted", "challenger", "open"), context);
        CHECK(!model.set.can_ready && model.set.can_cancel && model.set.status == UpdateLockReason(lock));
        // Ended: no rematch.
        auto ended = Set("finished", "challenged", "finished");
        ended.winner = "you";
        model = MakeOnlinePanelModel({}, ended, context);
        CHECK(model.set.stage == OnlinePanelSet::Stage::Ended && !model.set.can_rematch);
    }
    CHECK(UpdateLockReason(Lock::Outdated) == "Update Recharged first");
    CHECK(UpdateLockReason(Lock::Unchecked) == "Check for updates first");
    CHECK(UpdateLockNote(Lock::Outdated) ==
        "A newer version of Recharged is out: online play is off until you update. Close the game and start the "
        "launcher, which installs it.");
    CHECK(UpdateLockNote(Lock::Unchecked) ==
        "Recharged could not check for updates, so online play is off for now. Close the game and start the launcher "
        "to check again.");
    SetRecompLauncher(true);
    CHECK(UpdateLockReason(Lock::Outdated) == "Update in RecompLauncher first");
    CHECK(UpdateLockReason(Lock::Unchecked) == "Restart from RecompLauncher first");
    CHECK(UpdateLockNote(Lock::Outdated) ==
        "A newer version of Recharged is out. Online play is off until you update: close the game and update it in "
        "RecompLauncher.");
    CHECK(UpdateLockNote(Lock::Unchecked) ==
        "Recharged could not check for updates, so online play is off for now. Close the game and start it again from "
        "RecompLauncher to check again.");
    SetRecompLauncher(false);
    // Without a player profile the hub still says why and keeps WII ONLINE closed.
    auto signed_out = Context();
    signed_out.signed_out = true;
    signed_out.update_lock = Lock::Unchecked;
    CHECK(MakeOnlinePanelModel({}, std::nullopt, signed_out).update_lock == Lock::Unchecked);
    CHECK(UpdateLockReason(Lock::None).empty() && UpdateLockNote(Lock::None).empty());
    // A match first: its own reason.
    context.update_lock = Lock::Outdated;
    context.in_match = true;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && mario->blocked == "You're in a match");
}

// What a challenge starts from: the server's rule sets, then the player's
// own presets (only where the server has rule sets), the one chosen last (by
// name; else the first) for its setup.
void TestChallengeRules()
{
    auto context = Context();
    OnlinePanelPreset mine{"Palace tilt", {}, 0};
    mine.rules.stadium = "the_palace";
    context.my_presets = {mine};
    // Without rule sets: nothing to start from.
    auto model = MakeOnlinePanelModel({}, std::nullopt, context);
    CHECK(model.presets.empty() && model.chosen_preset == 0);

    platform::RuleSet competitive;
    competitive.id = 2;
    competitive.name = "Competitive";
    competitive.rules.skill = "rookie";
    competitive.rules.limit = "time";
    competitive.rules.time = 180;
    competitive.rules.games = 3;
    competitive.rules.stadium = "random";
    competitive.rules.tweaks = {"no_mega_strikes"};
    platform::RuleSet classic = competitive;
    classic.id = 5;
    classic.name = "Classic";
    classic.rules.time = 300;
    classic.rules.games = 1;
    classic.rules.tweaks.clear();
    context.rule_sets = {competitive, classic};
    context.chosen_rules = "Classic";
    model = MakeOnlinePanelModel({}, std::nullopt, context);
    CHECK(model.presets.size() == 3 && model.presets[0].name == "Competitive" && model.presets[0].rule_set == 2
          && model.presets[1].name == "Classic" && model.presets[1].rules == classic.rules
          && model.presets[2].name == "Palace tilt" && model.presets[2].rule_set == 0);
    CHECK(model.chosen_preset == 1);
    // The built-in presets first: by the server's rule set of the same name
    // when its rules are the same (Competitive, id 2), else as they are
    // (Retail ranked, none here); the server's Competitive doesn't show twice.
    {
        auto with = context;
        with.built_in_presets = {{"Retail ranked", classic.rules, 0}, {"Competitive", competitive.rules, 0}};
        const auto built = MakeOnlinePanelModel({}, std::nullopt, with);
        CHECK(built.presets.size() == 4 && built.presets[0].name == "Retail ranked" && built.presets[0].rule_set == 0
              && built.presets[1].name == "Competitive" && built.presets[1].rule_set == 2
              && built.presets[2].name == "Classic" && built.presets[3].name == "Palace tilt");
        auto other = competitive.rules;
        other.games = 7;
        with.built_in_presets = {{"Competitive", other, 0}};
        const auto changed = MakeOnlinePanelModel({}, std::nullopt, with);
        CHECK(changed.presets[0].name == "Competitive" && changed.presets[0].rule_set == 0
              && changed.presets[0].rules.games == 7 && changed.presets.size() == 3);
    }
    context.chosen_rules = "Palace tilt";
    CHECK(MakeOnlinePanelModel({}, std::nullopt, context).chosen_preset == 2);
    // None chosen, or one there isn't: the first.
    for (const char* name : {"", "Gone", "classic"})
    {
        context.chosen_rules = name;
        CHECK(MakeOnlinePanelModel({}, std::nullopt, context).chosen_preset == 0);
    }
}

// A search for a random opponent: possible with a server that knows them and
// rules to play by, not in a match or with a set to play; while it runs, how
// long and how many were asked.
void TestSearch()
{
    auto context = Context();
    platform::RuleSet competitive;
    competitive.id = 2;
    competitive.name = "Competitive";
    context.rule_sets = {competitive};
    CHECK(!MakeOnlinePanelModel({}, std::nullopt, context).can_search);
    context.searches = true;
    auto model = MakeOnlinePanelModel({}, std::nullopt, context);
    CHECK(model.can_search && !model.search.active);
    context.in_match = true;
    CHECK(!MakeOnlinePanelModel({}, std::nullopt, context).can_search);
    context.in_match = false;
    platform::ProfileMatch set;
    set.id = 4;
    set.state = "accepted";
    CHECK(!MakeOnlinePanelModel({}, set, context).can_search);
    platform::ProfileSearch search;
    search.rule_set = "Palace";
    search.asked = 2;
    context.search = search;
    context.search_seconds = 75;
    model = MakeOnlinePanelModel({}, std::nullopt, context);
    CHECK(model.search.active && model.search.rules == "Palace" && model.search.seconds == 75
          && model.search.asked == 2 && !model.can_search);
}
} // namespace

// What a match is: its kind as the server says it; an older game or server
// says none.
void TestMatchKinds()
{
    platform::PlayerLists lists;
    const std::pair<const char*, const char*> kinds[] = {
        {"ranked", "Ranked \xC2\xB7 playing"},
        {"friends", "Friend match \xC2\xB7 playing"},
        {"tournament", "Online tournament \xC2\xB7 playing"},
        {"cpu", "Vs CPU \xC2\xB7 playing"},
        {"local", "Local match \xC2\xB7 playing"},
        {"cup", "Striker Cup \xC2\xB7 playing"},
        {"challenge", "Striker Challenge \xC2\xB7 playing"},
        {"training", "Strikers 101 \xC2\xB7 in a lesson"},
        {"", "Playing a match"},
        {"golf", "Playing a match"},
    };
    std::int64_t id = 10;
    for (const auto& [kind, text] : kinds)
    {
        auto player = Online(id, (std::string("P") + std::to_string(id)).c_str(), "match");
        player.match_kind = kind;
        lists.friends.push_back(player);
        ++id;
    }
    // Miis: whom DWC's matchmaking was with.
    const std::tuple<const char*, const char*, const char*> miis[] = {
        {"match", "ranked", "Ranked \xC2\xB7 playing"},
        {"match", "friends", "Friend match \xC2\xB7 playing"},
        {"match", "", "Playing a match"},
        {"matchmaking", "ranked", "Ranked \xC2\xB7 looking for a match"},
        {"matchmaking", "friends", "Friend match \xC2\xB7 in a room"},
        {"matchmaking", "", "Online \xC2\xB7 looking for a match"},
        {"menu", "", "Online \xC2\xB7 in the menus"},
    };
    std::int32_t profile = 600;
    for (const auto& [status, kind, text] : miis)
    {
        auto mii = Mii(profile, (std::string("M") + std::to_string(profile)).c_str(), true, status, true);
        mii.match_kind = kind;
        lists.mii_friends.push_back(mii);
        ++profile;
    }
    const auto model = MakeOnlinePanelModel(lists, std::nullopt, Context());
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    CHECK(online != nullptr);
    if (!online) return;
    id = 10;
    for (const auto& [kind, text] : kinds)
    {
        const auto* row = Row(online, (std::string("P") + std::to_string(id++)).c_str());
        CHECK(row && row->status == text && row->presence == Presence::Busy && row->blocked == "In a match");
        const bool ranked = std::string_view(kind) == "ranked";
        const bool friendly = std::string_view(kind) == "friends" || std::string_view(kind) == "tournament";
        const bool known = row && row->status != "Playing a match";
        CHECK(row && row->state == (ranked ? "In a Ranked Match" : friendly ? "In a Private Match"
                                        : known                             ? "Playing Offline"
                                                                            : "Playing a match"));
        CHECK(row && row->tone == (ranked ? Tone::Ranked : friendly ? Tone::Private : known ? Tone::Solo : Tone::Busy));
    }
    profile = 600;
    for (const auto& [status, kind, text] : miis)
    {
        const auto* row = Row(online, (std::string("M") + std::to_string(profile++)).c_str());
        CHECK(row && row->status == text);
    }

    // What the game sends, from its snapshot.
    const auto kind_of = [](int mode, int online, int ranked, int lesson, int sides) {
        ChargedPresenceSnapshot s{};
        s.in_match = 1;
        s.mode = mode;
        s.online = online;
        s.ranked = ranked;
        s.strikers101 = lesson;
        s.human_sides = sides;
        const char* kind = platform::MatchKindOf(s);
        return std::string(kind ? kind : "-");
    };
    CHECK(kind_of(2, 0, 0, 0, 0) == "-"); // the title screen's demo
    CHECK(kind_of(0, 1, 1, 0, 1) == "ranked");
    CHECK(kind_of(0, 1, 0, 0, 2) == "friends");
    CHECK(kind_of(1, 1, 0, 0, 1) == "tournament");
    CHECK(kind_of(0, 0, 0, 1, 1) == "training");
    CHECK(kind_of(3, 0, 0, 0, 1) == "cup");
    CHECK(kind_of(4, 0, 0, 0, 1) == "challenge");
    CHECK(kind_of(0, 0, 0, 0, 1) == "cpu");
    CHECK(kind_of(0, 0, 0, 0, 0) == "cpu"); // CPU vs CPU
    CHECK(kind_of(0, 0, 0, 0, 3) == "local");
    ChargedPresenceSnapshot training{}; // Strikers 101's FREE PLAY, a Domination match
    training.in_match = 1;
    training.mode = 0;
    training.training = 1;
    training.human_sides = 1;
    CHECK(platform::MatchKindOf(training) == std::string("training"));
    ChargedPresenceSnapshot menus{};
    menus.mode = 0;
    CHECK(platform::MatchKindOf(menus) == nullptr);

    // A cup or Striker Challenges run holds the RANKED queue's TAKE IT back.
    const auto under_way = [](int in_match, int mode, int lesson, std::initializer_list<int> scenes) {
        ChargedPresenceSnapshot s{};
        s.in_match = in_match;
        s.mode = mode;
        s.strikers101 = lesson;
        s.human_sides = 1;
        for (int scene : scenes) s.scenes[s.scene_count++] = scene;
        return platform::CupOrChallengeUnderWay(s);
    };
    CHECK(under_way(1, 3, 0, {}));            // a cup match
    CHECK(under_way(1, 4, 0, {}));            // a Striker Challenge
    CHECK(!under_way(1, 4, 1, {}));           // a Strikers 101 lesson
    CHECK(!under_way(1, 0, 0, {}));           // against the CPU
    CHECK(under_way(0, 3, 0, {32}));          // the cup's schedule
    CHECK(under_way(0, 3, 0, {10, 31}));      // a popup over the cup's hub
    CHECK(under_way(0, 4, 0, {75}));          // the Striker Challenges list
    CHECK(!under_way(0, 4, 0, {76}));         // the Strikers 101 list
    CHECK(!under_way(0, 3, 0, {1}));          // back in the main menu
    CHECK(!under_way(0, 3, 0, {13}));         // Options, after a cup
}

// What a player's row says from their game's screens, their search and their
// set at each of its steps; and the screens the game sends, from its snapshot.
void TestScreensAndSets()
{
    const std::string dot = " \xC2\xB7 ";
    platform::PlayerLists lists;
    const std::pair<const char*, std::string> screens[] = {
        {"starting", "Starting the game"},
        {"menus", "In the menus"},
        {"domination", "Domination" + dot + "choosing teams"},
        {"cup", "Striker Cup" + dot + "Cup Central"},
        {"cup_team", "Striker Cup" + dot + "choosing a team"},
        {"challenges", "Striker Challenges" + dot + "choosing one"},
        {"lessons", "Strikers 101" + dot + "choosing a lesson"},
        {"results", "Looking at the results"},
        {"online", "Online" + dot + "in the menus"},
        {"ranked", "Ranked" + dot + "looking for a match"},
        {"room", "Friend match" + dot + "in a room"},
        {"golf", "In the game"}, // a screen this build doesn't know
    };
    std::int64_t id = 100;
    for (const auto& [screen, text] : screens)
    {
        auto player = Online(id, ("S" + std::to_string(id)).c_str(), "game");
        player.screen = screen;
        lists.friends.push_back(player);
        ++id;
    }
    // The online draft: a match is about to start, no challenge now.
    auto draft = Online(200, "Drafting", "game");
    draft.screen = "draft";
    lists.friends.push_back(draft);
    auto searching = Online(201, "Searching", "game");
    searching.screen = "menus";
    searching.searching = true;
    lists.friends.push_back(searching);

    // Sets, each from its player's side, against Mario.
    struct Case
    {
        const char* stage;
        bool challenger;
        const char* activity;
        const char* screen;
        int games, game;
        bool busy;
        std::string text;
    };
    const Case sets[] = {
        {"invited", true, "game", "menus", 3, 0, true, "Set" + dot + "waiting for Mario's answer"},
        {"invited", false, "launcher", "", 3, 0, true, "Set" + dot + "challenged by Mario"},
        {"open", false, "game", "online", 3, 0, false, "Set vs Mario" + dot + "getting ready"},
        {"go", false, "launcher", "", 3, 0, true, "Set vs Mario" + dot + "connecting"},
        {"playing", false, "game", "ranked", 3, 0, true, "Set vs Mario" + dot + "connecting"},
        {"playing", false, "game", "draft", 3, 0, true, "Set vs Mario" + dot + "choosing teams"},
        {"playing", false, "match", "", 3, 2, true, "Set vs Mario" + dot + "game 2 of 3"},
        {"playing", false, "match", "", 1, 1, true, "Set vs Mario" + dot + "playing"},
        {"playing", false, "match", "", 3, 0, true, "Set vs Mario" + dot + "playing"}, // an older game
        {"playing", false, "game", "online", 3, 1, true, "Set vs Mario" + dot + "between games"},
    };
    id = 300;
    for (const auto& set : sets)
    {
        auto player = Online(id, ("T" + std::to_string(id)).c_str(), set.activity, set.busy);
        player.screen = set.screen;
        player.set = platform::ListedSet{set.stage, set.challenger, "Mario", set.games, set.game};
        lists.friends.push_back(player);
        ++id;
    }

    const auto model = MakeOnlinePanelModel(lists, std::nullopt, Context());
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    CHECK(online != nullptr);
    if (!online) return;
    id = 100;
    for (const auto& [screen, text] : screens)
    {
        const auto* row = Row(online, "S" + std::to_string(id++));
        CHECK(row && row->status == text && row->presence == Presence::Free && row->can_challenge);
        if (row && row->status != text) std::fprintf(stderr, "  %s: %s\n", screen, row->status.c_str());
    }
    // The lists say it in one of a few words, each in its colour.
    const auto state_of = [&](const std::string& name) {
        const auto* row = Row(online, name);
        return row ? std::make_pair(row->state, row->tone) : std::make_pair(std::string("-"), Tone::Neutral);
    };
    CHECK(state_of("S101") == std::make_pair(std::string("Main Menu"), Tone::Good));
    CHECK(state_of("S102") == std::make_pair(std::string("Playing Offline"), Tone::Solo));
    CHECK(state_of("S109") == std::make_pair(std::string("Main Menu"), Tone::Good)); // looking for a RANKED match
    CHECK(state_of("S111") == std::make_pair(std::string("In the game"), Tone::Good));
    CHECK(state_of("T300") == std::make_pair(std::string("Main Menu"), Tone::Good)); // asked for a set
    CHECK(state_of("T301") == std::make_pair(std::string("In the launcher"), Tone::Good));
    CHECK(state_of("T306") == std::make_pair(std::string("In a Private Match"), Tone::Private));
    const auto* drafting = Row(online, "Drafting");
    CHECK(drafting && drafting->status == "Online match" + dot + "choosing teams");
    CHECK(drafting && drafting->presence == Presence::Busy && drafting->blocked == "In an online match");
    const auto* searcher = Row(online, "Searching");
    CHECK(searcher && searcher->status == "Looking for an opponent" && searcher->can_challenge);
    id = 300;
    for (const auto& set : sets)
    {
        const auto* row = Row(online, "T" + std::to_string(id++));
        CHECK(row && row->status == set.text);
        if (row && row->status != set.text) std::fprintf(stderr, "  %s\n", row->status.c_str());
        // A set that stopped before its games met keeps nobody from a challenge.
        CHECK(row && (row->presence == Presence::Busy) == set.busy && row->can_challenge == !set.busy);
        CHECK(row && row->blocked == (set.busy ? "In a set" : ""));
    }

    // The screens the game sends, from its snapshot's scene stack, top first.
    const auto screen_of = [](std::initializer_list<int> scenes, int online = 0, int in_match = 0, int mode = 0) {
        ChargedPresenceSnapshot s{};
        for (const int scene : scenes) s.scenes[s.scene_count++] = scene;
        s.online = online;
        s.in_match = in_match;
        s.mode = mode;
        const char* screen = platform::ScreenOf(s);
        return std::string(screen ? screen : "-");
    };
    CHECK(screen_of({0}) == "starting");  // the title screen
    CHECK(screen_of({22}) == "starting"); // the intro movie
    CHECK(screen_of({1}) == "menus");
    CHECK(screen_of({10, 1}) == "menus"); // a popup on the main menu
    CHECK(screen_of({3}) == "domination"); // Domination's sidekicks
    CHECK(screen_of({27}) == "domination"); // its match options
    CHECK(screen_of({27}, 1) == "room");    // a friend match's, online
    CHECK(screen_of({7}) == "cup_team");
    CHECK(screen_of({32}) == "cup");
    CHECK(screen_of({33}) == "results");
    CHECK(screen_of({75}) == "challenges");
    CHECK(screen_of({86}) == "lessons");
    CHECK(screen_of({40}) == "online");
    CHECK(screen_of({54}) == "online"); // choosing a Mii
    CHECK(screen_of({41}) == "ranked");
    CHECK(screen_of({49}) == "draft");
    CHECK(screen_of({50}) == "draft");
    CHECK(screen_of({53}) == "room");
    CHECK(screen_of({0}, 0, 1, 2) == "starting"); // the title screen's demo match
    CHECK(screen_of({}, 1, 1, 0) == "-");         // in a match: its kind says it
    CHECK(screen_of({}) == "menus");              // nothing known
}

void TestRanks()
{
    // The site's rank names find their icons: Unranked, Bronze I to Master
    // III by tier and step, Strikers Titan, then the season rewards.
    CHECK(RankCell("Unranked") == 0 && RankCell("Unranked", "Unranked") == 0);
    CHECK(RankCell("Bronze I", "Bronze") == 1);
    CHECK(RankCell("Silver II", "Silver") == 5);
    CHECK(RankCell("Silver II") == 5);
    CHECK(RankCell("Master III", "Master") == 18);
    CHECK(RankCell("Strikers Titan", "Strikers Titan") == 19 && RankCell("Strikers Titan") == 19);
    for (const char* none : {"", "Silver", "Silver IV", "Wood II"}) CHECK(RankCell(none) == -1);
    // The season's logo by its word in the name, whatever the year.
    CHECK(SeasonLogoFile("Chill Season 2026") == "chill.png" && SeasonLogoFile("Chill Season 2027") == "chill.png");
    CHECK(SeasonLogoFile("Dusk Season 2026") == "dusk.png" && SeasonLogoFile("BURST") == "burst.png");
    CHECK(SeasonLogoFile("Rise Season 2027") == "rise.png");
    for (const char* none : {"", "Season 5", "Sunrise Season", "Chilly", "../../x"}) CHECK(SeasonLogoFile(none).empty());
    // A Ranked Rush's logo by the words of its name, whatever is between.
    CHECK(RushLogoFile("Hot Saturday") == "hot_saturday.png" && RushLogoFile("HOT SATURDAY #3") == "hot_saturday.png");
    CHECK(RushLogoFile("Hot Saturday Test") == "hot_saturday.png" && RushLogoFile("Hot-Saturday") == "hot_saturday.png");
    for (const char* none : {"", "asdf", "Saturday Hot", "Hot Sunday"}) CHECK(RushLogoFile(none).empty());
    CHECK(SeasonRewardCell(1) == 20 && SeasonRewardCell(7) == 26);
    CHECK(SeasonRewardCell(0) == 0); // during the placement matches: Unranked's
    CHECK(SeasonRewardCell(-1) == -1 && SeasonRewardCell(8) == -1);
    // Cells run 8 to a row in an atlas of 4 rows: the icon's 128 pixels, with
    // the same room on every side for its glow.
    CHECK(kRankCell == 168 && kRankCellSide == 168.0f / 128.0f);
    const RankUv first = RankCellUv(0), ninth = RankCellUv(9);
    CHECK(first.u0 == 0.0f && first.v0 == 0.0f && first.u1 == 0.125f && first.v1 == 0.25f);
    CHECK(ninth.u0 == 0.125f && ninth.v0 == first.v1);
    // The card's texts: the placement matches played while unranked.
    platform::MarioStrikersStanding standing;
    standing.rank = "Unranked";
    standing.placement_played = 1;
    standing.placement_required = 5;
    standing.season_reward = platform::MarioStrikersSeasonReward{0, "Unranked", 0, 5};
    CHECK(SeasonRewardCount(standing) == "1/5 MATCHES PLAYED");
    standing.season_reward.reset(); // no level yet
    CHECK(SeasonRewardCount(standing) == "1/5 MATCHES PLAYED");
    standing.rank = "Diamond I";
    standing.placement_required = 0;
    standing.season_reward = platform::MarioStrikersSeasonReward{5, "Diamond", 3, 5};
    CHECK(SeasonRewardCount(standing) == "3/5 WINS");
    // A cell's tier: its colour, and where its picture is in the cell.
    CHECK(RankTierColour(RankCell("Diamond I")) == 0x82D8FF && RankTierColour(SeasonRewardCell(5)) == 0x82D8FF);
    CHECK(RankTierColour(RankCell("Strikers Titan")) == 0xFF0000 && RankTierColour(-1) == RankTierColour(0));
    for (int cell = 0; cell < kRankCells + kSeasonRewardCells; ++cell)
    {
        const RankInk ink = RankCellInk(cell);
        CHECK(ink.left >= float(kRankRoom) && ink.right <= float(kRankCell - kRankRoom) && ink.Height() > 80.0f);
    }
}

void TestXp()
{
    using platform::MarioStrikersMatchXp;
    using platform::MarioStrikersXp;
    const MarioStrikersXp xp{14, 150, 350, false, 0}, top{999, 0, std::nullopt, false, 0};
    CHECK(XpCount(xp) == "150/350 XP" && XpCount(top) == "MAX");
    CHECK(XpFill(xp) > 0.428f && XpFill(xp) < 0.429f && XpFill(top) == 1.0f);
    CHECK(XpFill({3, 400, 350, false, 0}) == 1.0f && XpFill({3, -5, 350, false, 0}) == 0.0f);
    // What the day's next matches give more.
    CHECK(XpHint(xp).empty());
    CHECK(XpHint({1, 0, 350, true, 3}) == "Your next RANKED match gives the daily bonus and double XP.");
    CHECK(XpHint({1, 0, 350, true, 0}) == "Your next RANKED match gives the daily bonus.");
    CHECK(XpHint({1, 0, 350, false, 2}) == "Your next 2 RANKED matches give double XP.");
    CHECK(XpHint({1, 0, 350, false, 1}) == "Your next RANKED match gives double XP.");
    // A match's parts, those that gave something.
    MarioStrikersMatchXp match;
    match.status = "awarded";
    match.match = 30;
    match.goals = 100;
    match.win = 50;
    match.boost = 180;
    match.daily_bonus = 100;
    CHECK(XpOfMatch(match) == "Match 30  \xC2\xB7  Goals 100  \xC2\xB7  Win 50  \xC2\xB7  Double XP 180  \xC2\xB7  Daily bonus 100");
    match.goals = match.win = match.boost = match.daily_bonus = 0;
    CHECK(XpOfMatch(match) == "Match 30");
    match.reduction = -23;
    match.reduced_by = {"same_opponent", "quick_match"};
    CHECK(XpOfMatch(match) == "Match 30  \xC2\xB7  Same opponent again, Short match -23");
    match.reduced_by = {"a_later_rule"};
    CHECK(XpOfMatch(match) == "Match 30  \xC2\xB7  -23");
    match = {};
    match.status = "pending";
    CHECK(XpOfMatch(match) == "The XP of your last match is on its way...");
    match.status = "none";
    match.reason = "forfeit";
    CHECK(XpOfMatch(match) == "No XP: you forfeited the match.");
    match.reason = "too_short";
    CHECK(XpOfMatch(match) == "No XP: the match was too short.");
    match.reason = "not_counted";
    CHECK(XpOfMatch(match).empty());
    // The bar on its way: within a level, over some, to the highest.
    CHECK((XpBetween({14, 100, 350, true, 3}, xp, 0.0f) == MarioStrikersXp{14, 100, 350, false, 0}));
    CHECK((XpBetween({14, 100, 350, true, 3}, xp, 0.5f) == MarioStrikersXp{14, 125, 350, false, 0}));
    CHECK(XpBetween({14, 100, 350, true, 3}, xp, 1.0f) == xp && XpBetween(xp, xp, 0.3f) == xp);
    const MarioStrikersXp level24{24, 175, 350, false, 0}, level26{26, 500, 1000, false, 0};
    CHECK((XpBetween(level24, level26, 0.0f) == MarioStrikersXp{24, 175, 350, false, 0}));
    CHECK((XpBetween(level24, level26, 0.5f) == MarioStrikersXp{25, 175, 350, false, 0}));
    CHECK((XpBetween(level24, level26, 0.875f) == MarioStrikersXp{26, 250, 1000, false, 0}));
    CHECK((XpBetween({998, 0, 3250, false, 0}, top, 0.25f) == MarioStrikersXp{998, 1625, 3250, false, 0}));
    CHECK(XpBetween({998, 0, 3250, false, 0}, top, 0.75f).level == 999);
    // Never backwards.
    CHECK(XpBetween(level26, level24, 0.2f) == level24);
}

void TestFlags()
{
    // Every ISO country's flag and the home nations', in the atlas's order: by their codes.
    const auto& countries = FlagCountries();
    CHECK(countries.size() > 240);
    bool sorted = true;
    for (std::size_t n = 1; n < countries.size(); ++n)
        sorted = sorted && std::string(countries[n - 1].code) < countries[n].code;
    CHECK(sorted);
    CHECK(FlagCell("AD") == 0);
    CHECK(FlagCell("CH") > 0 && FlagName("CH") == "Switzerland");
    CHECK(FlagName("AT") == "Austria");
    for (const char* none : {"", "C", "ch", "CHE", "ZZ", "EU", "ZZ-ENG", "-ENG"}) CHECK(FlagCell(none) == -1);
    CHECK(FlagName("GB") == "United Kingdom" && FlagName("GB-ENG") == "England" && FlagName("GB-SCT") == "Scotland"
          && FlagName("GB-WLS") == "Wales" && FlagName("GB-NIR") == "Northern Ireland");
    CHECK(FlagCell("GB-ENG") != FlagCell("GB") && FlagCell("GB-XYZ") == FlagCell("GB"));
    CHECK(FlagLetters("CH") == "CH" && FlagLetters("GB-ENG") == "ENG" && FlagLetters("").empty());
    // Cells run 16 to a row, 32x24 pixels, in an atlas 512 wide.
    const FlagUv first = FlagCellUv(0), seventeenth = FlagCellUv(17);
    CHECK(first.u0 == 0.0f && first.v0 == 0.0f && first.u1 == 32.0f / 512.0f);
    CHECK(seventeenth.u0 == 32.0f / 512.0f && seventeenth.v0 == first.v1);

    // A player's country reaches their row and the own card.
    platform::PlayerLists lists;
    auto birnen = Online(10, "Birnen", "game");
    birnen.country = "AT";
    lists.friends = {birnen, Online(11, "Kiki", "game")};
    auto context = Context();
    context.me.country = "CH";
    const auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    CHECK(Row(online, "Birnen") && Row(online, "Birnen")->country == "AT");
    CHECK(Row(online, "Kiki") && Row(online, "Kiki")->country.empty());
    CHECK(model.me.country == "CH");
}

// FIND A PLAYER's players: in the server's order, online or not, the player
// never, each challenged and befriended as the lists have them; what the
// section says before anything is looked for, while it looks, when nobody is
// found and when the server can't find players.
void TestFound()
{
    platform::PlayerLists lists;
    lists.friends = {Online(10, "Mario", "launcher")};
    lists.friends[0].is_friend = true;
    auto context = Context();
    context.discord_friends = {Online(30, "Peach", "game")};
    auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* found = Section(model, OnlinePanelSection::Id::Found);
    CHECK(found && found->rows.empty() && found->empty.empty());

    context.find_name = "ar";
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    found = Section(model, OnlinePanelSection::Id::Found);
    CHECK(found && found->rows.empty() && found->empty == "Searching\xE2\x80\xA6");

    context.found_answered = true;
    context.found = {Online(10, "Mario", "launcher"), Player(42, "Wario"), Online(30, "Peach", "game"),
                     Online(43, "Mario Bros", "game"), Player(1, "Anosch")};
    context.found[0].is_friend = true;
    context.found[3].do_not_disturb = true;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    found = Section(model, OnlinePanelSection::Id::Found);
    CHECK(found != nullptr);
    if (!found) return;
    const char* order[] = {"Mario", "Wario", "Peach", "Mario Bros"};
    CHECK(found->rows.size() == std::size(order));
    for (std::size_t i = 0; i < std::size(order) && i < found->rows.size(); ++i)
        if (found->rows[i].name != order[i])
            std::fprintf(stderr, "found %zu: %s, wanted %s\n", i, found->rows[i].name.c_str(), order[i]), ++failures;
    const auto* mario = Row(found, "Mario");
    CHECK(mario && mario->is_friend && mario->can_befriend && mario->can_challenge);
    const auto* wario = Row(found, "Wario");
    CHECK(wario && wario->presence == Presence::Offline && wario->status == "Offline" && !wario->can_challenge
          && wario->blocked == "Offline" && wario->can_befriend && !wario->is_friend);
    const auto* peach = Row(found, "Peach");
    CHECK(peach && peach->discord && !peach->can_befriend && peach->can_challenge);
    const auto* bros = Row(found, "Mario Bros");
    CHECK(bros && bros->stranger && !bros->can_challenge && bros->blocked == "Friends only" && bros->can_befriend);
    CHECK(FindRow(model, "p42") == wario);

    context.found.clear();
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    found = Section(model, OnlinePanelSection::Id::Found);
    CHECK(found && found->rows.empty() && found->empty == "Nobody found for \"ar\".");

    context.found = {Player(42, "Wario")};
    context.found_missing = true;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    found = Section(model, OnlinePanelSection::Id::Found);
    CHECK(found && found->rows.empty() && found->empty == "This server can't find players yet.");
}

// A player's mariostrikers.gg standing: their rank (with ELO), and their
// title in its look, on their screen and the own card; nothing without one.
void TestMarioStrikers()
{
    platform::PlayerLists lists;
    auto birnen = Online(10, "Birnen", "game");
    birnen.mariostrikers.rank = "Silver II";
    birnen.mariostrikers.elo = 812;
    birnen.mariostrikers.title = "TOURNAMENT WINNER";
    birnen.mariostrikers.title_style = "tournament-x5";
    auto kiki = Online(11, "Kiki", "game");
    kiki.mariostrikers.rank = "Unranked";
    kiki.mariostrikers.placement_played = 1;
    kiki.mariostrikers.placement_required = 5;
    lists.friends = {birnen, kiki, Online(12, "Sam", "game")};
    auto context = Context();
    context.me.mariostrikers.title = "WFC 200-0 SEASON WORLD RECORD";
    context.me.mariostrikers.title_style = "special";
    const auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    const OnlinePanelStanding ranked{"Silver II · 812 ELO on mariostrikers.gg", "TOURNAMENT WINNER", {0x77C300, {}},
                                       birnen.mariostrikers};
    CHECK(Row(online, "Birnen") && Row(online, "Birnen")->standing == ranked);
    const OnlinePanelStanding unranked{"Unranked (1/5) on mariostrikers.gg", "", {}, kiki.mariostrikers};
    CHECK(Row(online, "Kiki") && Row(online, "Kiki")->standing == unranked);
    CHECK(Row(online, "Sam") && Row(online, "Sam")->standing == OnlinePanelStanding{});
    const OnlinePanelStanding titled{"", "WFC 200-0 SEASON WORLD RECORD", {0xAEF7FF, 0x45A8FF},
                                      context.me.mariostrikers};
    CHECK(model.me.standing == titled);
    // A title of shame is brown, without a glow.
    CHECK((platform::TitleLookOf("shame") == platform::MarioStrikersTitleLook{0x8B5E34, {}}));
    // An unknown look is the plain one.
    CHECK(platform::TitleLookOf("free") == platform::MarioStrikersTitleLook{});
    CHECK((platform::TitleLookOf("brand-new") == platform::MarioStrikersTitleLook{0xB6B6B6, {}}));
}

// Friend requests: those sent to the player in their own section, the
// latest first, counted for the menus; those the player sent greyed after the
// friends; neither among the last opponents, nor to be challenged.
void TestFriendRequests()
{
    platform::PlayerLists lists;
    lists.friends = {Online(10, "Mario", "launcher")};
    lists.friends[0].is_friend = true;
    lists.requests = {Online(20, "Toad", "game"), Player(21, "Koopa")};
    lists.requests_sent = {Online(30, "Yoshi", "game")};
    for (auto& player : lists.requests) player.request = "received";
    for (auto& player : lists.requests_sent) player.request = "sent";
    for (auto* list : {&lists.requests, &lists.requests_sent})
        for (auto& player : *list) player.do_not_disturb = true;
    lists.recent = {Online(20, "Toad", "game"), Online(30, "Yoshi", "game"), Online(40, "Boo", "game")};
    lists.recent[0].request = "received";
    lists.recent[1].request = "sent";
    for (auto& player : lists.recent) player.do_not_disturb = true;
    auto context = Context();
    auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    CHECK(model.friend_requests == 2);

    const auto* requests = Section(model, OnlinePanelSection::Id::Requests);
    CHECK(requests && requests->rows.size() == 2);
    if (!requests || requests->rows.size() != 2) return;
    const auto& toad = requests->rows[0];
    CHECK(toad.name == "Toad" && toad.request == OnlinePanelRow::Request::Received);
    CHECK(toad.status == "Wants to be your friend" && toad.tone == Tone::Good);
    CHECK(toad.stranger && !toad.can_challenge && toad.can_befriend && !toad.is_friend);
    CHECK(requests->rows[1].name == "Koopa" && requests->rows[1].status == "Wants to be your friend");
    CHECK(FindRow(model, "p20") == &toad);

    const auto* friends = Section(model, OnlinePanelSection::Id::Friends);
    CHECK(friends && friends->rows.size() == 2);
    if (!friends || friends->rows.size() != 2) return;
    CHECK(friends->rows[0].name == "Mario" && friends->rows[0].can_challenge);
    const auto& yoshi = friends->rows[1];
    CHECK(yoshi.name == "Yoshi" && yoshi.request == OnlinePanelRow::Request::Sent);
    CHECK(yoshi.presence == Presence::Offline && yoshi.status == "Friend request sent" && yoshi.tone == Tone::Away);
    CHECK(yoshi.stranger && !yoshi.can_challenge && yoshi.can_befriend);

    // The last opponents leave out both: they show above.
    const auto* recent = Section(model, OnlinePanelSection::Id::Recent);
    CHECK(recent && recent->rows.size() == 1 && recent->rows[0].name == "Boo");

    // Nobody counted while the lists load; none without requests.
    auto loading = context;
    loading.loading = true;
    CHECK(MakeOnlinePanelModel(lists, std::nullopt, loading).friend_requests == 0);
    lists.requests.clear();
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    requests = Section(model, OnlinePanelSection::Id::Requests);
    CHECK(model.friend_requests == 0 && requests && requests->rows.empty());
}

// The players the player blocked (servers from 1.3.41): in their own section,
// by the server's order, with only UNBLOCK; gone from every other list, a
// Discord friend and a Mii friend too, and marked among the players found.
// Everyone else can be blocked, with such a server alone.
void TestBlocked()
{
    platform::PlayerLists lists;
    auto mario = Online(10, "Mario", "launcher");
    mario.is_friend = true;
    lists.friends = {mario};
    lists.requests = {Online(20, "Toad", "game")};
    lists.requests[0].request = "received";
    lists.recent = {Online(40, "Boo", "game")};
    auto mii = Mii(500, "Wah", true, "online", true);
    mii.player_id = 31;
    mii.player_activity = "game";
    lists.mii_friends = {mii};
    auto context = Context();
    context.discord_friends = {Online(30, "Wario", "game"), Player(32, "Peach")};
    context.find_name = "wa";
    context.found_answered = true;
    context.found = {Online(30, "Wario", "game"), Online(50, "Wart", "game")};

    // A server that can't block: nobody has a BLOCK PLAYER.
    auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    for (const auto& section : model.sections)
        for (const auto& row : section.rows) CHECK(!row.can_block && !row.is_blocked);
    CHECK(Section(model, OnlinePanelSection::Id::Blocked)->rows.empty());
    CHECK(Row(Section(model, OnlinePanelSection::Id::Online), "Wario") != nullptr);
    CHECK(Row(Section(model, OnlinePanelSection::Id::Online), "Wah") != nullptr);
    CHECK(model.friends_offline == 1);

    // Nobody blocked yet: everyone can be.
    lists.blocked.emplace();
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    for (const auto& section : model.sections)
        for (const auto& row : section.rows) CHECK(row.can_block && !row.is_blocked);

    lists.blocked = {Online(30, "Wario", "game"), Player(31, "Waluigi"), Player(32, "Peach")};
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* blocked = Section(model, OnlinePanelSection::Id::Blocked);
    CHECK(blocked && blocked->rows.size() == 3 && blocked->title == "BLOCKED PLAYERS");
    if (!blocked || blocked->rows.size() != 3) return;
    for (const auto& row : blocked->rows)
    {
        CHECK(row.is_blocked && !row.can_block && !row.can_befriend && !row.can_challenge && !row.can_party_invite);
        CHECK(row.status == "Blocked" && row.state == "Blocked" && row.tone == Tone::Away);
        CHECK(row.presence == Presence::Offline);
    }
    CHECK(blocked->rows[0].name == "Wario" && blocked->rows[1].name == "Waluigi");
    for (const auto id : {OnlinePanelSection::Id::Online, OnlinePanelSection::Id::Friends})
        for (const char* name : {"Wario", "Wah", "Waluigi", "Peach"}) CHECK(Row(Section(model, id), name) == nullptr);
    CHECK(Row(Section(model, OnlinePanelSection::Id::Online), "Mario") != nullptr);
    CHECK(model.friends_offline == 0); // Peach, offline, doesn't count
    const auto* found = Section(model, OnlinePanelSection::Id::Found);
    const auto* wario = Row(found, "Wario");
    const auto* wart = Row(found, "Wart");
    CHECK(wario && wario->is_blocked && !wario->can_block && wario->status == "Blocked" && !wario->can_befriend);
    CHECK(wart && !wart->is_blocked && wart->can_block && wart->can_befriend);
    CHECK(FindRow(model, "p30") && FindRow(model, "p30")->is_blocked);
}

// The corner's box: requests waiting until FRIEND LIST shows them, the
// player's requests accepted since the game started, those first.
void TestFriendNews()
{
    FriendNews news;
    CHECK(!news.Shown());

    // The first answer: a request waits; Yoshi's request of the player's was
    // accepted before it (nobody knows when): no news of it.
    platform::PlayerLists lists;
    lists.requests = {Player(10, "Toad")};
    lists.requests_sent = {Player(30, "Yoshi"), Player(31, "Peach")};
    lists.friends = {Player(20, "Mario")};
    news.Update(lists);
    auto box = news.Shown();
    CHECK(box && !box->accepted && box->title == "FRIEND REQUEST" && box->text == "Toad wants to be your friend");

    // Another one: both, counted.
    lists.requests = {Player(11, "Koopa"), Player(10, "Toad")};
    news.Update(lists);
    box = news.Shown();
    CHECK(box && box->title == "FRIEND REQUESTS" && box->text == "2 players want to be your friend");

    // FRIEND LIST showed them: no news, also with the next answer.
    news.Seen();
    CHECK(!news.Shown());
    news.Update(lists);
    CHECK(!news.Shown());

    // Yoshi accepts: that first, over a new request; Peach declines (gone
    // from both lists): no news of her.
    lists.requests = {Player(12, "Boo"), Player(11, "Koopa"), Player(10, "Toad")};
    lists.requests_sent.clear();
    lists.friends = {Player(20, "Mario"), Player(30, "Yoshi")};
    news.Update(lists);
    box = news.Shown();
    CHECK(box && box->accepted && box->title == "FRIEND REQUEST ACCEPTED" && box->text == "Yoshi is your friend now");
    // It stays with the next answers.
    news.Update(lists);
    box = news.Shown();
    CHECK(box && box->accepted && box->text == "Yoshi is your friend now");

    // Seen: Boo's request too.
    news.Seen();
    CHECK(!news.Shown());

    // Two more requests of the player's accepted between two answers.
    lists.requests_sent = {Player(40, "Wario"), Player(41, "Daisy")};
    news.Update(lists);
    CHECK(!news.Shown());
    lists.requests_sent.clear();
    lists.friends.push_back(Player(41, "Daisy"));
    lists.friends.push_back(Player(40, "Wario"));
    news.Update(lists);
    box = news.Shown();
    CHECK(box && box->accepted && box->title == "FRIEND REQUESTS ACCEPTED"
          && box->text == "2 players accepted your friend requests");

    // One removed again before it was seen: the other alone.
    lists.friends.pop_back();
    news.Update(lists);
    box = news.Shown();
    CHECK(box && box->text == "Daisy is your friend now");
    news.Seen();

    // A request taken back and sent again is news again; a seen one taken
    // back leaves nothing.
    lists.requests = {Player(11, "Koopa"), Player(10, "Toad")};
    news.Update(lists);
    CHECK(!news.Shown());
    lists.requests = {Player(12, "Boo"), Player(11, "Koopa"), Player(10, "Toad")};
    news.Update(lists);
    box = news.Shown();
    CHECK(box && !box->accepted && box->text == "Boo wants to be your friend");
}

// The party (2v2): who can be invited and why not, the party as the bar shows
// it with a partner or a second player at this computer, and who starts its
// matches.
void TestParty()
{
    platform::PlayerLists lists;
    lists.friends = {Online(10, "Mario", "launcher"), Online(11, "Luigi", "game"), Online(12, "Peach", "game", true),
                     Online(13, "Daisy", "game"), Player(14, "Wario")};
    for (auto& player : lists.friends) player.is_friend = true;
    lists.friends[3].party = true;
    lists.recent = {Online(40, "Boo", "game")};
    auto context = Context();

    // A server without parties: no bar, no party buttons.
    auto model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* online = Section(model, OnlinePanelSection::Id::Online);
    const auto* mario = Row(online, "Mario");
    CHECK(!model.party.known && mario && !mario->can_party_invite && mario->party_blocked.empty());

    // No party yet: free friends can be invited, the others say why not.
    context.party = platform::ProfileParty{};
    context.party->leader = context.me.id;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    online = Section(model, OnlinePanelSection::Id::Online);
    mario = Row(online, "Mario");
    CHECK(model.party.known && model.party.members.size() == 1 && model.party.members[0].you);
    CHECK(!model.party.members[0].leader && model.party.can_guest && !model.party.two_vs_two);
    CHECK(model.party.start_blocked.empty() && model.party.you_lead);
    CHECK(!model.party.coop && !model.party.can_coop);
    CHECK(mario && mario->can_party_invite && mario->party_blocked.empty());
    const auto* peach = Row(online, "Peach");
    CHECK(peach && !peach->can_party_invite && peach->party_blocked == "In a match");
    const auto* daisy = Row(online, "Daisy");
    CHECK(daisy && daisy->in_party && daisy->party_blocked == "In another party");
    CHECK(daisy && daisy->status == "In a party" && daisy->tone == Tone::Party);
    const auto* wario = FindRow(model, "p14");
    CHECK(wario && wario->party_blocked == "Offline");
    const auto* boo = FindRow(model, "p40");
    CHECK(boo && boo->party_blocked == "Only friends");

    // Discord friends are friends for it too, with the same reasons against
    // it, wherever they show (FIND A PLAYER), and whatever friend request
    // waits between the two; a server before 1.3.42 takes friends alone.
    context.discord_friends = {Online(30, "Toad", "game"), Online(31, "Koopa", "match"), Player(32, "Kamek"),
                               Online(33, "Yoshi", "game")};
    context.discord_friends[3].request = "sent";
    for (auto& player : context.discord_friends) player.do_not_disturb = true;
    lists.requests_sent = {context.discord_friends[3]};
    context.find_name = "o";
    context.found_answered = true;
    context.found = {context.discord_friends[0], Online(40, "Boo", "game")};
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    for (const auto* toad : {FindRow(model, "p30"), Row(Section(model, OnlinePanelSection::Id::Found), "Toad")})
        CHECK(toad && toad->discord && !toad->is_friend && toad->can_party_invite && toad->party_blocked.empty());
    const auto* koopa = FindRow(model, "p31");
    CHECK(koopa && !koopa->can_party_invite && koopa->party_blocked == "In a match");
    const auto* kamek = FindRow(model, "p32");
    CHECK(kamek && !kamek->can_party_invite && kamek->party_blocked == "Offline");
    const auto* yoshi = FindRow(model, "p33");
    CHECK(yoshi && yoshi->can_party_invite && yoshi->can_challenge && yoshi->status == "In the game");
    boo = Row(Section(model, OnlinePanelSection::Id::Found), "Boo");
    CHECK(boo && !boo->can_party_invite && boo->party_blocked == "Only friends");
    context.discord_party = false;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    const auto* toad = FindRow(model, "p30");
    CHECK(toad && !toad->can_party_invite && toad->party_blocked == "Only friends" && toad->can_challenge);
    mario = FindRow(model, "p10");
    CHECK(mario && mario->can_party_invite);
    context.discord_party = true;
    context.discord_friends.clear();
    context.found.clear();
    context.found_answered = false;
    context.find_name.clear();
    lists.requests_sent.clear();

    // P2 at this computer: a party of two, no online invites.
    context.guest_here = true;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    CHECK(model.party.members.size() == 2 && model.party.members[1].guest && model.party.full());
    CHECK(model.party.members[0].leader && model.party.two_vs_two && !model.party.can_guest);
    CHECK(model.party.start_blocked.empty() && !model.party.coop);
    mario = Row(Section(model, OnlinePanelSection::Id::Online), "Mario");
    CHECK(mario && !mario->can_party_invite && mario->party_blocked == "Not with a local player in your party");
    CHECK(mario && mario->can_challenge);
    context.guest_here = false;

    // An online partner the player leads: Mario in the party, the party full,
    // no P2; the player challenges others, not Mario.
    context.party->id = 5;
    context.rule_sets = {platform::RuleSet{1, "Competitive", {}, "h", false}};
    context.party->members = {context.me, lists.friends[0]};
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    online = Section(model, OnlinePanelSection::Id::Online);
    mario = Row(online, "Mario");
    CHECK(mario && mario->party_member && !mario->can_party_invite && mario->party_blocked.empty());
    CHECK(mario && !mario->can_challenge);
    const auto* luigi = Row(online, "Luigi");
    CHECK(luigi && luigi->party_blocked == "Your party is full");
    CHECK(luigi && luigi->can_challenge);
    CHECK(model.party.members.size() == 2 && model.party.members[1].row.name == "Mario");
    CHECK(model.party.members[0].leader && !model.party.members[1].leader && model.party.you_lead);
    CHECK(!model.party.can_guest && !model.party.guest_blocked.empty());
    // The player leads: they challenge; the search is for one player or a pair
    // at one computer.
    CHECK(model.party.start_blocked.empty() && !model.can_search);
    CHECK(model.search_blocked == "Not with a partner online yet");
    // CO-OP VS CPU with Mario, the player's to start.
    CHECK(model.party.coop && model.party.can_coop && model.party.coop_partner == "Mario");
    CHECK(model.party.coop_blocked.empty());
    // Mario offline: no co-op set until he is back.
    context.party->members[1].online = false;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    CHECK(model.party.coop && !model.party.can_coop && model.party.coop_blocked == "Mario is offline");
    context.party->members[1] = lists.friends[0];

    // Mario leads: only he starts its matches.
    context.party->leader = 10;
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    CHECK(!model.party.you_lead && !model.party.members[0].leader && model.party.members[1].leader);
    CHECK(model.party.start_blocked == "The leader starts matches");
    CHECK(model.party.coop && !model.party.can_coop && model.party.coop_blocked == "The leader starts matches");
    luigi = Row(Section(model, OnlinePanelSection::Id::Online), "Luigi");
    CHECK(luigi && !luigi->can_challenge && luigi->blocked == "The leader starts matches");

    // Invites either way: Luigi's to the player, the player's to Mario.
    context.party = platform::ProfileParty{};
    context.party->leader = context.me.id;
    context.party->invites = {{lists.friends[1], 50}};
    context.party->invites_sent = {{lists.friends[0], 40}};
    model = MakeOnlinePanelModel(lists, std::nullopt, context);
    online = Section(model, OnlinePanelSection::Id::Online);
    luigi = Row(online, "Luigi");
    mario = Row(online, "Mario");
    CHECK(luigi && luigi->party_invites_you && !luigi->can_party_invite && luigi->party_blocked.empty());
    CHECK(mario && mario->party_invited && !mario->can_party_invite);
    CHECK(model.party.invites.size() == 1 && model.party.invites[0].name == "Luigi");
    CHECK(model.party.invites_sent.size() == 1 && model.party.invites_sent[0].name == "Mario");
}

int main()
{
    TestPlayer();
    TestFlags();
    TestRanks();
    TestXp();
    TestMarioStrikers();
    TestMatchKinds();
    TestScreensAndSets();
    TestOnlineNow();
    TestRecent();
    TestChallengeBlockers();
    TestUpdateLock();
    TestVersions();
    TestSet();
    TestChallengeRules();
    TestSearch();
    TestFound();
    TestFriendRequests();
    TestBlocked();
    TestFriendNews();
    TestParty();
    if (failures)
    {
        std::fprintf(stderr, "%d online panel checks failed\n", failures);
        return 1;
    }
    std::printf("Online panel checks passed\n");
    return 0;
}
