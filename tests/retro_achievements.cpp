// RetroAchievements: the stand-in for the console's memory, the rule for when
// achievements count, the kept sign-in, and the client against a made-up site
// with made-up achievements (none of the real set's conditions). With a disc
// image as the argument, its hash too.
#include "platform/achievement_memory.h"
#include "platform/achievement_rule.h"
#include "platform/private_file.h"
#include "platform/retro_account.h"
#include "platform/retro_client.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace mscharged::platform;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace
{
int checks = 0;

void Require(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

ChargedAchievementValues Values(std::initializer_list<ChargedAchievementValue> list)
{
    ChargedAchievementValues values{};
    values.offline = 1;
    for (const auto& value : list) values.values[values.count++] = value;
    return values;
}

void Memory()
{
    AchievementMemory memory;
    std::uint8_t bytes[4]{};
    Require(memory.Empty() && memory.Read(0, bytes, 1) == 0, "an empty memory answers");
    Require(memory.Take(Values({{0x80C6079C, 0x01020304, 4}, {0x90000010, 0xABCD, 2}, {0x800000FF, 7, 1}})),
            "new values are no change");
    Require(!memory.Take(Values({{0x80C6079C, 0x01020304, 4}})), "the same value is a change");
    Require(memory.Take(Values({{0x80C6079C, 0x01020305, 4}})), "another value is no change");
    Require(memory.Read(0x00C6079C, bytes, 4) == 4 && bytes[0] == 1 && bytes[3] == 5, "not in the console's byte order");
    Require(memory.Read(0x80C6079E, bytes, 2) == 2 && bytes[0] == 3 && bytes[1] == 5, "a part of a value");
    Require(memory.Read(0x10000010, bytes, 2) == 2 && bytes[0] == 0xAB && bytes[1] == 0xCD, "MEM2");
    Require(memory.Read(0x00C6079C, bytes, 1) == 1, "one byte");
    Require(memory.Read(0x00C607A0, bytes, 1) == 0, "a missing byte answers");
    Require(memory.Read(0x000000FF, bytes, 1) == 1 && memory.Read(0x000000FF, bytes, 2) == 0, "past a page");
    Require(memory.Take(Values({{0x80000100, 8, 1}})) && memory.Read(0xFF, bytes, 2) == 2 && bytes[1] == 8,
            "across two pages");
    Require(!memory.Take(Values({{0x80000200, 8, 3}})) && memory.Read(0x200, bytes, 1) == 0, "an odd size");
}

void Rule()
{
    using Verdict = AchievementRule::Verdict;
    using mscharged::GameTweak;
    const auto bit = [](GameTweak tweak) { return mscharged::GameTweakBit(tweak); };
    AchievementRule rule;
    Require(rule.Judge(true, false, 0, false) == Verdict::Counts, "the menus do not count");
    Require(rule.Judge(true, true, 0, false) == Verdict::Counts, "an offline match does not count");
    Require(rule.Judge(false, true, 0, false) == Verdict::Elsewhere, "an online match counts");
    Require(rule.Judge(true, true, 0, false) == Verdict::Elsewhere, "a match counts again before it is over");
    Require(rule.Judge(true, false, 0, false) == Verdict::Counts, "the match after it does not count");
    for (const auto tweak : {GameTweak::NoMegaStrikes, GameTweak::CpuVsCpu, GameTweak::FastTerrain,
                             GameTweak::ThunderIslandWalls, GameTweak::SecureStadiums}) {
        Require(rule.Judge(true, true, bit(tweak), false) == Verdict::Options, "an option that changes play counts");
        Require(rule.Judge(true, true, 0, false) == Verdict::Options, "switched off during the match, it counts");
        Require(rule.Judge(true, false, bit(tweak), false) == Verdict::Options, "the menus with it count");
        Require(rule.Judge(true, false, 0, false) == Verdict::Counts, "without it nothing counts");
    }
    for (const auto tweak : {GameTweak::SkipIntro, GameTweak::FastMenus, GameTweak::UnlockAll, GameTweak::MirrorMatch,
                             GameTweak::BluePeach, GameTweak::RobotGoalies})
        Require(rule.Judge(true, true, bit(tweak), false) == Verdict::Counts, "an option for the look pauses");
    Require(rule.Judge(true, true, 0, true) == Verdict::Helped, "a helped match counts");
    Require(rule.Judge(true, true, 0, false) == Verdict::Helped, "a helped match counts again");
}

void Account()
{
    const fs::path folder = fs::temp_directory_path()
        / ("recharged-retro-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto file = RetroAccountFile(folder, folder / "recharged.ini");
    Require(file == folder / "online" / "recharged.retroachievements", "the file's name");
    Require(!LoadRetroAccount(file), "an account from nothing");
    SaveRetroAccount(file, {"ann \"a\"", "t0ken"});
    const auto account = LoadRetroAccount(file);
    Require(account && account->user == "ann \"a\"" && account->token == "t0ken", "the account is another");
#ifndef _WIN32
    Require((fs::status(file).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none,
            "others can read the account");
#endif
    { std::ofstream(file, std::ios::trunc) << "{\"user\":\"ann\""; }
    Require(!LoadRetroAccount(file), "a damaged file signs in");
    ForgetRetroAccount(file);
    Require(!fs::exists(file), "the account is still there");
    fs::remove_all(folder);

    const auto agent = RetroUserAgent("1.2.13-test+g123");
    Require(agent.rfind("Recharged/1.2.13 (", 0) == 0 && agent.find(") rcheevos/12.5") != std::string::npos,
            "the program's name: " + agent);
    Require(RetroUserAgent("1.3").rfind("Recharged/1.3 (", 0) == 0, "a short version");
}

// The made-up site. Achievements: 1 a value that turns 1; 2 a value held for
// 120 pictures; 3 a place nobody hands over; 4 the player has it; 5 behind a
// pointer; and the notice for an unknown program.
struct Site
{
    std::mutex mutex;
    std::vector<std::map<std::string, std::string>> asked;
    std::vector<std::string> agents;
    std::vector<int> awarded;
    bool known = true, token_good = true;
    std::atomic<int> refuse_awards{0};
    std::atomic<int> no_answer{0};
    std::chrono::milliseconds award_takes{0};

    static std::map<std::string, std::string> Form(const std::string& body)
    {
        std::map<std::string, std::string> form;
        for (std::size_t at = 0; at < body.size();) {
            const auto end = std::min(body.find('&', at), body.size());
            const auto equals = body.find('=', at);
            form[body.substr(at, equals - at)] = body.substr(equals + 1, end - equals - 1);
            at = end + 1;
        }
        return form;
    }

    static std::string Achievement(int id, const std::string& condition)
    {
        const auto n = std::to_string(id);
        return "{\"ID\":" + n + ",\"MemAddr\":\"" + condition + "\",\"Title\":\"Title " + n
            + "\",\"Description\":\"Do " + n + "\",\"Points\":5,\"Author\":\"x\",\"Modified\":1,\"Created\":1,"
              "\"BadgeName\":\"0000" + n.substr(0, 1) + "\",\"Flags\":3,\"Type\":null,\"Rarity\":1,\"RarityHardcore\":1,"
              "\"BadgeURL\":\"https://example/" + n + ".png\",\"BadgeLockedURL\":\"https://example/" + n + "_lock.png\"}";
    }

    HttpResponse Answer(const HttpRequest& request)
    {
        const auto form = Form(request.body);
        const std::string what = form.count("r") ? form.at("r") : "";
        {
            const std::lock_guard lock(mutex);
            asked.push_back(form);
            agents.push_back(request.user_agent);
        }
        if (no_answer > 0) {
            --no_answer;
            throw HttpError("no route");
        }
        HttpResponse answer;
        answer.status = 200;
        if (what == "login2") {
            const bool good = form.count("p") ? form.at("p") == "secret" : token_good;
            if (good)
                answer.body = "{\"Success\":true,\"User\":\"Ann\",\"Token\":\"t0ken\",\"Score\":1,\"SoftcoreScore\":2,"
                              "\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}";
            else {
                answer.status = 401;
                answer.body = "{\"Success\":false,\"Error\":\"Invalid user/password combination.\","
                              "\"Code\":\"invalid_credentials\",\"Status\":401}";
            }
        } else if (what == "achievementsets" && !known) {
            answer.status = 404;
            answer.body = "{\"Success\":false,\"Error\":\"Unknown game\",\"Code\":\"not_found\",\"Status\":404}";
        } else if (what == "achievementsets") {
            answer.body = "{\"Success\":true,\"GameId\":77,\"Title\":\"Made up\",\"ImageIconUrl\":\"https://example/i.png\","
                          "\"RichPresenceGameId\":77,\"RichPresencePatch\":\"\",\"ConsoleId\":19,\"Sets\":[{\"Title\":null,"
                          "\"Type\":\"core\",\"AchievementSetId\":9,\"GameId\":77,\"ImageIconUrl\":\"https://example/i.png\","
                          "\"Achievements\":["
                + Achievement(1, "0xH00001000=1_d0xH00001000=0") + "," + Achievement(2, "0xH00001001=1.120.") + ","
                + Achievement(3, "0xH00002000=1_d0xH00002000=0") + "," + Achievement(4, "0xH00001000=9") + ","
                + Achievement(5, "I:0xG00001004&33554431_0xH000001c7=3") + ","
                + Achievement(kRetroWarningId, "1=1") + "],\"Leaderboards\":[]}]}";
        } else if (what == "startsession") {
            answer.body = "{\"Success\":true,\"HardcoreUnlocks\":[],\"Unlocks\":[{\"ID\":4,\"When\":1700000000}],"
                          "\"ServerNow\":1800000000}";
        } else if (what == "unlocks") {
            answer.body = "{\"Success\":true,\"UserUnlocks\":[4],\"GameID\":77,\"HardcoreMode\":false}";
        } else if (what == "awardachievement") {
            if (award_takes.count()) std::this_thread::sleep_for(award_takes);
            if (refuse_awards > 0) {
                --refuse_awards;
                answer.status = 503;
                answer.body = "busy";
            } else {
                const std::lock_guard lock(mutex);
                awarded.push_back(std::stoi(form.at("a")));
                answer.body = "{\"Success\":true,\"Score\":1,\"SoftcoreScore\":7,\"AchievementID\":" + form.at("a")
                    + ",\"AchievementsRemaining\":2}";
            }
        } else {
            answer.body = "{\"Success\":true}";
        }
        return answer;
    }

    int Count(const std::string& what)
    {
        const std::lock_guard lock(mutex);
        return int(std::count_if(asked.begin(), asked.end(),
                                 [&](const auto& form) { return form.count("r") && form.at("r") == what; }));
    }
    bool Awarded(int id)
    {
        const std::lock_guard lock(mutex);
        return std::count(awarded.begin(), awarded.end(), id) == 1;
    }
};

// A client on that site and the game's values, drawn at `pictures` a second
// of a made-up clock.
struct Play
{
    Site& site;
    std::vector<std::string> log;
    ChargedAchievementValues values = Values({{0x80001000, 0, 1}, {0x80001001, 0, 1}, {0x80001004, 0x81780000, 4},
                                              {0x81780000 + 0x1C4, 0, 4}});
    std::vector<RetroClient::News> news;
    RetroClient::Clock::time_point now = RetroClient::Clock::now();
    bool counts = true;
    std::unique_ptr<RetroClient> client;

    explicit Play(Site& at) : site(at)
    {
        RetroClient::Options options;
        options.account = {"Ann", "t0ken"};
        options.user_agent = "Recharged/1 (Test)";
        options.disc_hash = [] { return std::string("0123456789abcdef0123456789abcdef"); };
        options.log = [this](const std::string& line) { log.push_back(line); };
        options.send = [this](const HttpRequest& request) { return site.Answer(request); };
        client = std::make_unique<RetroClient>(std::move(options));
    }

    void Frame(std::chrono::nanoseconds step)
    {
        now += step;
        client->Frame(&values, counts, now);
        while (auto one = client->TakeNews()) news.push_back(std::move(*one));
    }
    void For(std::chrono::nanoseconds time, int pictures)
    {
        const auto step = std::chrono::nanoseconds(1000000000 / pictures);
        for (auto gone = 0ns; gone < time; gone += step) Frame(step);
    }
    // Until `done` or two real seconds, the made-up clock standing still.
    bool Until(const std::function<bool()>& done)
    {
        const auto end = std::chrono::steady_clock::now() + 2s;
        while (!done()) {
            if (std::chrono::steady_clock::now() > end) return false;
            Frame(0ns);
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }
    void Start()
    {
        const bool started = Until([&] { return client->Now() == RetroClient::State::Ready; });
        std::string lines;
        for (const auto& line : log) lines += "\n  " + line;
        for (const auto& form : site.asked) lines += "\n  asked " + (form.count("r") ? form.at("r") : "?");
        Require(started, "the client does not start:" + lines);
    }
    unsigned Unlocks(std::uint32_t id) const
    {
        return unsigned(std::count_if(news.begin(), news.end(), [&](const auto& one) {
            return one.kind == RetroClient::News::Kind::Unlocked && one.achievement.id == id;
        }));
    }
    bool Heard(RetroClient::News::Kind kind) const
    {
        return std::any_of(news.begin(), news.end(), [&](const auto& one) { return one.kind == kind; });
    }
};

void Unlocks()
{
    Site site;
    Play play(site);
    play.Start();
    Require(play.news.size() == 1 && play.news[0].kind == RetroClient::News::Kind::Ready && play.news[0].unlocked == 1
                && play.news[0].total == 5,
            "the first words");
    const auto list = play.client->Achievements();
    Require(list.size() == 5, "the list has " + std::to_string(list.size()));
    Require(std::none_of(list.begin(), list.end(), [](const auto& one) { return one.id == kRetroWarningId; }),
            "the notice is in the list");
    Require(std::any_of(play.log.begin(), play.log.end(),
                        [](const auto& line) { return line.find("1 of 5 unlocked, 1 need") != std::string::npos; }),
            "the missing place is not told");
    for (const auto& line : play.log)
        Require(line.find("t0ken") == std::string::npos && line.find("Ann") == std::string::npos, "the log tells who");

    play.For(1s, 60);
    Require(play.Unlocks(1) == 0 && play.Unlocks(kRetroWarningId) == 0, "an unlock from nothing");
    play.values.values[0].value = 1;
    play.Frame(1ms); // a frame between two of the console's pictures
    Require(play.Unlocks(1) == 1, "a change is missed between two pictures");
    Require(play.Until([&] { return site.Awarded(1); }), "the site does not hear of it");
    play.values.values[0].value = 0;
    play.For(100ms, 60);
    play.values.values[0].value = 1;
    play.For(100ms, 60);
    Require(play.Unlocks(1) == 1 && site.Count("awardachievement") == 1, "unlocked twice");

    play.values.values[3].value = 3;
    play.For(50ms, 60);
    Require(play.Unlocks(5) == 1, "a value behind a pointer");
    Require(play.Until([&] { return site.Awarded(5); }), "the site does not hear of the second");

    // Never anything but the casual mode, and always our name.
    const std::lock_guard lock(site.mutex);
    for (const auto& form : site.asked)
        Require(!form.count("h") || form.at("h") == "0", "not the casual mode");
    for (const auto& agent : site.agents) Require(agent == "Recharged/1 (Test)", "another name");
}

// 120 pictures are two seconds at any frame rate.
void Pace()
{
    for (const int pictures : {30, 50, 60, 144, 500}) {
        Site site;
        Play play(site);
        play.Start();
        play.For(200ms, pictures);
        play.values.values[1].value = 1;
        play.For(1900ms, pictures);
        Require(play.Unlocks(2) == 0, "too early at " + std::to_string(pictures));
        play.For(200ms, pictures);
        Require(play.Unlocks(2) == 1, "too late at " + std::to_string(pictures));
    }
}

void Pause()
{
    Site site;
    Play play(site);
    play.Start();
    play.values.values[1].value = 1;
    play.For(1500ms, 60);
    play.counts = false;
    play.values.values[0].value = 1;
    play.For(3s, 60);
    Require(play.Unlocks(1) == 0 && play.Unlocks(2) == 0, "unlocked while paused");
    play.counts = true;
    play.For(1s, 60);
    Require(play.Unlocks(1) == 0, "what happened while paused unlocks after it");
    Require(play.Unlocks(2) == 0, "the count from before the pause goes on");
    play.For(1200ms, 60);
    Require(play.Unlocks(2) == 1, "nothing unlocks after the pause");
    play.values.values[0].value = 0;
    play.For(100ms, 60);
    play.values.values[0].value = 1;
    play.For(100ms, 60);
    Require(play.Unlocks(1) == 1, "the first one never again");
}

void Trouble()
{
    using State = RetroClient::State;
    {
        Site site;
        site.known = false;
        Play play(site);
        Require(play.Until([&] { return play.client->Now() == State::NoSet; }), "an unknown disc");
        Require(play.Heard(RetroClient::News::Kind::NoSet) && play.client->Achievements().empty(), "a set for it");
        play.For(1s, 60);
    }
    {
        Site site;
        site.token_good = false;
        Play play(site);
        Require(play.Until([&] { return play.client->Now() == State::SignedOut; }), "a refused token");
        play.For(400s, 10);
        Require(site.Count("login2") == 1, "a refused token is tried again");
    }
    { // No connection at the start: tried again, not at once.
        Site site;
        site.no_answer = 1;
        Play play(site);
        Require(play.Until([&] { return site.Count("login2") == 1 && !play.log.empty(); }), "no try");
        Require(play.client->Now() == State::Starting, "gave up");
        play.For(29s, 10);
        Require(site.Count("login2") == 1, "tried again too soon");
        play.For(2s, 10);
        play.Start();
        Require(site.Count("login2") == 2, "tries: " + std::to_string(site.Count("login2")));
    }
    { // The site is away for an unlock: it is told later, once.
        Site site;
        site.refuse_awards = 1;
        Play play(site);
        play.Start();
        play.values.values[0].value = 1;
        play.For(100ms, 60);
        Require(play.Unlocks(1) == 1, "the unlock waits for the site");
        const auto end = std::chrono::steady_clock::now() + 5s;
        while (!site.Awarded(1) && std::chrono::steady_clock::now() < end) {
            play.Frame(16ms);
            std::this_thread::sleep_for(5ms);
        }
        Require(site.Awarded(1), "the unlock is lost");
        Require(play.Unlocks(1) == 1, "told twice");
    }
    { // Quitting right after an unlock: it still gets there.
        Site site;
        site.award_takes = 300ms;
        {
            Play play(site);
            play.Start();
            play.values.values[0].value = 1;
            play.Frame(16ms);
            Require(play.Unlocks(1) == 1, "no unlock");
        }
        Require(site.Awarded(1), "quitting loses an unlock");
    }
    { // Quitting while it starts does not hang.
        Site site;
        const auto begin = std::chrono::steady_clock::now();
        { Play play(site); play.Frame(0ns); }
        Require(std::chrono::steady_clock::now() - begin < 2s, "quitting hangs");
    }
}

void List()
{
    Site site;
    const auto send = [&](const HttpRequest& request) { return site.Answer(request); };
    const auto account = SignInRetro("ann", "secret", "x", send);
    Require(account.user == "Ann" && account.token == "t0ken", "the sign-in");
    try {
        SignInRetro("ann", "wrong", "x", send);
        Require(false, "a wrong password signs in");
    } catch (const RetroError& error) {
        Require(error.Which() == RetroError::Kind::SignIn, std::string("a wrong password: ") + error.what());
    }
    site.no_answer = 1;
    try {
        SignInRetro("ann", "secret", "x", send);
        Require(false, "no answer signs in");
    } catch (const RetroError& error) {
        Require(error.Which() == RetroError::Kind::Network, "no answer is another trouble");
    }
    const auto game = FetchRetroGame(account, "0123456789abcdef0123456789abcdef", "x", send);
    Require(game.id == 77 && game.title == "Made up" && game.achievements.size() == 5, "the game");
    const auto& first = game.achievements.front();
    Require(first.id == 1 && first.title == "Title 1" && first.description == "Do 1" && first.points == 5
                && !first.unlocked && first.badge == "https://example/1.png"
                && first.badge_locked == "https://example/1_lock.png",
            "an achievement");
    Require(game.achievements[3].unlocked, "the player's own");
    Require(site.Count("startsession") == 0 && site.Count("ping") == 0, "looking at the list is playing");
    site.known = false;
    Require(FetchRetroGame(account, "00", "x", send).id == 0, "an unknown disc has a set");
}
}

int main(int argc, char** argv)
{
    try {
        Memory();
        Rule();
        Account();
        List();
        Unlocks();
        Pace();
        Pause();
        Trouble();
        if (argc > 1) {
            const auto hash = RetroDiscHash(argv[1]);
            Require(hash.size() == 32, "the disc's hash");
            std::cout << "disc: " << hash << '\n';
        }
        std::cout << "retro_achievements: " << checks << " checks\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "retro_achievements: " << error.what() << '\n';
        return 1;
    }
}
