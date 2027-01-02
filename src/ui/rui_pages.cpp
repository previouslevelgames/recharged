#include "ui/rui_pages.h"

#include "bootstrap/advanced_choices.h"
#include "bootstrap/frame_rate.h"
#include "bootstrap/game_tweaks.h"
#include "bootstrap/gamepad_actions.h"
#include "bootstrap/sound_groups.h"
#include "bootstrap/table_texts.h"
#include "bootstrap/texts.h"
#include "overlay/flags.h"
#include "overlay/ranks.h"
#include "platform/competitive_rules.h"
#include "ui/stadium_tiles.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace mscharged::ui
{
namespace
{
using texts::T;

std::string Percent(int value) { return T("menus.sound.percent", {{"value", std::to_string(value)}}); }

// A switch of a setting: its new state as the change.
void SettingSwitch(List& list, PageActions& actions, const char* label, bool on, overlay::GameSetting setting,
                   const char* about = nullptr)
{
    if (const auto next = list.Switch(label, on, about))
        actions.setting = overlay::GameSettingChange{setting, *next ? 1 : 0};
}

// A volume in percent, in steps of 5 over 20 bars.
std::optional<int> VolumeBars(List& list, const char* label, int value, const char* about)
{
    const std::string text = Percent(value);
    return list.Bars(label, value, 0, 100, 5, 20, text.c_str(), about);
}

// A choice of a list, stepped through by name (for lists too long for a row
// of buttons); a list of one is shown as a fact.
void CycleSetting(List& list, PageActions& actions, const char* label, const std::vector<std::string>& names,
                  int chosen, const char* about, overlay::GameSetting setting)
{
    if (names.empty()) return;
    const int count = int(names.size());
    chosen = std::clamp(chosen, 0, count - 1);
    if (count == 1)
    {
        list.Row(label, names.front().c_str(), about);
        return;
    }
    if (const auto step = list.Cycle(label, names[std::size_t(chosen)].c_str(), about))
        actions.setting = overlay::GameSettingChange{setting, (chosen + *step + count) % count};
}

// What waits for the player's answer on FRIEND LIST ("1 party invite · 2
// friend requests"), for the menus leading there; empty for nothing.
std::string FriendListText(const PageModel& model)
{
    const auto& online = model.overlay.online;
    if (online.signed_out) return {};
    std::string text;
    if (const int invites = int(online.party.invites.size()); invites > 0)
        text = texts::Count("menus.party.invites_waiting", invites);
    if (online.friend_requests > 0)
    {
        if (!text.empty()) text += " \u00b7 ";
        text += texts::Count("menus.play.friend_requests", online.friend_requests);
    }
    return text;
}

// The way to FRIEND LIST, with what waits there.
void FriendListPlate(const PageModel& model, List& list, PageActions& actions)
{
    const std::string waiting = FriendListText(model);
    if (list.Plate(T("menus.online.friends"), nullptr, true, waiting.empty() ? nullptr : waiting.c_str()))
        actions.open = PageId::Friends;
}

void DrawMenu(const PageModel& model, List& list, PageActions& actions)
{
    if (model.in_match)
    {
        // Nothing of ONLINE can start now, and the match keeps the gameplay
        // options it started with: of OPTIONS only SETTINGS is left, so it
        // is here itself.
        if (list.Plate(T("menus.options.settings"))) actions.open = PageId::Settings;
    }
    else
    {
        const std::string waiting = FriendListText(model);
        if (list.Plate(T("menus.menu.online"), nullptr, true, waiting.empty() ? nullptr : waiting.c_str()))
            actions.open = PageId::Online;
        if (list.Plate(T("menus.menu.options"))) actions.open = PageId::Options;
    }
    if (list.Plate(T("menus.menu.quit"))) actions.open = PageId::Quit;
}

void DrawQuit(const PageModel& model, List& list, PageActions& actions)
{
    list.Note(model.front_end ? T("menus.quit.note") : T("menus.quit.note_match"));
    if (list.Plate(T("menus.quit.quit"))) actions.quit = true;
    if (list.Plate(T("menus.common.cancel"))) actions.back = true;
}

// The names of Training's items (kTrainingItemKinds' types, -1 none to 9 the
// captain's own power-up) and skills (kTrainingSkills), as the launcher
// names them.
const char* TrainingItemName(int type)
{
    static constexpr const char* kNames[] = {"none",   "green_shell", "red_shell",   "spiny_shell",
                                             "freeze_shell", "banana", "bob_omb", "chain_chomp",
                                             "mushroom", "star", "captains_ability"};
    const int at = std::clamp(type + 1, 0, int(std::size(kNames)) - 1);
    return T(std::string("launcher.names.items.") + kNames[at]);
}

// A training match's options (the pause menu's TRAINING OPTIONS): the item
// of the team that trains, by kind and then how many (or one always giant),
// and the opponent.
void DrawTraining(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    list.Note(T("menus.training.note"));
    list.Caption(T("menus.training.your_team"));
    const int item = std::clamp(settings.training_item, 0, int(kTrainingItemKinds.size()) - 1);
    const int type = kTrainingItemKinds[std::size_t(item)].type;
    // The kinds in the table's order, each by its first entry (one of it).
    std::vector<int> kinds;
    for (std::size_t n = 0; n < kTrainingItemKinds.size(); ++n)
        if (n == 0 || kTrainingItemKinds[n].type != kTrainingItemKinds[n - 1].type) kinds.push_back(int(n));
    int kind = 0;
    for (std::size_t n = 0; n < kinds.size(); ++n)
        if (kTrainingItemKinds[std::size_t(kinds[n])].type == type) kind = int(n);
    if (const auto step = list.Cycle(T("menus.training.item"), TrainingItemName(type), T("menus.training.item_about")))
    {
        const int count = int(kinds.size());
        actions.setting = GameSettingChange{GameSetting::TrainingItem, kinds[std::size_t((kind + *step + count) % count)]};
    }
    // How many of it, where the game gives more than one. A single one is
    // thrown giant anyway, so there is no giant one to choose (a giant one of
    // the settings shows as one).
    std::vector<int> variants;
    std::vector<std::string> labels;
    int chosen = 0;
    for (std::size_t n = 0; n < kTrainingItemKinds.size(); ++n)
    {
        const TrainingItemKind& variant = kTrainingItemKinds[n];
        if (variant.type != type || variant.giant) continue;
        if (int(n) == item) chosen = int(variants.size());
        variants.push_back(int(n));
        labels.push_back(std::to_string(variant.count));
    }
    if (variants.size() > 1)
    {
        if (const auto picked = list.Choice(T("menus.training.quantity"), labels, chosen,
                                            T("menus.training.quantity_about")))
            actions.setting = GameSettingChange{GameSetting::TrainingItem, variants[std::size_t(*picked)]};
    }
    list.Caption(T("menus.training.opponent"));
    static const std::vector<std::string> kFielders{"0", "1", "2", "3", "4"};
    if (const auto picked = list.Choice(T("menus.training.fielders"), kFielders,
                                        std::clamp(settings.training_fielders, 0, 4),
                                        T("menus.training.fielders_about")))
        actions.setting = GameSettingChange{GameSetting::TrainingFielders, *picked};
    SettingSwitch(list, actions, T("menus.training.goalie"), settings.training_goalie, GameSetting::TrainingGoalie,
                  T("menus.training.goalie_about"));
    std::vector<std::string> skills;
    for (const char* skill : kTrainingSkills) skills.push_back(T(std::string("launcher.names.skills.") + skill));
    CycleSetting(list, actions, T("menus.training.skill"), skills, settings.training_skill,
                 T("menus.training.skill_about"), GameSetting::TrainingSkill);
    SettingSwitch(list, actions, T("menus.training.skip_goals"), settings.training_skip_goals,
                  GameSetting::TrainingSkipGoals, T("menus.training.skip_goals_about"));
}

void DrawOptions(const PageModel& model, List& list, PageActions& actions)
{
    if (list.Plate(T("menus.options.gameplay")))
        actions.open = PageId::Gameplay;
    if (list.Plate(T("menus.options.settings"))) actions.open = PageId::Settings;
    if (model.credits && list.Plate(T("menus.options.credits"))) actions.credits = true;
}

void DrawGameplay(int category, const PageModel& model, List& list, PageActions& actions)
{
    const auto& groups = overlay::GameOptionGroups();
    if (groups.empty()) return;
    const auto& group = groups[std::size_t(std::clamp(category, 0, int(groups.size()) - 1))];
    list.Note(group.about);
    for (const GameTweak tweak : group.tweaks)
    {
        const std::size_t index = GameTweakIndex(tweak);
        const GameTweakInfo& info = kGameTweaks[index];
        const bool on = model.overlay.options.tweaks[index];
        if (const auto next = list.Switch(texts::TweakName(info), on, texts::TweakAbout(info)))
            actions.option = overlay::GameOptionChange{tweak, *next};
    }
}

// The performance numbers, on or off, and their corner.
void DrawPerformanceNumbers(const overlay::GameSettingsModel& settings, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    SettingSwitch(list, actions, T("menus.display.performance_numbers"), settings.performance_numbers,
                  GameSetting::PerformanceNumbers, T("menus.display.performance_numbers_about"));
    if (settings.performance_numbers)
    {
        std::vector<std::string> corners{T("menus.display.top_left"), T("menus.display.top_right"),
                                         T("menus.display.bottom_left"), T("menus.display.bottom_right")};
        CycleSetting(list, actions, T("menus.display.corner"), corners, settings.performance_corner, nullptr,
                     GameSetting::PerformanceCorner);
    }
}

void DrawDisplay(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    if (model.game.known && model.network_match)
        list.Note(T("menus.display.camera_online"));
    else if (model.game.known)
    {
        list.Caption(T("menus.display.match_camera"));
        // The game's Visual Options, in its words.
        if (const auto on = list.Switch(T("menus.display.camera"), model.game.auto_zoom,
                                        T("menus.display.camera_about"), T("menus.display.static"),
                                        T("menus.display.dynamic")))
            actions.auto_zoom = *on;
        static const std::vector<std::string> kLevels{"1", "2", "3", "4", "5"};
        if (const auto zoom = list.Choice(T("menus.display.zoom_level"), kLevels, model.game.zoom,
                                          T("menus.display.zoom_level_about")))
            actions.zoom = *zoom;
    }
    if (!settings.console)
    {
        list.Caption(T("menus.display.window"));
        SettingSwitch(list, actions, T("menus.display.fullscreen"), settings.fullscreen, GameSetting::Fullscreen);
    }
    if (!settings.console && settings.pictures.size() > 1)
        if (const auto picked = list.Choice(T("menus.display.picture"), settings.pictures, settings.picture,
                                            settings.picture_about.c_str()))
            actions.setting = GameSettingChange{GameSetting::Picture, *picked};
    list.Caption(T("menus.display.rendering"));
    if (!settings.resolutions.empty())
        if (const auto picked = list.Choice(T("menus.display.resolution"), settings.resolutions, settings.resolution,
                                            settings.resolution_about.c_str()))
            actions.setting = GameSettingChange{GameSetting::Resolution, *picked};
    if (const auto tv = list.Switch(T("menus.display.style"), settings.picture_style == 1,
                                    T("menus.display.style_about"), T("menus.display.modern"),
                                    T("menus.display.original_tv")))
        actions.setting = GameSettingChange{GameSetting::PictureStyle, *tv ? 1 : 0};
    if (settings.picture_style == 1)
        SettingSwitch(list, actions, T("menus.display.tv_border"), settings.tv_border, GameSetting::TvBorder,
                      T("menus.display.tv_border_about"));
    else if (settings.upscaling_shown)
        if (const auto sharp = list.Switch(T("menus.display.upscaling"), settings.sharp,
                                           T("menus.display.upscaling_about"), T("menus.display.smooth"),
                                           T("menus.display.sharp")))
            actions.setting = GameSettingChange{GameSetting::Upscaling, *sharp ? 1 : 0};
    SettingSwitch(list, actions, T("menus.display.performance_mode"), settings.performance_mode,
                  GameSetting::PerformanceMode, T("menus.display.performance_mode_about"));

    list.Caption(T("menus.display.motion"));
    SettingSwitch(list, actions, T("menus.display.vsync"), settings.vsync, GameSetting::VSync,
                  T("menus.display.vsync_about"));
    {
        // A rate of recharged.ini the page does not offer is shown as it is
        // until another is chosen.
        std::vector<std::string> rates = settings.frame_rates;
        int chosen = settings.frame_rate;
        if (chosen < 0)
        {
            rates.push_back(settings.frame_rate_other);
            chosen = int(rates.size()) - 1;
        }
        const int count = int(rates.size());
        if (count > 0)
            if (const auto step = list.Cycle(T("menus.display.frame_rate"), rates[std::size_t(chosen)].c_str(),
                                             T("menus.display.frame_rate_about")))
            {
                const int offered = int(settings.frame_rates.size());
                const int next = (chosen + *step + count) % count;
                if (next < offered) actions.setting = GameSettingChange{GameSetting::FrameRate, next};
                else if (offered > 0)
                    actions.setting = GameSettingChange{GameSetting::FrameRate, *step > 0 ? 0 : offered - 1};
            }
    }
    if (!settings.console)
    {
        std::vector<std::string> rates{T("menus.display.background_off")};
        for (const int rate : kBackgroundFrameRates) rates.push_back(std::to_string(rate));
        if (const auto picked = list.Choice(T("menus.display.background"), rates, settings.background_rate,
                                            T("menus.display.background_about")))
            actions.setting = GameSettingChange{GameSetting::BackgroundRate, *picked};
    }

    list.Caption(T("menus.display.performance"));
    DrawPerformanceNumbers(settings, list, actions);
}

using Controller = overlay::GameSettingsModel::Controller;
// A controller's picture.
DeviceIcon DeviceIconOf(Controller::Kind kind)
{
    switch (kind)
    {
    case Controller::Kind::Keyboard: return DeviceIcon::Keyboard;
    case Controller::Kind::Remote: return DeviceIcon::Remote;
    case Controller::Kind::Nunchuk: return DeviceIcon::Nunchuk;
    case Controller::Kind::Gamepad: return DeviceIcon::Gamepad;
    case Controller::Kind::Off: break;
    }
    return DeviceIcon::None;
}

// What keeps a controller from playing, each with the way out: the udev
// rule's commands (Linux), Zadig's website (Windows), what to do on the
// device; nothing when all is fine.
void DrawDeviceProblems(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    using Adapter = overlay::GameSettingsModel::Adapter;
    const auto& settings = model.overlay.settings;
    if (settings.dolphinbar_mode) list.Note(T("menus.devices.dolphinbar_mode"));
    if (settings.remotes_blocked > 0)
    {
        if (!settings.udev) list.Note(T("menus.devices.remote_in_use"));
        else
        {
            list.Note(T("menus.devices.remote_no_access"));
            if (list.Plate(T("menus.devices.copy_commands"), T("menus.devices.remote_copy_about")))
                actions.setting = GameSettingChange{GameSetting::CopyUdevRule, 0};
        }
    }
    switch (settings.adapter)
    {
    case Adapter::NoAccess:
        list.Note(T("menus.devices.adapter_no_access"));
        if (list.Plate(T("menus.devices.copy_commands"), T("menus.devices.adapter_copy_about")))
            actions.setting = GameSettingChange{GameSetting::CopyUdevRule, 1};
        break;
    case Adapter::Driver:
        list.Note(T("menus.devices.adapter_driver"));
        if (list.Plate(T("menus.devices.open_zadig"), T("menus.devices.open_zadig_about")))
            actions.setting = GameSettingChange{GameSetting::OpenZadig};
        break;
    case Adapter::PcMode: list.Note(T("menus.devices.adapter_pc_mode")); break;
    case Adapter::Fine: break;
    }
    if (!settings.devices_result.empty()) list.Note(settings.devices_result.c_str());
}

void DrawControls(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    // Who plays as which player: each opens its choice of controllers.
    list.Caption(T("menus.controls.players_caption"));
    const bool players = settings.players_live && !model.network_match;
    if (!settings.players_live) list.Note(T("menus.controls.players_fixed"));
    else if (model.network_match) list.Note(T("menus.controls.players_network"));
    for (std::size_t n = 0; n < settings.players.size(); ++n)
    {
        const auto& player = settings.players[n];
        const std::string label = T("menus.controls.player", {{"number", std::to_string(n + 1)}});
        if (!players)
        {
            list.Note((label + ": " + player.name).c_str());
            continue;
        }
        // Its controller under it: grey, orange while it is not connected, dim for nobody.
        const Tone tone = player.kind == Controller::Kind::Off ? Tone::Away
                          : !player.connected                  ? Tone::Busy
                                                               : Tone::Neutral;
        if (list.DeviceRow(DeviceIconOf(player.kind), label.c_str(), player.name.c_str(), tone, player.battery, false,
                           true, player.about.empty() ? T("menus.controls.player_about") : player.about.c_str()))
        {
            actions.open = PageId::Controller;
            actions.open_key = std::to_string(n);
        }
    }
    if (players && settings.gamecube_unchosen) list.Note(T("menus.controls.gamecube_note"));
    // Windows: the game pairs Wii Remotes itself; elsewhere the system does.
    if (settings.bluetooth)
    {
        if (list.Row(T("menus.bluetooth.row"), T("menus.bluetooth.row_value"), T("menus.bluetooth.row_about")))
            actions.open = PageId::Bluetooth;
    }
    else if (settings.bluetooth_system && !settings.console) list.Note(T("menus.bluetooth.system_note"));
    if (!settings.console) DrawDeviceProblems(model, list, actions);

    // What each controller's buttons press, and the window's own keys.
    list.Caption(T("menus.keys.caption"));
    if (!settings.console)
    {
        if (list.Row(T("menus.controls.keyboard"),
                     settings.keys_default ? T("menus.keys.default_value") : T("menus.keys.changed_value"),
                     T("menus.keys.row_about")))
            actions.open = PageId::Keys;
        if (list.Row(T("menus.hotkeys.row"),
                     settings.hotkeys_default ? T("menus.keys.default_value") : T("menus.keys.changed_value"),
                     T("menus.hotkeys.row_about")))
            actions.open = PageId::Hotkeys;
    }
    for (std::size_t n = 0; n < settings.gamepads.size(); ++n)
    {
        const auto& pad = settings.gamepads[n];
        if (!pad.shown) continue;
        const std::string label = texts::GamepadName(n);
        const std::string about = pad.connected ? T("menus.gamepad.row_about", {{"controller", pad.controller}})
                                                : std::string(T("menus.gamepad.row_missing"));
        if (list.Row(label.c_str(), pad.profile_name.c_str(), about.c_str()))
        {
            actions.open = PageId::Gamepad;
            actions.open_key = std::to_string(n);
        }
    }

    list.Caption(T("menus.controls.rumble_caption"));
    SettingSwitch(list, actions, T("menus.controls.rumble"), settings.rumble, GameSetting::Rumble,
                  T("menus.controls.rumble_about"));
    if (settings.rumble)
        if (const auto strength = VolumeBars(list, T("menus.controls.rumble_strength"), settings.rumble_strength,
                                             T("menus.controls.rumble_strength_about")))
            actions.setting = GameSettingChange{GameSetting::RumbleStrength, *strength};

    list.Caption(T("menus.controls.play_caption"));
    SettingSwitch(list, actions, T("menus.controls.show_hud"), settings.show_hud, GameSetting::ShowHud,
                  T("menus.controls.show_hud_about"));
    if (!settings.console)
        SettingSwitch(list, actions, T("menus.controls.mouse_pointer"), settings.mouse_pointer,
                      GameSetting::MousePointer, T("menus.controls.mouse_pointer_about"));
    {
        const std::string text = Percent(settings.pointer_speed);
        if (const auto speed = list.Bars(T("menus.controls.pointer_speed"), settings.pointer_speed, kMinPointerSpeed,
                                         kMaxPointerSpeed, 25, 11, text.c_str(),
                                         T("menus.controls.pointer_speed_about")))
            actions.setting = GameSettingChange{GameSetting::PointerSpeed, *speed};
    }
    if (settings.console) return; // no Wii Remotes there

    list.Caption(T("menus.controls.wii_remote_caption"));
    SettingSwitch(list, actions, T("menus.controls.nunchuk_pointer"), settings.nunchuk_pointer,
                  GameSetting::NunchukPointer, T("menus.controls.nunchuk_pointer_about"));
    if (const auto top = list.Switch(T("menus.controls.sensor_bar"), settings.sensor_bar_top,
                                     T("menus.controls.sensor_bar_about"), T("menus.controls.below"),
                                     T("menus.controls.above")))
        actions.setting = GameSettingChange{GameSetting::SensorBar, *top ? 1 : 0};
    {
        static const std::vector<std::string> kLevels{"1", "2", "3", "4", "5"};
        if (const auto level = list.Choice(T("menus.controls.ir_sensitivity"), kLevels,
                                           std::clamp(settings.ir_sensitivity, 1, 5) - 1,
                                           T("menus.controls.ir_sensitivity_about")))
            actions.setting = GameSettingChange{GameSetting::IrSensitivity, *level + 1};
    }
    {
        const std::string text = settings.speaker_volume ? Percent(settings.speaker_volume)
                                                         : std::string(T("menus.controls.speaker_off"));
        if (const auto volume = list.Bars(T("menus.controls.speaker"), settings.speaker_volume, 0, 100, 10, 10,
                                          text.c_str(), T("menus.controls.speaker_about")))
            actions.setting = GameSettingChange{GameSetting::SpeakerVolume, *volume};
    }
}

// The controllers to play as a player (key: the player, "0"-"3"): the one
// chosen plays as them, the one that played as them swaps with it; OFF takes
// the player out.
void DrawController(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    const int player = key.size() == 1 && key[0] >= '0' && key[0] <= '3' ? key[0] - '0' : 0;
    const std::string number = std::to_string(player + 1);
    if (!settings.players_live || model.network_match)
    {
        list.Note(settings.players_live ? T("menus.controls.players_network") : T("menus.controls.players_fixed"));
        if (list.Plate(T("menus.footer.back"))) actions.back = true;
        return;
    }
    list.Note(T("menus.controls.choose_note", {{"number", number}}).c_str());
    for (std::size_t n = 0; n < settings.controllers.size(); ++n)
    {
        const auto& controller = settings.controllers[n];
        // Where it plays now: this player, another one (they swap), nobody.
        int plays = -1;
        for (std::size_t p = 0; p < settings.players.size(); ++p)
            if (settings.players[p].id == controller.id) plays = int(p);
        std::string status, about = controller.about;
        Tone tone = Tone::Neutral;
        const std::string other = std::to_string(plays + 1);
        if (!controller.connected)
        {
            status = plays >= 0 ? T("menus.controls.status_waiting", {{"number", other}})
                                : std::string(T("menus.controls.status_missing"));
            tone = Tone::Away;
        }
        else if (plays == player)
        {
            status = T("menus.controls.status_here", {{"number", number}});
            tone = Tone::Good;
        }
        else if (plays >= 0) status = T("menus.controls.status_other", {{"number", other}});
        else status = T("menus.controls.status_free");
        if (plays >= 0 && plays != player)
        {
            const std::string swap = T("menus.controls.swap_about", {{"player", other}, {"number", number}});
            about = about.empty() ? swap : about + " " + swap;
        }
        else if (plays != player)
        {
            const std::string choose = T("menus.controls.choose_about", {{"number", number}});
            about = about.empty() ? choose : about + " " + choose;
        }
        if (list.DeviceRow(DeviceIconOf(controller.kind), controller.name.c_str(), status.c_str(), tone,
                           controller.battery, plays == player, false, about.empty() ? nullptr : about.c_str()))
        {
            actions.setting = GameSettingChange{GameSetting::Player, int(n), player};
            actions.back = true;
        }
    }
    const bool nobody = settings.players[std::size_t(player)].kind == Controller::Kind::Off;
    if (list.DeviceRow(DeviceIcon::None, T("menus.controls.off"), T("menus.controls.status_nobody"), Tone::Away, -1,
                       nobody, false, T("menus.controls.off_about", {{"number", number}}).c_str()))
    {
        actions.setting = GameSettingChange{GameSetting::Player, -1, player};
        actions.back = true;
    }
}

// Wii Remotes over Bluetooth (Windows): SYNC pairs one for good, a search
// connects one after 1+2, continuous scanning, and forgetting them all.
void DrawBluetooth(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    if (!settings.bluetooth_adapter)
    {
        list.Note(T("menus.bluetooth.no_adapter"));
        return;
    }
    const bool idle = !settings.bluetooth_syncing && !settings.bluetooth_resetting;
    list.Note(settings.bluetooth_syncing     ? T("menus.bluetooth.syncing")
              : settings.bluetooth_resetting ? T("menus.bluetooth.forgetting")
                                             : T("menus.bluetooth.about"));
    if (list.Plate(settings.bluetooth_syncing ? T("menus.bluetooth.sync_busy") : T("menus.bluetooth.sync"),
                   T("menus.bluetooth.sync_about"), idle))
        actions.setting = GameSettingChange{GameSetting::BluetoothSync};
    if (list.Plate(T("menus.bluetooth.refresh"), T("menus.bluetooth.refresh_about"), idle))
        actions.setting = GameSettingChange{GameSetting::BluetoothRefresh};
    SettingSwitch(list, actions, T("menus.bluetooth.scanning"), settings.bluetooth_scanning,
                  GameSetting::BluetoothScanning, T("menus.bluetooth.scanning_about"));
    if (list.Plate(T("menus.bluetooth.reset"), T("menus.bluetooth.reset_about"), idle))
        actions.setting = GameSettingChange{GameSetting::BluetoothReset};
    if (!settings.bluetooth_result.empty())
    {
        list.Caption(T("menus.bluetooth.result"));
        list.Note(settings.bluetooth_result.c_str());
    }
}

// An action's keys as a row shows them: "Return, Space"; NONE without one.
std::string KeysText(const std::array<std::string, 2>& keys)
{
    std::string text;
    for (const auto& key : keys)
        if (!key.empty()) text += (text.empty() ? "" : ", ") + key;
    return text.empty() ? std::string(T("menus.keys.none")) : text;
}

// The action (the page's key, its kKeyActions index), or KeyActionCount.
std::size_t KeyActionOf(const std::string& key)
{
    std::size_t action = 0;
    for (const char c : key)
    {
        if (c < '0' || c > '9' || action > KeyActionCount) return KeyActionCount;
        action = action * 10 + std::size_t(c - '0');
    }
    return key.empty() || action >= KeyActionCount ? KeyActionCount : action;
}

// The keyboard & mouse keys: each action with its keys, each to its own page
// (DrawKey), as the launcher's keyboard groups them.
void DrawKeys(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    list.Note(T("menus.keys.about"));
    for (std::size_t n = 0; n < KeyActionCount; ++n)
    {
        if (n == KeyActionA) list.Caption(T("menus.keys.remote_caption"));
        if (n == KeyActionStickUp) list.Caption(T("menus.keys.nunchuk_caption"));
        const auto& action = kKeyActions[n];
        const std::string keys = settings.key_waiting_action == int(n) ? std::string(T("menus.keys.waiting"))
                                                                      : KeysText(settings.keys[n]);
        if (list.Row(texts::KeyActionName(action), keys.c_str(), texts::KeyActionAbout(action)))
        {
            actions.open = PageId::Key;
            actions.open_key = std::to_string(n);
        }
    }
    list.Note(T("menus.keys.mouse_note"));
    if (list.Plate(T("menus.keys.reset"), T("menus.keys.reset_about"), !settings.keys_default))
        actions.setting = GameSettingChange{GameSetting::ResetKeys};
    if (!settings.keys_result.empty())
    {
        list.Caption(T("menus.keys.result"));
        list.Note(settings.keys_result.c_str());
    }
}

// An action's keys (key: its kKeyActions index): each waits for a new key or
// mouse button when chosen; the second can go.
void DrawKey(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    const std::size_t n = KeyActionOf(key);
    if (n == KeyActionCount)
    {
        actions.back = true;
        return;
    }
    const auto& keys = settings.keys[n];
    const bool waits = settings.key_waiting_action == int(n);
    const std::string name = texts::KeyActionName(kKeyActions[n]);
    list.Note(waits ? T("menus.keys.waiting_note", {{"action", name}}).c_str() : T("menus.keys.key_about"));
    const char* slots[2] = {T("menus.keys.first"), T("menus.keys.second")};
    for (int slot = 0; slot < 2; ++slot)
    {
        // A second key only once there is a first.
        if (slot == 1 && keys[0].empty()) break;
        const bool waiting = waits && settings.key_waiting_slot == slot;
        const std::string value = waiting                    ? std::string(T("menus.keys.waiting"))
                                  : keys[std::size_t(slot)].empty() ? std::string(T("menus.keys.none"))
                                                                    : keys[std::size_t(slot)];
        if (list.Row(slots[slot], value.c_str(), slot == 0 ? T("menus.keys.first_about") : T("menus.keys.second_about")))
            actions.setting = GameSettingChange{GameSetting::KeyWait, waiting ? -1 : slot, int(n)};
    }
    if (list.Plate(T("menus.keys.remove"), T("menus.keys.remove_about"), !keys[1].empty() && !waits))
        actions.setting = GameSettingChange{GameSetting::KeyRemove, 0, int(n)};
    if (!settings.keys_result.empty())
    {
        list.Caption(T("menus.keys.result"));
        list.Note(settings.keys_result.c_str());
    }
}

// The hotkeys of the game window, whoever plays: each with its keys, waiting
// for new ones when chosen (pressed alone or with Ctrl, Shift or Alt; Escape
// keeps the old ones, Backspace or Delete leaves it unused).
void DrawHotkeys(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    const int waits = settings.hotkey_waiting;
    list.Note(waits >= 0 && waits < int(HotkeyCount)
                  ? T("menus.hotkeys.waiting_note", {{"hotkey", texts::HotkeyActionName(kHotkeys[std::size_t(waits)])}})
                        .c_str()
                  : T("menus.hotkeys.about"));
    // In the launcher's order: the picture first, the menus after.
    static constexpr HotkeyIndex kShown[] = {HotkeyScreenshot, HotkeyFullscreen,   HotkeyStretch,
                                             HotkeyResolutionUp, HotkeyResolutionDown, HotkeyPanel,
                                             HotkeyOptions,    HotkeyHud,          HotkeyMusic};
    static_assert(std::size(kShown) == HotkeyCount);
    for (const HotkeyIndex which : kShown)
    {
        if (which == HotkeyMusic && !settings.own_music.available) continue;
        const bool waiting = waits == int(which);
        std::string value;
        if (waiting)
            value = settings.hotkey_held.empty() ? std::string(T("menus.hotkeys.waiting"))
                                                 : settings.hotkey_held + "+...";
        else if (settings.hotkeys[which].empty()) value = T("menus.hotkeys.not_set");
        else value = settings.hotkeys[which];
        if (list.Row(texts::HotkeyActionName(kHotkeys[which]), value.c_str(), texts::HotkeyActionAbout(kHotkeys[which])))
            actions.setting = GameSettingChange{GameSetting::HotkeyWait, waiting ? -1 : 0, int(which)};
    }
    if (list.Plate(T("menus.hotkeys.reset"), T("menus.hotkeys.reset_about"), !settings.hotkeys_default))
        actions.setting = GameSettingChange{GameSetting::ResetHotkeys};
    if (!settings.hotkeys_result.empty())
    {
        list.Caption(T("menus.keys.result"));
        list.Note(settings.hotkeys_result.c_str());
    }
}

// A GAMEPAD page's key: the gamepad's slot ("0"-"7", gamepad_slots.h); the
// first one's for anything else.
int PadSlotOf(const std::string& key)
{
    const int slot = key.size() == 1 ? key[0] - '0' : 0;
    return slot >= 0 && slot < int(kGamepadSlots) ? slot : 0;
}

// Its title, or its BUTTONS page's.
std::string PadTitle(std::size_t slot, bool buttons)
{
    const char* id = IsGameCubeSlot(slot) ? buttons ? "menus.pad_buttons.gamecube_title" : "menus.gamepad.gamecube_title"
                     : buttons            ? "menus.pad_buttons.title"
                                          : "menus.gamepad.title";
    return T(id, {{"number", std::to_string(GamepadSlotNumber(slot))}});
}

// A gamepad's profile (key: the gamepad, PadSlotOf): which one it plays with,
// and that profile's sticks, dead zones, trigger press point and gyro. A
// change to a built-in profile goes into an own copy (the host makes it).
void DrawGamepad(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    const int n = PadSlotOf(key);
    const auto& pad = settings.gamepads[std::size_t(n)];
    const auto change = [&](GameSetting setting, int value) { actions.setting = GameSettingChange{setting, value, n}; };
    list.Note(pad.connected ? T("menus.gamepad.about", {{"controller", pad.controller}}).c_str()
                            : T("menus.gamepad.about_missing"));
    list.Caption(T("menus.gamepad.profile_caption"));
    if (!pad.profiles.empty())
    {
        const int count = int(pad.profiles.size());
        const int shown = std::clamp(pad.profile, 0, count - 1);
        if (const auto step = list.Cycle(T("menus.gamepad.profile"), pad.profiles[std::size_t(shown)].c_str(),
                                         T("menus.gamepad.profile_about")))
            change(GameSetting::PadProfile, ((shown + *step) % count + count) % count);
    }
    if (pad.builtin) list.Note(T("menus.gamepad.builtin_note"));
    else if (list.Row(T("menus.gamepad.manage"), T("menus.gamepad.manage_value"), T("menus.gamepad.manage_about")))
    {
        actions.open = PageId::PadProfile;
        actions.open_key = std::to_string(n);
    }
    if (!settings.gamepads_result.empty()) list.Note(settings.gamepads_result.c_str());
    // The first change to a built-in profile makes an own copy, whose Name row
    // and note come in above: the next press or click changes the same setting.
    list.KeepLitBelow();
    if (list.Row(T("menus.pad_buttons.row"), T("menus.pad_buttons.row_value"), T("menus.pad_buttons.row_about")))
    {
        actions.open = PageId::PadButtons;
        actions.open_key = std::to_string(n);
    }

    list.Caption(T("menus.gamepad.sticks_caption"));
    if (pad.connected)
    {
        // Its sticks and triggers now: how the dead zones below take them.
        using Role = overlay::GameSettingsModel::Gamepad::Stick::Role;
        std::vector<Gauge> gauges;
        for (std::size_t n = 0; n < pad.sticks_now.size(); ++n)
        {
            const auto& now = pad.sticks_now[n];
            Gauge gauge;
            gauge.octagon = now.octagon;
            gauge.dead = now.dead;
            gauge.x = now.x;
            gauge.y = now.y;
            gauge.pushed = now.pushed;
            gauge.inner = float(pad.inner_deadzone) / 100.0f;
            gauge.outer = float(pad.outer_deadzone) / 100.0f;
            const std::string stick = T(n == 0 ? "settings.controls.pad.left_stick" : "settings.controls.pad.right_stick");
            const char* role = now.octagon                     ? "settings.controls.gamepad.dead_zones.stick_real_nunchuk"
                : now.role == Role::NunchukPointer             ? "settings.controls.gamepad.dead_zones.stick_nunchuk_pointer"
                : now.role == Role::Nunchuk                    ? "settings.controls.gamepad.dead_zones.stick_nunchuk"
                : now.role == Role::Pointer                    ? "settings.controls.gamepad.dead_zones.stick_pointer"
                : now.role == Role::Buttons                    ? "settings.controls.gamepad.dead_zones.stick_buttons"
                                                               : "settings.controls.gamepad.dead_zones.stick_unused";
            gauge.name = T(role, {{"stick", stick}});
            gauge.state = T("settings.controls.gamepad.dead_zones.pushed",
                            {{"percent", std::to_string(int(std::lround(now.pushed * 100.0f)))}});
            gauges.push_back(std::move(gauge));
        }
        for (const auto& now : pad.triggers_now)
        {
            Gauge gauge;
            gauge.trigger = true;
            gauge.pushed = now.travel;
            gauge.press = float(pad.trigger_press) / 100.0f;
            gauge.on = now.pressed;
            gauge.name = now.name;
            gauge.state = T(now.pressed ? "settings.controls.gamepad.dead_zones.trigger_on"
                                        : "settings.controls.gamepad.dead_zones.trigger_off");
            gauges.push_back(std::move(gauge));
        }
        list.Gauges(gauges);
        if (list.Row(T("menus.pad_calibration.row"),
                     T(pad.calibrated ? "menus.pad_calibration.calibrated" : "menus.pad_calibration.not_calibrated"),
                     T("menus.pad_calibration.row_about")))
        {
            actions.open = PageId::PadCalibration;
            actions.open_key = std::to_string(n);
        }
    }
    const std::vector<std::string> sticks{T("settings.controls.gamepad.sticks.nunchuk_left"),
                                          T("settings.controls.gamepad.sticks.nunchuk_right"),
                                          T("settings.controls.gamepad.sticks.shared")};
    if (const auto chosen = list.Choice(T("settings.controls.gamepad.sticks.name"), sticks,
                                        std::clamp(pad.sticks, 0, 2), T("settings.controls.gamepad.sticks.about")))
        change(GameSetting::PadSticks, *chosen);
    if (const auto on = list.Switch(T("settings.controls.gamepad.dead_zones.octagon.name"), pad.octagon_stick,
                                    T("settings.controls.gamepad.dead_zones.octagon.about")))
        change(GameSetting::PadOctagon, *on ? 1 : 0);
    const auto bars = [&](const char* label, int value, int min, int max, int step, int count, const char* about,
                          GameSetting setting) {
        const std::string text = Percent(value);
        if (const auto next = list.Bars(label, value, min, max, step, count, text.c_str(), about))
            change(setting, *next);
    };
    bars(T("settings.controls.gamepad.dead_zones.inner.name"), pad.inner_deadzone, kMinInnerDeadzone,
         kMaxInnerDeadzone, 1, 15, T("settings.controls.gamepad.dead_zones.inner.about"),
         GameSetting::PadInnerDeadzone);
    bars(T("settings.controls.gamepad.dead_zones.outer.name"), pad.outer_deadzone, kMinOuterDeadzone,
         kMaxOuterDeadzone, 1, 15, T("settings.controls.gamepad.dead_zones.outer.about"),
         GameSetting::PadOuterDeadzone);
    bars(T("settings.controls.gamepad.dead_zones.trigger.name"), pad.trigger_press, kMinTriggerPress,
         kMaxTriggerPress, 5, 16, T("settings.controls.gamepad.dead_zones.trigger.about"),
         GameSetting::PadTriggerPress);

    list.Caption(T("menus.gamepad.gyro_caption"));
    if (pad.connected && !pad.gyro) list.Note(T("menus.gamepad.no_gyro"));
    if (const auto on = list.Switch(T("settings.controls.gamepad.gyro_pointer.name"), pad.gyro_pointer,
                                    T("settings.controls.gamepad.gyro_pointer.about")))
        change(GameSetting::PadGyro, *on ? 1 : 0);
    if (pad.gyro_pointer)
        bars(T("settings.controls.gamepad.gyro_speed.name"), pad.gyro_speed, kMinGyroSpeed, kMaxGyroSpeed, 25, 11,
             T("settings.controls.gamepad.gyro_speed.about"), GameSetting::PadGyroSpeed);
}

// A connected gamepad's sticks (key: the gamepad, PadSlotOf): where they rest
// and how far they go, as its controller reports them; the centre measured
// with both let go, the range by rolling them round their edge. The host
// measures while this page shows; the sticks press nothing here meanwhile.
void DrawPadCalibration(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    const int n = PadSlotOf(key);
    const auto& pad = settings.gamepads[std::size_t(n)];
    if (!pad.connected)
    {
        list.Note(T("menus.pad_calibration.about_missing"));
        if (list.Plate(T("menus.footer.back"))) actions.back = true;
        return;
    }
    const bool center = pad.calibrating == 1, range = pad.calibrating == 2;
    // What to do now, else what the latest one did.
    list.Note(center  ? T("menus.pad_calibration.center_note")
              : range ? T("menus.pad_calibration.range_note")
              : !settings.calibration_result.empty()
                  ? settings.calibration_result.c_str()
                  : T("menus.pad_calibration.about", {{"controller", pad.controller}}).c_str());
    std::vector<Gauge> gauges;
    for (std::size_t stick = 0; stick < pad.raw_sticks.size(); ++stick)
    {
        const auto& now = pad.raw_sticks[stick];
        const auto percent = [](float part) {
            const int value = int(std::lround(part * 100.0f));
            return (value > 0 ? "+" : "") + std::to_string(value);
        };
        Gauge gauge;
        gauge.raw = true;
        gauge.x = now.x;
        gauge.y = now.y;
        gauge.pushed = std::hypot(now.x - now.rest_x, now.y - now.rest_y);
        gauge.rest_x = now.rest_x;
        gauge.rest_y = now.rest_y;
        gauge.edge.assign(now.edge.begin(), now.edge.end());
        gauge.name = T(stick == 0 ? "settings.controls.pad.left_stick" : "settings.controls.pad.right_stick");
        gauge.state = range ? T("menus.pad_calibration.found", {{"percent", std::to_string(now.percent)}})
                            : T("menus.pad_calibration.position", {{"x", percent(now.x)}, {"y", percent(-now.y)}});
        gauges.push_back(std::move(gauge));
    }
    list.Gauges(gauges);
    // Either can start while the other measures, so the lit plate stays put.
    if (list.Plate(T(center ? "menus.pad_calibration.center_waiting" : "menus.pad_calibration.center"),
                   T("menus.pad_calibration.center_about")))
        actions.setting = GameSettingChange{GameSetting::PadCalibrateCenter, 0, n};
    if (list.Plate(T(range ? "menus.pad_calibration.range_save" : "menus.pad_calibration.range"),
                   T(range ? "menus.pad_calibration.range_save_about" : "menus.pad_calibration.range_about")))
        actions.setting = GameSettingChange{GameSetting::PadCalibrateRange, range ? 0 : 1, n};
    if (list.Plate(T("menus.pad_calibration.reset"), T("menus.pad_calibration.reset_about"), pad.calibrated))
        actions.setting = GameSettingChange{GameSetting::PadCalibrateReset, 0, n};
    if (pad.shared_calibration) list.Note(T("menus.pad_calibration.shared_note"));
}

// A gamepad's own profile (key: the gamepad, PadSlotOf): a new name typed
// (Return or RENAME), DELETE pressed twice; both go back to its GAMEPAD page,
// whose note says what happened. Built-in profiles have neither.
void DrawPadProfile(const std::string& key, const PageModel& model, PageState& state, List& list,
                    PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const int n = PadSlotOf(key);
    const auto& pad = model.overlay.settings.gamepads[std::size_t(n)];
    auto& page = state.pad_profile;
    // Opened again: it starts with the profile's name.
    const int frame = ImGui::GetFrameCount();
    if (page.drawn + 1 < frame)
    {
        page.typed = pad.profile_name;
        page.confirm = false;
    }
    page.drawn = frame;
    if (pad.builtin)
    {
        list.Note(T("menus.gamepad.builtin_note"));
        if (list.Plate(T("menus.footer.back"))) actions.back = true;
        return;
    }
    list.Note(T("menus.pad_profile.note"));
    const bool submitted = TypedField(model, list, T("menus.pad_profile.name"), page.typed,
                                      pad.profile_name.c_str(), 32);
    std::string name = page.typed;
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    const bool renamed = !name.empty() && name != pad.profile_name;
    if ((list.Plate(T("menus.pad_profile.rename"), nullptr, renamed) || submitted) && renamed)
    {
        actions.setting = GameSettingChange{GameSetting::PadProfileRename, 0, n, false, name};
        actions.back = true;
        return;
    }
    if (page.confirm) list.Note(T("menus.pad_profile.delete_note", {{"default", kDefaultGamepadProfile}}).c_str());
    if (list.Plate(page.confirm ? T("menus.pad_profile.really_delete") : T("menus.pad_profile.delete")))
    {
        if (!page.confirm) page.confirm = true;
        else
        {
            actions.setting = GameSettingChange{GameSetting::PadProfileDelete, 0, n};
            actions.back = true;
        }
    }
}

// A BUTTONS page's key: the gamepad ("0"-"7"), or the gamepad and action
// (gamepad * kPadActionGroup + action); -1 for neither.
int PadKeyOf(const std::string& key)
{
    int value = 0;
    for (const char c : key)
    {
        if (c < '0' || c > '9' || value > int(kGamepadSlots) * overlay::kPadActionGroup) return -1;
        value = value * 10 + (c - '0');
    }
    return key.empty() ? -1 : value;
}

// The inputs of a gamepad's action, "A / RT", or NONE.
std::string PadInputsText(const std::vector<std::string>& inputs)
{
    if (inputs.empty()) return T("menus.pad_buttons.none");
    std::string text = inputs[0];
    for (std::size_t n = 1; n < inputs.size(); ++n) text += " / " + inputs[n];
    return text;
}

// A gamepad's buttons (key: the gamepad, "0"-"7"): the Wii actions of its
// profile, each to its own page. The gyro pointer's recentring only with the
// gyro pointer on, as in the launcher.
void DrawPadButtons(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    const auto& settings = model.overlay.settings;
    const int n = PadKeyOf(key);
    if (n < 0 || n >= int(kGamepadSlots))
    {
        actions.back = true;
        return;
    }
    const auto& pad = settings.gamepads[std::size_t(n)];
    list.Note(pad.connected ? T("menus.pad_buttons.about", {{"profile", pad.profile_name}}).c_str()
                            : T("menus.pad_buttons.about_missing",
                                {{"gamepad", texts::GamepadName(std::size_t(n))}}).c_str());
    for (std::size_t action = 0; action < GamepadActionCount; ++action)
    {
        if (action == GamepadActionRecenterPointer && !pad.gyro_pointer) continue;
        if (action == GamepadActionA) list.Caption(T("menus.keys.remote_caption"));
        if (action == GamepadActionC) list.Caption(T("menus.keys.nunchuk_caption"));
        if (action == GamepadActionRecenterPointer) list.Caption(T("menus.gamepad.gyro_caption"));
        const bool waits = settings.pad_waiting == n && settings.pad_waiting_action == int(action);
        const std::string value = waits ? std::string(T("menus.pad_buttons.waiting")) : PadInputsText(pad.inputs[action]);
        if (list.Row(texts::PadActionName(action), value.c_str(), texts::PadActionAbout(action)))
        {
            actions.open = PageId::PadAction;
            actions.open_key = std::to_string(n * overlay::kPadActionGroup + int(action));
        }
    }
    if (pad.builtin) list.Note(T("menus.gamepad.builtin_note"));
    if (!settings.gamepads_result.empty())
    {
        list.Caption(T("menus.keys.result"));
        list.Note(settings.gamepads_result.c_str());
    }
}

// A gamepad action's inputs (key: gamepad * kPadActionGroup + action): each
// waits for a press on that gamepad when chosen, then one more can be added
// (up to three); the last can go.
void DrawPadAction(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    const int value = PadKeyOf(key);
    const int n = value / overlay::kPadActionGroup, action = value % overlay::kPadActionGroup;
    if (value < 0 || n >= int(kGamepadSlots) || action >= int(GamepadActionCount))
    {
        actions.back = true;
        return;
    }
    const auto& pad = settings.gamepads[std::size_t(n)];
    const auto& inputs = pad.inputs[std::size_t(action)];
    const bool waits = settings.pad_waiting == n && settings.pad_waiting_action == action;
    const std::string name = texts::PadActionName(std::size_t(action));
    const std::string gamepad = texts::GamepadName(std::size_t(n));
    if (waits) list.Note(T("menus.pad_buttons.waiting_note", {{"action", name}, {"gamepad", gamepad}}).c_str());
    else if (!pad.connected) list.Note(T("menus.pad_buttons.connect_note", {{"gamepad", gamepad}}).c_str());
    else list.Note(T("menus.pad_buttons.action_about", {{"gamepad", gamepad}}).c_str());
    const char* slots[3] = {T("menus.pad_buttons.first"), T("menus.pad_buttons.second"), T("menus.pad_buttons.third")};
    for (std::size_t slot = 0; slot < 3; ++slot)
    {
        // One more after the inputs it has.
        if (slot > inputs.size()) break;
        const bool waiting = waits && settings.pad_waiting_input == int(slot);
        const std::string shown = waiting                ? std::string(T("menus.pad_buttons.waiting"))
                                  : slot < inputs.size() ? inputs[slot]
                                  : slot == 0            ? std::string(T("menus.pad_buttons.none"))
                                                         : std::string(T("menus.pad_buttons.add"));
        if (list.Row(slots[slot], shown.c_str(),
                     slot < inputs.size() ? T("menus.pad_buttons.change_about") : T("menus.pad_buttons.add_about")))
            actions.setting = GameSettingChange{GameSetting::PadButtonWait, waiting ? -1 : int(slot), value};
    }
    if (list.Plate(T("menus.pad_buttons.remove"),
                   inputs.size() > 1 ? T("menus.pad_buttons.remove_about") : T("menus.pad_buttons.remove_only_about"),
                   !inputs.empty() && !waits))
        actions.setting = GameSettingChange{GameSetting::PadButtonRemove, 0, value};
    if (!pad.shared[std::size_t(action)].empty()) list.Note(pad.shared[std::size_t(action)].c_str());
    if (pad.builtin) list.Note(T("menus.gamepad.builtin_note"));
    if (!settings.gamepads_result.empty())
    {
        list.Caption(T("menus.keys.result"));
        list.Note(settings.gamepads_result.c_str());
    }
}

// How much the log keeps.
void LogDetailChoice(const overlay::GameSettingsModel& settings, List& list, PageActions& actions)
{
    std::vector<std::string> details;
    for (const auto& level : kLogLevels) details.push_back(texts::ChoiceLabel("log_levels", level));
    if (const auto picked = list.Choice(T("menus.advanced.log_detail"), details, settings.log_detail,
                                        T("menus.advanced.log_detail_about")))
        actions.setting = overlay::GameSettingChange{overlay::GameSetting::LogDetail, *picked};
}

void DrawAdvanced(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    const auto& settings = model.overlay.settings;
    const auto cycle = [&](const char* label, const std::vector<std::string>& names, int chosen, const char* about,
                           GameSetting setting) { CycleSetting(list, actions, label, names, chosen, about, setting); };
    // First, to be found in a language the player cannot read.
    list.Caption(Upper(T("settings.advanced.interface.title")).c_str());
    cycle(T("settings.advanced.interface.menu_language.name"), settings.menu_languages, settings.menu_language,
          T("settings.advanced.interface.menu_language.about"), GameSetting::MenuLanguage);
    cycle(T("menus.advanced.hud"), settings.hud_styles, settings.hud_style, T("menus.advanced.hud_about"),
          GameSetting::HudStyle);
    if (settings.console)
    {
        // Discord's pictures in the menus; what the log keeps.
        SettingSwitch(list, actions, T("menus.advanced.discord_pictures"), settings.discord_pictures,
                      GameSetting::DiscordPictures, T("menus.advanced.discord_pictures_about"));
        list.Caption(T("menus.advanced.diagnostics"));
        SettingSwitch(list, actions, T("menus.advanced.performance_stats"), settings.frame_logging,
                      GameSetting::FrameLogging, T("menus.advanced.performance_stats_about"));
        LogDetailChoice(settings, list, actions);
        return;
    }
    list.Caption(T("menus.advanced.discord"));
    if (settings.discord_available)
        SettingSwitch(list, actions, T("menus.advanced.discord_status"), settings.discord_status,
                      GameSetting::DiscordStatus, T("menus.advanced.discord_status_about"));
    SettingSwitch(list, actions, T("menus.advanced.discord_pictures"), settings.discord_pictures,
                  GameSetting::DiscordPictures, T("menus.advanced.discord_pictures_about"));
    list.Caption(T("menus.advanced.launcher"));
    if (settings.reopen_known)
        SettingSwitch(list, actions, T("menus.advanced.reopen_launcher"), settings.reopen_launcher,
                      GameSetting::ReopenLauncher, T("menus.advanced.reopen_launcher_about"));
    else list.Note(T("menus.advanced.no_launcher"));
    cycle(T("menus.advanced.launcher_size"), settings.launcher_sizes, settings.launcher_size,
          T("menus.advanced.launcher_size_about"), GameSetting::LauncherSize);

    list.Caption(T("menus.advanced.graphics"));
    cycle(T("menus.advanced.graphics_api"), settings.graphics_apis, settings.graphics_api,
          settings.graphics_apis.size() > 1 ? T("menus.advanced.graphics_api_about")
                                            : T("menus.advanced.graphics_api_only"),
          GameSetting::GraphicsApi);
    if (settings.graphics_cards_shown)
    {
        if (settings.graphics_cards_listing && settings.graphics_cards.size() <= 1)
            list.Row(T("menus.advanced.graphics_card"), T("menus.advanced.looking"),
                     T("menus.advanced.looking_about"));
        else
            cycle(T("menus.advanced.graphics_card"), settings.graphics_cards, settings.graphics_card,
                  T("menus.advanced.graphics_card_about"), GameSetting::GraphicsCard);
    }

    list.Caption(T("menus.advanced.diagnostics"));
    SettingSwitch(list, actions, T("menus.advanced.performance_stats"), settings.frame_logging,
                  GameSetting::FrameLogging, T("menus.advanced.performance_stats_about"));
    SettingSwitch(list, actions, T("menus.advanced.api_validation"), settings.graphics_validation,
                  GameSetting::GraphicsValidation, T("menus.advanced.api_validation_about"));
    LogDetailChoice(settings, list, actions);
    SettingSwitch(list, actions, T("menus.advanced.verbose_console"), settings.verbose_console,
                  GameSetting::VerboseConsole, T("menus.advanced.verbose_console_about"));
    if (settings.log_window_shown)
        SettingSwitch(list, actions, T("menus.advanced.log_window"), settings.log_window, GameSetting::LogWindow,
                      T("menus.advanced.log_window_about"));
    list.Note(T("menus.advanced.launcher_note"));
}

// The sound levels, each group's own, and back to the default ones.
void DrawSoundLevels(const overlay::GameSettingsModel& settings, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    list.Caption(T("menus.sound.sound_levels"));
    for (std::size_t n = 0; n < kSoundGroups.size(); ++n)
        if (const auto volume = VolumeBars(list, texts::SoundGroupName(kSoundGroups[n]), settings.sound_volumes[n],
                                           texts::SoundGroupAbout(kSoundGroups[n])))
            actions.setting = GameSettingChange{GameSetting::SoundVolume, *volume, int(n)};
    if (settings.sound_volumes != DefaultSoundVolumes()
        && list.Plate(T("menus.sound.reset_levels"), T("menus.sound.reset_levels_about")))
        actions.setting = GameSettingChange{GameSetting::ResetSoundLevels};
}

void DrawSound(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    list.Caption(T("menus.sound.master"));
    if (const auto volume = VolumeBars(list, T("menus.sound.master_volume"), settings.master_volume,
                                       T("menus.sound.master_volume_about")))
        actions.setting = GameSettingChange{GameSetting::MasterVolume, *volume};
    SettingSwitch(list, actions, T("menus.sound.mute"), settings.mute, GameSetting::Mute);
    SettingSwitch(list, actions, T("menus.sound.notification_sound"), settings.notification_sound,
                  GameSetting::NotificationSound, T("menus.sound.notification_sound_about"));
    DrawSoundLevels(settings, list, actions);
    if (const auto& music = settings.own_music; music.available)
    {
        const bool picked = std::any_of(music.places.begin(), music.places.end(),
                                        [](const auto& place) { return !place.song.empty(); });
        list.Caption(T("menus.music.caption"));
        if (list.Row(T("menus.music.row"), picked ? T(music.on ? "menus.music.on" : "menus.music.off")
                                                  : T("menus.music.none"),
                     T("menus.music.row_about")))
            actions.open = PageId::OwnMusic;
    }
}

// WATCH OPTIONS: what a watched match can use of the settings, its sound and
// its picture. Both change at once and stay for the next matches.
void DrawWatching(int category, const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    const auto& settings = model.overlay.settings;
    if (category == 0)
    {
        if (const auto volume = VolumeBars(list, T("menus.sound.master_volume"), settings.master_volume,
                                           T("menus.sound.master_volume_about")))
            actions.setting = GameSettingChange{GameSetting::MasterVolume, *volume};
        SettingSwitch(list, actions, T("menus.sound.mute"), settings.mute, GameSetting::Mute);
        DrawSoundLevels(settings, list, actions);
        return;
    }
    if (!settings.hud_styles.empty())
        CycleSetting(list, actions, T("menus.advanced.hud"), settings.hud_styles, settings.hud_style,
                     T("menus.advanced.hud_about"), GameSetting::HudStyle);
    if (settings.watched_players_known)
        SettingSwitch(list, actions, T("menus.watch_options.players"), settings.watched_players,
                      GameSetting::WatchedPlayers, T("menus.watch_options.players_about"));
    if (!settings.console)
        SettingSwitch(list, actions, T("menus.display.fullscreen"), settings.fullscreen, GameSetting::Fullscreen);
    DrawPerformanceNumbers(settings, list, actions);
}

// The player's own songs: on or off, where they are kept, and the song of
// each place in the game that has music.
void DrawOwnMusic(const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    using State = overlay::GameSettingsModel::OwnMusic::State;
    const auto& settings = model.overlay.settings;
    const auto& music = settings.own_music;
    list.Note(T(music.folder_opens ? "menus.music.about" : "menus.music.about_no_folder"));
    const std::string& key = settings.hotkeys[HotkeyMusic];
    SettingSwitch(list, actions, T("menus.music.switch"), music.on, GameSetting::OwnMusic,
                  key.empty() ? T("menus.music.switch_about")
                              : T("menus.music.switch_about_key", {{"key", key}}).c_str());
    if (music.folder_opens && list.Plate(T("menus.music.open_folder"), T("menus.music.open_folder_about")))
        actions.setting = GameSettingChange{GameSetting::OwnMusicFolder};
    if (!music.result.empty()) list.Note(music.result.c_str());
    list.KeepLitBelow();

    const auto places = [&](bool menus) {
        for (std::size_t n = 0; n < kMusicPlaces.size(); ++n)
        {
            if ((kMusicPlaces[n].kind == MusicPlaceKind::Menu) != menus) continue;
            const auto& place = music.places[n];
            const char* value = place.state == State::Original  ? T("menus.music.original")
                              : place.state == State::Missing    ? T("menus.music.missing")
                              : place.state == State::Unreadable ? T("menus.music.unreadable")
                                                                 : place.song.c_str();
            if (list.Row(texts::MusicPlaceName(kMusicPlaces[n]), value,
                         kMusicPlaces[n].crowd ? T("menus.music.crowd_about") : nullptr))
            {
                actions.open = PageId::MusicSong;
                actions.open_key = kMusicPlaces[n].key;
            }
        }
    };
    list.Caption(T("menus.music.menus"));
    places(true);
    list.Caption(T("menus.music.matches"));
    places(false);
    if (std::any_of(music.places.begin(), music.places.end(), [](const auto& place) { return !place.song.empty(); })
        && list.Plate(T("menus.music.reset"), T("menus.music.reset_about")))
        actions.setting = GameSettingChange{GameSetting::ResetOwnMusic};
}

// The song of a place: the game's own music, or one of the music folder,
// which is heard as soon as it is picked.
void DrawMusicSong(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    using overlay::GameSetting;
    using overlay::GameSettingChange;
    using State = overlay::GameSettingsModel::OwnMusic::State;
    const int index = MusicPlaceIndex(key);
    if (index < 0) return;
    const auto& music = model.overlay.settings.own_music;
    const auto& place = music.places[std::size_t(index)];
    if (kMusicPlaces[std::size_t(index)].crowd) list.Note(T("menus.music.crowd_about"));
    if (place.state == State::Missing)
        list.Note(T("menus.music.missing_note", {{"song", place.song}}).c_str());
    else if (place.state == State::Unreadable)
        list.Note(T("menus.music.unreadable_note", {{"song", place.song}}).c_str());
    list.KeepLitBelow();
    if (list.Pick(T("menus.music.original_song"), place.song.empty()))
        actions.setting = GameSettingChange{GameSetting::OwnMusicSong, -1, index};
    if (music.songs.empty())
    {
        list.Note(T(music.folder_opens ? "menus.music.empty" : "menus.music.empty_no_folder"));
        return;
    }
    list.Caption(T("menus.music.songs"));
    for (std::size_t n = 0; n < music.songs.size(); ++n)
        if (list.Pick(music.songs[n].c_str(), place.index == int(n)))
            actions.setting = GameSettingChange{GameSetting::OwnMusicSong, int(n), index};
}

// The online pages ---------------------------------------------------------

Tone ToneOf(overlay::Tone tone)
{
    switch (tone)
    {
    case overlay::Tone::Good: return Tone::Good;
    case overlay::Tone::Busy: return Tone::Busy;
    case overlay::Tone::Away: return Tone::Away;
    case overlay::Tone::Bad: return Tone::Bad;
    case overlay::Tone::Solo: return Tone::Solo;
    case overlay::Tone::Ranked: return Tone::Ranked;
    case overlay::Tone::Private: return Tone::Private;
    case overlay::Tone::Party: return Tone::Party;
    default: return Tone::Neutral;
    }
}

Person PersonOf(const PageModel& model, const std::string& image, const std::string& initials, std::int64_t tint,
                int presence, const std::string& country)
{
    Person person;
    if (model.image && !image.empty()) person.image = (*model.image)(image);
    person.initials = initials;
    person.tint = tint;
    person.presence = presence;
    person.country = country;
    if (const int cell = overlay::FlagCell(country); model.image && cell >= 0)
        if ((person.flag = (*model.image)(std::string(overlay::kFlagAtlas))))
        {
            const overlay::FlagUv uv = overlay::FlagCellUv(cell);
            person.flag_uv0 = {uv.u0, uv.v0};
            person.flag_uv1 = {uv.u1, uv.v1};
        }
    return person;
}

Person PersonOf(const PageModel& model, const overlay::OnlinePanelRow& row, bool presence = true)
{
    const int dot = !presence ? -1 : row.presence == overlay::Presence::Free ? 0
                    : row.presence == overlay::Presence::Busy ? 1 : 2;
    return PersonOf(model, row.image, row.initials, row.tint_seed, dot, row.country);
}

// A player's setup (or the search's) starts from the preset used last.
void OpenSetup(const PageModel& model, PageState& state, PageActions& actions, const std::string& key)
{
    overlay::StartOnlinePanelSetup(state.online, model.overlay.online, key);
    actions.open = PageId::Setup;
    actions.open_key = key;
}

void Choices(List& list, const char* label, const std::vector<platform::RuleChoice>& choices, std::string& key);

// A plate into the trophy room (TOURNAMENT, a tournament set's TROPHY ROOM):
// greyed where it can't go from, why on it, or while online play waits for an
// update (back to the room's pages it always goes).
bool TournamentPlate(const PageModel& model, List& list, const char* label)
{
    using Reach = PageModel::TournamentReach;
    const auto lock = model.overlay.online.update_lock;
    std::string why;
    if (model.tournament_reach == Reach::Elsewhere) why = T("menus.online.tournament_main_menu");
    else if (model.tournament_reach == Reach::Match) why = T("menus.blocked.in_match");
    else if (model.tournament_reach == Reach::Go && lock != overlay::UpdateLock::None)
        why = overlay::UpdateLockReason(lock);
    return list.Plate(label, nullptr, why.empty(), why.empty() ? nullptr : why.c_str());
}

// ANYONE CAN WATCH (issue #282): the player lets anyone watch their friends'
// sets, live and as replays: wherever one is asked for or answered, for that
// one and from then on. The other player's word counts as much, `about` says;
// without it there is nothing to choose.
void ViewableSwitch(List& list, PageActions& actions, const std::optional<bool>& viewable, const std::string& about)
{
    if (!viewable || about.empty()) return;
    if (const auto next = list.Switch(T("menus.watchable.switch"), *viewable, about.c_str()))
        actions.online.set_viewable = *next;
}

// The player's set (what it is, and what they can do now), wherever it is shown.
void DrawSet(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& set = model.overlay.online.set;
    if (set.stage == overlay::OnlinePanelSet::Stage::None) return;
    const Person opponent = PersonOf(model, set.opponent);
    std::vector<std::string> about{set.status};
    if (!set.rules.empty()) about.push_back(set.rules);
    if (set.you_pick) about.push_back(T("menus.sets.your_pick"));
    if (!set.watch.empty()) about.push_back(set.watch);
    list.Card(&opponent, T("menus.you.your_set"), set.title.c_str(), about, ToneOf(set.tone), set.games, set.won,
              set.lost);
    // A rematch that is the player's turn: ACCEPT or REMATCH goes with the
    // stadium under it, the set's to start with.
    auto& pick = state.online;
    if (set.you_pick && pick.pick_for != set.match)
    {
        pick.pick_for = set.match;
        pick.pick_stadium = set.stadium;
    }
    const std::string stadium =
        set.you_pick ? platform::RuleChoiceLabel(platform::StadiumChoices(), pick.pick_stadium) : std::string();
    const char* picked = set.you_pick ? stadium.c_str() : nullptr;
    if (set.can_accept && list.Plate(T("menus.you.accept"), nullptr, true, picked))
    {
        actions.online.accept = true;
        if (set.you_pick) actions.online.stadium = pick.pick_stadium;
    }
    if (set.you_pick && set.can_accept)
        Choices(list, T("menus.setup.stadium"), platform::StadiumChoices(), pick.pick_stadium);
    const auto& viewable = model.overlay.online.viewable;
    if (set.can_accept) ViewableSwitch(list, actions, viewable, set.viewable_about);
    if (set.can_decline && list.Plate(T("menus.you.decline"))) actions.online.decline = true;
    if (set.can_ready && list.Plate(T("menus.you.ready"))) actions.online.ready = true;
    // A tournament's set: on to the trophy room, the player's tournament.
    if (set.trophy_room && TournamentPlate(model, list, T("menus.you.trophy_room")))
    {
        actions.tournament = true;
        actions.tournament_own = true;
    }
    if (set.can_rematch && list.Plate(T("menus.you.rematch"), nullptr, true, picked))
    {
        actions.online.rematch = true;
        if (set.you_pick) actions.online.stadium = pick.pick_stadium;
    }
    if (set.you_pick && set.can_rematch)
        Choices(list, T("menus.setup.stadium"), platform::StadiumChoices(), pick.pick_stadium);
    if (set.can_rematch) ViewableSwitch(list, actions, viewable, set.viewable_about);
    if (set.can_cancel)
    {
        const std::string label =
            Upper(set.cancel_label.empty() ? T("menus.you.cancel_set") : set.cancel_label.c_str());
        if (list.Plate(label.c_str())) actions.online.cancel = true;
    }
}

// Without a player profile: where to make one (on a console, here).
void DrawNoProfile(const PageModel& model, List& list, PageActions& actions)
{
    if (model.account.available && model.account.stage == overlay::ConsoleProfileModel::Stage::Restart)
    {
        // Signed in already, to the profile whose Mii the next start brings.
        list.Card(nullptr, nullptr, model.account.name.c_str(),
                  {T("switch.profile.restart", {{"name", model.account.name}})});
        if (list.Plate(T("menus.menu.quit"))) actions.open = PageId::Quit;
        return;
    }
    list.Card(nullptr, nullptr, T("menus.you.no_profile_title"), {T("menus.you.no_profile")});
    if (model.account.available && list.Plate(T("switch.profile.create"), T("switch.profile.create_about")))
        actions.open = PageId::Account;
}

// The rows of a section of the online lists, or -1 when it is not there.
int SectionRows(const overlay::OnlinePanelModel& online, overlay::OnlinePanelSection::Id id)
{
    for (const auto& section : online.sections)
        if (section.id == id) return int(section.rows.size());
    return -1;
}

// The rule set a challenge or a search goes out with: the one used last.
const overlay::OnlinePanelPreset* ChosenPreset(const overlay::OnlinePanelModel& online)
{
    return online.presets.empty() ? nullptr : &online.presets[std::size_t(overlay::ChosenOnlinePanelPreset(online))];
}

// PLAY ONLINE has the season's line: its place until the ladder came, then
// while there is a season.
bool HasSeasonLine(const overlay::RankedModel& ranked)
{
    if (ranked.signed_out || ranked.missing) return false;
    return !ranked.boards || (ranked.season_left && ranked.boards->mariostrikers);
}

// The season of mariostrikers.gg's ladder and when it ends, in a button's
// place: kept free until the ladder came; nothing between two seasons.
void DrawSeasonLine(const PageModel& model, List& list)
{
    const overlay::RankedModel& ranked = model.overlay.ranked;
    if (!HasSeasonLine(ranked)) return;
    // With a Ranked Rush's line over it, both are less tall: the page's plates
    // stay in view.
    const bool small = ranked.rush.has_value();
    if (!ranked.boards)
    {
        list.SeasonLine({}, {}, "", {}, small);
        return;
    }
    const std::int64_t minutes = *ranked.season_left / 60;
    const std::string& season = ranked.boards->mariostrikers->season;
    const ImTextureID logo = model.image ? (*model.image)(std::string(overlay::kSeasonLogo) + season) : ImTextureID(0);
    list.SeasonLine(Upper(season.c_str()), logo, T("menus.online.season_ends"),
                    {{std::to_string(minutes / (24 * 60)), T("menus.online.days")},
                     {std::to_string(minutes / 60 % 24), T("menus.online.hours")},
                     {std::to_string(minutes % 60), T("menus.online.minutes")}},
                    small);
}

// A Ranked Rush's time left, each number with its unit: its days, hours
// and minutes, or within the hour its minutes and seconds.
std::vector<std::pair<std::string, std::string>> RushLeft(std::int64_t seconds)
{
    const std::int64_t minutes = seconds / 60;
    if (minutes < 60)
        return {{std::to_string(minutes), T("menus.online.minutes")}, {std::to_string(seconds % 60), T("menus.online.seconds")}};
    std::vector<std::pair<std::string, std::string>> left;
    if (minutes >= 24 * 60) left.push_back({std::to_string(minutes / (24 * 60)), T("menus.online.days")});
    left.push_back({std::to_string(minutes / 60 % 24), T("menus.online.hours")});
    left.push_back({std::to_string(minutes % 60), T("menus.online.minutes")});
    return left;
}

// The player's place `me` among a Rush's `players` ("#3 OF 12 · 5 W 2 L"),
// their wins and losses alone while its standings aren't published, or that
// they have no result yet.
std::string RushPlace(const std::optional<platform::RushRow>& me, int players)
{
    if (!me) return T("menus.online.rush_no_place");
    if (!me->place)
        return T("menus.online.rush_record",
                 {{"wins", std::to_string(me->wins)}, {"losses", std::to_string(me->losses)}});
    return T("menus.online.rush_place", {{"place", std::to_string(me->place)},
                                         {"players", std::to_string(players)},
                                         {"wins", std::to_string(me->wins)},
                                         {"losses", std::to_string(me->losses)}});
}

ImTextureID RushLogo(const PageModel& model, const std::string& name)
{
    return model.image ? (*model.image)(std::string(overlay::kRushLogo) + name) : ImTextureID(0);
}

// The Ranked Rush to come or running, over the season: its logo, when it
// starts or ends, and the player's place in it.
void DrawRushLine(const PageModel& model, List& list)
{
    const auto& rush = model.overlay.ranked.rush;
    if (!rush) return;
    list.RushLine(Upper(rush->name.c_str()), RushLogo(model, rush->name),
                  rush->running ? T("menus.online.rush_ends") : T("menus.online.rush_starts"), RushLeft(rush->left),
                  rush->running ? RushPlace(rush->me, rush->players) : std::string(),
                  HasSeasonLine(model.overlay.ranked));
}

// ONLINE: the set going on first, then where to go, the same whichever way it
// opened (TOURNAMENT greyed where it can't go from, issue #192). While online
// play waits for an update, why first. (The game's own online menu, WII ONLINE
// (LEGACY), is gone: these pages stand in for it, issue #219.)
void DrawOnline(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& online = model.overlay.online;
    const bool locked = online.update_lock != overlay::UpdateLock::None;
    if (locked) list.Note(overlay::UpdateLockNote(online.update_lock).c_str());
    // A set going on or waiting; an ended one only for a tournament (the
    // trophy room goes on from it): another's rematch is QUICK PLAY's.
    using Stage = overlay::OnlinePanelSet::Stage;
    const bool set = online.set.stage != Stage::None
        && (online.set.stage != Stage::Ended || online.set.trophy_room);
    if (online.signed_out) DrawNoProfile(model, list, actions);
    else if (set) DrawSet(model, state, list, actions);
    else
    {
        // The corner's cards about the RANKED queue, which the pages hide:
        // someone to play (TAKE IT is on QUICK PLAY), else the player's wait.
        const auto& ranked = model.overlay.ranked;
        if (!ranked.take.empty()) list.Card(nullptr, T("menus.status.waiting_title"), nullptr, {ranked.take}, Tone::Good);
        else if (ranked.queued && !ranked.going)
            list.Card(nullptr, T("menus.ranked.queue_title"), nullptr, {ranked.queue_status}, Tone::Busy);
        DrawRushLine(model, list);
        DrawSeasonLine(model, list);
    }
    // In a party only its leader starts a match (QUICK PLAY says 2V2).
    const auto& party = online.party;
    const bool start = party.start_blocked.empty();
    const char* play = !start ? party.start_blocked.c_str()
        : party.two_vs_two    ? T("menus.party.two_vs_two")
                              : nullptr;
    if (list.Plate(T("menus.online.play"), nullptr, start, play)) actions.open = PageId::Play;
    if (list.Plate(T("menus.online.profile"))) actions.open = PageId::Profile;
    if (list.Plate(T("menus.online.leaderboard"))) actions.open = PageId::Leaderboard;
    if (TournamentPlate(model, list, T("menus.online.tournament"))) actions.tournament = true;
    // The friends and the party; how many party invites and friend requests
    // wait there.
    if (!online.signed_out) FriendListPlate(model, list, actions);
}

// Play RANKED: greyed when it can't go now, why on it; else the official
// rules it plays by, ticked, and what they are: in its help (`in_help`), or
// under it on a page whose other items have none.
bool RankedPlate(List& list, const char* label, const overlay::RankedModel& ranked, bool in_help)
{
    const char* why = ranked.can_play || ranked.blocked.empty() ? nullptr : ranked.blocked.c_str();
    const bool official = !why && !ranked.official.empty();
    const std::string about = official ? T("menus.ranked.official", {{"rules", ranked.official_rules}}) : std::string();
    const bool pressed = list.Plate(label, official && in_help ? about.c_str() : nullptr, ranked.can_play,
                                    why ? why : official ? ranked.official.c_str() : nullptr, official);
    if (!in_help) list.Note(about.c_str());
    return pressed;
}

// STADIUM PREFERENCES' row, with how many are liked and disliked: on PLAY and
// on RANKED.
void StadiumsRow(const overlay::RankedModel& ranked, List& list, PageActions& actions)
{
    if (!ranked.stadiums) return;
    const auto &liked = ranked.stadiums->liked, &disliked = ranked.stadiums->disliked;
    const std::string chosen = liked.empty() && disliked.empty()
        ? std::string(T("menus.stadiums.none"))
        : std::string(T("menus.stadiums.chosen", {{"liked", std::to_string(liked.size())},
                                                  {"disliked", std::to_string(disliked.size())}}));
    if (list.Row(T("menus.stadiums.title"), chosen.c_str())) actions.open = PageId::Stadiums;
}

// Someone wants to play RANKED and the player could play them now: TAKE IT, as
// the card in the corner, which the pages hide. What is lit below it stays lit.
void DrawTakeIt(const overlay::RankedModel& ranked, List& list, PageActions& actions)
{
    if (!ranked.take.empty())
    {
        list.Card(nullptr, T("menus.status.waiting_title"), ranked.take.c_str(), {}, Tone::Good);
        if (list.Plate(T("menus.status.take_it"))) actions.ranked.take = true;
    }
    list.KeepLitBelow();
}

// PLAY: a RANKED match (straight away, no page between), or a PRIVATE MATCH
// against a friend or a recent opponent (PageId::PrivateMatch); each with how
// it stands. How many others are available is not shown. UNRANKED MATCH (the
// server's search, PageId::Random) is hidden: its page stays
// (RECHARGED_CAPTURE_PAGE=random). What the player sent from this game and
// waits for (a challenge, a rematch, a search) first, with its cancel; after a
// set played in this game, REMATCH <name> under the two. Only friends
// challenge each other, so there is nothing to switch off.
void DrawPlay(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& online = model.overlay.online;
    if (const auto& request = online.request; request.waiting)
    {
        const Person person = PersonOf(model, request.opponent, false);
        list.Card(request.search ? nullptr : &person, request.kicker.c_str(), request.status.c_str(), {},
                  Tone::Busy);
        if (list.Plate(request.search ? T("menus.you.stop_searching") : T("menus.play.cancel_request")))
            actions.online.cancel_request = true;
    }
    std::string friends;
    if (!online.signed_out)
    {
        if (const int count = SectionRows(online, overlay::OnlinePanelSection::Id::Online); count > 0)
            friends = texts::Count("menus.play.online_count", count);
    }
    // RANKED MATCH is PLAY RANKED itself (greyed, why on it, when it can't
    // go now); on the way, the RANKED page with its STOP.
    const auto& ranked = model.overlay.ranked;
    DrawTakeIt(ranked, list, actions);
    if (ranked.going || ranked.queued)
    {
        if (list.Plate(T("menus.play.ranked"), nullptr, true,
                       ranked.going ? T("menus.play.on_the_way") : ranked.queue_status.c_str()))
            actions.open = PageId::Ranked;
    }
    else
    {
        if (RankedPlate(list, T("menus.play.ranked"), ranked, true)) actions.ranked.play = true;
    }
    if (online.party.two_vs_two) friends = T("menus.party.two_vs_two");
    if (list.Plate(T("menus.play.friends"), T("menus.play.friends_about"), true, friends.c_str()))
        actions.open = PageId::PrivateMatch;
    // CO-OP VS CPU: the party's two against the CPU; its leader sets it up.
    if (const auto& party = online.party; party.coop && !online.signed_out)
    {
        const std::string with = party.can_coop ? T("menus.coop.with", {{"name", party.coop_partner}})
                                                : party.coop_blocked;
        if (list.Plate(T("menus.coop.plate"), T("menus.coop.about"), party.can_coop, with.c_str()))
            OpenSetup(model, state, actions, kCoopKey);
    }
    if (const auto& rematch = online.rematch; rematch.shown && !online.signed_out)
    {
        const std::string label = Upper(T("menus.play.rematch", {{"name", rematch.opponent.name}}).c_str());
        if (list.Plate(label.c_str(), nullptr, rematch.can, rematch.can ? nullptr : rematch.blocked.c_str()))
            actions.open = PageId::Rematch;
    }
    list.ToBottom();
    StadiumsRow(ranked, list, actions);
}

// REMATCH: the last set this game played (its result, its rules) and the
// way to ask for it again by the same rules; when it is the player's turn,
// with the stadium they pick (the set's to start with). Sent, the menu
// closes and the box in the corner waits for the answer.
void DrawRematch(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& rematch = model.overlay.online.rematch;
    if (!rematch.shown)
    {
        list.Note(T("menus.rematch.gone"));
        return;
    }
    const Person opponent = PersonOf(model, rematch.opponent, false);
    std::vector<std::string> about{rematch.status};
    if (!rematch.rules.empty()) about.push_back(rematch.rules);
    about.push_back(rematch.you_pick ? T("menus.sets.your_pick")
                                     : T("menus.rematch.their_pick", {{"name", rematch.opponent.name}}));
    list.Card(&opponent, T("menus.rematch.last_set"), rematch.title.c_str(), about, ToneOf(rematch.tone),
              rematch.games, rematch.won, rematch.lost);
    auto& pick = state.online;
    if (rematch.you_pick && pick.pick_for != rematch.match)
    {
        pick.pick_for = rematch.match;
        pick.pick_stadium = rematch.stadium;
    }
    const std::string stadium =
        rematch.you_pick ? platform::RuleChoiceLabel(platform::StadiumChoices(), pick.pick_stadium) : std::string();
    const char* value = !rematch.can ? rematch.blocked.c_str() : rematch.you_pick ? stadium.c_str() : nullptr;
    if (list.Plate(T("menus.rematch.send"), nullptr, rematch.can, value))
    {
        actions.online.rematch = true;
        if (rematch.you_pick) actions.online.stadium = pick.pick_stadium;
    }
    if (rematch.you_pick && rematch.can)
        Choices(list, T("menus.setup.stadium"), platform::StadiumChoices(), pick.pick_stadium);
    if (rematch.can) ViewableSwitch(list, actions, model.overlay.online.viewable, rematch.viewable_about);
}

// A section of the online lists, each player to their page.
void DrawSection(const PageModel& model, List& list, PageActions& actions, overlay::OnlinePanelSection::Id id)
{
    const auto& online = model.overlay.online;
    if (online.signed_out)
    {
        list.Note(T("menus.players.no_profile"));
        return;
    }
    for (const auto& section : online.sections)
    {
        if (section.id != id) continue;
        if (!section.aside.empty()) list.Note(section.aside.c_str());
        if (section.rows.empty())
        {
            list.Note(section.empty.c_str());
            if (!section.hint.empty()) list.Note(section.hint.c_str());
        }
        for (const auto& row : section.rows)
        {
            const Person person = PersonOf(model, row);
            if (list.PlayerRow(person, row.name.c_str(), row.state.c_str(), ToneOf(row.tone),
                               row.version.empty() ? nullptr : row.version.c_str(), nullptr))
            {
                actions.open = PageId::Player;
                actions.open_key = row.key;
            }
        }
    }
}

// FRIEND LIST (issue #264): everything about the friends and the party. The
// party invites to answer, the party, the friend requests (each only while
// there are any), all of the friends (those online first, the others as
// offline, then the requests the player sent, greyed), ADD FRIEND (FIND A
// PLAYER), the last opponents of a set who aren't friends, and the players the
// player blocked; each to their page. Challenges are PRIVATE MATCH's.
void DrawFriends(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    using Id = overlay::OnlinePanelSection::Id;
    const auto& online = model.overlay.online;
    if (online.signed_out)
    {
        DrawNoProfile(model, list, actions);
        return;
    }
    const auto& party = online.party;
    const auto player = [&](const overlay::OnlinePanelRow& row, const char* status, PageId page) {
        if (!list.PlayerRow(PersonOf(model, row), row.name.c_str(), status, Tone::Party, nullptr, nullptr)) return;
        actions.open = page;
        actions.open_key = row.key;
    };
    if (!party.invites.empty())
    {
        list.Caption(T("menus.party.invites"));
        for (const auto& row : party.invites) player(row, T("menus.party.invites_you"), PageId::Player);
    }
    if (party.full())
    {
        // The partner (their page has KICK PLAYER and MAKE PARTY LEADER, for
        // the leader) or P2, and the way out of a party with a partner.
        list.Caption(T("menus.party.title"));
        bool partner = false;
        for (const auto& member : party.members)
        {
            if (member.you) continue;
            partner |= !member.guest;
            player(member.row, member.leader ? T("menus.party.leader") : T("menus.party.member"), PageId::Party);
        }
        if (partner && list.Plate(T("menus.party.leave"))) actions.online.party_leave = true;
    }
    if (SectionRows(online, Id::Requests) > 0)
    {
        list.Caption(T("menus.friends.requests"));
        DrawSection(model, list, actions, Id::Requests);
    }
    // An invite or a request coming in above moves no friend from under the hand.
    list.KeepLitBelow();
    list.Caption(T("menus.friends.friends"));
    DrawSection(model, list, actions, Id::Friends);
    if (list.Plate(T("menus.party.add_friend")))
    {
        actions.open = PageId::FindPlayer;
        state.find = {};
    }
    list.Caption(T("menus.friends.recent"));
    DrawSection(model, list, actions, Id::Recent);
    if (SectionRows(online, Id::Blocked) > 0)
    {
        list.Caption(T("menus.friends.blocked"));
        DrawSection(model, list, actions, Id::Blocked);
    }
}

// PRIVATE MATCH (issue #264): only challenges. The set still to be played
// first (a challenge to answer, the player's own waiting for its answer), then
// the friends online and the last opponents of a set, each to the match's
// setup: its rules, and SEND CHALLENGE (greyed, why on it, when they can't be
// challenged now). Only friends challenge each other: an opponent who isn't
// one opens their page, with SEND FRIEND REQUEST. The friends and the party
// are FRIEND LIST's, linked at the end.
void DrawPrivateMatch(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    using Id = overlay::OnlinePanelSection::Id;
    using Stage = overlay::OnlinePanelSet::Stage;
    const auto& online = model.overlay.online;
    if (online.signed_out)
    {
        DrawNoProfile(model, list, actions);
        return;
    }
    if (!online.note.empty()) list.Note(online.note.c_str());
    if (online.set.stage != Stage::None && online.set.stage != Stage::Ended) DrawSet(model, state, list, actions);
    // A challenge coming in puts no ACCEPT under a press meant for a friend.
    list.KeepLitBelow();
    const auto opponents = [&](const overlay::OnlinePanelSection& section) {
        bool any = false;
        for (const auto& row : section.rows)
        {
            // A Mii whose player has no Recharged profile plays no sets.
            if (row.player_id == 0) continue;
            any = true;
            // Why a stranger can't be challenged, rather than how they are.
            const bool stranger = row.stranger;
            if (!list.PlayerRow(PersonOf(model, row), row.name.c_str(),
                                stranger ? T("menus.blocked.not_friend") : row.state.c_str(),
                                stranger ? Tone::Away : ToneOf(row.tone),
                                row.version.empty() ? nullptr : row.version.c_str(), nullptr))
                continue;
            if (!stranger)
            {
                OpenSetup(model, state, actions, row.key);
                continue;
            }
            actions.open = PageId::Player;
            actions.open_key = row.key;
        }
        return any;
    };
    for (const auto& section : online.sections)
    {
        if (section.id != Id::Online) continue;
        list.Caption(T("menus.players.online_now"));
        if (!opponents(section)) list.Note(section.empty.c_str());
    }
    for (const auto& section : online.sections)
    {
        if (section.id != Id::Recent || section.rows.empty()) continue;
        list.Caption(T("menus.friends.recent"));
        opponents(section);
    }
    FriendListPlate(model, list, actions);
}

// FIND A PLAYER: a name typed (looked for once the typing pauses, or at
// Return), then the players the server finds by it, online or not, each to
// their page (SEND FRIEND REQUEST; CHALLENGE for a friend). The server
// forgives how it is written: letter case, accents, spaces, a part of the
// name, a typo.
void DrawFindPlayer(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& online = model.overlay.online;
    if (online.signed_out)
    {
        DrawNoProfile(model, list, actions);
        return;
    }
    auto& find = state.find;
    const double now = ImGui::GetTime();
    const std::string before = find.typed;
    const bool submitted = TypedField(model, list, T("menus.find.name"), find.typed,
                                      T("menus.find.placeholder"), 32);
    if (find.typed != before) find.changed = now;
    // What is looked for: the name as typed, trimmed.
    std::string name = find.typed;
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    if (name.empty()) find.looked_for.clear();
    else if (name != find.looked_for && (submitted || now - find.changed >= 0.4)) find.looked_for = name;
    if (find.looked_for.empty())
    {
        list.Note(T("menus.find.hint"));
        return;
    }
    list.Caption(T("menus.find.players"));
    DrawSection(model, list, actions, overlay::OnlinePanelSection::Id::Found);
}

// UNRANKED MATCH: the search (its setup: the rules, FIND NOW); the
// server finds the opponent, nobody else is listed. Do not disturb is on
// QUICK PLAY.
void DrawRandom(const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& online = model.overlay.online;
    if (online.signed_out)
    {
        DrawNoProfile(model, list, actions);
        return;
    }
    const double now = ImGui::GetTime();
    if (overlay::OnlinePanelSearchRunning(online, state.online, now))
    {
        const std::string time = online.search.active
            ? T("menus.random.search_time", {{"seconds", std::to_string(online.search.seconds)},
                                             {"asked", std::to_string(online.search.asked)}})
            : std::string();
        if (list.Plate(T("menus.you.stop_searching"), nullptr, true, time.c_str()))
        {
            actions.online.stop_search = true;
            state.online.search_sent = -100.0;
        }
    }
    else
    {
        const auto* preset = ChosenPreset(online);
        const bool can = online.can_search && preset;
        const char* about = !online.search_blocked.empty() ? online.search_blocked.c_str()
                          : preset                         ? preset->name.c_str()
                                                           : nullptr;
        if (list.Plate(T("menus.random.find"), nullptr, can, about, preset && preset->official))
            OpenSetup(model, state, actions, kSearchKey);
    }
    if (!online.note.empty()) list.Note(online.note.c_str());
}

// A record as sets "won – lost", with the share won once a set was decided.
std::string SetsText(const platform::StatsRecord& record)
{
    const std::string won = std::to_string(record.series_won), lost = std::to_string(record.series_lost);
    const int decided = record.series_won + record.series_lost;
    if (decided == 0) return T("menus.profile.record", {{"won", won}, {"lost", lost}});
    const int share = int((100.0 * record.series_won / decided) + 0.5);
    return T("menus.profile.record_percent", {{"won", won}, {"lost", lost}, {"percent", std::to_string(share)}});
}

// A player's mariostrikers.gg standing as a card's lines: their rank, then
// their title in its look (the card's look of that line).
std::optional<List::LineLook> AddStanding(std::vector<std::string>& lines, const overlay::OnlinePanelStanding& standing)
{
    if (!standing.rank.empty()) lines.push_back(standing.rank);
    if (standing.title.empty()) return std::nullopt;
    lines.push_back(standing.title);
    return List::LineLook{lines.size() - 1, standing.title_look.colour, standing.title_look.glow};
}

// A player's standing on their card, as mariostrikers.gg's profile card:
// with a rank, the title among the lines (its look returned) and the rank in
// `rank`'s box (the placement matches while unranked), and the strip of the
// season reward level for the player's own (`season`); without one, as
// AddStanding.
std::optional<List::LineLook> AddCardStanding(const PageModel& model, std::vector<std::string>& lines,
                                              const overlay::OnlinePanelStanding& standing, bool season,
                                              std::optional<List::CardRank>& rank)
{
    const auto& site = standing.site;
    if (site.rank.empty()) return AddStanding(lines, standing);
    std::optional<List::LineLook> look;
    if (!standing.title.empty())
    {
        lines.push_back(standing.title);
        look = List::LineLook{lines.size() - 1, standing.title_look.colour, standing.title_look.glow};
    }
    List::CardRank shown;
    shown.rank = Upper(site.rank.c_str());
    if (site.elo) shown.elo = std::to_string(*site.elo);
    shown.one_v_one = T("menus.profile.one_v_one");
    if (model.image) shown.icon = (*model.image)(std::string(overlay::kRankAtlas));
    shown.cell = overlay::RankCell(site.rank, site.tier);
    // The season reward level, on the player's own card: UNRANKED with the
    // placement matches until those are played.
    if (const auto& reward = site.season_reward; season && (reward || site.placement_required > 0))
    {
        shown.season = T("menus.profile.season_reward_level");
        shown.season_name = Upper(reward ? reward->name.c_str() : site.rank.c_str());
        shown.season_count = overlay::SeasonRewardCount(site);
        shown.season_cell = overlay::SeasonRewardCell(reward ? int(reward->number) : 0);
    }
    rank = std::move(shown);
    return look;
}

// PROFILE: the player, their record of all time, and all their friends.
void DrawProfile(const PageModel& model, List& list, PageActions& actions)
{
    const auto& online = model.overlay.online;
    if (online.signed_out)
    {
        DrawNoProfile(model, list, actions);
        return;
    }
    const auto& me = online.me;
    const Person you = PersonOf(model, me.image, me.initials, me.tint_seed, -1, me.country);
    std::vector<std::string> lines;
    if (!me.detail.empty()) lines.push_back(me.detail);
    // With a rank on mariostrikers.gg, as the site's profile card.
    std::optional<List::CardRank> rank;
    const auto look = AddCardStanding(model, lines, me.standing, true, rank);
    list.Card(&you, nullptr, me.name.c_str(), lines, Tone::Neutral, 0, 0, 0, look, rank ? &*rank : nullptr);
    if (!online.message.empty()) list.Note(online.message.c_str());
    // A player with a profile on mariostrikers.gg picks their title there
    // (where it shows is on TITLE).
    if (!me.standing.rank.empty() || !me.standing.title.empty())
        if (list.Row(T("menus.profile.title_row"),
                     me.standing.title.empty() ? T("menus.titles.none") : me.standing.title.c_str()))
            actions.open = PageId::Titles;
    if (model.account.available
        && list.Row(T("switch.profile.account"), model.account.discord_name.empty()
                        ? T("switch.profile.account_plain")
                        : T("switch.profile.connected", {{"name", model.account.discord_name}}).c_str(),
                    T("switch.profile.account_about")))
        actions.open = PageId::Account;

    list.Caption(T("menus.profile.stats"));
    if (online.stats_missing) list.Note(T("menus.profile.no_stats"));
    else if (!online.stats) list.Note(T("menus.common.loading"));
    else
    {
        // Sets won and lost: RANKED (it opens its page, this season and
        // today) and unranked (friends, quick matches, the game's friendly
        // online; the server's "friends").
        if (const auto* ranked = online.stats->Mode("ranked"))
            if (list.Row(T("menus.profile.ranked"), SetsText(ranked->all).c_str())) actions.open = PageId::Ranked;
        if (const auto* unranked = online.stats->Mode("friends"))
            list.Row(T("menus.profile.unranked"), SetsText(unranked->all).c_str());
    }

    list.Caption(T("menus.profile.friends"));
    DrawSection(model, list, actions, overlay::OnlinePanelSection::Id::Friends);
}

// TITLE: the titles the player can pick on mariostrikers.gg (servers from
// 1.3.28), NO TITLE first; the one shown is ticked. A pick goes back to
// PROFILE, which shows it once the site took it.
void DrawTitles(const PageModel& model, List& list, PageActions& actions)
{
    const auto& online = model.overlay.online;
    if (!online.titles_error.empty()) list.Note(overlay::TitleErrorText(online.titles_error));
    if (online.title_picking)
    {
        list.Note(T("menus.titles.picking"));
        return;
    }
    if (!online.titles)
    {
        if (online.titles_error.empty()) list.Note(T("menus.common.loading"));
        return;
    }
    list.Note(T("menus.profile.title_about"));
    const auto& titles = *online.titles;
    const bool locked = !titles.locked_until.empty();
    if (locked) list.Note(T("menus.titles.locked_until", {{"date", titles.locked_until.substr(0, 10)}}).c_str());
    const auto plate = [&](const std::string& code, const char* label, const std::string& style) {
        const bool shown = titles.selected == code;
        // Each in its look, as the card shows it (No title plain).
        const auto look = code.empty() ? platform::MarioStrikersTitleLook{0xDCE4E8, std::nullopt}
                                       : platform::TitleLookOf(style);
        if (list.TitlePlate(label, look.colour, look.glow, !locked, shown ? T("menus.titles.current") : nullptr)
            && !shown)
        {
            actions.online.pick_title = code;
            actions.back = true;
        }
    };
    plate({}, T("menus.titles.none"), {});
    for (const auto& title : titles.titles) plate(title.code, title.title.c_str(), title.title_style);
}

// The friendship's buttons: ACCEPT and DECLINE a friend request they sent,
// WITHDRAW REQUEST the player's, REMOVE FRIEND (for both) or SEND FRIEND
// REQUEST; a Mii's ADD or REMOVE FRIEND (Mii friends are the player's own
// list). A Discord friend stays Discord's: no buttons but a request's. A
// player's buttons go back to the list they came from, which shows what
// changed (and a second press can't undo it on the same spot); a request
// sent or accepted goes back to FRIEND LIST, where the player
// now is (from FIND A PLAYER too, past its search).
// The party's buttons on a player's screen: their invite to answer, the
// player's to withdraw, INVITE TO PARTY (greyed, why on it, when it can't go
// now), or for the partner MAKE PARTY LEADER and KICK PLAYER (the leader's)
// or LEAVE PARTY.
void PartyButtons(const overlay::OnlinePanelRow& row, const overlay::OnlinePanelParty& party, List& list,
                  PageActions& actions)
{
    if (!party.known || row.kind != overlay::OnlinePanelRow::Kind::Player) return;
    if (row.party_invites_you)
    {
        if (list.Plate(T("menus.party.accept"))) actions.online.party_accept = row.player_id;
        if (list.Plate(T("menus.party.decline")))
        {
            actions.online.party_decline = row.player_id;
            actions.back = true;
        }
        return;
    }
    if (row.party_invited)
    {
        if (list.Plate(T("menus.party.withdraw"), nullptr, true, T("menus.party.invited")))
            actions.online.party_withdraw = row.player_id;
        return;
    }
    if (row.party_member)
    {
        if (party.you_lead)
        {
            if (list.Plate(T("menus.party.make_leader"))) actions.online.party_leader = row.player_id;
            if (list.Plate(T("menus.party.kick")))
            {
                actions.online.party_kick = row.player_id;
                actions.back = true;
            }
        }
        else if (list.Plate(T("menus.party.leave")))
        {
            actions.online.party_leave = true;
            actions.back = true;
        }
        return;
    }
    const char* why = row.can_party_invite || row.party_blocked.empty() ? nullptr : row.party_blocked.c_str();
    if (list.Plate(T("menus.party.invite"), nullptr, row.can_party_invite, why))
        actions.online.party_invite = row.player_id;
}

void FriendButton(const overlay::OnlinePanelRow& row, List& list, PageActions& actions)
{
    using Request = overlay::OnlinePanelRow::Request;
    if (row.kind == overlay::OnlinePanelRow::Kind::Mii)
    {
        if (!row.can_befriend) return;
        if (list.Plate(row.is_friend ? T("menus.player.remove_friend") : T("menus.player.add_friend")))
            row.is_friend ? void(actions.online.remove_mii_friend = row.mii_profile)
                          : void(actions.online.add_mii_friend = row.mii_profile);
        return;
    }
    const auto befriend = [&](const char* label) {
        if (!list.Plate(label)) return;
        actions.online.add_friend = row.player_id;
        actions.back_to = PageId::Friends;
    };
    const auto unfriend = [&](const char* label) {
        if (!list.Plate(label)) return;
        actions.online.remove_friend = row.player_id;
        actions.back = true;
    };
    if (row.request == Request::Received)
    {
        befriend(T("menus.player.accept_request"));
        unfriend(T("menus.player.decline_request"));
    }
    else if (!row.can_befriend) return;
    else if (row.request == Request::Sent) unfriend(T("menus.player.withdraw_request"));
    else if (row.is_friend) unfriend(T("menus.player.remove_friend"));
    else befriend(T("menus.player.send_request"));
}

// BLOCK PLAYER, pressed twice (it ends the friendship and their party too),
// or UNBLOCK PLAYER: back to FRIEND LIST, which lists the blocked players.
void BlockButton(const overlay::OnlinePanelRow& row, PageState& state, List& list, PageActions& actions)
{
    if (row.is_blocked)
    {
        if (!list.Plate(T("menus.player.unblock"))) return;
        actions.online.unblock = row.player_id;
        actions.back_to = PageId::Friends;
        return;
    }
    if (!row.can_block) return;
    auto& block = state.block;
    const int frame = ImGui::GetFrameCount();
    if (block.player != row.player_id || block.drawn + 1 < frame) block.confirm = false;
    block.player = row.player_id;
    block.drawn = frame;
    if (block.confirm) list.Note(T("menus.player.block_note"));
    if (!list.Plate(block.confirm ? T("menus.player.really_block") : T("menus.player.block"))) return;
    if (!block.confirm)
    {
        block.confirm = true;
        return;
    }
    actions.online.block = row.player_id;
    actions.back_to = PageId::Friends;
}

void DrawPlayer(const std::string& key, const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto* row = overlay::FindRow(model.overlay.online, key);
    if (!row)
    {
        list.Note(T("menus.player.gone"));
        return;
    }
    // Who they are and how they are.
    const Person person = PersonOf(model, *row);
    std::vector<std::string> lines{row->status};
    if (!row->detail.empty()) lines.push_back(row->detail);
    // Their rank as the player's own card shows it, without the season
    // reward level (the player's own).
    std::optional<List::CardRank> rank;
    const auto look = AddCardStanding(model, lines, row->standing, false, rank);
    if (!row->version.empty()) lines.push_back(T("menus.player.version", {{"version", row->version}}));
    list.Card(&person, row->is_friend ? T("menus.player.friend") : T("menus.player.player"), row->name.c_str(), lines,
              ToneOf(row->tone), 0, 0, 0, look, rank ? &*rank : nullptr);
    // CHALLENGE: the match's setup, once they can be challenged; greyed
    // until then, why on it. Only friends challenge each other: a stranger's
    // page has no CHALLENGE, a blocked player's only UNBLOCK PLAYER.
    if (row->is_blocked)
    {
        BlockButton(*row, state, list, actions);
        return;
    }
    const auto& online = model.overlay.online;
    const bool can = row->can_challenge && !online.presets.empty();
    const char* why = can || row->blocked.empty() ? nullptr : row->blocked.c_str();
    if (!row->stranger && list.Plate(T("menus.player.challenge"), nullptr, can, why))
        OpenSetup(model, state, actions, row->key);
    PartyButtons(*row, online.party, list, actions);
    FriendButton(*row, list, actions);
    BlockButton(*row, state, list, actions);
}

// A member of the player's party, from the party bar: the partner's own page;
// the player (LEAVE PARTY, or how to make one), P2 (KICK PLAYER: they leave
// this computer's team).
void DrawParty(const std::string& key, const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& party = model.overlay.online.party;
    const overlay::OnlinePanelParty::Member* member = nullptr;
    for (const auto& one : party.members)
        if (one.row.key == key) member = &one;
    if (!member)
    {
        list.Note(T("menus.party.gone"));
        return;
    }
    if (!member->you && !member->guest)
    {
        DrawPlayer(key, model, state, list, actions);
        return;
    }
    const Person person = PersonOf(model, member->row, false);
    std::vector<std::string> lines;
    if (member->guest) lines.push_back(T("menus.party.guest_about"));
    else if (party.full()) lines.push_back(member->leader ? T("menus.party.you_lead") : T("menus.party.they_lead"));
    else lines.push_back(T("menus.party.how_to"));
    if (!party.guest_blocked.empty() && !member->guest) lines.push_back(party.guest_blocked);
    list.Card(&person, member->leader ? T("menus.party.leader") : T("menus.party.member"), member->row.name.c_str(),
              lines, Tone::Party);
    if (member->guest)
    {
        if (list.Plate(T("menus.party.kick")))
        {
            actions.online.party_guest_out = true;
            actions.back = true;
        }
        return;
    }
    if (party.full() && list.Plate(T("menus.party.leave")))
    {
        actions.online.party_leave = true;
        actions.back = true;
    }
    if (list.Plate(T("menus.online.friends"))) actions.open = PageId::Friends;
}

std::string GameLength(int seconds)
{
    if (seconds % 60 == 0) return T("menus.setup.minutes", {{"minutes", std::to_string(seconds / 60)}});
    return std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60);
}

// One of a few values as buttons (the value kept among them).
void Values(List& list, const char* label, std::vector<int> values, int& value,
            const std::function<std::string(int)>& text)
{
    if (std::find(values.begin(), values.end(), value) == values.end())
    {
        values.push_back(value);
        std::sort(values.begin(), values.end());
    }
    std::vector<std::string> names;
    int chosen = 0;
    for (std::size_t n = 0; n < values.size(); ++n)
    {
        names.push_back(text(values[n]));
        if (values[n] == value) chosen = int(n);
    }
    if (const auto picked = list.Choice(label, names, chosen)) value = values[std::size_t(*picked)];
}

// One of the choices of a list, stepped through by name.
void Choices(List& list, const char* label, const std::vector<platform::RuleChoice>& choices, std::string& key)
{
    if (const auto step = list.Cycle(label, platform::RuleChoiceLabel(choices, key).c_str()))
        key = platform::StepRuleChoice(choices, key, *step);
}

void DrawSetup(const std::string& key, const PageModel& model, PageState& state, List& list, PageActions& actions)
{
    const auto& online = model.overlay.online;
    const bool coop = key == kCoopKey;
    const bool search = key == kSearchKey;
    const auto* row = search || coop ? nullptr : overlay::FindRow(online, key);
    auto& setup = state.online;
    if ((!search && !coop && !row) || (coop && !online.party.coop) || online.presets.empty()
        || setup.setup_for != key)
    {
        list.Note(coop ? T("menus.coop.gone") : !search && !row ? T("menus.player.gone") : T("menus.players.no_rules"));
        return;
    }
    const int count = int(online.presets.size());
    setup.preset = std::clamp(setup.preset, 0, count - 1);
    const auto& preset = online.presets[std::size_t(setup.preset)];
    auto& rules = setup.rules;
    // (The CPU's skill of a co-op set is its own row: no change of the rules.)
    platform::MatchRules compared = rules;
    if (coop) compared.skill = preset.rules.skill;
    const bool changed = !(compared == preset.rules);
    if (coop)
    {
        const auto& party = online.party;
        std::optional<Person> partner;
        for (const auto& member : party.members)
            if (!member.you && !member.guest) partner = PersonOf(model, member.row);
        const std::string with = T("menus.coop.with", {{"name", party.coop_partner}});
        list.Card(partner ? &*partner : nullptr, T("menus.coop.kicker"), with.c_str(), {T("menus.coop.card")},
                  Tone::Party);
        const std::string going = !party.can_coop ? party.coop_blocked
            : changed ? T("menus.setup.changed_rules", {{"rules", preset.name}})
                      : preset.name;
        if (list.Plate(T("menus.coop.start"), nullptr, party.can_coop, going.c_str(),
                       preset.official && !changed && party.can_coop))
        {
            auto challenge = overlay::MakeOnlinePanelChallenge(preset, compared, 0);
            if (rules.skill != preset.rules.skill)
            {
                challenge.rule_set = 0;
                challenge.rules = rules;
            }
            challenge.opponent = party.coop_partner;
            actions.online.coop = challenge;
            actions.online.set_challenge_rules = preset.name;
            actions.back = true;
        }
        list.Caption(T("menus.coop.cpu"));
        Choices(list, T("menus.coop.cpu_skill"), platform::CpuSkillChoices(), rules.skill);
    }
    // A search runs from its request until the server has it, or says why not.
    const double now = ImGui::GetTime();
    const bool searching = overlay::OnlinePanelSearchRunning(online, setup, now) && search;
    if (row)
    {
        const Person person = PersonOf(model, *row);
        list.Card(&person, nullptr, row->name.c_str(), {row->status}, ToneOf(row->tone));
    }
    // The way on first (the rules it goes out with on it, or why it can't go
    // now), the rules under it.
    const bool can = coop ? false : search ? online.can_search || searching : row->can_challenge;
    const char* label = !search ? T("menus.setup.send_challenge")
        : searching             ? T("menus.setup.stop_searching")
                                : T("menus.setup.find_now");
    const std::string going = !can && row && !row->blocked.empty() ? row->blocked
        : changed ? T("menus.setup.changed_rules", {{"rules", preset.name}})
                  : preset.name;
    // The official rules, as they are: with their badge.
    const bool official = preset.official && !changed && (can || !row || row->blocked.empty());
    if (!coop && list.Plate(label, nullptr, can, searching ? nullptr : going.c_str(), official))
    {
        if (searching)
        {
            actions.online.stop_search = true;
            setup.search_sent = -100.0;
        }
        else
        {
            auto challenge = overlay::MakeOnlinePanelChallenge(preset, rules, search ? 0 : row->player_id);
            challenge.discord_friend = row && row->discord;
            if (row) challenge.opponent = row->name;
            actions.online.set_challenge_rules = preset.name;
            if (search)
            {
                actions.online.search = challenge;
                setup.search_sent = now;
                // Give and take: who looks for an opponent can be found.
                if (!online.me.available && online.me.can_set_available) actions.online.set_available = true;
            }
            else
            {
                actions.online.challenge = challenge;
                actions.back = true;
            }
        }
    }
    if (searching) return;
    if (row && can && online.viewable)
    {
        list.Caption(T("menus.watchable.caption"));
        ViewableSwitch(list, actions, online.viewable, T("menus.watchable.ask_about", {{"name", row->name}}));
    }
    list.Caption(T("menus.setup.preset"));
    if (const auto step = list.Cycle(T("menus.setup.start_from"), preset.name.c_str(), nullptr, preset.official))
    {
        setup.preset = (setup.preset + *step + count) % count;
        const std::string skill = rules.skill;
        rules = online.presets[std::size_t(setup.preset)].rules;
        if (coop) rules.skill = skill;
    }
    list.Caption(T("menus.setup.match"));
    Values(list, T("menus.setup.series"), {1, 3, 5, 7}, rules.games, [](int n) { return std::to_string(n); });
    const std::vector<std::string> limits{T("menus.setup.by_time"), T("menus.setup.by_goals")};
    if (const auto picked = list.Choice(T("menus.setup.win_by"), limits, rules.limit == "goals" ? 1 : 0))
        rules.limit = *picked == 1 ? "goals" : "time";
    if (rules.limit == "goals")
        Values(list, T("menus.setup.goals"), {3, 4, 5, 6, 7, 8, 9, 10}, rules.goals,
               [](int n) { return std::to_string(n); });
    else Values(list, T("menus.setup.time"), {120, 180, 240, 300}, rules.time, GameLength);
    Choices(list, T("menus.setup.stadium"), platform::StadiumChoices(), rules.stadium);
    list.Caption(T("menus.setup.cheats"));
    Choices(list, T("menus.setup.stadium_cheat"), platform::StadiumCheatChoices(), rules.stadium_cheat);
    Choices(list, T("menus.setup.player_cheat"), platform::PlayerCheatChoices(), rules.player_cheat);
    Choices(list, T("menus.setup.powerup_cheat"), platform::PowerupCheatChoices(), rules.powerup_cheat);
    list.Caption(T("menus.setup.gameplay"));
    for (const auto& tweak : platform::RuleTweakChoices())
    {
        const auto found = std::find(rules.tweaks.begin(), rules.tweaks.end(), tweak.key);
        const bool on = found != rules.tweaks.end();
        if (const auto next = list.Switch(tweak.label, on))
        {
            if (!*next) rules.tweaks.erase(found);
            else
            {
                rules.tweaks.push_back(tweak.key);
                std::sort(rules.tweaks.begin(), rules.tweaks.end());
            }
        }
    }
}

std::string Record(const platform::LeaderboardEntry& entry);
std::string LadderRecord(const platform::LadderRow& row);

// STADIUM PREFERENCES (issue #278): every stadium in the order of the game's
// own stadium screen; a press goes from neutral to liked to disliked and
// back, RESET ALL in the footer clears them.
void DrawStadiums(const PageModel& model, List& list, PageActions& actions)
{
    using platform::StadiumChoice;
    const auto& ranked = model.overlay.ranked;
    if (ranked.signed_out || ranked.stadiums_missing || !ranked.stadiums)
    {
        list.Note(ranked.signed_out         ? T("menus.stadiums.no_profile")
                  : ranked.stadiums_missing ? T("menus.stadiums.missing")
                                            : T("menus.common.loading"));
        return;
    }
    platform::StadiumPreferences preferences = *ranked.stadiums;
    const auto& stadiums = platform::PreferenceStadiums();

    // What they do, and how many of each are chosen.
    const auto head = list.Strip(34.0f);
    const auto& p = head.p;
    ImFont* font = head.fonts.small;
    const float line = (head.top + head.bottom) * 0.5f;
    const ImU32 white = p.Col(250, 250, 250), grey = p.Col(196, 204, 208), accent = p.Col(255, 205, 150);
    constexpr float kThumb = 25.0f;
    float size = kSmallSize;
    const auto put = [&](float x, float y, const char* text, ImU32 colour) {
        p.Text(font, size, x, y, text, colour, 0.0f);
        return x + p.TextWidth(font, size, text);
    };
    const auto thumb = [&](float x, float y, bool up) {
        DrawThumb(p, x + kThumb * 0.5f, y, kThumb, up, ThumbColour(p, up));
        return x + kThumb;
    };
    float x = put(head.x0 + 4.0f, line, T("menus.ranked.title"), accent) + 22.0f;
    x = put(thumb(x, line, true) + 9.0f, line, T("menus.stadiums.more_often"), white) + 22.0f;
    x = put(thumb(x, line, false) + 9.0f, line, T("menus.stadiums.less_often"), white) + 22.0f;
    put(x, line, T("menus.stadiums.limit", {{"count", std::to_string(platform::kStadiumPreferencesMost)}}).c_str(),
        grey);
    x = head.x1 - 4.0f;
    for (const bool up : {false, true})
    {
        const std::string count = std::to_string((up ? preferences.liked : preferences.disliked).size()) + "/"
            + std::to_string(platform::kStadiumPreferencesMost);
        x -= p.TextWidth(font, kSmallSize, count.c_str());
        put(x, line, count.c_str(), white);
        x -= 9.0f + kThumb;
        thumb(x, line, up);
        x -= 22.0f;
    }

    // The stadiums, the lit one last (its frame over its neighbours).
    const auto cells = list.Grid(int(stadiums.size()), 5, 137.0f);
    const auto tile = [&](std::size_t n) {
        StadiumTile tile;
        tile.name = Upper(T(stadiums[n].name));
        tile.picture = model.image ? (*model.image)("stadium:" + std::string(stadiums[n].key)) : ImTextureID(0);
        tile.choice = platform::ChoiceOf(preferences, stadiums[n].key);
        return tile;
    };
    std::optional<std::size_t> lit;
    for (std::size_t n = 0; n < cells.size(); ++n)
    {
        if (cells[n].pressed && platform::SwitchStadium(preferences, std::string(stadiums[n].key)))
            actions.ranked.stadiums = preferences;
        if (cells[n].lit) lit = n;
        else DrawStadiumTile(p, head.fonts, cells[n], tile(n));
    }
    if (lit) DrawStadiumTile(p, head.fonts, cells[*lit], tile(*lit));
    if (list.FooterPlate(T("menus.stadiums.reset"), !preferences.liked.empty() || !preferences.disliked.empty()))
        actions.ranked.stadiums = platform::StadiumPreferences{};

    // The lit one's name and what a press does to it.
    list.ToBottom();
    const auto foot = list.Strip(61.0f);
    p.Gradient(foot.x0, foot.top, foot.x1, foot.bottom, p.Col(18, 24, 28, 225), p.Col(6, 9, 11, 225));
    p.Rect(foot.x0, foot.top, foot.x1, foot.top + 2.5f, p.Col(255, 132, 24));
    const float mid = (foot.top + foot.bottom) * 0.5f + 1.0f;
    x = foot.x0 + 18.0f;
    size = kSmallSize * 0.88f;
    if (lit)
    {
        x = put(x, mid, Upper(T(stadiums[*lit].name)).c_str(), accent) + 20.0f;
        auto next = preferences;
        if (!platform::SwitchStadium(next, std::string(stadiums[*lit].key)))
            x = put(x, mid, T("menus.stadiums.full"), white);
        else
        {
            const auto arrow = [&](float from) {
                const float at = from + 10.0f, point = at + 24.0f;
                p.Rect(at, mid - 1.5f, point - 8.0f, mid + 1.5f, white);
                p.draw->AddTriangleFilled(p.At(point - 10.0f, mid - 7.0f), p.At(point, mid),
                                          p.At(point - 10.0f, mid + 7.0f), white);
                return point + 10.0f;
            };
            x = put(x, mid, T("menus.stadiums.press"), white) + 14.0f;
            x = arrow(thumb(x, mid, true));
            x = arrow(thumb(x, mid, false));
            x = put(x, mid, T("menus.stadiums.press_none"), white);
        }
    }
    else x = put(x, mid, T("menus.stadiums.reset_about"), white);
    // Where they are kept, in what is left of the line (smaller for a long name).
    const char* saved = T("menus.stadiums.saved");
    const float room = foot.x1 - 18.0f - x - 26.0f, width = p.TextWidth(font, size, saved);
    if (room < width) size *= room / width;
    if (size >= kSmallSize * 0.62f) put(foot.x1 - 18.0f - p.TextWidth(font, size, saved), mid, saved, grey);
}

// RANKED: play it, and the player's places this season and today, each
// opening its board.
void DrawRanked(const PageModel& model, List& list, PageActions& actions)
{
    const auto& ranked = model.overlay.ranked;
    DrawTakeIt(ranked, list, actions);
    if (ranked.queued && !ranked.going)
    {
        // In the queue: the player plays on meanwhile.
        list.Card(nullptr, T("menus.ranked.queue_title"), ranked.queue_status.c_str(), {}, Tone::Busy);
        if (list.Plate(T("menus.ranked.leave_queue"))) actions.ranked.leave_queue = true;
        list.Note(T("menus.ranked.queue_note_auto"));
    }
    else if (ranked.going)
    {
        // Waiting: the player has to go back to a menu the game goes on from.
        if (ranked.waiting) list.Note(T("menus.ranked.waiting"));
        if (list.Plate(T("menus.ranked.stop"), nullptr, true, T("menus.play.on_the_way"))) actions.ranked.stop = true;
    }
    else
    {
        if (RankedPlate(list, T("menus.ranked.play"), ranked, false)) actions.ranked.play = true;
    }
    StadiumsRow(ranked, list, actions);
    if (ranked.boards && !ranked.signed_out && ranked.boards->mariostrikers)
    {
        // mariostrikers.gg's ladder instead of the game's boards: one place.
        list.Caption(T("menus.ranked.your_place"));
        const auto& ladder = *ranked.boards->mariostrikers;
        const auto* you = ladder.You();
        const std::string place = you ? T("menus.ranked.ladder_place", {{"place", std::to_string(you->position)},
                                                                        {"rank", you->rank},
                                                                        {"elo", std::to_string(you->elo)},
                                                                        {"record", LadderRecord(*you)}})
                                      : std::string(T("menus.ranked.ladder_not_placed"));
        const std::string label = ladder.season.empty() ? std::string(T("menus.ranked.season")) : ladder.season;
        if (list.Row(label.c_str(), place.c_str()))
        {
            actions.open = PageId::Leaderboard;
            actions.open_category = 0;
        }
    }
    else if (ranked.boards && !ranked.signed_out)
    {
        list.Caption(T("menus.ranked.your_place"));
        // A row without a game (the game puts an empty one) is no place.
        const auto place = [](const platform::LeaderboardBoard& board) {
            const auto& you = board.you;
            if (!you || you->rank <= 0 || (you->points == 0 && you->wins.value_or(0) + you->losses.value_or(0) == 0))
                return std::string(T("menus.ranked.not_placed"));
            return texts::Count("menus.ranked.place", board.you->points,
                                {{"place", std::to_string(board.you->rank)}, {"record", Record(*board.you)}});
        };
        const std::string season = place(ranked.boards->season), today = place(ranked.boards->daily);
        if (list.Row(T("menus.ranked.season"), season.c_str()))
        {
            actions.open = PageId::Leaderboard;
            actions.open_category = 0;
        }
        if (list.Row(T("menus.ranked.today"), today.c_str()))
        {
            actions.open = PageId::Leaderboard;
            actions.open_category = 1;
        }
    }
}

std::string Record(const platform::LeaderboardEntry& entry)
{
    return (entry.wins ? std::to_string(*entry.wins) : std::string("-")) + " \xE2\x80\x93 "
        + (entry.losses ? std::to_string(*entry.losses) : std::string("-"));
}

// Wins and losses as the boards show them ("5 – 2").
std::string WinLoss(int wins, int losses) { return std::to_string(wins) + " \xE2\x80\x93 " + std::to_string(losses); }

std::string LadderRecord(const platform::LadderRow& row) { return WinLoss(row.wins, row.losses); }

// mariostrikers.gg's ladder of the season, whole, its first ten in view: the
// player's own row also in the footer, and a word when they are not on it.
void DrawLadder(const PageModel& model, const platform::Ladder& ladder, List& list)
{
    if (ladder.rows.empty()) list.Note(T("menus.leaderboard.ladder_nobody"));
    const ImTextureID ranks = model.image ? (*model.image)(std::string(overlay::kRankAtlas)) : ImTextureID(0);
    for (const auto& row : ladder.rows)
    {
        BoardEntry entry;
        entry.place = row.position;
        entry.name = row.name;
        entry.points = std::to_string(row.elo);
        entry.you = row.you;
        entry.ranks = ranks;
        entry.rank_cell = overlay::RankCell(row.rank, row.tier);
        if (entry.rank_cell < 0) entry.record = LadderRecord(row);
        list.BoardRow(entry);
        if (row.you) list.OwnBoardRow(std::move(entry));
    }
    if (!ladder.You()) list.Note(T("menus.leaderboard.ladder_not_on"));
}

// A row of the server's own boards (a server without that ladder).
BoardEntry EntryOf(const platform::LeaderboardEntry& row, bool you)
{
    BoardEntry entry;
    entry.place = row.rank;
    entry.name = row.player.empty() ? row.mii : row.player;
    entry.record = Record(row);
    entry.points = std::to_string(row.points);
    entry.you = you;
    return entry;
}

// How many of the LEADERBOARD's categories are RANKED's own boards (before
// the Ranked Rushes'): mariostrikers.gg's ladder (1V1), else the game's
// season and today.
std::size_t OwnBoards(const PageModel& model)
{
    const auto& boards = model.overlay.ranked.boards;
    return boards && boards->mariostrikers ? 1 : 2;
}

// A Ranked Rush's standings on the LEADERBOARD: its logo with its time left
// (or that it is over), then its players by place once they are published,
// the player's own row also in the footer.
void DrawRushBoard(const PageModel& model, const overlay::RankedModel::BoardRush& rush, List& list)
{
    const auto& standings = model.overlay.ranked.rush_standings;
    const bool known = standings && standings->id == rush.id;
    const bool running = rush.stage == "running", published = known ? standings->published : rush.published;
    const std::string place = known && standings->me ? RushPlace(standings->me, standings->players) : std::string();
    list.RushLine(Upper(rush.name.c_str()), RushLogo(model, rush.name),
                  running ? T("menus.online.rush_ends")
                  : rush.stage == "settling" ? T("menus.leaderboard.rush_over")
                  : published ? T("menus.leaderboard.rush_final")
                              : T("menus.leaderboard.rush_waiting"),
                  running ? RushLeft(rush.left) : std::vector<std::pair<std::string, std::string>>{}, place);
    if (!known)
    {
        list.Note(T("menus.common.loading"));
        return;
    }
    if (!published) list.Note(T("menus.leaderboard.rush_unpublished"));
    else if (standings->standings.empty()) list.Note(T("menus.leaderboard.rush_nobody"));
    for (const auto& row : standings->standings)
    {
        BoardEntry entry;
        entry.place = row.place;
        entry.name = row.name;
        entry.record = WinLoss(row.wins, row.losses);
        entry.points = std::to_string(row.wins);
        // Not by the place: level players share theirs.
        entry.you = standings->me && row.player_id && standings->me->player_id == row.player_id;
        list.BoardRow(entry);
        if (entry.you) list.OwnBoardRow(std::move(entry));
    }
}

void DrawLeaderboard(int category, const PageModel& model, PageState& state, List& list)
{
    const auto& ranked = model.overlay.ranked;
    // A Ranked Rush's, after RANKED's own.
    state.leaderboard_rush = 0;
    if (const std::size_t own = OwnBoards(model); category >= int(own) && std::size_t(category) - own < ranked.board_rushes.size())
    {
        const auto& rush = ranked.board_rushes[std::size_t(category) - own];
        state.leaderboard_rush = rush.id;
        DrawRushBoard(model, rush, list);
        return;
    }
    if (ranked.signed_out)
    {
        list.Note(T("menus.leaderboard.no_profile"));
        return;
    }
    if (ranked.missing)
    {
        list.Note(T("menus.leaderboard.missing"));
        return;
    }
    if (!ranked.boards)
    {
        list.Note(T("menus.common.loading"));
        return;
    }
    if (ranked.boards->mariostrikers)
    {
        DrawLadder(model, *ranked.boards->mariostrikers, list);
        return;
    }
    const bool daily = category == 1;
    const auto& board = daily ? ranked.boards->daily : ranked.boards->season;
    const std::string days = board.first_day == board.last_day || board.last_day.empty()
        ? board.first_day : board.first_day + "  \xE2\x80\x93  " + board.last_day;
    const std::string players = texts::Count("menus.leaderboard.players", board.players);
    const std::string summary = T("menus.leaderboard.summary", {{"days", days}, {"players", players}});
    list.Note(summary.c_str());
    if (board.top.empty())
        list.Note(daily ? T("menus.leaderboard.nobody_today") : T("menus.leaderboard.nobody"));
    bool youShown = false;
    for (const auto& entry : board.top)
    {
        list.BoardRow(EntryOf(entry, entry.you));
        youShown = youShown || entry.you;
    }
    if (board.you && !youShown)
    {
        list.Caption(T("menus.leaderboard.you_caption"));
        list.BoardRow(EntryOf(*board.you, true));
    }
}

void DrawMatch(List& list, PageActions& actions)
{
    if (list.Plate(T("menus.match.continue"))) actions.close = true;
    if (list.Plate(T("menus.match.forfeit"))) actions.open = PageId::Forfeit;
}

void DrawForfeit(const PageModel& model, List& list, PageActions& actions)
{
    if (model.forfeiting)
    {
        list.Note(T("menus.forfeit.leaving"));
        return;
    }
    list.Note(model.tournament_match ? T("menus.forfeit.tournament_note")
              : model.set_match      ? T("menus.forfeit.set_note")
                                     : T("menus.forfeit.match_note"));
    if (list.Plate(T("menus.forfeit.forfeit"))) actions.forfeit = true;
    if (list.Plate(T("menus.common.cancel"))) actions.back = true;
}

// TOURNAMENTS, over the trophy room: the big card (the player's own or the
// newest) with its way in, then the others and the last that ended, each a
// row that opens its page (the footer's BACK leaves the room).
void DrawTournaments(const PageModel& model, List& list, PageActions& actions)
{
    if (!model.tournaments) return;
    const auto& tournaments = *model.tournaments;
    const auto open = [&](const TournamentEntry& entry) {
        actions.open = PageId::Tournament;
        actions.open_key = entry.key;
    };
    if (!tournaments.note.empty()) list.Note(tournaments.note.c_str());
    if (const auto& featured = tournaments.featured)
    {
        const Person picture = PersonOf(model, std::string{}, featured->initials,
                                        std::int64_t(std::hash<std::string>{}(featured->key) & 0x7FFFFFFF), -1,
                                        std::string{});
        list.Card(&picture, featured->kicker.c_str(), featured->name.c_str(), featured->lines, featured->tone);
        if (list.Plate(T("menus.tournaments.open"))) open(*featured);
    }
    const auto rows = [&](const char* caption, const std::vector<TournamentEntry>& entries) {
        if (entries.empty()) return;
        list.Caption(caption);
        for (const auto& entry : entries)
            if (list.Row(entry.name.c_str(), entry.value.c_str(), entry.kicker.c_str())) open(entry);
    };
    rows(T("menus.tournaments.others"), tournaments.others);
    rows(T("menus.tournaments.past"), tournaments.past);
}

// TOURNAMENT, over the trophy room: the player's next set, READY, BRACKET
// (the footer's BACK leaves the room).
void DrawTournament(const PageModel& model, List& list, PageActions& actions)
{
    if (!model.tournament) return;
    const auto& tournament = *model.tournament;
    if (tournament.sample) list.Note(T("menus.tournament.sample"));
    if (!tournament.note.empty()) list.Note(tournament.note.c_str());
    if (tournament.has_set)
    {
        const Person opponent = PersonOf(model, std::string{}, tournament.opponent_initials, 0, -1, std::string{});
        std::vector<std::string> lines{tournament.round, tournament.event};
        if (tournament.games > 0) lines.push_back(texts::Count("menus.common.best_of", tournament.games));
        if (!tournament.score.empty()) lines.push_back(tournament.score);
        list.Card(&opponent, tournament.name.c_str(), tournament.opponent.c_str(), lines);
    }
    else if (!tournament.name.empty()) list.Card(nullptr, nullptr, tournament.name.c_str(), {tournament.event});
    if (list.Plate(tournament.you_ready ? T("menus.tournament.server.unready") : T("menus.tournament.ready"), nullptr,
                   tournament.has_set && tournament.opponent_known))
        actions.tournament_ready = true;
    if (tournament.can_join && list.Plate(T("menus.tournament.server.join"), nullptr, true))
        actions.tournament_join = true;
    if (tournament.can_leave && list.Plate(T("menus.tournament.server.leave"), nullptr, true))
        actions.tournament_leave = true;
    if (list.Plate(T("menus.tournament.bracket"), nullptr, !tournament.bracket.empty()))
        actions.open = PageId::Bracket;
}

// BRACKET: the player's pool, the winners' bracket above the losers' (or the
// main bracket above the ash bracket; the footer's BACK goes back).
void DrawBracket(const PageModel& model, List& list, PageActions& actions)
{
    if (!model.tournament) return;
    const auto& bracket = model.tournament->bracket;
    if (bracket.empty()) list.Note(T("menus.tournament.no_sets"));
    const auto found = std::find_if(bracket.begin(), bracket.end(), [&](const BracketSet& set) {
        return !set.games.empty() && set.id == model.bracket_picked;
    });
    const BracketSet* picked = found == bracket.end() ? nullptr : &*found;
    const bool losers =
        std::any_of(bracket.begin(), bracket.end(), [](const BracketSet& set) { return set.round < 0; });
    const bool ash = model.tournament->ash;
    if (const auto pressed = list.Bracket(bracket, model.bracket_picked, losers ? T(ash ? "menus.bracket.main" : "menus.bracket.winners") : nullptr,
                                          T(ash ? "menus.bracket.ash" : "menus.bracket.losers")))
        actions.bracket_pick = bracket[*pressed].id;
    // Under it, the picked set's games: each its result on the game's screen
    // (a game reported without its stats has only its line).
    if (picked)
        for (const auto& game : picked->games)
        {
            if (list.Plate(game.text.c_str(), nullptr, game.stats.has_value())) actions.game_results = game;
        }
    else if (std::any_of(bracket.begin(), bracket.end(), [](const BracketSet& set) { return !set.games.empty(); }))
        list.Note(T("menus.bracket.pick"));
}

// A ready check: who started it and the time left, each side's computers and
// their answers (the starter's on top), READY and NOT NOW (CANCEL for the
// starter); once it ended, how.
void DrawReadyCheck(const PageModel& model, List& list, PageActions& actions)
{
    const auto& prompt = *model.prompt;
    const auto& card = prompt.ready;
    const auto pictured = [](const overlay::OnlinePanelRow& row) {
        return !row.image.empty() || !row.initials.empty();
    };
    const Person head = PersonOf(model, prompt.opponent, false);
    list.ReadyHead(pictured(prompt.opponent) ? &head : nullptr, card.mode.c_str(), prompt.title.c_str(),
                   prompt.detail.c_str(), card.clock_label.c_str(), card.clock.c_str(), card.left);
    const auto side = [&](const overlay::OverlayPrompt::ReadySide& side, bool top) {
        const std::string caption = side.aside.empty() ? side.label : side.label + " \xC2\xB7 " + side.aside;
        list.Caption(caption.c_str());
        if (!side.cpu.empty()) list.ReadyRow(nullptr, side.cpu.c_str(), nullptr, nullptr, Tone::Neutral, false, top);
        for (const auto& player : side.players)
        {
            const Person person = PersonOf(model, player.person, false);
            list.ReadyRow(pictured(player.person) ? &person : nullptr, player.name.c_str(), player.note.c_str(),
                          player.tag.c_str(), ToneOf(player.tone), player.you, top);
        }
    };
    side(card.top, true);
    list.Versus(card.versus.c_str());
    side(card.bottom, false);
    if (!card.banner.empty()) list.Banner(card.banner.c_str(), ToneOf(card.banner_tone));
    else if (!prompt.primary.empty())
    {
        const std::string primary = Upper(prompt.primary.c_str()), secondary = Upper(prompt.secondary.c_str());
        if (const int pressed = list.PlatePair(primary.c_str(), secondary.c_str())) actions.answer = pressed;
        // The player's pick of the stadium goes with READY.
        if (!prompt.stadium.empty())
        {
            std::string key = prompt.stadium;
            Choices(list, T("menus.setup.stadium"), platform::StadiumChoices(), key);
            if (key != prompt.stadium) actions.prompt_stadium = key;
        }
        ViewableSwitch(list, actions, prompt.viewable, prompt.viewable_about);
    }
    if (!prompt.watch.empty()) list.Note(prompt.watch.c_str());
    if (!prompt.note.empty()) list.Note(prompt.note.c_str());
}

void DrawPrompt(const PageModel& model, List& list, PageActions& actions)
{
    if (!model.prompt) return;
    const auto& prompt = *model.prompt;
    if (prompt.kind == overlay::OverlayPrompt::Kind::ReadyCheck)
    {
        DrawReadyCheck(model, list, actions);
        return;
    }
    const Person person = PersonOf(model, prompt.opponent, false);
    std::vector<std::string> lines;
    if (!prompt.detail.empty()) lines.push_back(prompt.detail);
    if (!prompt.turn.empty()) lines.push_back(prompt.turn);
    if (!prompt.watch.empty()) lines.push_back(prompt.watch);
    // Its kind ("CHALLENGE") is the page's title. The RANKED queue's shows
    // nobody: who the opponent is stays unsaid until RANKED.
    const bool queue = prompt.kind == overlay::OverlayPrompt::Kind::Queue;
    list.Card(queue ? nullptr : &person, nullptr, prompt.title.c_str(), lines, Tone::Neutral,
              prompt.has_score ? prompt.games : 0, prompt.won, prompt.lost);
    const std::string primary = Upper(prompt.primary.c_str()), secondary = Upper(prompt.secondary.c_str());
    // The player's pick of the stadium: the first answer goes with the one
    // under it (shown at its end).
    const std::string stadium =
        prompt.stadium.empty() ? std::string() : platform::RuleChoiceLabel(platform::StadiumChoices(), prompt.stadium);
    if (list.Plate(primary.c_str(), nullptr, true, stadium.empty() ? nullptr : stadium.c_str())) actions.answer = 1;
    if (!prompt.stadium.empty())
    {
        std::string key = prompt.stadium;
        Choices(list, T("menus.setup.stadium"), platform::StadiumChoices(), key);
        if (key != prompt.stadium) actions.prompt_stadium = key;
    }
    ViewableSwitch(list, actions, prompt.viewable, prompt.viewable_about);
    if (!secondary.empty() && list.Plate(secondary.c_str())) actions.answer = 2;
    if (queue && !prompt.note.empty()) list.Note(prompt.note.c_str());
}
// DOMINATION DRAFT: the players' cards as the game's screen has its rows; in a
// search the player's own, then the rows still to come.
void DrawDraft(const PageModel& model, List& list)
{
    const DraftModel& draft = model.draft;
    std::size_t next = 0;
    for (const DraftTeam& team : draft.teams)
    {
        list.TeamHeader(team);
        for (int n = 0; n < team.cards && next < draft.cards.size(); ++n) list.DraftCard(draft.cards[next++]);
    }
    for (; next < draft.cards.size(); ++next) list.DraftCard(draft.cards[next]);
    for (int n = 0; n < draft.waiting; ++n)
    {
        const bool connecting = n < draft.connecting;
        const std::string& own = connecting ? draft.meeting : draft.coming;
        list.DraftSlot(!own.empty() ? own.c_str()
                       : connecting ? T("menus.draft.connecting")
                                    : T("menus.draft.searching"),
                       draft.compact);
    }
    // A running Ranked Rush this match counts for: its logo, its time left,
    // the player's place in it.
    if (const auto& rush = draft.rush)
        list.RushLine(Upper(rush->name.c_str()), RushLogo(model, rush->name), T("menus.draft.rush_counts"),
                      RushLeft(rush->left), RushPlace(rush->me, rush->players));
}

// WATCH LIVE and REPLAYS: a row for each game, which asks whether to watch it.
void DrawLive(const LiveModel& model, const char* about, const char* full, List& list, PageActions& actions)
{
    if (!model.note.empty()) list.Note(model.note.c_str());
    for (const auto& game : model.games)
        // (A full game's question says so; a damaged replay has nothing to show.)
        if (list.LiveRow(game.row, game.row.full ? full : about) && !(game.row.full && IsReplayKey(game.key)))
        {
            actions.open = IsReplayKey(game.key) ? PageId::Replay : PageId::TuneIn;
            actions.open_key = game.key;
        }
}

const LiveModel::Game* FindGame(const LiveModel& model, const std::string& key)
{
    const auto game = std::find_if(model.games.begin(), model.games.end(),
                                   [&](const LiveModel::Game& entry) { return entry.key == key; });
    return game == model.games.end() ? nullptr : &*game;
}

// Where WATCH shows it: in a window of its own beside this game, or in its
// place, with this game back afterwards (a console has no other window).
void WatchWhere(const overlay::GameSettingsModel& settings, List& list)
{
    list.Note(T(settings.watch_new_window && !settings.console ? "menus.live.beside" : "menus.live.in_its_place"));
}

void WindowSwitch(const overlay::GameSettingsModel& settings, List& list, PageActions& actions)
{
    if (settings.console) return;
    SettingSwitch(list, actions, T("menus.live.window"), settings.watch_new_window,
                  overlay::GameSetting::WatchNewWindow);
}

// TUNE IN?: the game, and where it plays.
void DrawTuneIn(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    const auto* game = FindGame(model.live, key);
    if (!game) list.Note(T("menus.live.over"));
    else
    {
        const auto& row = game->row;
        const std::string title =
            T("settings.live.prompt.matchup", {{"home", row.home.name}, {"away", row.away.name}});
        list.Card(nullptr, row.kind.c_str(), title.c_str(), {});
        if (row.full) list.Note(T("settings.live.full_tooltip"));
        else
        {
            WatchWhere(model.overlay.settings, list);
            if (list.Plate(T("menus.live.watch"))) actions.watch = key;
            WindowSwitch(model.overlay.settings, list, actions);
        }
    }
    if (list.Plate(T("menus.live.back"))) actions.back = true;
}

// A replay: the match, WATCH and its match stats.
void DrawReplay(const std::string& key, const PageModel& model, List& list, PageActions& actions)
{
    const auto* game = model.replays ? FindGame(*model.replays, key) : nullptr;
    if (!game)
    {
        list.Note(T("menus.replays.failed"));
        return;
    }
    const ReplayStats* stats = model.replay && model.replay->key == key ? model.replay : nullptr;
    List::LiveGame head = game->row;
    if (stats) AddSidekicks(*stats, head);
    const std::string facts = stats ? stats->facts : std::string();
    if (!facts.empty()) head.under.clear(); // how long it was: among them
    list.LiveHead(head, facts);
    WatchWhere(model.overlay.settings, list);
    if (list.Plate(Upper(T("settings.replays.stats.watch")).c_str())) actions.watch = key;
    WindowSwitch(model.overlay.settings, list, actions);
    if (stats) DrawReplayStats(*stats, {head.home.name, head.away.name}, list);
}
} // namespace

