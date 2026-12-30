// The profile service client of competitive play: server addresses, the
// saved session, the rules the game module gets, and (where the system has
// libcurl) the requests themselves against a small HTTP server here.
#include "bootstrap/game_tweaks.h"
#include "platform/base64.h"
#include "platform/competitive_host.h"
#include "platform/competitive_rules.h"
#include "platform/http_client.h"
#include "platform/json.h"
#include "platform/online_panel_feed.h"
#include "platform/profile_service.h"
#include "platform/tournament_feed.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace mscharged::platform;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
        ++failures;
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

void Addresses()
{
    CHECK(ProfileServerAddress("https://wfc.example.com") == "https://wfc.example.com");
    CHECK(ProfileServerAddress("  HTTPS://WFC.Example.com/ ") == "https://wfc.example.com");
    CHECK(ProfileServerAddress("https://wfc.example.com:443") == "https://wfc.example.com");
    CHECK(ProfileServerAddress("https://wfc.example.com:8443") == "https://wfc.example.com:8443");
    for (const char* local : {"http://127.0.0.1:8080", "http://localhost:8080", "http://[::1]:8080",
                              "http://192.168.1.20:8080", "http://10.0.0.5", "http://172.16.0.1",
                              "http://169.254.3.4", "http://[fd00::1]:8080"})
        CHECK(ProfileServerAddress(local) == std::string(local));
    CHECK(ProfileServerAddress("http://127.0.0.1:80") == "http://127.0.0.1");
    std::string error;
    for (const char* refused : {"http://wfc.example.com", "http://203.0.113.10:8080", "http://172.32.0.1",
                                "http://[2001:db8::1]", "https://wfc.example.com/api", "https://wfc.example.com/?x=1",
                                "https://user@wfc.example.com", "wfc.example.com", "ftp://wfc.example.com",
                                "https://", "https://wfc.example.com:0", "https://wfc.example.com:65536",
                                "https://wfc.example.com:x", "http://127.0.0.1.5", "http://256.0.0.1"})
    {
        error.clear();
        CHECK(!ProfileServerAddress(refused, &error));
        CHECK(!error.empty());
    }
}

void Sessions()
{
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-session-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto file = ProfileSessionFile(folder, "/games/recharged/second.ini");
    CHECK(file == folder / "online" / "second.session");
    CHECK(!LoadProfileSession(file));
    SaveProfileSession(file, {"https://wfc.example.com", "token \"quoted\"\n", "Nelly"});
    const auto loaded = LoadProfileSession(file);
    CHECK(loaded && loaded->server == "https://wfc.example.com" && loaded->token == "token \"quoted\"\n"
          && loaded->player_name == "Nelly");
#ifndef _WIN32
    struct stat info{};
    CHECK(::stat(file.c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
#endif
    SaveProfileSession(file, {"https://other.example.com", "second", "Sam"});
    CHECK(LoadProfileSession(file)->token == "second");
    { std::ofstream(file) << "not json"; }
    CHECK(!LoadProfileSession(file));
    ForgetProfileSession(file);
    CHECK(!std::filesystem::exists(file));

    // The Discord friends' link, beside the session.
    const auto link = DiscordLinkFile(folder, "/games/recharged/second.ini");
    CHECK(link == folder / "online" / "second.discord");
    CHECK(!LoadDiscordLink(link));
    SaveDiscordLink(link, {"https://wfc.example.com", "refresh \"token\""});
    const auto saved = LoadDiscordLink(link);
    CHECK(saved && saved->server == "https://wfc.example.com" && saved->refresh_token == "refresh \"token\"");
#ifndef _WIN32
    CHECK(::stat(link.c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
#endif
    SaveDiscordLink(link, {"https://wfc.example.com", ""});
    CHECK(!LoadDiscordLink(link));
    ForgetProfileSession(link);
    CHECK(!std::filesystem::exists(link));

    // The profiles that signed in here, beside the session, kept in order.
    const auto known = KnownProfilesFile(folder, "/games/recharged/second.ini");
    CHECK(known == folder / "online" / "second.profiles");
    CHECK(LoadKnownProfiles(known).empty());
    SaveKnownProfiles(known, {{"https://wfc.example.com", 11, "Bob \"the\" Builder", "mii", {"0868-9934-5920"}},
                              {"https://wfc.example.com", 12, "Anosch", "discord", {"0310-6477-1073", "1234-5678-9012"}},
                              {"https://other.example.com", 13, "Sam", "test", {}}});
    const auto profiles = LoadKnownProfiles(known);
    CHECK(profiles.size() == 3);
    if (profiles.size() == 3)
    {
        CHECK(profiles[0].server == "https://wfc.example.com" && profiles[0].player_id == 11
              && profiles[0].name == "Bob \"the\" Builder" && profiles[0].account == "mii"
              && profiles[0].friend_codes == std::vector<std::string>{"0868-9934-5920"});
        CHECK(profiles[1].account == "discord" && profiles[1].friend_codes.size() == 2
              && profiles[1].friend_codes[1] == "1234-5678-9012");
        CHECK(profiles[2].name == "Sam" && profiles[2].friend_codes.empty());
    }
    { std::ofstream(known) << "{\"profiles\":[{\"server\":\"\",\"id\":5},{\"server\":\"x\",\"id\":0}]}"; }
    CHECK(LoadKnownProfiles(known).empty());
    std::filesystem::remove_all(folder);
}

void Rules()
{
    MatchRules rules;
    rules.tweaks = {"fast_terrain", "no_mega_strikes", "thunder_island_walls"};
    rules.skill = "superstar";
    rules.limit = "goals";
    rules.time = 180;
    rules.goals = 3;
    rules.games = 5;
    rules.stadium = "the_palace";
    ProfilePlayer opponent;
    opponent.wfc = {{1000000001, "R4QE", "", ""}, {1000000002, "R4QP", "", ""}};
    const auto module = ModuleRules(rules, opponent);
    CHECK(module && module->tweaks == ((1u << 2) | (1u << 5) | (1u << 7)) && module->skill == 3 && module->limit == 1
          && module->goals == 3 && module->games == 5 && module->stadium == 10 && module->opponent_count == 2
          && module->opponents[1] == 1000000002u);
    CHECK(module->stadium_cheat == 0 && module->player_cheat == 0 && module->powerup_cheat == 0);
    CHECK(DescribeRules(rules)
          == "First to 3 goals, best of 5, The Palace, Fast terrain, No Mega Strikes, Thunder Island walls");
    // The cheats: their enum values for the module, the game's names.
    rules.stadium_cheat = "field_tilt";
    rules.player_cheat = "classic_mode";
    rules.powerup_cheat = "no_power_ups";
    const auto cheats = ModuleRules(rules, opponent);
    CHECK(cheats && cheats->stadium_cheat == 4 && cheats->player_cheat == 4 && cheats->powerup_cheat == 11);
    CHECK(DescribeRules(rules) == "First to 3 goals, best of 5, The Palace, Fast terrain, No Mega Strikes, Thunder "
                                  "Island walls, Field Tilt, Classic Mode, No Power-Ups");
    CHECK(RulesJson(rules)
          == R"({"tweaks":["fast_terrain","no_mega_strikes","thunder_island_walls"],"skill":"superstar","limit":"goals",)"
             R"("time":180,"goals":3,"games":5,"stadium":"the_palace","stadium_cheat":"field_tilt",)"
             R"("player_cheat":"classic_mode","powerup_cheat":"no_power_ups"})");
    rules.powerup_cheat = "butterfingers";
    CHECK(!ModuleRules(rules, opponent));
    // A RANKED search's key: the hash's first 31 bits.
    CHECK(RankedRulesKey("ffffffff" + std::string(56, '0')) == 0x7FFFFFFF);
    CHECK(RankedRulesKey("00000003" + std::string(56, 'a')) == 1);
    CHECK(RankedRulesKey("00000001" + std::string(56, 'a')) == 1);
    CHECK(RankedRulesKey("abc") == 0 && RankedRulesKey("ABCDEF01" + std::string(56, '0')) == 0);
    // The key this build's RANKED search says: the official set's, when this
    // build plays all of its rules and the server gave its hash; else 0.
    {
        RuleSet other, official;
        other.rules.skill = official.rules.skill = "superstar";
        other.rules.limit = official.rules.limit = "time";
        other.rules.time = official.rules.time = 180;
        other.rules.goals = official.rules.goals = 3;
        other.rules.games = official.rules.games = 1;
        other.rules.stadium = official.rules.stadium = "random";
        other.hash = "00000003" + std::string(56, 'a');
        official.hash = "ffffffff" + std::string(56, '0');
        official.official = true;
        CHECK(OfficialRankedKey({other, official}) == 0x7FFFFFFF && OfficialRankedKey({other}) == 0);
        official.hash.clear();
        CHECK(OfficialRankedKey({official}) == 0);
        official.hash = "ffffffff" + std::string(56, '0');
        official.rules.tweaks = {"super_team"};
        CHECK(OfficialRankedKey({official}) == 0);
    }
    rules.stadium_cheat = rules.player_cheat = rules.powerup_cheat = "none";
    CHECK(StadiumCheatChoices().size() == 6 && PlayerCheatChoices().size() == 5 && PowerupCheatChoices().size() == 12
          && StadiumChoices().size() == 17 && std::string(StadiumChoices()[11].label) == "The Palace"
          && RuleTweakChoices().size() == 4);
    rules.tweaks = {"fast_terrain", "no_mega_strikes", "thunder_island_walls"};
    rules.limit = "time";
    rules.time = 150;
    rules.games = 1;
    rules.stadium = "random";
    rules.tweaks.clear();
    CHECK(DescribeRules(rules) == "2:30 minutes, one game, random stadium");
    CHECK(ModuleRules(rules, opponent)->stadium == -1);
    std::string error;
    rules.tweaks = {"super_team"};
    CHECK(!ModuleRules(rules, opponent, &error) && !error.empty());
    rules.tweaks.clear();
    rules.stadium = "tutorial_field";
    CHECK(!ModuleRules(rules, opponent));
    CHECK(CaptainKey(0) == "mario" && CaptainKey(3) == "donkey_kong" && CaptainKey(11) == "petey" && CaptainKey(12).empty()
          && CaptainKey(-1).empty());
    CHECK(StadiumKey(0) == "battle_dome" && StadiumKey(15) == "sand_tomb" && StadiumKey(16).empty());
    CHECK(NameLabel("bowser_jr") == "Bowser Jr");
    // Profile names as the game's screens show them.
    CHECK(ScreenName("Christopher Columbus the Great") == u"Christopher Columbus the Great");
    CHECK(ScreenName("  Bob \t the\u00a0 Builder  ") == u"Bob the Builder");
    CHECK(ScreenName("Zo\u00eb \U0001F600 \u200bK\u00e4the\uE000") == u"Zo\u00eb K\u00e4the");
    CHECK(ScreenName("\U0001F600\U0001F680").empty() && ScreenName("bad \xff byte").empty());
    CHECK(ScreenName(std::string(40, 'x')) == std::u16string(32, u'x'));
    CHECK(ScreenName("\xe3\x83\x9e\xe3\x83\xaa\xe3\x82\xaa") == u"\u30DE\u30EA\u30AA");
    // Malformed UTF-8 is refused: an overlong form, a surrogate, a value past
    // U+10FFFF, a missing continuation byte.
    CHECK(ScreenName("a\xc0\xaf").empty() && ScreenName("a\xed\xa0\x80").empty()
          && ScreenName("a\xf4\x90\x80\x80").empty() && ScreenName("a\xc3" "b").empty());
}

// The stadium preferences' presses (issue #278), and their stadiums: the
// game's seventeen, those of RANKED by the names the rules know.
void Stadiums()
{
    using C = StadiumChoice;
    StadiumPreferences p;
    const auto press = [&](const char* stadium) { return SwitchStadium(p, stadium); };
    CHECK(press("a") && ChoiceOf(p, "a") == C::Liked);
    CHECK(press("a") && ChoiceOf(p, "a") == C::Disliked);
    CHECK(press("a") && ChoiceOf(p, "a") == C::Neutral && p == StadiumPreferences{});
    // Three liked: the next goes on to the disliked, a liked one still turns.
    CHECK(press("a") && press("b") && press("c"));
    CHECK(press("d") && ChoiceOf(p, "d") == C::Disliked && p.liked.size() == 3);
    CHECK(press("a") && ChoiceOf(p, "a") == C::Disliked && p.liked.size() == 2);
    CHECK(press("e") && press("f") && ChoiceOf(p, "f") == C::Disliked);
    // Both full: a neutral one stays, a liked one goes to neutral.
    CHECK(p.liked.size() == 3 && p.disliked.size() == 3 && !press("g") && ChoiceOf(p, "g") == C::Neutral);
    CHECK(press("b") && ChoiceOf(p, "b") == C::Neutral && p.liked.size() == 2 && p.disliked.size() == 3);

    const auto& stadiums = PreferenceStadiums();
    CHECK(stadiums.size() == 17 && stadiums[0].key == "the_vice" && stadiums[4].key == "lava_pit");
    std::set<int> known;
    for (const auto& stadium : stadiums)
    {
        const int index = StadiumIndex(stadium.key);
        CHECK((index >= 0) == stadium.in_ranked);
        if (index >= 0) known.insert(index);
    }
    CHECK(known.size() == 16);
}

#ifndef _WIN32
// One exchange the little server expects, and its answer.
struct Exchange
{
    std::string request; // "POST /api/v1/matches"
    int status;
    std::string answer;
};

// What the client sent.
struct Sent
{
    std::string body, authorization, content_type, activity, match_kind, game, screen, set_game, ranked_search;
    bool expected = false;
};

// Serves `exchanges` in order on 127.0.0.1, one connection each.
class Server
{
public:
    Server(const std::vector<Exchange>& exchanges, std::vector<Sent>& sent) : exchanges_(exchanges), sent_(sent)
    {
        socket_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof address;
        if (::bind(socket_, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || ::listen(socket_, 4) != 0
            || ::getsockname(socket_, reinterpret_cast<sockaddr*>(&address), &size) != 0)
            throw std::runtime_error("the test server cannot listen");
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { Serve(); });
    }
    ~Server()
    {
        thread_.join();
        ::close(socket_);
    }
    std::string Url() const { return "http://127.0.0.1:" + std::to_string(port_); }

private:
    void Serve()
    {
        for (const auto& exchange : exchanges_)
        {
            auto& sent = sent_.emplace_back();
            const int client = ::accept(socket_, nullptr, nullptr);
            if (client < 0) return;
            std::string text;
            char buffer[4096];
            std::size_t headers = std::string::npos, length = 0;
            while (true)
            {
                if (headers == std::string::npos && (headers = text.find("\r\n\r\n")) != std::string::npos)
                {
                    const auto found = text.find("Content-Length: ");
                    if (found != std::string::npos && found < headers) length = std::stoul(text.substr(found + 16));
                }
                if (headers != std::string::npos && text.size() >= headers + 4 + length) break;
                const auto got = ::recv(client, buffer, sizeof buffer, 0);
                if (got <= 0) break;
                text.append(buffer, std::size_t(got));
            }
            const auto line = text.substr(0, text.find(" HTTP/1.1"));
            auto header = [&](const char* name) {
                const auto at = text.find(name);
                return at == std::string::npos || at > headers
                    ? std::string() : text.substr(at + std::strlen(name), text.find("\r\n", at) - at - std::strlen(name));
            };
            sent.body = headers == std::string::npos ? std::string() : text.substr(headers + 4);
            sent.authorization = header("Authorization: ");
            sent.content_type = header("Content-Type: ");
            sent.activity = header("Recharged-Activity: ");
            sent.match_kind = header("Recharged-Match: ");
            sent.game = header("Recharged-Game: ");
            sent.screen = header("Recharged-Screen: ");
            sent.set_game = header("Recharged-Set-Game: ");
            sent.ranked_search = header("Recharged-Ranked-Search: ");
            sent.expected = line == exchange.request;
            const std::string answer = sent.expected ? exchange.answer : "{\"error\":\"unexpected " + line + "\"}";
            const std::string reply = "HTTP/1.1 " + std::to_string(sent.expected ? exchange.status : 599)
                + " X\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(answer.size())
                + "\r\nConnection: close\r\n\r\n" + answer;
            ::send(client, reply.data(), reply.size(), 0);
            ::close(client);
        }
    }

    const std::vector<Exchange>& exchanges_;
    std::vector<Sent>& sent_;
    int socket_ = -1;
    int port_ = 0;
    std::thread thread_;
};

const char* kMatch = R"({"id":12,"state":"accepted","side":"challenger","opponent":{"id":8,"name":"Sam","avatar_url":null,
"discord":"sam","wfc":[{"profile_id":1000000001,"game":"R4QE","friend_code":"0868-9934-5920","mii":"Sam"}]},
"rule_set":"Competitive","rules":{"tweaks":["no_mega_strikes"],"skill":"rookie","limit":"time","time":180,"goals":5,
"games":3,"stadium":"random"},"rules_hash":"abc","paired":false,"reported":false,"winner":null,"games":[],"created_at":1})";
// The same set on a server with sets: both ready, go.
const char* kSet = R"({"id":12,"state":"accepted","side":"challenger","opponent":{"id":8,"name":"Sam","discord":"sam",
"country":"DE","mariostrikers":{"rank":"Silver II","tier":"Silver","elo":812,"title":null,"title_style":null}},
"you_country":"GB","you_region":"WLS",
"you_mariostrikers":{"rank":null,"tier":null,"elo":null,"placement":null,"title":"TOURNAMENT WINNER",
"title_style":"tournament"},
"rule_set":"Competitive","rules":{"tweaks":[],"skill":"rookie","limit":"time","time":180,"goals":5,"games":3,
"stadium":"random"},"rules_hash":"abc","paired":false,"reported":false,"winner":null,"games":[],"created_at":1,
"stage":"go","reason":null,"you_ready":true,"opponent_ready":true,"opponent_online":true,"go_at":1792771200,
"playing_at":null,"rematch_of":11})";

