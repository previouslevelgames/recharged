#include "runtime/live_page.h"

#include "bootstrap/texts.h"
#include "launcher/game_pictures.h"
#include "launcher/live_texts.h"
#include "overlay/flags.h"
#include "overlay/online_panel_model.h"
#include "platform/competitive_rules.h"
#include "platform/disc.h"
#include "platform/watch_window.h"
#include "platform/wpad_sdl.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_stdinc.h>
#include <aurora/imgui.h>
#include <revolution/wpad/WPAD.h>

#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>

namespace mscharged::runtime
{
namespace
{
std::string KeyOf(const launcher::LiveGame& game)
{
    return (game.tournament ? "set:" : "match:") + std::to_string(game.id);
}
} // namespace

LivePage::LivePage(const std::string& server, std::filesystem::path disc, Log log)
    : disc_(std::move(disc)), log_(std::move(log))
{
    if (const char* file = std::getenv("RECHARGED_CAPTURE_LIVE"); file && *file)
    {
        std::ifstream input(file, std::ios::binary);
        const std::string body{std::istreambuf_iterator<char>(input), {}};
        state_.asked = true;
        state_.list = launcher::ParseLiveList(body);
        return;
    }
    if (!server.empty()) games_ = std::make_unique<launcher::LiveGames>(server, log_);
}

LivePage::~LivePage()
{
    if (reader_.joinable()) reader_.join();
}

void LivePage::Show(bool page, bool main_menu)
{
    if (page) ReadPictures();
    if (!games_) return;
    using Pace = launcher::LiveGames::Pace;
    games_->SetPace(page ? Pace::Fast : main_menu ? Pace::Slow : Pace::Paused);
    state_ = games_->Snapshot();
}

int LivePage::Playing() const { return state_.Playing() ? int(state_.list->games.size()) : 0; }

std::optional<launcher::LiveGame> LivePage::Find(const std::string& key) const
{
    if (state_.list)
        for (const auto& game : state_.list->games)
            if (KeyOf(game) == key) return game;
    return std::nullopt;
}

void LivePage::ReadPictures()
{
    if (reader_.joinable() || disc_.empty()) return;
    reader_ = std::thread([pictures = pictures_, disc = disc_, log = log_] {
        constexpr std::size_t kMost = 32u << 20;
        try
        {
            const auto main = ReadDiscFile(disc, launcher::kMainPictureBundle, kMost);
            for (std::size_t team = 0; team < pictures->heads.size(); ++team)
            {
                const auto head = launcher::BundleEntry({main.data(), main.size()},
                                                        launcher::CaptainHeadHash(int(team)));
                pictures->heads[team].assign(head.data, head.data + head.size);
            }
            pictures->sidekicks = ReadDiscFile(disc, launcher::kSidekickPictureBundle, kMost);
        }
        catch (const std::exception& error)
        {
            log(std::string("Live: the teams' pictures cannot be read: ") + error.what());
        }
        pictures->ready = true;
    });
}

ImTextureID LivePage::Picture(int team, int sidekick)
{
    if (!pictures_->ready || team < 0 || team >= int(pictures_->heads.size())) return 0;
    const auto [made, first] = textures_.try_emplace({team, sidekick}, ImTextureID(0));
    if (first)
    {
        const auto& head = pictures_->heads[std::size_t(team)];
        const auto& bundle = pictures_->sidekicks;
        const launcher::ByteView texture = sidekick < 0
            ? launcher::ByteView{head.data(), head.size()}
            : launcher::BundleEntry({bundle.data(), bundle.size()}, launcher::SidekickPicturePath(sidekick, team));
        launcher::Picture picture;
        if (!texture.empty() && launcher::DecodePicture(texture, picture))
            made->second = aurora_imgui_add_texture(std::uint32_t(picture.width), std::uint32_t(picture.height),
                                                    picture.rgba.data());
    }
    return made->second;
}

ui::List::LiveSide LivePage::Side(const launcher::LiveSide& side, const Image& image)
{
    ui::List::LiveSide shown;
    shown.name = side.name.empty() ? "?" : side.name;
    shown.person.country = side.country;
    if (const int cell = overlay::FlagCell(side.country); image && cell >= 0)
        if ((shown.person.flag = image(std::string(overlay::kFlagAtlas))))
        {
            const auto uv = overlay::FlagCellUv(cell);
            shown.person.flag_uv0 = {uv.u0, uv.v0};
            shown.person.flag_uv1 = {uv.u1, uv.v1};
        }
    const int team = platform::CaptainIndex(side.captain);
    if (team < 0) return shown;
    shown.captain = Picture(team, -1);
    for (const auto& name : side.sidekicks)
        if (const int sidekick = platform::SidekickIndex(name); sidekick >= 0)
            shown.sidekicks.push_back(Picture(team, sidekick));
    return shown;
}

void LivePage::Fill(ui::LiveModel& model, const Image& image)
{
    using texts::T;
    model = {};
    if (state_.unsupported) model.note = T("settings.live.unsupported");
    else if (!state_.list) model.note = T(state_.failing ? "settings.live.failed" : "settings.live.loading");
    else if (state_.list->games.empty()) model.note = T("settings.live.none");
    else if (state_.failing) model.note = T("settings.live.stale");
    if (!state_.list) return;
    for (const auto& game : state_.list->games)
    {
        ui::LiveModel::Game shown;
        shown.key = KeyOf(game);
        shown.row.kind = launcher::LiveKind(game);
        shown.row.tournament = game.tournament;
        shown.row.watching = launcher::LiveWatching(game);
        shown.row.full = game.full;
        shown.row.home = Side(game.home, image);
        shown.row.away = Side(game.away, image);
        shown.row.score = launcher::LiveScore(game);
        shown.row.under = launcher::LiveSeries(game);
        model.games.push_back(std::move(shown));
    }
}

unsigned WatchPads::Take(std::chrono::steady_clock::time_point now)
{
    using namespace platform;
    unsigned down = 0;
    const auto lean = [&](int x) {
        // Let go only near the middle, so a stick at the edge presses once.
        if (x <= -50 || (x < -30 && (down_ & kWatchControlLeft))) down |= kWatchControlLeft;
        if (x >= 50 || (x > 30 && (down_ & kWatchControlRight))) down |= kWatchControlRight;
    };
    int count = 0;
    if (SDL_JoystickID* pads = SDL_GetGamepads(&count))
    {
        for (int n = 0; n < count; ++n)
        {
            SDL_Gamepad* pad = SDL_GetGamepadFromID(pads[n]); // those the game has open
            if (!pad) continue;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) down |= kWatchControlChoose;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) down |= kWatchControlBack;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) down |= kWatchControlLeft;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) down |= kWatchControlRight;
            lean(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) * 100 / 32767);
        }
        SDL_free(pads);
    }
    // The Wii Remotes (the desktop's pads report nothing without the focus).
    unsigned tapped = 0;
    const auto remotes = TakeNativeWpadPanelButtons();
    const auto bits = [](unsigned buttons) {
        return (buttons & WPAD_BUTTON_A ? kWatchControlChoose : 0u) | (buttons & WPAD_BUTTON_B ? kWatchControlBack : 0u)
            | (buttons & WPAD_BUTTON_LEFT ? kWatchControlLeft : 0u)
            | (buttons & WPAD_BUTTON_RIGHT ? kWatchControlRight : 0u);
    };
    for (std::size_t n = 0; n < remotes.down.size(); ++n)
    {
        down |= bits(remotes.down[n]);
        tapped |= bits(remotes.pressed[n]);
        lean(remotes.stick_x[n]);
    }
    unsigned pressed = (down | tapped) & ~down_;
    if (!(down & kWatchControlBack)) back_ = {}, held_ = false;
    else if (back_ == std::chrono::steady_clock::time_point{}) back_ = now;
    else if (!held_ && now - back_ >= std::chrono::seconds(1)) held_ = true, pressed |= kWatchControlHeld;
    down_ = down;
    return pressed;
}
} // namespace mscharged::runtime