std::string PageTitle(PageId id, const std::string& key, const PageModel& model)
{
    switch (id)
    {
    case PageId::Menu: return T("menus.menu.title");
    case PageId::Options: return T("menus.options.title");
    case PageId::Gameplay: return T("menus.gameplay.title");
    case PageId::Settings: return T("menus.settings.title");
    case PageId::Quit: return T("menus.quit.title");
    case PageId::Online: return T("menus.online.title");
    case PageId::Play: return T("menus.play.title");
    case PageId::Rematch: return T("menus.rematch.title");
    case PageId::PrivateMatch: return T("menus.private_match.title");
    case PageId::Friends: return T("menus.friends.title");
    case PageId::Party:
        if (const auto* row = overlay::FindRow(model.overlay.online, key)) return Upper(row->name.c_str());
        return T("menus.party.title");
    case PageId::Random: return T("menus.random.title");
    case PageId::FindPlayer: return T("menus.find.title");
    case PageId::Profile: return T("menus.profile.title");
    case PageId::Titles: return T("menus.titles.title");
    case PageId::Draft: return model.draft.title.empty() ? T("menus.draft.title") : model.draft.title;
    case PageId::Player:
        if (const auto* row = overlay::FindRow(model.overlay.online, key)) return row->name;
        return T("menus.player.title");
    case PageId::Setup:
        return key == kSearchKey ? T("menus.setup.title_random")
             : key == kCoopKey   ? T("menus.coop.title")
                                 : T("menus.setup.title_challenge");
    case PageId::Ranked: return T("menus.ranked.title");
    case PageId::Stadiums: return T("menus.stadiums.title");
    case PageId::Leaderboard: return T("menus.leaderboard.title");
    case PageId::Prompt:
        if (model.prompt && !model.prompt->kicker.empty()) return model.prompt->kicker;
        return T("menus.prompt.title");
    case PageId::Match: return T("menus.match.title");
    case PageId::Forfeit: return T("menus.forfeit.title");
    case PageId::Live: return T("menus.live.title");
    case PageId::Replays: return T("menus.replays.title");
    case PageId::TuneIn: return T("menus.live.tune_in");
    case PageId::Replay: return T("menus.replays.replay");
    case PageId::Watching: return T("menus.watch_options.title");
    case PageId::Account:
        return model.overlay.online.signed_out ? T("switch.profile.title_new") : T("switch.profile.title");
    case PageId::Tournaments: return T("menus.tournaments.title");
    case PageId::Tournament: return T("menus.tournament.title");
    case PageId::Bracket: return T("menus.bracket.title");
    case PageId::Training: return T("menus.training.title");
    case PageId::Bluetooth: return T("menus.bluetooth.title");
    case PageId::Keys: return T("menus.keys.title");
    case PageId::Hotkeys: return T("menus.hotkeys.title");
    case PageId::OwnMusic: return T("menus.music.title");
    case PageId::MusicSong:
        return MusicPlaceIndex(key) >= 0
            ? Upper(texts::MusicPlaceName(kMusicPlaces[std::size_t(MusicPlaceIndex(key))]))
            : std::string(T("menus.music.title"));
    case PageId::Gamepad: return PadTitle(std::size_t(PadSlotOf(key)), false);
    case PageId::PadProfile: return T("menus.pad_profile.title");
    case PageId::PadCalibration: return T("menus.pad_calibration.title");
    case PageId::PadButtons: return PadTitle(std::size_t(PadSlotOf(key)), true);
    case PageId::PadAction:
        return PadKeyOf(key) >= 0 && PadKeyOf(key) % overlay::kPadActionGroup < int(GamepadActionCount)
            ? Upper(texts::PadActionName(std::size_t(PadKeyOf(key) % overlay::kPadActionGroup)))
            : PadTitle(0, true);
    case PageId::Key:
        return KeyActionOf(key) < KeyActionCount ? Upper(texts::KeyActionName(kKeyActions[KeyActionOf(key)]))
                                                 : std::string(T("menus.keys.title"));
    case PageId::Controller:
        return T("menus.controls.player_title",
                 {{"number", std::to_string(key.size() == 1 && key[0] >= '0' && key[0] <= '3' ? key[0] - '0' + 1 : 1)}});
    }
    return "";
}