// The friends list's wording of when a player last had Recharged open.
void LastOnline()
{
    const std::int64_t now = 1793300000;
    CHECK(DescribeLastOnline(now, std::nullopt) == "Not online yet");
    CHECK(DescribeLastOnline(now, now - 30) == "Last online just now");
    CHECK(DescribeLastOnline(now, now + 300) == "Last online just now");
    CHECK(DescribeLastOnline(now, now - 60 * 60 + 1) == "Last online 59 minutes ago");
    CHECK(DescribeLastOnline(now, now - 60 * 60) == "Last online 1 hour ago");
    CHECK(DescribeLastOnline(now, now - 5 * 60 * 60) == "Last online 5 hours ago");
    CHECK(DescribeLastOnline(now, now - 30 * 60 * 60) == "Last online yesterday");
    CHECK(DescribeLastOnline(now, now - 3 * 86400) == "Last online 3 days ago");
    const auto longer = DescribeLastOnline(now, now - 40 * 86400);
    CHECK(longer.rfind("Last online on ", 0) == 0 && longer.find("ago") == std::string::npos);
    CHECK(DescribeLastOnline(now, now - 400 * 86400).find("202") != std::string::npos);

    // Chat times: the clock today, then "Yesterday", then the day.
    const auto today = DescribeChatTime(now, now);
    CHECK(today.size() == 5 && today[2] == ':');
    CHECK(DescribeChatTime(now, now - 86400).rfind("Yesterday ", 0) == 0);
    const auto earlier = DescribeChatTime(now, now - 40 * 86400);
    CHECK(earlier.find(", ") != std::string::npos && earlier.find("202") == std::string::npos);
    CHECK(DescribeChatTime(now, now - 400 * 86400).find("202") != std::string::npos);
    // The day's words are texts: 9 December at 18:05 local time.
    std::tm day{};
    day.tm_year = 2026 - 1900;
    day.tm_mon = 11;
    day.tm_mday = 9;
    day.tm_hour = 18;
    day.tm_min = 5;
    day.tm_isdst = -1;
    const std::int64_t evening = std::int64_t(std::mktime(&day));
    CHECK(DescribeChatTime(evening + 20 * 86400, evening) == "9 December, 18:05");
    CHECK(DescribeChatTime(evening + 40 * 86400, evening) == "9 December 2026, 18:05");
    CHECK(DescribeChatTime(evening + 86400, evening) == "Yesterday 18:05");
}

void Requests()
{
    if (!HttpUnavailable().empty())
    {
        std::printf("HTTP requests skipped: %s\n", HttpUnavailable().c_str());
        return;
    }
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/server", 200,
         R"({"version":"1.0.4","sign_in":{"discord":true,"test":false},"discord_application":"1561321462327943259",)"
         R"("ranked_needs_discord":true})"},
        {"POST /api/v1/sign-in/test", 200,
         R"({"status":"signed_in","token":"t0k3n","player":{"id":7,"name":"Nelly","discord":"nelly","test":true,"wfc":[]}})"},
        {"POST /api/v1/matches", 201, kMatch},
        {"POST /api/v1/matches/12/ready", 200, R"({"paired":true,"other_release":false})"},
        {"POST /api/v1/matches/12/report", 200, kMatch},
        {"POST /api/v1/matches/12/accept", 409, R"({"error":"the match is accepted already"})"},
        {"GET /api/v1/matches/current", 200, R"({"match":null})"},
        {"GET /api/v1/me", 401, R"({"error":"signed out"})"},
        {"GET /api/v1/players", 200,
         R"({"recent":[{"id":8,"name":"Sam","discord":"sam","test":false,"online":true,"busy":false,)"
         R"("activity":"match","match":"cpu","last_online":1793000000,"friend":false,"screen":"cup_team",)"
         R"("searching":true,"set":{"stage":"playing","challenger":true,"opponent":"Bo","games":3,"game":2},)"
         R"("do_not_disturb":true}],)"
         R"("friends":[{"id":9,"name":"Bo","online":false,"busy":false,"last_online":null,"friend":true}],)"
         R"("available_count":3})"},
        {"POST /api/v1/matches", 201, kSet},
        {"POST /api/v1/matches/12/ready-to-play", 200, kSet},
        {"POST /api/v1/matches/12/rematch", 200, kSet},
        {"GET /api/v1/matches/current", 200, std::string(R"({"poll_interval":2,"server_time":5,"match":)") + kSet + "}"},
        {"GET /api/v1/me", 200,
         R"({"id":7,"name":"Nelly","discord":"nelly","test":false,"wfc":[],"discord_id":"80351110224678912"})"},
        {"POST /api/v1/friends", 200, R"({"friends":[{"id":8,"name":"Sam","online":true,"friend":true}]})"},
        {"POST /api/v1/friends", 200, R"({"friends":[{"id":8,"name":"Sam"},{"id":9,"name":"Bo"}]})"},
        {"DELETE /api/v1/friends/8", 200, R"({"friends":[{"id":9,"name":"Bo","chat":true,"unread":2}]})"},
        {"GET /api/v1/chat/9?after=5", 200,
         R"({"messages":[{"id":6,"mine":false,"body":"hi","sent_at":1793000100}],"can_send":true})"},
        {"POST /api/v1/chat/9", 201, R"({"id":7,"mine":true,"body":"yo \"x\"","sent_at":1793000200})"},
        {"POST /api/v1/discord/token", 200,
         R"({"access_token":"a","refresh_token":"r","expires_in":604800,"scope":"openid sdk.social_layer_presence"})"},
        {"POST /api/v1/discord/token", 400, R"({"error":"Discord refused: connect Discord again"})"},
        {"POST /api/v1/players/discord", 200,
         R"({"players":[{"id":8,"name":"Sam","online":true,"discord_id":"41771983423143937"}]})"},
        // FIND A PLAYER (1.3.8): the name in the query, escaped.
        {"GET /api/v1/players/search?q=Bo%20B%C3%B6", 200,
         R"({"players":[{"id":9,"name":"Bo B\u00f6","online":false,"friend":false,"do_not_disturb":true}]})"},
        // A Discord sign-in that brings the Discord SDK's tokens (1.2.1).
        {"GET /api/v1/sign-in/abc", 200,
         R"({"status":"signed_in","token":"t2","player":{"id":7,"name":"Nelly","discord":"nelly","test":false},)"
         R"("discord":{"access_token":"a2","refresh_token":"r2","expires_in":604800,"scope":"identify openid sdk.social_layer_presence"}})"},
        // The RANKED leaderboards (1.2.1).
        {"GET /api/v1/leaderboard", 200,
         R"({"season":{"first_day":"2026-10-01","last_day":"2026-10-31","players":3,"top":[)"
         R"({"rank":1,"mii":"Mario","player":null,"wins":5,"losses":1,"points":50,"region":2,"you":false},)"
         R"({"rank":2,"mii":"Nelly","player":"Nelly","wins":3,"losses":null,"points":30,"region":4,"you":true}],)"
         R"("you":{"rank":2,"mii":"Nelly","player":"Nelly","wins":3,"losses":null,"points":30,"region":4,"you":true}},)"
         R"("daily":{"first_day":"2026-10-31","last_day":"2026-10-31","players":0,"top":[],"you":null},)"
         R"("mariostrikers":{"season":{"name":"Dusk Season 2026","ends_at":"2026-12-02T08:00:00.000Z"},"players":2,"rows":[)"
         R"({"position":1,"name":"einBirnenbaum","rank":"Silver III","tier":"Silver","elo":940,"wins":6,"losses":0,"you":false},)"
         R"({"position":2,"name":"Nelly","rank":"Bronze I","tier":"Bronze","elo":500,"wins":4,"losses":9,"you":true}]}})"},
        // Available for random games (1.2.1).
        {"PUT /api/v1/me/available", 200, R"({"available":true})"},
        // Mii friends (1.2.1).
        {"POST /api/v1/friends/miis", 200,
         R"({"mii_friends":[{"profile_id":1000000004,"mii":"Tommy","game":"R4QE","friend_code":"3789-5712-2052","online":true,)"
         R"("status":"matchmaking","last_online":1793000000,"friend":true}]})"},
        {"DELETE /api/v1/friends/miis/1000000004", 200, R"({"mii_friends":[]})"},
        {"GET /api/v1/wfc/1000000005/mariostrikers", 200,
         R"({"mariostrikers":{"rank":"Unranked","tier":"Unranked","elo":500,"placement":{"played":1,"required":5},)"
         R"("season_reward":{"number":0,"name":"Unranked","wins":0,"required":5},)"
         R"("title":"MSL WORLD","title_style":"msl-world"},"country":"GB","region":"ENG",)"
         R"("avatar_url":"https://cdn.discordapp.com/avatars/1/a.png","name":"Kiki"})"},
        {"GET /api/v1/wfc/1000000006/mariostrikers", 200,
         R"({"mariostrikers":null,"country":null,"avatar_url":null,"name":null})"},
        // The player's own profile: with its RANKED ticket (1.3.17); none
        // while the site has not answered, and none of a broken one.
        {"GET /api/v1/wfc/1000000007/mariostrikers", 200,
         R"({"mariostrikers":null,"ranked_ticket":{"ticket":")"
             + Base64Encode(std::string(76, 'T')) + R"(","key":")" + Base64Encode(std::string(32, 'K'))
             + R"("},"avatar_url":"https://cdn.discordapp.com/avatars/7/b.png"})"},
        {"GET /api/v1/wfc/1000000007/mariostrikers", 200, R"({"mariostrikers":null})"},
        {"GET /api/v1/wfc/1000000007/mariostrikers", 200,
         R"({"mariostrikers":null,"ranked_ticket":{"ticket":"VFRU","key":")" + Base64Encode(std::string(32, 'K'))
             + R"("}})"},
        // None either without a mariostrikers.gg profile (1.3.20).
        {"GET /api/v1/wfc/1000000007/mariostrikers", 200,
         R"({"mariostrikers":null,"ranked_blocked":"mariostrikers_profile"})"},
        // The titles to pick (1.3.28), a pick, and one a title of shame
        // keeps from going.
        {"GET /api/v1/me/mariostrikers/titles", 200,
         R"({"selected":"recharged-dev","locked_until":null,"titles":[)"
         R"({"code":"recharged-dev","title":"RECHARGED DEV","title_style":"developer"},)"
         R"({"code":"three-ghosts","title":"3 GHOSTS","title_style":"free"},{"code":"","title":"NONE"}]})"},
        {"PUT /api/v1/me/mariostrikers/title", 200,
         R"({"mariostrikers":{"rank":"Silver II","tier":"Silver","elo":812,"title":"3 GHOSTS","title_style":"free"}})"},
        {"PUT /api/v1/me/mariostrikers/title", 409,
         R"({"error":"a moderator's title of shame keeps the player's title for now","code":"locked",)"
         R"("locked_until":"2026-12-20T00:00:00.000Z"})"},
        // The Discord link kept on this computer, traded for a pick's token.
        {"POST /api/v1/discord/token", 200, R"({"access_token":"fresh","refresh_token":"next","expires_in":604800})"},
        // The player's XP (1.3.50): alone, with what a RANKED match gave, of
        // one that still comes, at the highest level after a match that gave
        // none, switched off, and while the site can't say.
        {"GET /api/v1/me/mariostrikers/xp", 200,
         R"({"xp":{"level":14,"max_level":999,"xp_in_level":150,"xp_for_level":350,"total_xp":4700,)"
         R"("daily_bonus_available":true,"boosted_matches_left":2,"xp_day_ends_at":"2026-12-10T00:00:00Z"},"match":null})"},
        {"GET /api/v1/me/mariostrikers/xp?match_id=812", 200,
         R"({"xp":{"level":50,"max_level":999,"xp_in_level":60,"xp_for_level":350,"total_xp":17210,)"
         R"("daily_bonus_available":false,"boosted_matches_left":1},"match":{"status":"awarded","gained":230,)"
         R"("parts":{"match":30,"goals":100,"win":50,"boost":180,"reduction":-230,"daily_bonus":100},)"
         R"("reduced_by":["same_opponent","quick_match"],"reason":null,"level_before":49,"level_after":50,)"
         R"("title":{"code":"xp-level-50","title":"WARMED UP","title_style":"plain"},"level":50}})"},
        {"GET /api/v1/me/mariostrikers/xp?match_id=813", 200,
         R"({"xp":{"level":50,"xp_in_level":60,"xp_for_level":350},"match":{"status":"pending"}})"},
        {"GET /api/v1/me/mariostrikers/xp?match_id=814", 200,
         R"({"xp":{"level":999,"max_level":999,"xp_in_level":0,"xp_for_level":null,"daily_bonus_available":false,)"
         R"("boosted_matches_left":0},"match":{"status":"none","gained":0,"parts":{},"reduced_by":[],)"
         R"("reason":"forfeit","level_before":999,"level_after":999,"title":null}})"},
        {"GET /api/v1/me/mariostrikers/xp?match_id=815", 200, R"({"xp":null,"match":null})"},
        {"GET /api/v1/me/mariostrikers/xp", 503, R"({"error":"mariostrikers.gg doesn't answer","code":"unavailable"})"},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url());
        const auto info = api.Info();
        CHECK(info.version == "1.0.4" && info.discord && !info.test
              && info.discord_application == "1561321462327943259" && info.ranked_needs_discord);
        const auto signed_in = api.TestSignIn("Nel\"ly");
        CHECK(signed_in.status == SignInResult::Status::SignedIn && signed_in.token == "t0k3n"
              && signed_in.player.name == "Nelly" && signed_in.player.test && !signed_in.discord);
        api.SetToken(signed_in.token);
        const auto match = api.Challenge("sam", 2);
        CHECK(match.id == 12 && match.state == "accepted" && match.opponent.wfc.size() == 1
              && match.opponent.wfc[0].friend_code == "0868-9934-5920" && match.rules.games == 3 && match.Open()
              && match.winner.empty());
        CHECK(api.Ready(12, 1000000000, "abc").paired);
        MatchGame broke_off{1, 0, "mario", "bowser", "vice"};
        broke_off.interrupted = true;
        broke_off.played = 0.4f;
        MatchGame won{3, 1, "mario", "bowser", "the_palace"};
        won.my_stats = GameTeamStats{12, 3, 9, 4, 2, 1, 6150};
        won.opponent_stats = GameTeamStats{};
        api.Report(12, {won, broke_off});
        try
        {
            api.Accept(12);
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 409 && std::string(e.what()) == "The match is accepted already");
        }
        CHECK(!api.CurrentMatch());
        try
        {
            api.Me();
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.SignedOut());
        }
        const auto lists = api.Players();
        CHECK(lists.recent.size() == 1 && lists.recent[0].id == 8 && lists.recent[0].online && !lists.recent[0].busy
              && lists.recent[0].activity == "match" && lists.recent[0].match_kind == "cpu"
              && lists.recent[0].last_online == 1793000000 && !lists.recent[0].is_friend);
        // Nobody else is named, only counted; Do not disturb as the player sees it (servers from 1.3.3).
        CHECK(lists.available_count == 3 && lists.recent[0].do_not_disturb && !lists.friends[0].do_not_disturb);
        CHECK(lists.friends.size() == 1 && lists.friends[0].id == 9 && lists.friends[0].is_friend
              && !lists.friends[0].online && lists.friends[0].activity.empty() && !lists.friends[0].last_online);
        // What their game shows, their search and their set (servers from 1.2.12 on).
        CHECK(lists.recent[0].screen == "cup_team" && lists.recent[0].searching && lists.recent[0].set
              && lists.recent[0].set->stage == "playing" && lists.recent[0].set->challenger
              && lists.recent[0].set->opponent == "Bo" && lists.recent[0].set->games == 3
              && lists.recent[0].set->game == 2);
        CHECK(lists.friends[0].screen.empty() && !lists.friends[0].searching && !lists.friends[0].set);
        const auto set = api.ChallengePlayer(8, 2, true);
        CHECK(set.stage == "go" && set.you_ready && set.opponent_ready && set.opponent_online
              && set.go_at == 1792771200 && set.playing_at == 0 && set.rematch_of == 11 && set.reason.empty());
        // Both players' standings on mariostrikers.gg (servers from 1.3.8).
        CHECK(set.opponent.mariostrikers.rank == "Silver II" && set.opponent.mariostrikers.tier == "Silver"
              && set.opponent.mariostrikers.elo == 812 && set.opponent.mariostrikers.title.empty()
              && set.opponent.mariostrikers.RankShown() == "Silver II");
        CHECK(set.you_mariostrikers.rank.empty() && !set.you_mariostrikers.elo
              && set.you_mariostrikers.title == "TOURNAMENT WINNER"
              && set.you_mariostrikers.title_style == "tournament");
        CHECK(!set.you_mariostrikers.Empty() && lists.friends[0].mariostrikers.Empty());
        // And their flags (servers from 1.3.24).
        CHECK(set.opponent.country == "DE" && set.you_country == "GB-WLS");
        api.ReadyToPlay(12, true);
        api.Rematch(12);
        int interval = 0;
        const auto current = api.CurrentMatch(&interval);
        CHECK(current && current->stage == "go" && interval == 2);
        CHECK(api.Me().discord_id == "80351110224678912");
        const auto added = api.AddFriend(std::int64_t(8));
        CHECK(added.size() == 1 && added[0].id == 8 && added[0].is_friend);
        CHECK(api.AddFriend(std::string("b\"o")).size() == 2);
        api.SetActivity("game", {}, "online");
        const auto removed = api.RemoveFriend(8);
        CHECK(removed.size() == 1 && removed[0].id == 9 && removed[0].chat && removed[0].unread == 2);
        api.SetActivity("match", "ranked", {}, 2);
        ProfileService::SetPlayedGame("R4QP01"); // the game's id: its first four characters go
        ProfileService::SetRankedSearch(0x52430002u, 12345); // how the game would search RANKED
        const auto page = api.Chat(9, 5);
        ProfileService::SetPlayedGame({});
        ProfileService::SetRankedSearch(0x52430002u, -1); // no rules: the game's own (0)
        CHECK(page.can_send && page.messages.size() == 1 && page.messages[0].id == 6 && !page.messages[0].mine
              && page.messages[0].body == "hi" && page.messages[0].sent_at == 1793000100);
        const auto written = api.SendChat(9, "yo \"x\"");
        CHECK(written.id == 7 && written.mine && written.body == "yo \"x\"");
        const auto tokens = api.DiscordToken("c0de", "v", "http://127.0.0.1:5000/callback");
        CHECK(tokens.access_token == "a" && tokens.refresh_token == "r" && tokens.expires_in == 604800);
        try
        {
            api.RefreshDiscordToken("old");
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 400 && !e.SignedOut());
        }
        const auto found = api.PlayersByDiscord({"41771983423143937", "123"});
        CHECK(found.size() == 1 && found[0].id == 8 && found[0].online && found[0].discord_id == "41771983423143937");
        const auto named = api.FindPlayers("Bo B\xC3\xB6");
        CHECK(named.size() == 1 && named[0].id == 9 && named[0].name == "Bo B\xC3\xB6" && !named[0].online
              && !named[0].is_friend && named[0].do_not_disturb);
        const auto with_discord = api.PollSignIn("abc");
        CHECK(with_discord.status == SignInResult::Status::SignedIn && with_discord.token == "t2" && with_discord.discord
              && with_discord.discord->access_token == "a2" && with_discord.discord->refresh_token == "r2"
              && with_discord.discord->expires_in == 604800);
        const auto board = api.RankedLeaderboard();
        CHECK(board.season.players == 3 && board.season.top.size() == 2 && board.season.first_day == "2026-10-01"
              && board.season.top[0].mii == "Mario" && board.season.top[0].player.empty()
              && board.season.top[0].wins == 5 && board.season.top[1].you && !board.season.top[1].losses
              && board.season.you && board.season.you->rank == 2 && board.season.you->region == 4);
        CHECK(board.daily.players == 0 && board.daily.top.empty() && !board.daily.you);
        CHECK(board.mariostrikers && board.mariostrikers->season == "Dusk Season 2026"
              && board.mariostrikers->players == 2 && board.mariostrikers->rows.size() == 2
              && board.mariostrikers->rows[0].rank == "Silver III" && board.mariostrikers->rows[0].elo == 940
              && board.mariostrikers->You() && board.mariostrikers->You()->position == 2
              && board.mariostrikers->You()->tier == "Bronze" && board.mariostrikers->You()->losses == 9);
        CHECK(api.SetAvailable(true));
        const auto miis = api.AddMiiFriend(1000000004);
        CHECK(miis.size() == 1 && miis[0].mii == "Tommy" && miis[0].game == "R4QE" && miis[0].online
              && miis[0].friend_code == "3789-5712-2052"
              && miis[0].status == "matchmaking" && miis[0].last_online == 1793000000 && miis[0].is_friend);
        CHECK(api.RemoveMiiFriend(1000000004).empty());
        // A RANKED opponent by their WFC profile: their standing, flag,
        // Discord picture and name; none for nobody.
        const auto kiki = api.WfcStanding(1000000005);
        const auto& standing = kiki.standing;
        CHECK(standing && standing->rank == "Unranked" && standing->elo == 500 && standing->title == "MSL WORLD"
              && standing->title_style == "msl-world" && standing->RankShown() == "Unranked (1/5)"
              && kiki.country == "GB-ENG" && kiki.avatar_url == "https://cdn.discordapp.com/avatars/1/a.png"
              && kiki.name == "Kiki");
        CHECK((standing->season_reward == MarioStrikersSeasonReward{0, "Unranked", 0, 5}));
        const auto nobody = api.WfcStanding(1000000006);
        CHECK(!nobody.standing && nobody.country.empty() && nobody.avatar_url.empty() && nobody.name.empty());
        auto own = api.WfcOwnStanding(1000000007);
        CHECK(!own.standing && own.ticket && own.ticket->ticket == std::string(76, 'T')
              && own.ticket->key == std::string(32, 'K') && !own.needs_site_profile
              && own.avatar_url == "https://cdn.discordapp.com/avatars/7/b.png");
        own = api.WfcOwnStanding(1000000007);
        CHECK(!own.ticket && !own.needs_site_profile && own.avatar_url.empty());
        CHECK(!api.WfcOwnStanding(1000000007).ticket);
        own = api.WfcOwnStanding(1000000007);
        CHECK(!own.ticket && own.needs_site_profile);
        // The titles, without the one that has no code.
        const auto titles = api.Titles();
        CHECK(titles.selected == "recharged-dev" && titles.locked_until.empty() && titles.titles.size() == 2
              && titles.titles[1].code == "three-ghosts" && titles.titles[1].title == "3 GHOSTS"
              && titles.titles[1].title_style == "free");
        const auto picked = api.PickTitle("a\"ccess", "three-ghosts");
        CHECK(picked && picked->title == "3 GHOSTS" && picked->title_style == "free" && picked->rank == "Silver II");
        try
        {
            api.PickTitle("access", "");
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 409 && e.Code() == "locked" && !e.SignedOut());
        }
        // A pick's token from the kept link, whose refresh token the trade
        // replaces; none from another server's link.
        const auto link = std::filesystem::temp_directory_path()
            / ("recharged-link-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        SaveDiscordLink(link, {"https://elsewhere.example.com", "kept"});
        CHECK(FreshDiscordAccessToken(api, link).empty());
        SaveDiscordLink(link, {api.Server(), "kept"});
        CHECK(FreshDiscordAccessToken(api, link) == "fresh");
        const auto kept = LoadDiscordLink(link);
        CHECK(kept && kept->refresh_token == "next");
        std::filesystem::remove(link);
        // The player's XP.
        const auto idle = api.Xp();
        CHECK(idle.xp && (*idle.xp == MarioStrikersXp{14, 150, 350, true, 2}) && !idle.match);
        const auto awarded = api.Xp(812);
        CHECK(awarded.xp && (*awarded.xp == MarioStrikersXp{50, 60, 350, false, 1}) && awarded.match);
        const auto& gained = *awarded.match;
        CHECK(gained.status == "awarded" && !gained.Pending() && gained.gained == 230 && gained.match == 30
              && gained.goals == 100 && gained.win == 50 && gained.boost == 180 && gained.reduction == -230
              && gained.daily_bonus == 100 && gained.reason.empty() && gained.level_before == 49
              && gained.level_after == 50 && gained.LevelUp());
        CHECK((gained.reduced_by == std::vector<std::string>{"same_opponent", "quick_match"}));
        CHECK(gained.title && gained.title->code == "xp-level-50" && gained.title->title == "WARMED UP"
              && gained.title->title_style == "plain");
        const auto pending = api.Xp(813);
        CHECK(pending.xp && pending.match && pending.match->Pending() && !pending.match->LevelUp());
        const auto none = api.Xp(814);
        CHECK(none.xp && none.xp->level == 999 && !none.xp->for_level && none.match && none.match->status == "none"
              && none.match->reason == "forfeit" && !none.match->title && !none.match->LevelUp());
        CHECK((api.Xp(815) == MarioStrikersXpAnswer{}));
        try
        {
            api.Xp();
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 503 && e.Code() == "unavailable" && !e.SignedOut());
        }
    }
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[1].body == R"({"name":"Nel\"ly"})" && sent[1].content_type == "application/json"
              && sent[1].authorization.empty());
        CHECK(sent[2].body == R"({"opponent":"sam","rule_set":2,"uneven":true})" && sent[2].authorization == "Bearer t0k3n");
        CHECK(sent[3].body == R"({"profile_id":1000000000,"rules_hash":"abc"})");
        CHECK(sent[4].body == R"({"games":[{"my_score":3,"opponent_score":1,"my_captain":"mario",)"
                              R"("opponent_captain":"bowser","stadium":"the_palace","my_stats":{"shots_on_goal":12,)"
                              R"("skillshots":3,"hits":9,"steals":4,"mega_strikes":2,"mega_strike_goals":1,)"
                              R"("possession":6150},"opponent_stats":{"shots_on_goal":0,"skillshots":0,"hits":0,)"
                              R"("steals":0,"mega_strikes":0,"mega_strike_goals":0,"possession":0}},)"
                              R"({"my_score":1,"opponent_score":0,)"
                              R"("my_captain":"mario","opponent_captain":"bowser","stadium":"vice",)"
                              R"("interrupted":true,"played":0.400}]})");
        CHECK(sent[5].body == R"({"uneven":true})");
        CHECK(sent[6].body.empty() && sent[6].content_type.empty());
        CHECK(sent[9].body == R"({"opponent_id":8,"rule_set":2,"discord_friend":true,"uneven":true})");
        CHECK(sent[10].body == R"({"ready":true})");
        CHECK(sent[11].body == R"({"uneven":true})");
        CHECK(sent[14].body == R"({"player_id":8})" && sent[14].content_type == "application/json");
        CHECK(sent[15].body == R"({"name":"b\"o"})");
        CHECK(sent[16].authorization == "Bearer t0k3n" && sent[16].activity == "game" && sent[15].activity.empty());
        CHECK(sent[16].match_kind.empty() && sent[17].activity == "match" && sent[17].match_kind == "ranked");
        CHECK(sent[16].game.empty() && sent[17].game == "R4QP" && sent[18].game.empty());
        CHECK(sent[16].ranked_search.empty() && sent[17].ranked_search == "1380122626 12345"
              && sent[18].ranked_search == "1380122626 0");
        CHECK(sent[16].screen == "online" && sent[16].set_game.empty() && sent[15].screen.empty());
        CHECK(sent[17].screen.empty() && sent[17].set_game == "2");
        CHECK(sent[18].body == R"({"body":"yo \"x\""})");
        CHECK(sent[19].body == R"({"code":"c0de","code_verifier":"v","redirect_uri":"http://127.0.0.1:5000/callback"})");
        CHECK(sent[20].body == R"({"refresh_token":"old"})");
        CHECK(sent[21].body == R"({"ids":["41771983423143937","123"]})");
        CHECK(sent[22].body.empty() && sent[22].authorization == "Bearer t0k3n");
        CHECK(sent[25].body == R"({"available":true})" && sent[25].content_type == "application/json");
        CHECK(sent[26].body == R"({"profile_id":1000000004})" && sent[27].body.empty());
        const std::size_t picks = sent.size() - 9; // before the six of the XP
        CHECK(sent[picks - 1].body.empty());
        CHECK(sent[picks].body == R"({"discord_access_token":"a\"ccess","title":"three-ghosts"})");
        CHECK(sent[picks + 1].body == R"({"discord_access_token":"access","title":""})");
        CHECK(sent[picks + 2].body == R"({"refresh_token":"kept"})");
    }

    // Unencrypted only for addresses ProfileServerAddress lets through.
    HttpRequest request;
    request.url = "http://127.0.0.1:1/";
    try
    {
        HttpGet(request);
        CHECK(false);
    }
    catch (const HttpError& e)
    {
        CHECK(std::string(e.what()).find("Only https") != std::string::npos);
    }
}

