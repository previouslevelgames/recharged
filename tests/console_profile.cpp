// The own Mii of a console without a launcher (src/runtime/console_profile):
// a new one at the first start, the same one afterwards, and what waited in
// data/own-mii.next for the next start.

#include "platform/mii_head.h"
#include "platform/mii_maker.h"
#include "platform/save_import.h"
#include "runtime/console_profile.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace mscharged;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "console_profile.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

// One start of the program in `folder`: its settings read, its Mii prepared.
struct Start
{
    ResolvedLaunch launch;
    std::vector<std::string> log;
    platform::MiiDatabaseStatus miis;

    explicit Start(const fs::path& folder, const std::string& user = "Anna")
    {
        const auto& release = ReleaseAt(0);
        LaunchOptions options;
        options.disc = folder / "game.iso";
        launch = LoadLaunch(options, folder);
        runtime::PrepareConsoleProfile(launch, release, folder, user,
                                       [this](const std::string& line) { log.push_back(line); });
        miis = platform::InstalledMiis(
            TitleSaveFolder(ResolveSaveFolder(launch.settings, launch.config.path, folder), release.title_id),
            {release.title_id, 0x1001, release.title_group});
    }
    std::string Own() const { return platform::MiiCreateIdText(launch.competitive_mii); }
};

void Wait(const fs::path& folder, const std::string& bytes)
{
    fs::create_directories(DataFolder(folder));
    std::ofstream(DataFolder(folder) / "own-mii.next", std::ios::binary) << bytes;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    const fs::path folder = argv[1];
    fs::remove_all(folder);
    fs::create_directories(folder);

    // The first start: a Mii named after the console's user, the player's own.
    const Start first(folder);
    CHECK(first.miis.miis.size() == 1 && first.miis.miis[0].name == "Anna");
    if (first.miis.miis.empty()) return 1;
    const auto record = first.miis.miis[0].record;
    CHECK(first.miis.miis[0].create_id == first.launch.competitive_mii);
    CHECK(first.log.size() == 1);

    // The next one, by another user too: the same.
    const Start second(folder, "Ben");
    CHECK(second.miis.miis.size() == 1 && second.Own() == first.Own() && second.log.empty());
    CHECK(second.launch.settings.online_mii == first.Own());

    // A new name and face made in the menus: the same Mii with them.
    auto changed = platform::MakeRandomMii("Ignored", 7, 1767225600);
    platform::mii::WriteMiiFace(platform::mii::ReadMiiFace(changed), changed = record);
    platform::SetMiiRecordName(changed, "Annabell");
    Wait(folder, "RMI1" + changed);
    const Start renamed(folder);
    CHECK(renamed.miis.miis.size() == 1 && renamed.miis.miis[0].name == "Annabell"
          && renamed.miis.miis[0].record == changed && renamed.Own() == first.Own());
    CHECK(!fs::exists(DataFolder(folder) / "own-mii.next"));

    // A profile from elsewhere brings its Mii, the own one from then on.
    const auto other = platform::MakeRandomMii("Peach", 11, 1767225999);
    Wait(folder, "RMI2" + other);
    const Start moved(folder);
    CHECK(moved.miis.miis.size() == 2);
    CHECK(moved.launch.competitive_mii == platform::MiiRecordCreateId(other) && moved.Own() != first.Own());
    CHECK(Start(folder).Own() == moved.Own());

    // A damaged file is left behind, and changes nothing.
    for (const std::string& bytes : {std::string("RMI1"), "RMI9" + other, "RMI1" + other.substr(1), "RMI2" + other + "x"})
    {
        Wait(folder, bytes);
        const Start damaged(folder);
        CHECK(damaged.Own() == moved.Own() && damaged.miis.miis.size() == 2);
    }

    fs::remove_all(folder);
    if (failures) return 1;
    std::puts("console_profile: ok");
    return 0;
}