std::vector<std::string> PageCategories(PageId id, const PageModel& model)
{
    switch (id)
    {
    case PageId::Gameplay:
    {
        std::vector<std::string> names;
        for (const auto& group : overlay::GameOptionGroups()) names.push_back(Upper(group.short_title));
        return names;
    }
    case PageId::Settings:
        return {T("menus.settings.display"), T("menus.settings.sound"), T("menus.settings.controls"),
                T("menus.settings.advanced")};
    case PageId::Watching: return {T("menus.settings.sound"), T("menus.watch_options.picture")};
    case PageId::Leaderboard:
    {
        // RANKED's own (mariostrikers.gg's ladder, 1V1; else the game's two
        // boards), always, then each Ranked Rush's (RankedModel::board_rushes).
        std::vector<std::string> names;
        const auto& boards = model.overlay.ranked.boards;
        if (boards && boards->mariostrikers) names.push_back(T("menus.leaderboard.one_v_one"));
        else names = {T("menus.leaderboard.season"), T("menus.leaderboard.today")};
        for (const auto& rush : model.overlay.ranked.board_rushes) names.push_back(Upper(rush.name.c_str()));
        return names;
    }
    default: return {};
    }
}

bool PageWide(PageId id)
{
    // All but the hubs and the questions: room for a page's lists and for
    // the facts on its buttons.
    switch (id)
    {
    case PageId::Menu:
    case PageId::Options:
    case PageId::Online:
    case PageId::Quit:
    case PageId::Prompt:
    case PageId::Match:
    case PageId::Forfeit:
    case PageId::TuneIn:
    case PageId::Tournament: return false;
    default: return true;
    }
}