// Players without Discord: a Mii sign-in by a profile name (refused while
// the server takes no more), the account it gives, and connecting Discord
// to it later with the session, which a Discord account with a profile of
// its own refuses.
void MiiAccounts()
{
    if (!HttpUnavailable().empty()) return;
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/server", 200, R"({"version":"1.2.4","sign_in":{"discord":true,"test":false,"mii":true}})"},
        {"POST /api/v1/sign-in/mii", 429, R"({"error":"too many new players from here: try again in an hour"})"},
        {"POST /api/v1/sign-in/mii", 400, R"({"error":"a name has 1 to 32 characters, without control characters"})"},
        {"POST /api/v1/sign-in/mii", 200,
         R"({"status":"signed_in","token":"m0","player":{"id":10,"name":"Al","account":"mii","friend_code":null,)"
         R"("discord_id":null,"wfc":[]}})"},
        {"POST /api/v1/sign-in/mii", 200,
         R"({"token":"m1","player":{"id":11,"name":"Bob the Builder","account":"mii","wfc":[]}})"},
        {"GET /api/v1/me", 200,
         R"({"id":11,"name":"Bob the Builder","account":"mii","friend_code":"0868-9934-5920",)"
         R"("wfc":[{"profile_id":1000000000,"game":"R4QE","friend_code":"0868-9934-5920","mii":"Bob"}]})"},
        {"POST /api/v1/sign-in", 200,
         R"({"id":"up-1","code":"K7Q2","url":"http://127.0.0.1/sign-in/up-1","expires_in":600,"poll_interval":2,)"
         R"("link":true})"},
        {"GET /api/v1/sign-in/up-1", 409, R"({"error":"this Discord account already has a Recharged profile"})"},
        {"GET /api/v1/sign-in/up-1", 200, R"({"status":"refused","message":"Discord said no"})"},
        {"GET /api/v1/sign-in/up-1", 200,
         R"({"status":"signed_in","token":"m2","player":{"id":11,"name":"Bob","discord":"bob","account":"discord"}})"},
        {"GET /api/v1/me", 200, R"({"id":7,"name":"Nelly","discord":"nelly","test":false})"},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url());
        const auto info = api.Info();
        CHECK(info.mii && info.discord && !info.test);
        try
        {
            api.MiiSignIn("Bob the Builder");
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 429 && !e.SignedOut()
                  && std::string(e.what()) == "Too many new players from here: try again in an hour");
        }
        try
        {
            api.MiiSignIn("x\x01");
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 400);
        }
        const auto first = api.MiiSignIn("Al");
        CHECK(first.status == SignInResult::Status::SignedIn && first.token == "m0" && first.player.MiiAccount()
              && first.player.friend_code.empty() && first.player.discord_id.empty());
        const auto signed_in = api.MiiSignIn("Bob the Builder");
        CHECK(signed_in.status == SignInResult::Status::SignedIn && signed_in.token == "m1"
              && signed_in.player.id == 11 && signed_in.player.MiiAccount() && !signed_in.player.test
              && signed_in.player.discord.empty() && !signed_in.discord);
        api.SetToken(signed_in.token);
        const auto me = api.Me();
        CHECK(me.MiiAccount() && me.friend_code == "0868-9934-5920" && me.wfc.size() == 1 && me.wfc[0].mii == "Bob");
        // Connecting Discord: the sign-in with the Mii player's session.
        const auto start = api.StartSignIn();
        CHECK(start.id == "up-1" && start.code == "K7Q2" && start.link);
        const auto taken = api.PollSignIn(start.id);
        CHECK(taken.status == SignInResult::Status::Refused
              && taken.message == "This Discord account already has a Recharged profile");
        const auto refused = api.PollSignIn(start.id);
        CHECK(refused.status == SignInResult::Status::Refused && refused.message == "Discord said no");
        const auto connected = api.PollSignIn(start.id);
        CHECK(connected.status == SignInResult::Status::SignedIn && connected.token == "m2"
              && connected.player.account == "discord" && !connected.player.MiiAccount());
        // Servers before Mii accounts say nothing of the account.
        const auto older = api.Me();
        CHECK(older.account.empty() && !older.MiiAccount() && older.friend_code.empty());
    }
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[1].body == R"({"name":"Bob the Builder"})" && sent[1].content_type == "application/json"
              && sent[1].authorization.empty());
        CHECK(sent[2].body == R"({"name":"x\u0001"})");
        CHECK(sent[4].authorization.empty() && sent[5].authorization == "Bearer m1");
        CHECK(sent[6].body == "{}" && sent[6].authorization == "Bearer m1");
        CHECK(sent[7].authorization == "Bearer m1");
    }
}

// One profile per player (servers from 1.3.0): what a sign-in says about the
// profile, signing in from the game save, its name, face and Discord, and what
// brings it back on a fresh install.
void Profiles()
{
    ProfileServerInfo info;
    info.version = "1.3.0";
    CHECK(info.Profiles() && info.AtLeast(1, 2, 29) && !info.AtLeast(1, 3, 1) && info.AtLeast(0, 9, 9));
    info.version = "1.2.29";
    CHECK(!info.Profiles());
    info.version = "2.0";
    CHECK(info.Profiles());
    info.version = "";
    CHECK(!info.Profiles());
    if (!HttpUnavailable().empty()) return;
    const std::string player = R"({"id":7,"name":"Anosch","account":"mii","friend_code":"0868-9934-5920"})";
    const std::string slot(0xB10, 'S');
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/sign-in/abc", 200,
         R"({"status":"signed_in","token":"t1","player":)" + player + R"(,"created":true})"},
        {"GET /api/v1/sign-in/def", 200,
         R"({"status":"discord_has_profile","player":)" + player + R"(,"takeover":"tk"})"},
        {"POST /api/v1/sign-in/save", 200, R"({"status":"signed_in","token":"t2","player":)" + player + "}"},
        {"POST /api/v1/sign-in/take-over", 200,
         R"({"status":"signed_in","token":"t3","player":)" + player + R"(,"welcome_back":true})"},
        {"GET /api/v1/names?name=Nelly%20B.%C3%A9", 200, R"({"name":"Nelly B.é","free":true})"},
        {"PUT /api/v1/me/name", 409, R"({"error":"that name is taken: choose another one"})"},
        {"PUT /api/v1/me/mii", 200, player},
        {"DELETE /api/v1/me/discord", 200, player},
        {"POST /api/v1/me/take-over-save", 200, player},
        {"GET /api/v1/me/restore", 200,
         R"({"mii":")" + Base64Encode(std::string(74, 'm')) + R"(","slots":[{"profile_id":1000000000,"game":"R4QE",)"
             R"("friend_code":"0868-9934-5920","data":")" + Base64Encode(slot) + R"("},{"profile_id":0,"data":"AA=="}]})"},
        {"POST /api/v1/me/miis", 200, R"({"stored":1,"slots":1})"},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url(), "session");
        const auto created = api.PollSignIn("abc");
        CHECK(created.status == SignInResult::Status::SignedIn && created.created && !created.welcome_back);
        const auto asked = api.PollSignIn("def");
        CHECK(asked.status == SignInResult::Status::DiscordHasProfile && asked.takeover == "tk"
              && asked.player.name == "Anosch");
        CHECK(api.SaveSignIn(0x123456789ABull, "R4QE24qnjff").token == "t2");
        const auto back = api.TakeOver("tk");
        CHECK(back.token == "t3" && back.welcome_back);
        CHECK(api.NameFree("Nelly B.\xC3\xA9"));
        try
        {
            api.Rename("Kiki");
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 409 && std::string(e.what()) == "That name is taken: choose another one");
        }
        CHECK(api.ChooseMii(std::string(74, '\x07')).name == "Anosch");
        CHECK(api.DisconnectDiscord().id == 7);
        CHECK(api.TakeOverSave(5, "R4QPaaaaaaa").id == 7);
        const auto restore = api.Restore();
        CHECK(restore.mii.size() == 74 && restore.slots.size() == 1);
        if (restore.slots.size() == 1)
            CHECK(restore.slots[0].profile_id == 1000000000 && restore.slots[0].game == "R4QE"
                  && restore.slots[0].bytes == slot);
        CHECK(api.UploadMiis({{1000000000, std::string(74, 'r'), slot}, {1000000001, std::string(74, 'q'), {}}})
              == 1);
    }
    CHECK(sent.size() == exchanges.size());
    for (const auto& one : sent) CHECK(one.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[2].body == R"({"user_id":1250999896491,"gsbrcd":"R4QE24qnjff"})");
        CHECK(sent[3].body == R"({"takeover":"tk"})");
        CHECK(sent[5].body == R"({"name":"Kiki"})" && sent[5].authorization == "Bearer session");
        CHECK(sent[6].body == R"({"data":")" + Base64Encode(std::string(74, '\x07')) + "\"}");
        CHECK(sent[8].body == R"({"user_id":5,"gsbrcd":"R4QPaaaaaaa"})");
        CHECK(sent[10].body
              == R"({"miis":[{"profile_id":1000000000,"data":")" + Base64Encode(std::string(74, 'r')) + R"(","slot":")"
                  + Base64Encode(slot) + R"("},{"profile_id":1000000001,"data":")" + Base64Encode(std::string(74, 'q'))
                  + R"("}]})");
    }
}

// Signed out: which of the game save's Miis play for a profile already.
void KnownWfc()
{
    if (!HttpUnavailable().empty()) return;
    const std::vector<Exchange> exchanges{
        {"POST /api/v1/sign-in/wfc/known", 200,
         R"({"profiles":[{"profile_id":1000000000,"sign_in":"game"},{"profile_id":1000000002,"sign_in":"discord"},)"
         R"({"profile_id":-4,"sign_in":"game"}]})"},
        {"POST /api/v1/sign-in/wfc/known", 404, R"({"error":"not found"})"},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url());
        const auto known = api.KnownWfc({1000000000u, 1000000001u, 1000000002u});
        CHECK(known.size() == 2);
        if (known.size() == 2)
            CHECK(known[0].first == 1000000000u && known[0].second == "game" && known[1].first == 1000000002u
                  && known[1].second == "discord");
        try
        {
            api.KnownWfc({7u});
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 404);
        }
    }
    CHECK(sent.size() == exchanges.size());
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[0].body == R"({"profile_ids":[1000000000,1000000001,1000000002]})"
              && sent[0].authorization.empty());
        CHECK(sent[1].body == R"({"profile_ids":[7]})");
    }
}

// The game's online panel with the Discord friends the launcher gave it: they
// are looked up with the lists, in parts as large as the server takes; a
// failed lookup keeps the last list, fails nothing else and is logged once.
void FeedDiscordFriends()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    std::string off;
    CHECK(!OnlinePanelFeed::Start("", "unused.session", "", {"1"}, {}, &off) && !off.empty());
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-feed-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto session = ProfileSessionFile(folder, "feed.ini");
    SaveProfileSession(session, {"http://127.0.0.1:1", "t0k3n", "Nelly"});
    off.clear();
    CHECK(!OnlinePanelFeed::Start("http://127.0.0.1:2", session, "", {"1"}, {}, &off) && !off.empty());

    std::vector<std::string> ids;
    for (int i = 0; i < 250; ++i) ids.push_back(std::to_string(900000000000000000LL + i));
    const std::string me = R"({"id":7,"name":"Nelly","discord":"nelly","discord_id":"80351110224678912"})";
    const std::string lists = R"({"recent":[],"friends":[{"id":9,"name":"Zed","online":false,"friend":true}]})";
    const std::string none = R"({"match":null})";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/leaderboard", 404, R"({"error":"not found"})"},
        {"GET /api/v1/players", 200, lists},
        {"POST /api/v1/players/discord", 200,
         R"({"players":[{"id":9,"name":"Zed","online":false,"discord_id":"900000000000000003"}]})"},
        {"POST /api/v1/players/discord", 200,
         R"({"players":[{"id":8,"name":"Sam","online":true,"busy":false,"activity":"game",)"
         R"("discord_id":"900000000000000210"}]})"},
        {"GET /api/v1/matches/current", 200, none},
        // A server without parties: not asked again.
        {"GET /api/v1/party", 404, R"({"error":"not found"})"},
        {"GET /api/v1/rules", 200,
         R"({"rule_sets":[{"id":2,"name":"Competitive","rules":{"tweaks":[],"skill":"rookie","limit":"time",)"
         R"("time":180,"goals":5,"games":3,"stadium":"random"},"hash":"abc","official":true}]})"},
        {"GET /api/v1/server", 200,
         R"({"version":"1.2.1","sign_in":{"discord":true,"test":false},"ranked_needs_discord":true})"},
        // Nor one without stadium preferences.
        {"GET /api/v1/me/stadiums", 404, R"({"error":"not found"})"},
        // The next two asks: the lookup fails, the lists don't.
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, lists},
        {"POST /api/v1/players/discord", 500, R"({"error":"down for a moment"})"},
        {"GET /api/v1/matches/current", 200, none},
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, lists},
        {"POST /api/v1/players/discord", 500, R"({"error":"still down"})"},
        {"GET /api/v1/matches/current", 200, none},
    };
    std::vector<Sent> sent;
    std::mutex log_mutex;
    std::vector<std::string> logs;
    OnlinePanelFeed::Snapshot first, last;
    {
        Server server(exchanges, sent);
        SaveProfileSession(session, {server.Url(), "t0k3n", "Nelly"});
        auto feed = OnlinePanelFeed::Start(
            server.Url(), session, "", ids,
            [&](const std::string& text) {
                std::lock_guard<std::mutex> lock(log_mutex);
                logs.push_back(text);
            },
            &off);
        CHECK(feed != nullptr);
        if (feed)
        {
            feed->SetOpen(true);
            const auto deadline = std::chrono::steady_clock::now() + 30s;
            while (std::chrono::steady_clock::now() < deadline)
            {
                last = feed->Latest();
                if (last.loaded && !first.loaded) first = last;
                if (last.version >= 3) break;
                std::this_thread::sleep_for(20ms);
            }
            feed.reset();
        }
    }
    std::filesystem::remove_all(folder);

    // The first answer: both parts, online first.
    CHECK(first.loaded && first.error.empty() && first.discord_friends.size() == 2);
    if (first.discord_friends.size() == 2)
    {
        CHECK(first.discord_friends[0].id == 8 && first.discord_friends[0].online
              && first.discord_friends[0].activity == "game"
              && first.discord_friends[0].discord_id == "900000000000000210");
        CHECK(first.discord_friends[1].id == 9 && !first.discord_friends[1].online);
    }
    CHECK(first.lists.friends.size() == 1 && first.server_version == "1.2.1" && first.rule_sets.size() == 1
          && first.rule_sets[0].official);
    // The failed lookups keep that list, and the lists still come.
    CHECK(last.version == 3 && last.error.empty() && last.lists.friends.size() == 1);
    // What the server said once stays with the later answers.
    CHECK(first.ranked_needs_discord && last.ranked_needs_discord && last.server_version == "1.2.1");
    CHECK(last.discord_friends.size() == 2 && last.discord_friends[0].id == 8);
    CHECK(logs.size() == 1 && logs[0].find("Down for a moment") != std::string::npos);

    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        auto body = [&](std::size_t from, std::size_t to) {
            std::string text = "{\"ids\":[";
            for (std::size_t i = from; i < to; ++i) text += (i > from ? ",\"" : "\"") + ids[i] + "\"";
            return text + "]}";
        };
        CHECK(sent[3].body == body(0, 200) && sent[4].body == body(200, 250));
        CHECK(sent[3].authorization == "Bearer t0k3n" && sent[3].activity == "game"
              && sent[3].content_type == "application/json");
    }
}

// The panel's choice of rules: each challenge goes out with the rule set
// chosen when it was asked for (by name; one the server doesn't have: its first).
void FeedChallengeRules()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-feed-rules-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto session = ProfileSessionFile(folder, "feed.ini");
    const std::string me = R"({"id":7,"name":"Nelly","discord":"nelly"})";
    // A server before 1.3.3: who is available comes as a list, counted.
    const std::string lists = R"({"online":[],"recent":[],"friends":[],"available":[{"id":5},{"id":6}]})";
    const std::string none = R"({"match":null})";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/leaderboard", 404, R"({"error":"not found"})"},
        {"GET /api/v1/players", 200, lists},
        {"GET /api/v1/matches/current", 200, none},
        // A server without parties: not asked again.
        {"GET /api/v1/party", 404, R"({"error":"not found"})"},
        {"GET /api/v1/rules", 200,
         R"({"rule_sets":[{"id":2,"name":"Competitive","rules":{"tweaks":[],"skill":"rookie","limit":"time",)"
         R"("time":180,"goals":5,"games":3,"stadium":"random"},"hash":"abc"},)"
         R"({"id":5,"name":"Classic","rules":{"tweaks":[],"skill":"legend","limit":"time",)"
         R"("time":300,"goals":5,"games":1,"stadium":"random"},"hash":"def"}]})"},
        {"GET /api/v1/server", 200, R"({"version":"1.2.1","sign_in":{"discord":true,"test":false}})"},
        // Nor one without stadium preferences.
        {"GET /api/v1/me/stadiums", 404, R"({"error":"not found"})"},
        // By the server's Classic as it is; then by rules of the player's own.
        {"POST /api/v1/matches", 200, kSet},
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, lists},
        {"GET /api/v1/matches/current", 200, none},
        {"POST /api/v1/matches", 200, kSet},
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, lists},
        {"GET /api/v1/matches/current", 200, none},
    };
    std::vector<Sent> sent;
    std::string off;
    {
        Server server(exchanges, sent);
        SaveProfileSession(session, {server.Url(), "t0k3n", "Nelly"});
        auto feed = OnlinePanelFeed::Start(server.Url(), session, "Competitive", {}, {}, &off);
        CHECK(feed != nullptr);
        if (feed)
        {
            CHECK(feed->ChallengeRules() == "Competitive");
            const auto wait = [&](std::uint64_t version) {
                const auto deadline = std::chrono::steady_clock::now() + 30s;
                while (std::chrono::steady_clock::now() < deadline && feed->Latest().version < version)
                    std::this_thread::sleep_for(10ms);
                return feed->Latest().version >= version;
            };
            feed->SetOpen(true);
            CHECK(wait(1) && feed->Latest().rule_sets.size() == 2);
            CHECK(feed->Latest().lists.available_count == 2);
            feed->SetOpen(false); // only the actions ask now
            feed->SetChallengeRules("Classic");
            CHECK(feed->ChallengeRules() == "Classic");
            feed->Challenge(8, 5, {}, "Classic", false);
            CHECK(wait(2));
            MatchRules own = feed->Latest().rule_sets[0].rules;
            own.stadium_cheat = "field_tilt";
            feed->Challenge(9, 0, own, "Competitive (changed)", true);
            CHECK(wait(3));
            feed.reset();
        }
    }
    std::filesystem::remove_all(folder);
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[8].body == R"({"opponent_id":8,"rule_set":5,"uneven":true})");
        CHECK(sent[12].body
              == R"({"opponent_id":9,"rules":{"tweaks":[],"skill":"rookie","limit":"time","time":180,"goals":5,)"
                 R"("games":3,"stadium":"random","stadium_cheat":"field_tilt","player_cheat":"none",)"
                 R"x("powerup_cheat":"none"},"name":"Competitive (changed)","discord_friend":true,"uneven":true})x");
    }
}

// Party invites: a friend by the player's id alone; a Discord friend by the
// player's word (servers from 1.3.42), which an older server refuses as any
// stranger.
void PartyInvites()
{
    if (!HttpUnavailable().empty()) return;
    const std::string invited = R"({"id":0,"leader":1,"members":[],"guest":false,"invites":[],)"
                                R"("invites_sent":[{"to":{"id":9,"name":"Bo"},"expires_in":60}],"ended":null})";
    const std::vector<Exchange> exchanges{
        {"POST /api/v1/party/invites", 200, invited},
        {"POST /api/v1/party/invites", 200, invited},
        {"POST /api/v1/party/invites", 403, R"({"error":"Only friends.","code":"not_friends"})"},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url(), "t0k3n");
        const auto party = api.InviteToParty(8);
        CHECK(!party.InParty() && party.invites_sent.size() == 1 && party.invites_sent[0].player.id == 9);
        CHECK(api.InviteToParty(9, true).invites_sent.size() == 1);
        try
        {
            api.InviteToParty(9, true);
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 403 && e.Code() == "not_friends");
        }
    }
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[0].body == R"({"player_id":8})");
        CHECK(sent[1].body == R"({"player_id":9,"discord_friend":true})");
    }
}

// Blocked players (servers from 1.3.41): the lists name them, none from an
// older server (which can't block); a block and its end by the player's id,
// and a refusal with its code.
void Blocks()
{
    if (!HttpUnavailable().empty()) return;
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/players", 200, R"({"recent":[],"friends":[{"id":9,"name":"Bo","friend":true}]})"},
        {"GET /api/v1/players", 200, R"({"recent":[],"friends":[],"blocked":[]})"},
        {"POST /api/v1/blocks", 200, R"({"blocked":[{"id":9,"name":"Bo"}]})"},
        {"GET /api/v1/players", 200, R"({"recent":[],"friends":[],"blocked":[{"id":9,"name":"Bo"}]})"},
        {"DELETE /api/v1/blocks/9", 200, R"({"blocked":[]})"},
        {"POST /api/v1/blocks", 409, R"({"error":"not while your party's set goes on","code":"in_set"})"},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url(), "t0k3n");
        CHECK(!api.Players().blocked);
        const auto nobody = api.Players();
        CHECK(nobody.blocked && nobody.blocked->empty());
        api.BlockPlayer(9);
        const auto lists = api.Players();
        CHECK(lists.blocked && lists.blocked->size() == 1 && lists.blocked->front().id == 9
              && lists.blocked->front().name == "Bo");
        api.UnblockPlayer(9);
        try
        {
            api.BlockPlayer(9);
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 409 && e.Code() == "in_set");
        }
    }
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[2].body == R"({"player_id":9})" && sent[2].content_type == "application/json");
        CHECK(sent[4].body.empty() && sent[4].authorization == "Bearer t0k3n");
    }
}

// A friend request sent or accepted shows in the lists at once, as the
// server will list it: one sent among the requests sent (FIND A PLAYER's
// answer too), one of theirs accepted among the friends; the server's next
// answer replaces it, with nothing twice. A player the answers don't name
// changes nothing until the server says.
void FeedFriendRequests()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-feed-friends-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto session = ProfileSessionFile(folder, "feed.ini");
    const std::string me = R"({"id":7,"name":"Nelly","discord":"nelly"})";
    const std::string first = R"({"recent":[{"id":14,"name":"Nina"}],"friends":[],)"
                              R"("requests":[{"id":13,"name":"Kit","request":"received"}],"requests_sent":[]})";
    const std::string sent_one = R"({"recent":[{"id":14,"name":"Nina"}],"friends":[],)"
                                 R"("requests":[{"id":13,"name":"Kit","request":"received"}],)"
                                 R"("requests_sent":[{"id":12,"name":"Rosa","request":"sent"}]})";
    const std::string accepted = R"({"recent":[{"id":14,"name":"Nina"}],"friends":[{"id":13,"name":"Kit","friend":true}],)"
                                 R"("requests":[],"requests_sent":[{"id":12,"name":"Rosa","request":"sent"}]})";
    const std::string found = R"({"players":[{"id":12,"name":"Rosa"},{"id":13,"name":"Kit","request":"received"}]})";
    const std::string found_sent = R"({"players":[{"id":12,"name":"Rosa","request":"sent"},)"
                                   R"({"id":13,"name":"Kit","request":"received"}]})";
    const std::string none = R"({"match":null})";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/leaderboard", 404, R"({"error":"not found"})"},
        {"GET /api/v1/players", 200, first},
        {"GET /api/v1/matches/current", 200, none},
        // A server without parties: not asked again.
        {"GET /api/v1/party", 404, R"({"error":"not found"})"},
        {"GET /api/v1/rules", 200,
         R"({"rule_sets":[{"id":2,"name":"Competitive","rules":{"tweaks":[],"skill":"rookie","limit":"time",)"
         R"("time":180,"goals":5,"games":3,"stadium":"random"},"hash":"abc"}]})"},
        {"GET /api/v1/server", 200, R"({"version":"1.3.12","sign_in":{"discord":true,"test":false}})"},
        // Nor one without stadium preferences.
        {"GET /api/v1/me/stadiums", 404, R"({"error":"not found"})"},
        // FIND A PLAYER finds Rosa (and Kit, who asked the player).
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, first},
        {"GET /api/v1/players/search?q=Rosa", 200, found},
        {"GET /api/v1/matches/current", 200, none},
        // Rosa is asked.
        {"POST /api/v1/friends", 200, R"({"friends":[]})"},
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, sent_one},
        {"GET /api/v1/players/search?q=Rosa", 200, found_sent},
        {"GET /api/v1/matches/current", 200, none},
        // Kit's request accepted (the search left).
        {"POST /api/v1/friends", 200, R"({"friends":[]})"},
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, accepted},
        {"GET /api/v1/matches/current", 200, none},
        // Someone the lists don't name.
        {"POST /api/v1/friends", 200, R"({"friends":[]})"},
        {"GET /api/v1/me", 200, me},
        {"GET /api/v1/players", 200, accepted},
        {"GET /api/v1/matches/current", 200, none},
    };
    std::vector<Sent> sent;
    std::string off;
    const auto has = [](const std::vector<ProfilePlayer>& players, std::int64_t id) {
        return std::count_if(players.begin(), players.end(), [id](const ProfilePlayer& p) { return p.id == id; });
    };
    {
        Server server(exchanges, sent);
        SaveProfileSession(session, {server.Url(), "t0k3n", "Nelly"});
        auto feed = OnlinePanelFeed::Start(server.Url(), session, "", {}, {}, &off);
        CHECK(feed != nullptr);
        if (feed)
        {
            const auto wait = [&](std::uint64_t version) {
                const auto deadline = std::chrono::steady_clock::now() + 30s;
                while (std::chrono::steady_clock::now() < deadline && feed->Latest().version < version)
                    std::this_thread::sleep_for(10ms);
                return feed->Latest().version >= version;
            };
            CHECK(wait(1));
            feed->FindPlayers("Rosa");
            CHECK(wait(2) && feed->Latest().found.size() == 2);

            // Rosa, found: among the requests sent at once, the latest first.
            feed->AddFriend(12);
            auto now = feed->Latest();
            CHECK(now.version >= 3 && has(now.lists.requests_sent, 12) == 1);
            if (!now.lists.requests_sent.empty())
                CHECK(now.lists.requests_sent[0].id == 12 && now.lists.requests_sent[0].name == "Rosa"
                      && now.lists.requests_sent[0].request == "sent" && !now.lists.requests_sent[0].is_friend);
            CHECK(now.found.size() == 2 && now.found[0].request == "sent");
            CHECK(wait(4));
            now = feed->Latest();
            CHECK(has(now.lists.requests_sent, 12) == 1 && has(now.lists.requests, 13) == 1);

            // Kit's request accepted: a friend at once, no request left.
            feed->FindPlayers("");
            feed->AddFriend(13);
            now = feed->Latest();
            CHECK(now.version >= 5 && has(now.lists.friends, 13) == 1 && has(now.lists.requests, 13) == 0);
            if (!now.lists.friends.empty())
                CHECK(now.lists.friends.back().is_friend && now.lists.friends.back().request.empty());
            CHECK(wait(6));
            now = feed->Latest();
            CHECK(has(now.lists.friends, 13) == 1 && has(now.lists.requests_sent, 12) == 1);

            // Nobody the lists name: as they were until the server answers.
            feed->AddFriend(99);
            now = feed->Latest();
            CHECK(has(now.lists.requests_sent, 99) == 0 && has(now.lists.friends, 99) == 0);
            CHECK(wait(7));
            feed.reset();
        }
    }
    std::filesystem::remove_all(folder);
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[12].body == R"({"player_id":12})");
        CHECK(sent[17].body == R"({"player_id":13})");
        CHECK(sent[21].body == R"({"player_id":99})");
    }
}