bool PageCompact(PageId id)
{
    return id == PageId::Prompt || id == PageId::Match || id == PageId::Forfeit || id == PageId::TuneIn;
}

bool PageTakesText(PageId id)
{
    return id == PageId::FindPlayer || id == PageId::PadProfile || id == PageId::Account;
}

void DrawPage(PageId id, int category, const std::string& key, const PageModel& model, PageState& state, List& list,
              PageActions& actions)
{
    switch (id)
    {
    case PageId::Menu: DrawMenu(model, list, actions); break;
    case PageId::Options: DrawOptions(model, list, actions); break;
    case PageId::Quit: DrawQuit(model, list, actions); break;
    case PageId::Gameplay: DrawGameplay(category, model, list, actions); break;
    case PageId::Settings:
        if (category == kSettingsSound) DrawSound(model, list, actions);
        else if (category == kSettingsControls) DrawControls(model, list, actions);
        else if (category == kSettingsAdvanced) DrawAdvanced(model, list, actions);
        else DrawDisplay(model, list, actions);
        break;
    case PageId::Online: DrawOnline(model, state, list, actions); break;
    case PageId::Play: DrawPlay(model, state, list, actions); break;
    case PageId::Rematch: DrawRematch(model, state, list, actions); break;
    case PageId::PrivateMatch: DrawPrivateMatch(model, state, list, actions); break;
    case PageId::Friends: DrawFriends(model, state, list, actions); break;
    case PageId::Party: DrawParty(key, model, state, list, actions); break;
    case PageId::Random: DrawRandom(model, state, list, actions); break;
    case PageId::Profile: DrawProfile(model, list, actions); break;
    case PageId::Player: DrawPlayer(key, model, state, list, actions); break;
    case PageId::Setup: DrawSetup(key, model, state, list, actions); break;
    case PageId::Ranked: DrawRanked(model, list, actions); break;
    case PageId::Stadiums: DrawStadiums(model, list, actions); break;
    case PageId::Leaderboard: DrawLeaderboard(category, model, state, list); break;
    case PageId::Prompt: DrawPrompt(model, list, actions); break;
    case PageId::Tournaments: DrawTournaments(model, list, actions); break;
    case PageId::Tournament: DrawTournament(model, list, actions); break;
    case PageId::Bracket: DrawBracket(model, list, actions); break;
    case PageId::Match: DrawMatch(list, actions); break;
    case PageId::Forfeit: DrawForfeit(model, list, actions); break;
    case PageId::Training: DrawTraining(model, list, actions); break;
    case PageId::FindPlayer: DrawFindPlayer(model, state, list, actions); break;
    case PageId::Controller: DrawController(key, model, list, actions); break;
    case PageId::Bluetooth: DrawBluetooth(model, list, actions); break;
    case PageId::Keys: DrawKeys(model, list, actions); break;
    case PageId::Key: DrawKey(key, model, list, actions); break;
    case PageId::Hotkeys: DrawHotkeys(model, list, actions); break;
    case PageId::OwnMusic: DrawOwnMusic(model, list, actions); break;
    case PageId::MusicSong: DrawMusicSong(key, model, list, actions); break;
    case PageId::Gamepad: DrawGamepad(key, model, list, actions); break;
    case PageId::PadProfile: DrawPadProfile(key, model, state, list, actions); break;
    case PageId::PadCalibration: DrawPadCalibration(key, model, list, actions); break;
    case PageId::PadButtons: DrawPadButtons(key, model, list, actions); break;
    case PageId::PadAction: DrawPadAction(key, model, list, actions); break;
    case PageId::Titles: DrawTitles(model, list, actions); break;
    case PageId::Draft: DrawDraft(model, list); break;
    case PageId::Live:
        DrawLive(model.live, T("menus.live.about"), T("settings.live.full_tooltip"), list, actions);
        break;
    case PageId::Replays:
        if (model.replays)
            DrawLive(*model.replays, T("menus.replays.about"), T("settings.replays.unreadable"), list, actions);
        break;
    case PageId::TuneIn: DrawTuneIn(key, model, list, actions); break;
    case PageId::Replay: DrawReplay(key, model, list, actions); break;
    case PageId::Watching: DrawWatching(category, model, list, actions); break;
    case PageId::Account: DrawAccount(model, state, list, actions); break;
    }
}
} // namespace mscharged::ui