// A server for a client whose calls come in no fixed order (the game host's
// worker): `answer` gets each request line ("GET /api/v1/matches/current")
// and body and gives the status and answer.
class RoutedServer
{
public:
    using Answer = std::function<std::pair<int, std::string>(const std::string& line, const std::string& body)>;
    explicit RoutedServer(Answer answer) : answer_(std::move(answer))
    {
        socket_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof address;
        if (::bind(socket_, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || ::listen(socket_, 8) != 0
            || ::getsockname(socket_, reinterpret_cast<sockaddr*>(&address), &size) != 0)
            throw std::runtime_error("the test server cannot listen");
        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { Serve(); });
    }
    ~RoutedServer()
    {
        stop_ = true;
        // A connection of its own wakes the accept.
        const int wake = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(std::uint16_t(port_));
        ::connect(wake, reinterpret_cast<sockaddr*>(&address), sizeof address);
        thread_.join();
        ::close(wake);
        ::close(socket_);
    }
    std::string Url() const { return "http://127.0.0.1:" + std::to_string(port_); }

private:
    void Serve()
    {
        while (true)
        {
            const int client = ::accept(socket_, nullptr, nullptr);
            if (client < 0 || stop_)
            {
                if (client >= 0) ::close(client);
                return;
            }
            std::string text;
            char buffer[4096];
            std::size_t headers = std::string::npos, length = 0;
            while (true)
            {
                if (headers == std::string::npos && (headers = text.find("\r\n\r\n")) != std::string::npos)
                {
                    const auto found = text.find("Content-Length: ");
                    if (found != std::string::npos && found < headers) length = std::stoul(text.substr(found + 16));
                }
                if (headers != std::string::npos && text.size() >= headers + 4 + length) break;
                const auto got = ::recv(client, buffer, sizeof buffer, 0);
                if (got <= 0) break;
                text.append(buffer, std::size_t(got));
            }
            const auto line = text.substr(0, text.find(" HTTP/1.1"));
            const auto [status, answer] =
                answer_(line, headers == std::string::npos ? std::string() : text.substr(headers + 4));
            const std::string reply = "HTTP/1.1 " + std::to_string(status)
                + " X\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(answer.size())
                + "\r\nConnection: close\r\n\r\n" + answer;
            ::send(client, reply.data(), reply.size(), 0);
            ::close(client);
        }
    }

    Answer answer_;
    std::atomic<bool> stop_{false};
    int socket_ = -1;
    int port_ = 0;
    std::thread thread_;
};

// Issue #253: PLAY ONLINE's season (its name and logo) comes from the ladder,
// which came last of all a page asked for. Now the game's first answer has it,
// before any page opens and while the rest is still on its way; it isn't asked
// for again until a page wants it and it is old. A ladder that fails costs the
// first answer nothing, and comes once a page wants it.
void FeedLeaderboard()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    const std::string ladder =
        R"({"season":{"first_day":"2026-12-01","last_day":"2026-12-31","players":0,"top":[],"you":null},)"
        R"("daily":{"first_day":"2026-12-13","last_day":"2026-12-13","players":0,"top":[],"you":null},)"
        R"("mariostrikers":{"season":{"name":"Chill Season 2026","ends_at":"2027-03-01T08:00:00.000Z"},)"
        R"("players":0,"rows":[]}})";
    for (const bool failing : {false, true})
    {
        std::mutex mutex;
        std::vector<std::string> lines;
        std::atomic<bool> hold{!failing}, down{failing};
        RoutedServer server([&](const std::string& line, const std::string&) -> std::pair<int, std::string> {
            {
                std::lock_guard<std::mutex> lock(mutex);
                lines.push_back(line);
            }
            if (line == "GET /api/v1/me") return {200, R"({"id":7,"name":"Nelly","discord":"nelly"})"};
            if (line == "GET /api/v1/leaderboard")
                return down ? std::pair<int, std::string>{500, R"({"error":"down"})"} : std::pair{200, ladder};
            if (line == "GET /api/v1/players")
            {
                for (int i = 0; hold && i < 1000; ++i) std::this_thread::sleep_for(10ms);
                return {200, R"({"recent":[],"friends":[{"id":9,"name":"Zed","friend":true}]})"};
            }
            if (line == "GET /api/v1/matches/current") return {200, R"({"match":null})"};
            if (line == "GET /api/v1/rules") return {200, R"({"rule_sets":[]})"};
            if (line == "GET /api/v1/server") return {200, R"({"version":"1.3.29","sign_in":{"discord":true,"test":false}})"};
            return {404, R"({"error":"not here"})"};
        });
        const auto count = [&](const std::string& line) {
            std::lock_guard<std::mutex> lock(mutex);
            return std::count(lines.begin(), lines.end(), line);
        };
        const auto folder = std::filesystem::temp_directory_path()
            / ("recharged-feed-ladder-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::remove_all(folder);
        const auto session = ProfileSessionFile(folder, "feed.ini");
        SaveProfileSession(session, {server.Url(), "t0k3n", "Nelly"});
        std::string off;
        auto feed = OnlinePanelFeed::Start(server.Url(), session, "", {}, {}, &off);
        CHECK(feed != nullptr);
        if (feed)
        {
            const auto wait = [&](auto done) {
                const auto deadline = std::chrono::steady_clock::now() + 5s;
                while (std::chrono::steady_clock::now() < deadline && !done(feed->Latest()))
                    std::this_thread::sleep_for(5ms);
                return done(feed->Latest());
            };
            const auto season = [](const OnlinePanelFeed::Snapshot& s) {
                return s.leaderboard && s.leaderboard->mariostrikers
                    && s.leaderboard->mariostrikers->season == "Chill Season 2026";
            };
            if (!failing)
            {
                // The lists are held back: the ladder is there without them.
                CHECK(wait(season));
                CHECK(!feed->Latest().loaded && feed->Latest().version == 0);
                hold = false;
            }
            CHECK(wait([](const auto& s) { return s.loaded; }));
            CHECK(feed->Latest().error.empty() && feed->Latest().lists.friends.size() == 1);
            CHECK(season(feed->Latest()) == !failing);
            CHECK(count("GET /api/v1/leaderboard") == 1);
            // A page wants it: there already, or asked for now.
            down = false;
            const auto before = feed->Latest().version;
            feed->SetOpen(true);
            feed->WantLeaderboard(true);
            CHECK(wait([&](const auto& s) { return s.version > before && season(s); }));
            CHECK(count("GET /api/v1/leaderboard") == (failing ? 2 : 1));
            feed.reset();
        }
        hold = false;
        std::filesystem::remove_all(folder);
    }
}

// Issue #230: a set's games meet in RANKED but the presence snapshot leaves
// them out of `ranked` (they are unranked). The game host still counts the
// set's series, reports it and ends the set as played, at once, not only
// after its 20 seconds' wait as a set without a game.
void HostCountsSetSeries()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    const std::string set = R"({"id":860,"state":"accepted","side":"challenged","opponent":{"id":8,"name":"BKXO",)"
                            R"("wfc":[{"profile_id":1000000001,"game":"R4QP","friend_code":"0868-9934-5920",)"
                            R"("mii":"B"}]},"rule_set":"Competitive","rules":{"tweaks":["no_mega_strikes"],)"
                            R"("skill":"rookie","limit":"time","time":180,"goals":5,"games":3,"stadium":"random"},)"
                            R"("rules_hash":"abc","paired":true,"reported":false,"winner":null,"games":[],)"
                            R"("created_at":1,"stage":"go","you_ready":true,"opponent_ready":true,)"
                            R"("opponent_online":true,"go_at":1792771200,"first_pick":"opponent"})";
    std::string finished = set;
    finished.replace(finished.find(R"("state":"accepted")"), 18, R"("state":"finished")");
    finished.replace(finished.find(R"("winner":null)"), 13, R"("winner":"you")");
    std::mutex mutex;
    std::vector<std::string> reports, said;
    RoutedServer server([&](const std::string& line, const std::string& body) -> std::pair<int, std::string> {
        std::lock_guard<std::mutex> lock(mutex);
        if (line == "GET /api/v1/matches/current")
            return {200, "{\"match\":" + (reports.empty() ? set : finished) + "}"};
        if (line == "POST /api/v1/matches/860/report")
        {
            reports.push_back(body);
            return {200, finished};
        }
        return {404, R"({"error":"not here"})"};
    });
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-host-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto session = ProfileSessionFile(folder, "host.ini");
    SaveProfileSession(session, {server.Url(), "t0k3n", "Virt"});
    {
        std::string off;
        auto host = CompetitiveHost::Start(
            server.Url(), session,
            [&](const std::string& text) {
                std::lock_guard<std::mutex> lock(mutex);
                said.push_back(text);
            },
            &off);
        CHECK(host && off.empty());
        if (!host)
        {
            std::filesystem::remove_all(folder);
            return;
        }
        auto saw = [&](const std::string& part) {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& text : said)
                if (text.find(part) != std::string::npos) return true;
            return false;
        };
        for (int wait = 0; wait < 100 && !saw("match 860 against BKXO"); ++wait) std::this_thread::sleep_for(20ms);
        CHECK(saw("match 860 against BKXO"));
        host->PlaySet(860);

        // The set's game, as the module and the presence snapshot give it.
        ChargedWfcSnapshot wfc{};
        wfc.competitive = 1;
        wfc.set_stage = CHARGED_SET_PLAYING;
        wfc.set_popup = -1;
        wfc.competitive_setups = 1;
        wfc.competitive_games = 3;
        wfc.local_side = 0;
        wfc.ranked_online = 1;
        ChargedPresenceSnapshot game{};
        for (int& scene : game.scenes) scene = -2;
        game.mode = 0;
        game.online = 1;
        game.ranked = 0; // a set's game (presence_snapshot.cpp)
        game.in_match = 1;
        game.teams[0] = 0; // mario
        game.teams[1] = 1; // bowser
        game.stadium = 2;
        game.human_sides = 3;
        std::optional<ChargedCompetitiveRules> rules;
        auto step = [&](int state, int home, int away) {
            game.game_state = state;
            game.scores[0] = home;
            game.scores[1] = away;
            host->Observe(wfc, &game, rules);
        };
        constexpr int kPreGame = 0, kEnd = 3, kPlay = 5;
        step(kPreGame, 0, 0);
        step(kPlay, 4, 2);
        step(kEnd, 10, 6);
        const auto status = host->CurrentSet();
        CHECK(status && status->opponent == "BKXO" && status->won == 1 && status->lost == 0);
        step(kPreGame, 0, 0);
        step(kPlay, 7, 1);
        step(kEnd, 10, 4);
        // Back from the match.
        game.in_match = 0;
        game.game_state = -1;
        wfc.set_stage = CHARGED_SET_OVER;
        host->Observe(wfc, &game, rules);

        std::optional<CompetitiveHost::SetEnd> end;
        for (int wait = 0; wait < 250 && !end; ++wait)
        {
            std::this_thread::sleep_for(20ms);
            end = host->TakeSetEnd();
        }
        CHECK(end && end->match == 860 && end->how == CompetitiveHost::SetEnd::How::Over && end->won == 2
              && end->lost == 0 && end->games == 3);
    }
    std::filesystem::remove_all(folder);
    std::lock_guard<std::mutex> lock(mutex);
    CHECK(reports.size() == 1);
    if (reports.size() == 1)
        CHECK(reports[0]
              == R"({"games":[{"my_score":10,"opponent_score":6,"my_captain":"mario","opponent_captain":"bowser",)"
                 R"("stadium":")"
                     + StadiumKey(2) + R"("},{"my_score":10,"opponent_score":4,"my_captain":"mario",)"
                     + R"("opponent_captain":"bowser","stadium":")" + StadiumKey(2) + R"("}]})");
}
#endif
} // namespace

// Tournaments: the list, a page with its bracket and the player's place,
// joining, READY with its match, and a player without Discord refused.
void Tournaments()
{
    if (!HttpUnavailable().empty()) return;
    const std::string tournament = R"({"id":4,"name":"Recharged Cup","organizer":null,"format":"double",)"
                                   R"("state":"running","rule_set":"Competitive","rules":{"tweaks":[],"skill":"rookie",)"
                                   R"("limit":"goals","time":180,"goals":10,"games":3,"stadium":"random"},"best_of":3,)"
                                   R"("semifinals_best_of":5,"finals_best_of":5,"max_entrants":null,"entrants":2,)"
                                   R"("registration_ends_at":1795000000,"starts_at":1795003600,)"
                                   R"("created_at":1,"started_at":2,"ended_at":null})";
    const std::string page = R"({"tournament":)" + tournament
        + R"(,"entrants":[{"player":{"id":7,"name":"Mario","account":"discord"},"seed":0,"dropped":false,)"
          R"("place":null},{"player":{"id":8,"name":"Bowser","account":"discord"},"seed":1,"dropped":false,)"
          R"("place":null}],"sets":[{"id":30,"index":0,"side":"winners","round":1,"position":0,"games":5,)"
          R"("state":"ready","home":7,"away":8,"winner":null,"decided_by":null,"home_wins":null,)"
          R"("from":[{"seed":0},{"seed":1}],)"
          R"("away_wins":null,"match":null,"game_home":8,"played":[{"home_captain":"mario","away_captain":)"
          R"("bowser","home_score":3,"away_score":10,"stadium":"the_palace","interrupted":false,)"
          R"("home_stats":{"shots_on_goal":5,"skillshots":1,"hits":7,"steals":2,"mega_strikes":0,)"
          R"("mega_strike_goals":0,"possession":4210},"away_stats":{"shots_on_goal":14,"skillshots":4,)"
          R"("hits":3,"steals":6,"mega_strikes":2,"mega_strike_goals":2,"possession":5790}},)"
          R"({"home_captain":"bowser","away_captain":"mario","home_score":1,"away_score":0,"stadium":null,)"
          R"("interrupted":false,"home_stats":null,"away_stats":null}]},)"
          R"({"id":31,"index":1,"side":"grand_final","round":1,"position":0,)"
          R"("games":5,"state":"pending","home":null,"away":null,"winner":null,"decided_by":null,)"
          R"("from":[{"winner":30},{"loser":30}],)"
          R"("home_wins":null,"away_wins":null,"match":null}],"me":{"player":7,"entrant":true,"eligible":true,)"
          R"("reason":null,"dropped":false,"place":null,"set":30},"poll_interval":5})";
    const std::string made = R"({"match":{"id":12,"state":"accepted","side":"challenger","opponent":{"id":8,)"
                             R"("name":"Bowser"},"rule_set":"Competitive","rules":{"tweaks":[],"skill":"rookie",)"
                             R"("limit":"goals","time":180,"goals":10,"games":5,"stadium":"random"},)"
                             R"("rules_hash":"h","stage":"open","you_ready":true,"opponent_ready":false,)"
                             R"("tournament":{"id":4,"name":"Recharged Cup","set":30,"side":"winners","round":1,)"
                             R"("games":5,"home_wins":0,"away_wins":1,"won":0,"lost":1,"state":"ready",)"
                             R"("winner":null,"home":"you"}}})";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/tournaments", 200, R"({"tournaments":[)" + tournament.substr(0, tournament.size() - 1)
                                             + R"(,"joined":true}]})"},
        {"GET /api/v1/tournaments/4", 200, page},
        {"POST /api/v1/tournaments/4/join", 403, R"({"error":"discord_required","message":"connect Discord"})"},
        {"POST /api/v1/tournaments/4/sets/30/ready", 200, made},
        {"POST /api/v1/tournaments/4/sets/30/ready", 200, R"({"match":null})"},
        {"DELETE /api/v1/tournaments/4/join", 200, page},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url(), "t1");
        const auto listed = api.Tournaments();
        CHECK(listed.size() == 1 && listed[0].id == 4 && listed[0].name == "Recharged Cup"
              && listed[0].format == "double" && listed[0].state == "running" && listed[0].joined
              && listed[0].best_of == 3 && listed[0].semifinals_best_of == 5 && listed[0].finals_best_of == 5 && listed[0].max_entrants == 0
              && listed[0].entrants == 2 && listed[0].rules.goals == 10 && listed[0].started_at == 2
              && listed[0].ended_at == 0 && listed[0].registration_ends_at == 1795000000
              && listed[0].starts_at == 1795003600);
        const auto shown = api.Tournament(4);
        CHECK(shown.entrants.size() == 2 && shown.entrants[1].player.name == "Bowser" && shown.entrants[1].seed == 1
              && shown.entrants[0].place == 0);
        CHECK(shown.sets.size() == 2 && shown.sets[0].state == "ready" && shown.sets[0].home == 7
              && shown.sets[0].away == 8 && shown.sets[0].games == 5 && shown.sets[0].home_wins == -1
              && shown.sets[0].match == 0 && shown.sets[1].home == 0 && shown.sets[1].side == "grand_final"
              && shown.sets[0].game_home == 8 && shown.sets[1].game_home == 0);
        CHECK(shown.sets[0].played.size() == 2 && shown.sets[0].played[0].home_captain == "mario"
              && shown.sets[0].played[0].away_captain == "bowser" && shown.sets[0].played[0].home_score == 3
              && shown.sets[0].played[0].away_score == 10 && !shown.sets[0].played[0].interrupted
              && shown.sets[1].played.empty());
        // Its stats; none for a game reported without them.
        if (shown.sets[0].played.size() == 2)
        {
            const auto& stats = shown.sets[0].played[0];
            CHECK(stats.home_stats && stats.away_stats && stats.home_stats->shots_on_goal == 5
                  && stats.home_stats->possession == 4210 && stats.away_stats->mega_strikes == 2
                  && stats.away_stats->mega_strike_goals == 2 && stats.away_stats->steals == 6);
            CHECK(!shown.sets[0].played[1].home_stats && !shown.sets[0].played[1].away_stats);
        }
        using Kind = TournamentFrom::Kind;
        CHECK(shown.sets[0].from[1].kind == Kind::Seed && shown.sets[0].from[1].value == 1
              && shown.sets[1].from[0].kind == Kind::Winner && shown.sets[1].from[1].kind == Kind::Loser
              && shown.sets[1].from[1].value == 30);
        CHECK(shown.me && shown.me->entrant && shown.me->eligible && shown.me->set == 30 && shown.me->reason.empty());
        CHECK(shown.Set(30) == &shown.sets[0] && !shown.Set(99) && shown.Entrant(8) == &shown.entrants[1]);
        CHECK(shown.poll_interval == 5);
        try
        {
            api.JoinTournament(4);
            CHECK(false);
        }
        catch (const ProfileError& e)
        {
            CHECK(e.Status() == 403);
        }
        const auto match = api.TournamentReady(4, 30, true);
        CHECK(match && match->id == 12 && match->stage == "open" && match->rules.games == 5
              && match->tournament.id == 4 && match->tournament.set == 30 && match->tournament.name == "Recharged Cup"
              && match->tournament.side == "winners" && match->tournament.round == 1 && match->tournament.games == 5
              && match->tournament.won == 0 && match->tournament.lost == 1 && match->tournament.state == "ready"
              && match->tournament.winner.empty() && match->tournament.home == "you");
        CHECK(!api.TournamentReady(4, 30, false));
        CHECK(api.LeaveTournament(4).tournament.id == 4);
    }
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
    {
        CHECK(sent[0].authorization == "Bearer t1");
        CHECK(sent[3].body == R"({"ready":true})" && sent[4].body == R"({"ready":false})");
        CHECK(sent[5].body.empty());
    }
    // A set's match from a server without tournaments has none.
    CHECK(ParseJson(kSet)["tournament"].IsNull());
}

// A set's turn (servers from 1.3.3): who drafts first and picked the
// stadium, for the module; a rematch or its accept by the player whose turn
// it is sends their stadium.
void Turns()
{
    ProfileMatch match;
    CHECK(FirstPickOf(match) == -1);
    match.first_pick = "you";
    CHECK(FirstPickOf(match) == 1);
    match.first_pick = "opponent";
    CHECK(FirstPickOf(match) == 0);
    // A tournament's set: its bracket gives the side.
    match.tournament.id = 4;
    CHECK(FirstPickOf(match) == -1);
    MatchRules rules;
    rules.skill = "rookie";
    rules.limit = "time";
    rules.time = 180;
    rules.goals = 5;
    rules.games = 3;
    rules.stadium = "random";
    const auto module = ModuleRules(rules, ProfilePlayer{});
    CHECK(module && module->first_pick == -1);
#ifndef _WIN32
    if (!HttpUnavailable().empty()) return;
    // Its rules still name Defence priority (issue #256): played without it.
    const std::string rematch = R"({"id":13,"state":"challenged","side":"challenger","opponent":{"id":8,)"
                                R"("name":"Bowser"},"rule_set":"Competitive",)"
                                R"("rules":{"tweaks":["fair_ball_contests","fast_terrain"],"skill":"rookie",)"
                                R"("limit":"time","time":180,"goals":5,"games":3,"stadium":"the_palace"},)"
                                R"("rules_hash":"h","stage":"invited","rematch_of":12,"first_pick":"you"})";
    const std::vector<Exchange> exchanges{
        {"POST /api/v1/matches/12/rematch", 200, rematch},
        {"POST /api/v1/matches/14/accept", 200, rematch},
        {"POST /api/v1/matches/15/rematch", 200, rematch},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url());
        const auto asked = api.Rematch(12, "the_palace");
        CHECK(asked.first_pick == "you" && asked.rematch_of == 12 && asked.rules.stadium == "the_palace");
        CHECK(asked.rules.tweaks == std::vector<std::string>{"fast_terrain"}
              && ModuleRules(asked.rules, ProfilePlayer{}));
        CHECK(FirstPickOf(asked) == 1);
        api.Accept(14, "random");
        // Not the player's turn: the ended set's stadium stays.
        api.Rematch(15);
    }
    CHECK(sent.size() == 3);
    if (sent.size() == 3)
        CHECK(sent[0].body == R"({"stadium":"the_palace","uneven":true})"
              && sent[1].body == R"({"stadium":"random","uneven":true})" && sent[2].body == R"({"uneven":true})");
#endif
}

// A set anyone may watch (issue #282, servers from 1.3.49): the player's word
// goes with a challenge, a rematch and their answers, only when they give it;
// a set says whether it is one.
void ViewableSets()
{
#ifndef _WIN32
    if (!HttpUnavailable().empty()) return;
    const std::string viewable = R"({"id":13,"state":"challenged","side":"challenged","opponent":{"id":8,)"
                                 R"("name":"Bowser"},"rule_set":"Competitive","rules":{"games":3},)"
                                 R"("rules_hash":"h","stage":"invited","viewable":true})";
    const std::string kept = R"({"id":13,"state":"accepted","side":"challenged","opponent":{"id":8,)"
                             R"("name":"Bowser"},"rule_set":"Competitive","rules":{"games":3},)"
                             R"("rules_hash":"h","stage":"go","viewable":false})";
    const std::vector<Exchange> exchanges{
        {"POST /api/v1/matches", 201, viewable},
        {"POST /api/v1/matches", 201, viewable},
        {"POST /api/v1/matches/12/rematch", 201, viewable},
        {"POST /api/v1/matches/13/accept", 200, viewable},
        {"POST /api/v1/matches/13/accept", 200, kept},
        {"POST /api/v1/matches/13/ready-check", 200, viewable},
        {"POST /api/v1/matches/13/ready-check", 200, kept},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url());
        CHECK(api.ChallengePlayer(8, 7, false, false, true).viewable);
        MatchRules rules;
        rules.games = 3;
        api.ChallengePlayer(8, rules, "Mine", true, true, true);
        api.Rematch(12, "the_palace", false, true);
        CHECK(api.Accept(13, {}, true).viewable);
        CHECK(!api.Accept(13, {}, false).viewable);
        api.AnswerReadyCheck(13, true, {}, true);
        // A NOT NOW has nothing more to say.
        api.AnswerReadyCheck(13, false, {}, true);
    }
    CHECK(sent.size() == 7);
    if (sent.size() == 7)
    {
        CHECK(sent[0].body == R"({"opponent_id":8,"rule_set":7,"viewable":true,"uneven":true})");
        CHECK(sent[1].body.find(R"(,"discord_friend":true,"ready_check":true,"viewable":true,"uneven":true})")
              != std::string::npos);
        CHECK(sent[2].body == R"({"stadium":"the_palace","viewable":true,"uneven":true})");
        CHECK(sent[3].body == R"({"viewable":true,"uneven":true})" && sent[4].body == R"({"uneven":true})");
        CHECK(sent[5].body == R"({"ready":true,"viewable":true,"uneven":true})");
        CHECK(sent[6].body == R"({"ready":false})");
    }
#endif
}

// A set of two parties on three or four computers (servers from 1.3.30): the
// partners' WFC profiles and the set's games go to the module's rules; a set
// without them, or a team of two computers, adds none.
void TeamSets()
{
    ProfileMatch plain;
    ChargedCompetitiveRules module{};
    CHECK(!AddTeam(module, plain) && module.team_games == 0 && module.partner_count == 0);
    plain.team.you = "leader";
    plain.team.games = 2;
    CHECK(!AddTeam(module, plain) && module.team_games == 0);
#ifndef _WIN32
    if (!HttpUnavailable().empty()) return;
    const std::string set =
        R"({"id":21,"state":"accepted","side":"challenged","opponent":{"id":8,"name":"Bowser",)"
        R"("wfc":[{"profile_id":1000000008,"game":"R4QE"}]},"rule_set":"Competitive","rules":{"tweaks":[],)"
        R"("skill":"rookie","limit":"time","time":180,"goals":5,"games":3,"stadium":"random"},)"
        R"("rules_hash":"h","stage":"go","first_pick":"opponent","uneven":true,"team":{"you":"partner",)"
        R"("partner":{"id":3,"name":"Peach","wfc":[{"profile_id":1000000003,"game":"R4QE"},)"
        R"({"profile_id":1000000013,"game":"R4QP"}]},"opponent_partner":{"id":9,"name":"Wario",)"
        R"("wfc":[{"profile_id":1000000009,"game":"R4QE"}]},"games":4}})";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/matches/current", 200, R"({"match":)" + set + "}"},
    };
    std::vector<Sent> sent;
    Server server(exchanges, sent);
    ProfileService api(server.Url());
    const auto current = api.CurrentMatch();
    CHECK(current && current->Partner() && current->team.games == 4);
    CHECK(current && current->uneven && !plain.uneven);
    CHECK(current && current->team.partner.name == "Peach" && current->team.opponent_partner.name == "Wario");
    if (!current) return;
    auto rules = ModuleRules(current->rules, current->opponent);
    CHECK(rules && AddTeam(*rules, *current));
    if (!rules) return;
    CHECK(rules->team_games == 4 && rules->leader == 0);
    CHECK(rules->opponent_count == 1 && rules->opponents[0] == 1000000008u);
    CHECK(rules->partner_count == 2 && rules->partners[0] == 1000000003u && rules->partners[1] == 1000000013u);
    CHECK(rules->opponent_partner_count == 1 && rules->opponent_partners[0] == 1000000009u);
#endif
}

// A co-op set against the CPU (servers from 1.3.31): the two players of a
// party on one team; its leader drafts. Asked by a rule set or by rules.
void CoopSets()
{
    ProfileMatch plain;
    ChargedCompetitiveRules module{};
    CHECK(!AddCoop(module, plain) && module.coop == 0);
#ifndef _WIN32
    if (!HttpUnavailable().empty()) return;
    const std::string set =
        R"({"id":31,"state":"accepted","side":"challenged","coop":true,"opponent":{"id":3,"name":"Peach",)"
        R"("wfc":[{"profile_id":1000000003,"game":"R4QE"}]},"rule_set":"Competitive","rules":{"tweaks":[],)"
        R"("skill":"legend","limit":"time","time":180,"goals":5,"games":3,"stadium":"random"},)"
        R"("rules_hash":"h","stage":"go"})";
    const std::string ended =
        R"({"id":31,"state":"finished","side":"challenger","coop":true,"coop_result":"cpu","winner":"opponent",)"
        R"("opponent":{"id":3,"name":"Peach"},"rules":{"tweaks":[],"skill":"legend","limit":"time","time":180,)"
        R"("goals":5,"games":3,"stadium":"random"},"rules_hash":"h","stage":"over"})";
    MatchRules rules;
    rules.skill = "superstar";
    rules.limit = "goals";
    rules.time = 180;
    rules.goals = 5;
    rules.games = 1;
    rules.stadium = "the_palace";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/matches/current", 200, R"({"match":)" + set + "}"},
        {"POST /api/v1/matches", 200, ended},
        {"POST /api/v1/matches", 200, ended},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url());
        const auto current = api.CurrentMatch();
        CHECK(current && current->coop && current->CoopPartner() && current->coop_result.empty());
        if (current)
        {
            auto module_rules = ModuleRules(current->rules, current->opponent);
            CHECK(module_rules && AddCoop(*module_rules, *current));
            if (module_rules)
                CHECK(module_rules->coop == 1 && module_rules->leader == 0 && module_rules->team_games == 0
                      && module_rules->skill == 4);
        }
        const auto asked = api.Coop(7, rules, "Mine");
        CHECK(asked.coop && !asked.CoopPartner() && asked.coop_result == "cpu");
        api.Coop(0, rules, "Mine (changed)");
    }
    CHECK(sent.size() == 3);
    if (sent.size() == 3)
    {
        CHECK(sent[1].body == R"({"coop":true,"rule_set":7})");
        CHECK(sent[2].body.rfind(R"({"coop":true,"rules":{)", 0) == 0
              && sent[2].body.find(R"("skill":"superstar")") != std::string::npos
              && sent[2].body.find(R"x("name":"Mine (changed)")x") != std::string::npos);
    }
#endif
}

// A party's set with a ready check (servers from 1.3.33): asked for on a
// challenge, a co-op set and a rematch, read back with every computer's
// answer, answered READY (with a rematch's stadium) or NOT NOW.
void ReadyChecks()
{
#ifndef _WIN32
    if (!HttpUnavailable().empty()) return;
    const std::string waiting =
        R"({"id":40,"state":"challenged","side":"challenged","opponent":{"id":8,"name":"Bowser"},)"
        R"("rule_set":"Competitive","rules":{"tweaks":[],"skill":"rookie","limit":"time","time":180,"goals":5,)"
        R"("games":3,"stadium":"random"},"rules_hash":"h","stage":"invited","ready_check":{"started_by":8,)"
        R"("expires_at":1793000060,"expires_in":48,"computers":[{"player_id":8,"team":"theirs","players":1,)"
        R"("answer":"ready"},{"player_id":2,"team":"yours","players":2,"answer":"waiting"},{"player_id":9,)"
        R"("team":"theirs","players":1,"answer":"waiting"}],"ended_by":null}})";
    const std::string plain = R"({"id":41,"state":"challenged","side":"challenger","opponent":{"id":8,)"
                              R"("name":"Bowser"},"rules_hash":"h","stage":"invited","ready_check":null})";
    MatchRules rules;
    rules.skill = "legend";
    rules.limit = "time";
    rules.time = 180;
    rules.goals = 5;
    rules.games = 3;
    rules.stadium = "random";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/matches/current", 200, R"({"match":)" + waiting + "}"},
        {"POST /api/v1/matches", 200, plain},
        {"POST /api/v1/matches", 200, plain},
        {"POST /api/v1/matches/12/rematch", 200, plain},
        {"POST /api/v1/matches/40/ready-check", 200, waiting},
        {"POST /api/v1/matches/40/ready-check", 200, waiting},
    };
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        ProfileService api(server.Url());
        const auto current = api.CurrentMatch();
        CHECK(current && current->ready_check.shown && current->ready_check.started_by == 8);
        if (current)
        {
            const auto& check = current->ready_check;
            CHECK(check.expires_in == 48 && check.ended_by == 0 && check.computers.size() == 3);
            if (check.computers.size() == 3)
                CHECK(check.computers[0].answer == "ready" && check.computers[1].team == "yours"
                      && check.computers[1].players == 2 && check.computers[2].answer == "waiting");
        }
        const auto none = api.ChallengePlayer(8, 7, false, true);
        CHECK(!none.ready_check.shown);
        api.Coop(7, rules, "Mine", true);
        api.Rematch(12, "the_palace", true);
        api.AnswerReadyCheck(40, true, "the_palace");
        api.AnswerReadyCheck(40, false, "the_palace");
    }
    CHECK(sent.size() == 6);
    if (sent.size() == 6)
    {
        CHECK(sent[1].body.find(R"(,"ready_check":true,"uneven":true)") != std::string::npos);
        CHECK(sent[2].body == R"({"coop":true,"ready_check":true,"rule_set":7})");
        CHECK(sent[3].body == R"({"stadium":"the_palace","ready_check":true,"uneven":true})");
        CHECK(sent[4].body == R"({"stadium":"the_palace","ready":true,"uneven":true})");
        CHECK(sent[5].body == R"({"ready":false})");
    }
#endif
}

// The tournament the page shows, and the feed asking for it and acting on it.
void TournamentFeedRounds()
{
    auto tournament = [](std::int64_t id, const char* state, bool joined) {
        ProfileTournament t;
        t.id = id;
        t.state = state;
        t.joined = joined;
        return t;
    };
    CHECK(!ChooseTournament({}));
    CHECK(ChooseTournament({tournament(1, "finished", true), tournament(2, "running", false)}) == 1u);
    CHECK(ChooseTournament({tournament(1, "registration", false), tournament(2, "running", false)}) == 0u);
    CHECK(ChooseTournament({tournament(1, "registration", false), tournament(2, "registration", true)}) == 1u);
    CHECK(ChooseTournament({tournament(1, "registration", true), tournament(2, "running", true)}) == 1u);
    CHECK(ChooseTournament({tournament(1, "cancelled", false), tournament(2, "finished", false)}) == 1u);
    CHECK(!ChooseTournament({tournament(1, "cancelled", true)}));
    if (!HttpUnavailable().empty()) return;

    const std::string list = R"({"tournaments":[{"id":4,"name":"Cup","format":"single","state":"running",)"
                             R"("joined":true,"best_of":3,"finals_best_of":3,"entrants":2}]})";
    const std::string page = R"({"tournament":{"id":4,"name":"Cup","format":"single","state":"running",)"
                             R"("best_of":3,"finals_best_of":3,"entrants":2},"entrants":[],"sets":[{"id":30,)"
                             R"("state":"STATE","home":7,"away":8,"games":3,"match":MATCH}],"me":{"player":7,)"
                             R"("entrant":true,"eligible":true,"set":30},"poll_interval":60})";
    auto with = [](std::string text, const std::string& state, const std::string& match) {
        text.replace(text.find("STATE"), 5, state);
        text.replace(text.find("MATCH"), 5, match);
        return text;
    };
    const std::string two = R"({"tournaments":[{"id":4,"name":"Cup","format":"single","state":"running",)"
                            R"("joined":true,"best_of":3,"finals_best_of":3,"entrants":2},{"id":5,"name":"Old",)"
                            R"("format":"double","state":"finished","joined":true,"place":2,"best_of":3,)"
                            R"("finals_best_of":3,"entrants":4}]})";
    const std::string other = R"({"tournament":{"id":5,"name":"Old","format":"double","state":"finished",)"
                              R"("best_of":3,"finals_best_of":3,"entrants":4},"entrants":[],"sets":[],)"
                              R"("me":{"player":7,"entrant":true,"eligible":true,"place":2},"poll_interval":60})";
    // Cup called off, and another open for entries: the pages stay on Cup.
    const std::string called_off =
        R"({"tournaments":[{"id":6,"name":"Next","format":"single","state":"registration","joined":false,)"
        R"("best_of":3,"finals_best_of":3,"entrants":1},{"id":4,"name":"Cup","format":"single",)"
        R"("state":"cancelled","joined":true,"best_of":3,"finals_best_of":3,"entrants":2}]})";
    const std::string called_off_page =
        R"({"tournament":{"id":4,"name":"Cup","format":"single","state":"cancelled","best_of":3,)"
        R"("finals_best_of":3,"entrants":2},"entrants":[],"sets":[],"me":{"player":7,"entrant":true,)"
        R"("eligible":true},"poll_interval":60})";
    const std::string match = R"({"id":12,"state":"accepted","stage":"open","you_ready":true,)"
                              R"("opponent_ready":false,"opponent":{"id":8,"name":"Bowser"}})";
    const std::string taken_back = R"({"id":12,"state":"accepted","stage":"open","you_ready":false,)"
                                   R"("opponent_ready":false,"opponent":{"id":8,"name":"Bowser"}})";
    const std::vector<Exchange> exchanges{
        {"GET /api/v1/tournaments", 200, list},
        {"GET /api/v1/tournaments/4", 200, with(page, "ready", "null")},
        {"POST /api/v1/tournaments/4/sets/30/ready", 200, R"({"match":)" + match + "}"},
        {"GET /api/v1/tournaments", 200, list},
        {"GET /api/v1/tournaments/4", 200, with(page, "playing", "12")},
        {"GET /api/v1/matches/current", 200, R"({"match":)" + match + R"(,"poll_interval":2})"},
        // The pages show another tournament (Show): the player's own, of
        // their READY, is asked too.
        {"GET /api/v1/tournaments", 200, two},
        {"GET /api/v1/tournaments/5", 200, other},
        {"GET /api/v1/tournaments/4", 200, with(page, "playing", "12")},
        {"GET /api/v1/matches/current", 200, R"({"match":)" + match + R"(,"poll_interval":2})"},
        // READY taken back there goes to the own one; the page shown that
        // fails to come stays as it was.
        {"POST /api/v1/tournaments/4/sets/30/ready", 200, R"({"match":)" + taken_back + "}"},
        {"GET /api/v1/tournaments", 200, two},
        {"GET /api/v1/tournaments/5", 500, R"({"error":"down"})"},
        {"GET /api/v1/tournaments/4", 200, with(page, "playing", "12")},
        {"GET /api/v1/matches/current", 200, R"({"match":)" + taken_back + R"(,"poll_interval":2})"},
        // Back on the feed's choice (Cup, chosen when the pages opened), Cup
        // called off: it stays, not the one open for entries.
        {"GET /api/v1/tournaments", 200, called_off},
        {"GET /api/v1/tournaments/4", 200, called_off_page},
    };
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-feed-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::vector<Sent> sent;
    {
        Server server(exchanges, sent);
        const auto file = folder / "online" / "game.session";
        SaveProfileSession(file, {server.Url(), "t9", "Mario"});
        auto feed = TournamentFeed::Start(server.Url(), file, nullptr, nullptr);
        CHECK(feed != nullptr);
        auto wait = [&](auto&& done) {
            for (int n = 0; n < 500 && !done(feed->Latest()); ++n)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return feed->Latest();
        };
        feed->SetOpen(true);
        auto shown = wait([](const TournamentFeed::Snapshot& s) { return s.loaded; });
        CHECK(shown.signed_in && shown.page && shown.page->tournament.id == 4 && shown.page->me
              && shown.page->me->set == 30 && !shown.match && shown.error.empty());
        feed->Ready(true);
        shown = wait([](const TournamentFeed::Snapshot& s) { return !s.busy && s.match.has_value(); });
        CHECK(!shown.busy && shown.action_error.empty() && shown.match && shown.match->id == 12
              && shown.match->you_ready && !shown.match->opponent_ready);
        CHECK(feed->ReadyMatch() == 12);
        feed->Show(5);
        shown = wait([](const TournamentFeed::Snapshot& s) { return s.page && s.page->tournament.id == 5; });
        CHECK(shown.page && shown.page->tournament.id == 5 && shown.tournaments.size() == 2
              && shown.tournaments[1].place == 2 && shown.tournaments[0].place == 0);
        shown = wait([](const TournamentFeed::Snapshot& s) { return s.own && s.match; });
        CHECK(shown.own && shown.own->tournament.id == 4 && shown.match && shown.match->you_ready);
        feed->Ready(false);
        shown = wait([](const TournamentFeed::Snapshot& s) { return !s.busy && s.match && !s.match->you_ready; });
        CHECK(shown.action_error.empty() && shown.match && !shown.match->you_ready && !shown.error.empty()
              && shown.page && shown.page->tournament.id == 5 && shown.own && shown.own->tournament.id == 4);
        feed->Show(0);
        shown = wait([](const TournamentFeed::Snapshot& s) { return s.tournaments.size() == 2 && !s.own; });
        CHECK(shown.page && shown.page->tournament.id == 4 && shown.page->tournament.state == "cancelled"
              && !shown.own && shown.error.empty());
    }
    std::filesystem::remove_all(folder);
    CHECK(sent.size() == exchanges.size());
    for (const auto& request : sent) CHECK(request.expected);
    if (sent.size() == exchanges.size())
        CHECK(sent[0].authorization == "Bearer t9" && sent[2].body == R"({"ready":true})"
              && sent[10].body == R"({"ready":false})");
}

// GET /api/v1/rushes/current: the Ranked Rush to show, its first places and
// the player's own row; none when the server has none to show.
// The RANKED queue's calls and answers (servers from 1.3.43).
void RankedQueueCalls()
{
    if (!HttpUnavailable().empty()) return;
    std::mutex mutex;
    std::vector<std::string> bodies, lines;
    RoutedServer server([&](const std::string& line, const std::string& body) -> std::pair<int, std::string> {
        {
            std::lock_guard<std::mutex> lock(mutex);
            lines.push_back(line);
            bodies.push_back(body);
        }
        if (line == "POST /api/v1/ranked/queue")
            return {200, R"({"ranked_queue":{"since":1797100000,"via":"game","state":"waiting","offer":null,)"
                         R"("notice":null},"ranked_queue_ended":null,"ranked_waiting":{"count":2,"since":1797099000}})"};
        if (line == "GET /api/v1/matches/current")
            return {200, R"({"match":null,"server_time":1797100030,"ranked_queue":{"since":1797100000,"via":"game",)"
                         R"("state":"offered","offer":{"expires_in":25,"accepted":false,"opponent_accepted":true},)"
                         R"("notice":null},"ranked_queue_ended":null,"ranked_waiting":null,)"
                         R"("ranked_searching":{"count":3,"since":1797099500}})"};
        if (line == "POST /api/v1/ranked/queue/answer")
            return {200, R"({"ranked_queue":{"since":1797100000,"via":"game","state":"going",)"
                         R"("offer":{"expires_in":150,"accepted":true,"opponent_accepted":true},)"
                         R"("notice":"opponent_gone"},"ranked_queue_ended":null,"ranked_waiting":null})"};
        if (line == "POST /api/v1/ranked/queue/ready")
            return {200, body.find("\"met\":true") != std::string::npos
                             ? R"({"paired":true,"opponent_profile":1000000002})"
                             : R"({"paired":false,"opponent_profile":null})"};
        if (line == "POST /api/v1/ranked/queue/failed")
            return {200, R"({"ranked_queue":{"since":1797100000,"via":"game","state":"waiting","offer":null,)"
                         R"("notice":"turned_down"},"ranked_queue_ended":null,"ranked_waiting":null})"};
        if (line == "DELETE /api/v1/ranked/queue?for=cup" || line == "DELETE /api/v1/ranked/queue") return {204, ""};
        return {404, R"({"error":"not here"})"};
    });
    ProfileService api(server.Url(), "t0k3n");
    const auto joined = api.JoinRankedQueue("R4QE", "game");
    CHECK(joined.entry && joined.entry->state == "waiting" && joined.entry->since == 1797100000
          && joined.entry->via == "game" && !joined.entry->offer && joined.entry->notice.empty() && !joined.ended
          && joined.others_waiting == 2 && joined.others_since == 1797099000 && joined.others_searching == 0);
    RankedQueueStatus queue;
    std::int64_t server_time = 0;
    CHECK(!api.CurrentMatch(nullptr, nullptr, &server_time, &queue));
    CHECK(server_time == 1797100030 && queue.entry && queue.entry->state == "offered" && queue.entry->offer
          && queue.entry->expires_in == 25 && !queue.entry->accepted && queue.entry->opponent_accepted
          && queue.others_waiting == 0 && queue.others_searching == 3 && queue.searching_since == 1797099500);
    const auto answered = api.AnswerRankedQueue(true);
    CHECK(answered.entry && answered.entry->state == "going" && answered.entry->accepted
          && answered.entry->notice == "opponent_gone" && answered.entry->expires_in == 150);
    const auto alone = api.RankedQueueReady(1000000001, false);
    CHECK(!alone.paired && alone.opponent_profile == 0);
    const auto met = api.RankedQueueReady(1000000001, true);
    CHECK(met.paired && met.opponent_profile == 1000000002);
    const auto failed = api.RankedQueueFailed("declined");
    CHECK(failed.entry && failed.entry->state == "waiting" && failed.entry->notice == "turned_down");
    api.LeaveRankedQueue("cup");
    api.LeaveRankedQueue({});
    std::lock_guard<std::mutex> lock(mutex);
    CHECK(lines.size() == 8 && bodies[0] == R"({"game":"R4QE","via":"game"})" && bodies[2] == R"({"accept":true})"
          && bodies[3] == R"({"profile_id":1000000001,"met":false})"
          && bodies[4] == R"({"profile_id":1000000001,"met":true})" && bodies[5] == R"({"why":"declined"})"
          && lines[6] == "DELETE /api/v1/ranked/queue?for=cup" && lines[7] == "DELETE /api/v1/ranked/queue");
}

// The game's place in the RANKED queue, from TAKE IT to a match that falls
// through: the player is asked once each time whether they stay, though the
// server's notice stands until they say, and the server hears why the match
// fell through even when it doesn't answer at first.
void HostRankedQueue()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    std::mutex mutex;
    std::vector<std::string> calls;
    std::string state = "waiting", notice = "null";
    std::string searching = R"({"count":1,"since":1797100010})";
    bool queued = false, down = true;
    RoutedServer server([&](const std::string& line, const std::string& body) -> std::pair<int, std::string> {
        std::lock_guard<std::mutex> lock(mutex);
        const auto queue = [&] {
            return (queued ? R"("ranked_queue":{"since":1797100000,"via":"notice","state":")" + state + R"(","offer":)"
                                 + (state == "waiting" ? std::string("null")
                                                       : R"({"expires_in":30,"accepted":false,"opponent_accepted":true})")
                                 + R"(,"notice":)" + notice + "}"
                           : std::string(R"("ranked_queue":null)"))
                + R"(,"ranked_queue_ended":null,"ranked_waiting":null,"ranked_searching":)" + searching;
        };
        if (line == "GET /api/v1/matches/current")
            return {200, R"({"match":null,"server_time":1797100030,)" + queue() + "}"};
        if (line == "POST /api/v1/wfc")
            return {200, R"({"profile_id":1000000001,"game":"R4QE","friend_code":"0868-9934-5920"})"};
        if (line.find("/ranked/queue") == std::string::npos) return {404, R"({"error":"not here"})"};
        calls.push_back(line.substr(line.rfind('/') + 1) + " " + body);
        if (line == "POST /api/v1/ranked/queue")
        {
            // Too late for the one who waited; joining again answers it.
            notice = queued ? "null" : R"("already_gone")";
            queued = true;
        }
        else if (line == "POST /api/v1/ranked/queue/answer") state = "going";
        else if (line == "POST /api/v1/ranked/queue/ready")
            return {200, R"({"paired":true,"opponent_profile":1000000002})"};
        else if (line == "POST /api/v1/ranked/queue/failed")
        {
            if (std::exchange(down, false)) return {503, R"({"error":"down"})"};
            state = "waiting";
            notice = R"("opponent_gone")";
        }
        else if (line.rfind("DELETE /api/v1/ranked/queue", 0) == 0)
        {
            queued = false;
            return {204, ""};
        }
        return {200, "{" + queue() + "}"};
    });
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-queue-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto session = ProfileSessionFile(folder, "host.ini");
    SaveProfileSession(session, {server.Url(), "t0k3n", "Virt"});
    const auto called = [&](const std::string& call) {
        std::lock_guard<std::mutex> lock(mutex);
        return std::count(calls.begin(), calls.end(), call);
    };
    {
        std::string off;
        auto host = CompetitiveHost::Start(server.Url(), session, [](const std::string&) {}, &off);
        CHECK(host && off.empty());
        if (!host)
        {
            std::filesystem::remove_all(folder);
            return;
        }
        const auto until = [&](auto done) {
            for (int wait = 0; wait < 800; ++wait)
            {
                if (done()) return true;
                std::this_thread::sleep_for(10ms);
            }
            return false;
        };
        using State = CompetitiveHost::QueueStatus::State;
        const auto is = [&](State wanted) {
            const auto queue = host->CurrentQueue();
            return queue && queue->state == wanted;
        };
        std::optional<std::string> asked;
        const auto asks = [&] { return (asked = host->TakeQueueNotice()).has_value(); };

        // Someone in the game's own RANKED search, by the match check.
        CHECK(until([&] { return host->OthersSearching().has_value(); }) && host->OthersSearching()->count == 1
              && host->OthersSearching()->started == 1797100010);
        // TAKE IT, too late: asked once, and they stay.
        host->JoinQueue("R4QE", "notice");
        CHECK(until(asks) && asked == "already_gone" && is(State::Waiting));
        CHECK(host->OthersSearching().has_value()); // beside the player's own wait
        std::this_thread::sleep_for(100ms);
        CHECK(!asks());
        host->StayInQueue("R4QE");
        CHECK(until([&] { return called(R"(queue {"game":"R4QE","via":"game"})") == 1; }));
        // The next opponent: both accept, and the game says it is on its way.
        {
            std::lock_guard<std::mutex> lock(mutex);
            state = "offered";
        }
        CHECK(until([&] { return is(State::Offered); }) && !asks());
        CHECK(!host->OthersSearching()); // not beside the queue's own offer
        host->QueueFailed("lost");
        CHECK(is(State::Offered) && !asks()); // nothing to fall through yet
        host->AnswerQueue(true);
        CHECK(until([&] { return host->TakeQueueGo(); }) && is(State::Going));
        ChargedWfcSnapshot wfc{};
        wfc.set_popup = -1;
        wfc.logged_in = 1;
        wfc.profile_id = 1000000001;
        std::snprintf(wfc.login_ticket, sizeof wfc.login_ticket, "lt");
        std::optional<ChargedCompetitiveRules> rules;
        host->Observe(wfc, nullptr, rules);
        CHECK(until([&] { return called(R"(ready {"profile_id":1000000001,"met":false})") == 1; }));
        CHECK(until([&] { return host->CurrentQueue() && host->CurrentQueue()->paired; })
              && host->CurrentQueue()->opponent == 1000000002);
        host->QueueMet();
        CHECK(until([&] { return called(R"(ready {"profile_id":1000000001,"met":true})") == 1; }));
        // The opponent turns the connection down: they wait again at once,
        // asked in this game's words, once; the server hears it at the
        // second try.
        host->QueueFailed("opponent_declined");
        CHECK(is(State::Waiting) && asks() && asked == "opponent_gone");
        CHECK(!host->CurrentQueue()->paired && host->CurrentQueue()->opponent == 0);
        CHECK(until([&] { return called(R"(failed {"why":"opponent_declined"})") == 2; }));
        std::this_thread::sleep_for(100ms);
        CHECK(is(State::Waiting) && !asks() && !host->TakeQueueGo());
        // They leave: the one who searched since before isn't shown again
        // for a while.
        host->LeaveQueue();
        CHECK(!host->CurrentQueue() && until([&] { return called("queue ") == 1; }) && !asks());
        CHECK(!host->OthersSearching());
        // Unless they join again: they want an opponent. TAKE IT leaves the
        // queue for the one who searches, which says no to nobody.
        {
            std::lock_guard<std::mutex> lock(mutex);
            state = "waiting";
        }
        host->JoinQueue("R4QE", "game");
        CHECK(until([&] { return is(State::Waiting); }) && host->OthersSearching().has_value());
        host->LeaveQueue("ranked");
        CHECK(!host->CurrentQueue() && until([&] { return called("queue?for=ranked ") == 1; }));
        CHECK(host->OthersSearching().has_value());
    }
    std::filesystem::remove_all(folder);
}

void CurrentRush()
{
    if (!HttpUnavailable().empty()) return;
    std::atomic<bool> none{false}, hidden{false}, line_was_whole{false};
    RoutedServer server([&](const std::string& line, const std::string&) -> std::pair<int, std::string> {
        if (line == "GET /api/v1/rushes")
            return {200, R"({"rushes":[{"id":2,"name":"Friday","stage":"settling","starts_at":1796900000,)"
                         R"("ends_at":1796950000,"settled_at":null,"published_at":null,"rule_set":null},{"id":3,)"
                         R"("name":"Hot Saturday #3","stage":"running","starts_at":1797000000,)"
                         R"("ends_at":1797172800,"settled_at":null,"rule_set":null}],"now":1797100000})"};
        if (line == "GET /api/v1/rushes/3") line_was_whole = true;
        if (line != "GET /api/v1/rushes/current" && line != "GET /api/v1/rushes/3")
            return {404, R"({"error":"not here"})"};
        if (none) return {200, R"({"rush":null,"standings":[],"players":0,"me":null,"now":1797100000})"};
        // A server from 1.3.38, its standings not published: the player's own
        // row, without its place.
        if (hidden)
            return {200, R"({"rush":{"id":3,"name":"Hot Saturday #3","stage":"finished","starts_at":1797000000,)"
                         R"("ends_at":1797172800,"settled_at":1797174000,"published_at":null,"rule_set":null},)"
                         R"("standings":[],"players":null,"me":{"place":null,"player_id":7,"name":"Nelly",)"
                         R"("wins":3,"losses":2,"last_win_at":null},"now":1797180000})"};
        return {200, R"({"rush":{"id":3,"name":"Hot Saturday #3","stage":"running","starts_at":1797000000,)"
                     R"("ends_at":1797172800,"settled_at":null,"rule_set":{"id":4,"name":"Provolone"}},)"
                     R"("standings":[{"place":1,"player_id":12,"name":"Birnen","wins":7,"losses":1,)"
                     R"("opponents_elo":1093.5,"last_win_at":1797090000}],"players":23,)"
                     R"("me":{"place":4,"player_id":7,"name":"Nelly","wins":3,"losses":2,"opponents_elo":990.0,)"
                     R"("last_win_at":null},"now":1797100000})"};
    });
    ProfileService api(server.Url(), "t0k3n");
    const auto rush = api.CurrentRush();
    CHECK(rush && rush->id == 3 && rush->name == "Hot Saturday #3" && rush->stage == "running"
          && rush->starts_at == 1797000000 && rush->ends_at == 1797172800 && rush->now == 1797100000
          && rush->rule_set == "Provolone" && rush->players == 23 && rush->published);
    CHECK(rush && rush->standings.size() == 1 && rush->standings[0].name == "Birnen" && rush->standings[0].wins == 7
          && rush->standings[0].losses == 1 && rush->standings[0].place == 1 && rush->standings[0].player_id == 12);
    CHECK(rush && rush->me && rush->me->place == 4 && rush->me->player_id == 7 && rush->me->wins == 3
          && rush->me->losses == 2);
    // The LEADERBOARD's: the Rushes beside RANKED's own, and one's standings.
    const auto boards = api.BoardRushes();
    CHECK(boards.size() == 2 && boards[0].name == "Friday" && boards[0].stage == "settling" && boards[1].id == 3
          && boards[1].ends_at == 1797172800 && boards[1].now == 1797100000 && boards[1].standings.empty()
          && !boards[0].published && boards[1].published);
    const auto whole = api.RushStandings(3);
    CHECK(line_was_whole && whole.id == 3 && whole.standings.size() == 1 && whole.me && whole.me->place == 4);
    hidden = true;
    const auto unpublished = api.RushStandings(3);
    CHECK(!unpublished.published && unpublished.standings.empty() && unpublished.players == 0 && unpublished.me
          && unpublished.me->place == 0 && unpublished.me->wins == 3 && unpublished.me->losses == 2);
    none = true;
    CHECK(!api.CurrentRush());
}

// RANKED from the main menu: the game is in RANKED a moment before its WFC
// login (it logs in again on the way). The host asks the player's standing
// (their Discord name and picture, their rank) once the login comes, and
// never for no profile.
void HostAsksRankedAfterLogin()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    std::mutex mutex;
    std::vector<std::string> asked;
    RoutedServer server([&](const std::string& line, const std::string&) -> std::pair<int, std::string> {
        std::lock_guard<std::mutex> lock(mutex);
        if (line.rfind("GET /api/v1/wfc/", 0) == 0)
        {
            asked.push_back(line);
            return {200, R"({"mariostrikers":{"rank":"Silver III","tier":"Silver","elo":871},"country":"IT",)"
                         R"("avatar_url":"https://cdn.discordapp.com/avatars/1/a.png","name":"Kiki"})"};
        }
        return {404, R"({"error":"not here"})"};
    });
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-ranked-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto session = ProfileSessionFile(folder, "host.ini");
    SaveProfileSession(session, {server.Url(), "t0k3n", "Virt"});
    {
        std::string off;
        auto host = CompetitiveHost::Start(server.Url(), session, [](const std::string&) {}, &off);
        CHECK(host && off.empty());
        if (!host)
        {
            std::filesystem::remove_all(folder);
            return;
        }
        std::optional<ChargedCompetitiveRules> rules;
        ChargedWfcSnapshot wfc{};
        wfc.set_popup = -1;
        wfc.ranked_online = 1; // in RANKED, not logged in yet
        host->Observe(wfc, nullptr, rules);
        std::this_thread::sleep_for(200ms);
        CHECK(!host->CurrentRanked() || host->CurrentRanked()->own_name.empty());
        wfc.logged_in = 1;
        wfc.profile_id = 1000000005;
        std::snprintf(wfc.login_ticket, sizeof wfc.login_ticket, "lt");
        host->Observe(wfc, nullptr, rules);
        std::optional<CompetitiveHost::RankedStandings> ranked;
        for (int wait = 0; wait < 100; ++wait)
        {
            ranked = host->CurrentRanked();
            if (ranked && !ranked->own_name.empty()) break;
            std::this_thread::sleep_for(20ms);
        }
        CHECK(ranked && ranked->own_name == "Kiki" && ranked->own.rank == "Silver III"
              && ranked->own_avatar == "https://cdn.discordapp.com/avatars/1/a.png");
    }
    std::filesystem::remove_all(folder);
    std::lock_guard<std::mutex> lock(mutex);
    CHECK(!asked.empty());
    for (const auto& line : asked) CHECK(line == "GET /api/v1/wfc/1000000005/mariostrikers");
}

// The stadium preferences (issue #278) as the game's menus have them: there
// with the first answer, a change shown at once and sent whole, the last one
// of several, and the server's again when it refuses one.
void FeedStadiums()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    std::mutex mutex;
    std::string kept = R"({"liked":["lava_pit"],"disliked":[]})";
    std::vector<std::string> chosen;
    std::atomic<bool> refuse{false};
    RoutedServer server([&](const std::string& line, const std::string& body) -> std::pair<int, std::string> {
        std::lock_guard<std::mutex> lock(mutex);
        if (line == "GET /api/v1/me") return {200, R"({"id":7,"name":"Nelly","discord":"nelly"})"};
        if (line == "GET /api/v1/players") return {200, R"({"recent":[],"friends":[]})"};
        if (line == "GET /api/v1/matches/current") return {200, R"({"match":null})"};
        if (line == "GET /api/v1/rules") return {200, R"({"rule_sets":[]})"};
        if (line == "GET /api/v1/server") return {200, R"({"version":"1.3.47","sign_in":{"discord":true,"test":false}})"};
        if (line == "GET /api/v1/me/stadiums") return {200, kept};
        if (line == "PUT /api/v1/me/stadiums")
        {
            chosen.push_back(body);
            if (refuse) return {400, R"({"error":"no"})"};
            kept = body;
            return {200, kept};
        }
        return {404, R"({"error":"not here"})"};
    });
    const auto folder = std::filesystem::temp_directory_path()
        / ("recharged-feed-stadiums-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    const auto session = ProfileSessionFile(folder, "feed.ini");
    SaveProfileSession(session, {server.Url(), "t0k3n", "Nelly"});
    std::string off;
    auto feed = OnlinePanelFeed::Start(server.Url(), session, "", {}, {}, &off);
    CHECK(feed != nullptr);
    if (feed)
    {
        const auto wait = [&](auto done) {
            const auto deadline = std::chrono::steady_clock::now() + 10s;
            while (std::chrono::steady_clock::now() < deadline && !done()) std::this_thread::sleep_for(5ms);
            return done();
        };
        const auto shows = [&](const StadiumPreferences& p) { return feed->Latest().stadiums == p; };
        CHECK(wait([&] { return shows({{"lava_pit"}, {}}); }));
        CHECK(!feed->Latest().stadiums_missing);
        const StadiumPreferences two{{"lava_pit", "the_palace"}, {"the_dump"}};
        feed->ChooseStadiums({{"lava_pit", "the_palace"}, {}});
        feed->ChooseStadiums(two);
        CHECK(shows(two)); // at once
        const std::string sent = R"({"liked":["lava_pit","the_palace"],"disliked":["the_dump"]})";
        CHECK(wait([&] {
            std::lock_guard<std::mutex> lock(mutex);
            return !chosen.empty() && chosen.back() == sent;
        }));
        CHECK(shows(two));
        // Refused: the server's come back.
        refuse = true;
        feed->ChooseStadiums({});
        CHECK(shows({}));
        CHECK(wait([&] { return shows(two); }));
        feed.reset();
    }
    std::filesystem::remove_all(folder);
}

// A RANKED match's stadium (issue #278): the host of the draft asks the
// server once with the opponent's WFC profile and gives the game the answer
// once; every match anew. A server without preferences isn't asked again.
void HostAsksRankedStadium()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    for (const bool missing : {false, true})
    {
        std::mutex mutex;
        std::vector<std::string> asked;
        std::string stadium = "lava_pit";
        RoutedServer server([&](const std::string& line, const std::string& body) -> std::pair<int, std::string> {
            std::lock_guard<std::mutex> lock(mutex);
            if (line != "POST /api/v1/ranked/stadium") return {404, R"({"error":"not here"})"};
            asked.push_back(body);
            if (missing) return {404, R"({"error":"not found"})"};
            return {200, R"({"stadium":")" + stadium + "\"}"};
        });
        const auto folder = std::filesystem::temp_directory_path()
            / ("recharged-stadium-test-"
               + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::remove_all(folder);
        const auto session = ProfileSessionFile(folder, "host.ini");
        SaveProfileSession(session, {server.Url(), "t0k3n", "Virt"});
        std::string off;
        auto host = CompetitiveHost::Start(server.Url(), session, [](const std::string&) {}, &off);
        CHECK(host != nullptr);
        if (host)
        {
            std::optional<ChargedCompetitiveRules> rules;
            ChargedWfcSnapshot wfc{};
            wfc.set_popup = -1;
            wfc.ranked_online = wfc.logged_in = 1;
            wfc.profile_id = 1000000005;
            const auto take = [&](std::chrono::milliseconds most) {
                std::optional<CompetitiveHost::RankedStadium> taken;
                for (const auto end = std::chrono::steady_clock::now() + most;
                     !taken && std::chrono::steady_clock::now() < end; std::this_thread::sleep_for(10ms))
                {
                    host->Observe(wfc, nullptr, rules);
                    taken = host->TakeRankedStadium();
                }
                return taken;
            };
            const auto asks = [&] {
                std::lock_guard<std::mutex> lock(mutex);
                return asked;
            };
            CHECK(!take(100ms) && asks().empty()); // no draft of its own
            wfc.ranked_stadium_for = 1000000009;
            auto taken = take(missing ? 700ms : 5000ms);
            CHECK(!asks().empty() && asks()[0] == R"({"opponent":1000000009})");
            CHECK(missing ? !taken : taken && taken->opponent == 1000000009 && taken->stadium == StadiumIndex("lava_pit"));
            CHECK(!take(200ms) && asks().size() == 1);
            // The next match; one the game doesn't know is left to it.
            wfc.ranked_stadium_for = 0;
            CHECK(!take(50ms));
            wfc.ranked_stadium_for = 1000000009;
            taken = take(missing ? 300ms : 5000ms);
            CHECK(asks().size() == (missing ? 1u : 2u) && bool(taken) != missing);
            {
                std::lock_guard<std::mutex> lock(mutex);
                stadium = "the_moon";
            }
            wfc.ranked_stadium_for = 1000000010;
            CHECK(!take(700ms) && asks().size() == (missing ? 1u : 3u));
            host.reset();
        }
        std::filesystem::remove_all(folder);
    }
}

// The player's XP in the game: asked for while a page shows it and after a
// RANKED match, until the server knows what that gave. A server without XP is
// asked once.
void HostAsksXp()
{
    if (!HttpUnavailable().empty()) return;
    using namespace std::chrono_literals;
    for (const bool missing : {false, true})
    {
        std::mutex mutex;
        std::vector<std::string> asked;
        RoutedServer server([&](const std::string& line, const std::string&) -> std::pair<int, std::string> {
            std::lock_guard<std::mutex> lock(mutex);
            if (line == "GET /api/v1/matches/current") return {200, R"({"match":null})"};
            if (line.rfind("GET /api/v1/me/mariostrikers/xp", 0) != 0) return {404, R"({"error":"not here"})"};
            asked.push_back(line);
            if (missing) return {404, R"({"error":"not found"})"};
            if (line.back() != '2')
                return {200, R"({"xp":{"level":14,"xp_in_level":150,"xp_for_level":350},"match":null})"};
            if (asked.size() < 3)
                return {200, R"({"xp":{"level":14,"xp_in_level":150,"xp_for_level":350},"match":{"status":"pending"}})"};
            return {200, R"({"xp":{"level":15,"xp_in_level":30,"xp_for_level":350},"match":{"status":"awarded",)"
                         R"("gained":230,"level_before":14,"level_after":15,"title":null}})"};
        });
        const auto folder = std::filesystem::temp_directory_path()
            / ("recharged-xp-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::remove_all(folder);
        const auto session = ProfileSessionFile(folder, "host.ini");
        SaveProfileSession(session, {server.Url(), "t0k3n", "Virt"});
        std::string off;
        auto host = CompetitiveHost::Start(server.Url(), session, [](const std::string&) {}, &off);
        CHECK(host != nullptr);
        if (host)
        {
            const auto asks = [&] {
                std::lock_guard<std::mutex> lock(mutex);
                return asked;
            };
            const auto wait = [&](std::chrono::milliseconds most, auto done) {
                const auto end = std::chrono::steady_clock::now() + most;
                while (!done())
                {
                    if (std::chrono::steady_clock::now() >= end) return false;
                    std::this_thread::sleep_for(10ms);
                }
                return true;
            };
            std::this_thread::sleep_for(100ms);
            CHECK(asks().empty()); // no page shows it
            const MarioStrikersXp before{14, 150, 350, false, 0}, after{15, 30, 350, false, 0};
            const bool shown = wait(missing ? 500ms : 5000ms, [&] { return host->ShowXp().xp == before; });
            CHECK(shown != missing && !host->ShowXp().gained);
            CHECK((asks() == std::vector<std::string>{"GET /api/v1/me/mariostrikers/xp"}));
            // The match, without a page: its card.
            std::this_thread::sleep_for(2100ms);
            host->RankedEnded(812);
            std::optional<XpAsks::Known> news;
            wait(missing ? 3000ms : 9000ms, [&] { return (news = host->TakeXpNews()).has_value(); });
            CHECK(news.has_value() != missing && asks().size() == (missing ? 1u : 3u));
            if (news)
                CHECK(news->xp == after && news->before == before && news->match == 812 && news->gained
                      && news->gained->gained == 230 && news->gained->LevelUp());
            CHECK(!host->TakeXpNews());
            // A page still says what it gave, until the next match.
            CHECK(host->ShowXp().gained.has_value() != missing);
            std::optional<ChargedCompetitiveRules> rules;
            ChargedPresenceSnapshot presence{};
            presence.in_match = 1;
            host->Observe({}, &presence, rules);
            CHECK(!host->ShowXp().gained && host->ShowXp().xp.has_value() != missing);
            host.reset();
        }
        std::filesystem::remove_all(folder);
    }
}

int main()
{
    Addresses();
    Stadiums();
    Sessions();
    Rules();
    LastOnline();
#ifndef _WIN32
    Requests();
    MiiAccounts();
    KnownWfc();
    Profiles();
    FeedDiscordFriends();
    FeedChallengeRules();
    PartyInvites();
    Blocks();
    FeedFriendRequests();
    FeedLeaderboard();
    HostCountsSetSeries();
    HostAsksRankedAfterLogin();
    FeedStadiums();
    HostAsksRankedStadium();
    HostAsksXp();
    HostRankedQueue();
    CurrentRush();
    RankedQueueCalls();
    Tournaments();
#endif
    Turns();
    ViewableSets();
    TeamSets();
    CoopSets();
    ReadyChecks();
    TournamentFeedRounds();
    if (failures)
    {
        std::fprintf(stderr, "%d profile service checks failed\n", failures);
        return 1;
    }
    std::printf("Profile service checks passed\n");
    return 0;
}
