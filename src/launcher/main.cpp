#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "imgui_stdlib.h"

#include "bootstrap/advanced_choices.h"
#include "bootstrap/antialiasing.h"
#include "bootstrap/display_shape.h"
#include "bootstrap/launch_options.h"
#include "bootstrap/watch_link.h"
#include "platform/watch_link_handler.h"
#include "bootstrap/graphics_backend.h"
#include "bootstrap/table_texts.h"
#include "bootstrap/texts.h"
#include "launcher/background_job.h"
#include "launcher/competitive_service.h"
#include "launcher/current_build.h"
#include "launcher/discord_friends.h"
#include "launcher/disc_search.h"
#include "launcher/image_library.h"
#include "launcher/issue_reporters.h"
#include "launcher/game_pictures.h"
#include "launcher/match_presets.h"
#include "launcher/match_report.h"
#include "launcher/mii_faces.h"
#include "launcher/online_gate.h"
#include "launcher/player_lineup.h"
#include "launcher/live_games.h"
#include "launcher/live_texts.h"
#include "launcher/replay_match.h"
#include "launcher/players_online.h"
#include "launcher/release_banner.h"
#include "launcher/release_notes_view.h"
#include "launcher/server_message.h"
#include "launcher/texture_pack_download.h"
#include "launcher/texture_pack_library.h"
#include "launcher/fallback_fonts.h"
#include "launcher/ui_kit.h"
#include "launcher/ui_metrics.h"
#include "launcher/update_check.h"
#include "launcher/update_install.h"
#include "launcher/update_service.h"
#include "mscharged/build_version.h"
#include "overlay/flags.h"
#include "overlay/queue_notice.h"
#include "overlay/ranks.h"
#include "platform/community.h"
#include "platform/competitive_rules.h"
#include "platform/utf8.h"
#include "platform/parse_float.h"
#include "platform/name_glyphs.h"
#include "platform/profile_service.h"
#include "platform/window_fit.h"
#include "platform/disc.h"
#include "platform/game_folder_lock.h"
#include "platform/gamecube_ports.h"
#include "platform/game_release.h"
#include "platform/match_replay_file.h"
#include "platform/pc_languages.h"
#include "platform/console_verbosity.h"
#include "platform/log_window.h"
#ifdef __APPLE__
#include "platform/macos_app.h"
#endif
#include "platform/app_icon.h"
#include "platform/path.h"
#include "platform/mii_head.h"
#include "platform/mii_maker.h"
#include "platform/alert_sound.h"
#include "platform/discord_presence.h"
#include "platform/save_import.h"
#include "platform/shader_cache.h"
#include "platform/texture_packs.h"
#include "ui/stadium_tiles.h"
#ifdef MSCHARGED_HAS_STADIUM_PICTURES
#include "resources/stadium_pictures.h"
#endif
#include "platform/session_log.h"
#include "platform/graphics_cards.h"
#include "platform/key_bindings.h"
#include "platform/launcher_reopen.h"
#include "platform/game_return.h"
#include "platform/open_here.h"
#include "platform/watch_window.h"
#include "platform/live_watch.h"
#include "platform/wiimote_hid.h"
#ifdef MSCHARGED_HAS_GAME_STARTUP
#include "runtime/startup.h"
#endif
#include "runtime/scene.h"
#ifdef MSCHARGED_HAS_ORIGINAL_FRONTEND
#include "runtime/original_game.h"
#endif
#ifdef MSCHARGED_WINDOWS_GAME_MODULE_BASE
#include "platform/native_module_loader.h"
#endif
#include <charconv>
#include <cmath>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace mscharged;
using namespace mscharged::launcher;

namespace
{
// Window title of the game and the launcher: the port's name and build.
std::string GameTitle()
{
    if (std::string_view(mscharged::build::channel) == "test")
        return texts::T("launcher.window.test_build_title",
                        {{"version", mscharged::build::version},
                         {"number", std::to_string(mscharged::build::pull_request)}});
    return std::string("Recharged ") + mscharged::build::version;
}

// The name desktops show for the program (task switcher, audio mixer). SDL
// forgets it at SDL_Quit, so the game sets it again after the launcher.
void SetAppName() { SDL_SetAppMetadata("Recharged", mscharged::build::version, nullptr); }

// The set a launcher started the game for: the game reads it, and so does
// the launcher it opens again afterwards (an environment variable, as
// Windows starts that one with this run's command line).
constexpr const char* kCompetitiveSetVariable = "RECHARGED_COMPETITIVE_SET";
// The page a match was watched from in the launcher's place, for the launcher
// it opens again afterwards.
constexpr const char* kPageVariable = "RECHARGED_LAUNCHER_PAGE";
// The HD texture pack to download (MSCHARGED_TEXTURE_PACK_DOWNLOAD, off on the
// Nintendo Switch): without it the server isn't asked and the page shows none.
#if MSCHARGED_TEXTURE_PACK_DOWNLOAD
constexpr bool kTexturePackDownload = true;
#else
constexpr bool kTexturePackDownload = false;
#endif
// From both players ready to the set's game starting: 3, 2, 1.
constexpr std::uint64_t kSetCountdownMs = 3000;

void SetEnvironment(const char* name, const std::string& value)
{
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

// Seconds since 1970 as local date and time.
std::string LocalTime(std::int64_t seconds)
{
    SDL_DateTime time{};
    if (!SDL_TimeToDateTime(SDL_SECONDS_TO_NS(seconds), &time, true)) return FormatUtcTime(seconds);
    char text[48];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d", time.year, time.month, time.day, time.hour,
                  time.minute);
    return text;
}

std::string Megabytes(std::uint64_t bytes)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", double(bytes) / (1024.0 * 1024.0));
    return texts::T("launcher.update.megabytes", {{"size", text}});
}

// A softly tinted note with an icon and wrapped text, as wide as the content region.
void Callout(const std::string& text, const ImVec4& tint, Icon icon)
{
    const auto& fonts = CurrentFonts();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x, wrap = width - Dp(58);
    const float size = FontSize(fonts.body);
    const float height = fonts.body->CalcTextSizeA(size, FLT_MAX, wrap, text.c_str()).y + Dp(24);
    const ImVec2 max{pos.x + width, pos.y + height};
    draw->AddRectFilled(pos, max, Col(tint, 0.10f));
    draw->AddRectFilled(pos, {pos.x + Dp(4), max.y}, Col(tint));
    DrawIcon(draw, icon, {pos.x + Dp(23), pos.y + Dp(12) + size * 0.5f}, Dp(16), Col(tint, 0.9f));
    draw->AddText(fonts.body, size, {pos.x + Dp(44), pos.y + Dp(12)}, Col(Mix(color::muted, color::text, 0.7f)),
                  text.c_str(), nullptr, wrap);
    ImGui::Dummy({width, height});
}

// The Wii's twelve favourite colours (RFLGetFavoriteColor, RFL_Model.c) and
// their names (in the launcher's language: LoadTableTexts), in
// RFLFavoriteColor order.
constexpr unsigned char kMiiColorRgb[12][3] = {
    {184, 64, 48},  {240, 120, 40}, {248, 216, 32}, {128, 200, 40}, {0, 116, 40},    {32, 72, 152},
    {64, 160, 216}, {232, 96, 120}, {112, 44, 168}, {72, 56, 24},   {224, 224, 224}, {24, 24, 20}};
const char* kMiiColorNames[12] = {};

ImVec4 MiiColor(int favorite_color)
{
    const auto& rgb = kMiiColorRgb[favorite_color >= 0 && favorite_color < 12 ? favorite_color : 0];
    return {rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f, 1.0f};
}

// A Mii's figure on a disc of its favourite colour (RFLGetFavoriteColor,
// RFL_Model.c), the colour the Wii puts behind its Mii icons.
void DrawMiiFigure(ImDrawList* draw, ImVec2 center, float size, int favorite_color)
{
    const ImVec4 fill = MiiColor(favorite_color);
    draw->AddCircleFilled(center, size * 0.5f, Col(fill));
    draw->AddCircle(center, size * 0.5f, Col(color::border), 0, Dp(1));
    // Dark ink on the light colours (white, yellow, yellow-green).
    const bool light = 0.2126f * fill.x + 0.7152f * fill.y + 0.0722f * fill.z > 0.6f;
    DrawIcon(draw, Icon::Person, center, size * 0.62f, Col(light ? color::window : color::text));
}

// Round swatches of `count` colours, `per_row` to a row, the chosen one
// ringed and ticked, each with its name as a tooltip when `names` has them;
// true when another is chosen.
bool ColorSwatches(const char* id, int* chosen, int count, const std::function<ImVec4(int)>& colour,
                   const char* const* names, float size, int per_row, int first = 0)
{
    bool changed = false;
    auto* draw = ImGui::GetWindowDrawList();
    ImGui::PushID(id);
    for (int n = 0; n < count; ++n)
    {
        const int c = first + n;
        if (n % per_row) ImGui::SameLine(0, Dp(10));
        ImGui::PushID(c);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (ClickArea("##swatch", {size, size}))
        {
            changed = *chosen != c;
            *chosen = c;
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (names) ImGui::SetTooltip("%s", names[n]);
        }
        const ImVec4 fill = colour(c);
        const ImVec2 center{at.x + size * 0.5f, at.y + size * 0.5f};
        const float selected = Animate(ImGui::GetID("##selected"), *chosen == c, 14.0f);
        draw->AddCircleFilled(center, size * 0.5f - Dp(3) * selected, Col(fill));
        draw->AddCircle(center, size * 0.5f - Dp(3) * selected, Col(color::border, hovered ? 1.0f : 0.7f), 0, Dp(1));
        if (selected > 0.0f) draw->AddCircle(center, size * 0.5f, Col(color::accent, selected), 0, Dp(2));
        if (*chosen == c)
        {
            const bool light = 0.2126f * fill.x + 0.7152f * fill.y + 0.0722f * fill.z > 0.6f;
            DrawIcon(draw, Icon::Check, center, size * 0.42f, Col(light ? color::window : color::text));
        }
        ImGui::PopID();
    }
    ImGui::PopID();
    return changed;
}

// The Wii's twelve favourite colours as swatches (ColorSwatches).
bool MiiColorSwatches(const char* id, int* chosen, float size, int per_row)
{
    return ColorSwatches(id, chosen, 12, MiiColor, kMiiColorNames, size, per_row);
}

// The Mii editor's rows, each a value of the face (kMiiFaceFields): its
// parts as thumbnails of the head with each of them, colour swatches, a
// slider (Height: higher to the right, where the value grows downwards), or
// a switch; and the Mii's name.
enum class MiiControl { Parts, Colors, Slider, Height, Toggle, Name };
// The square of the head a part's thumbnails show (centre and half its
// side, 0..1 of the head picture).
struct MiiCrop
{
    float x = 0.5f, y = 0.5f, half = 0.5f;
};
struct MiiEditorRow
{
    const char* label;
    const char* field;
    MiiControl control;
    MiiCrop crop = {};
    const char* needs = nullptr; // a part this row changes, off while it is none
};
struct MiiEditorSection
{
    const char* key; // the same in every language ("facial_hair"; development captures pick by it)
    const char* name;
    std::vector<MiiEditorRow> rows;
};

// The sections in the launcher's language (LoadTableTexts makes them).
std::vector<MiiEditorSection> g_mii_editor_sections;
const std::vector<MiiEditorSection>& MiiEditorSections() { return g_mii_editor_sections; }

std::vector<MiiEditorSection> MakeMiiEditorSections()
{
    using C = MiiControl;
    const MiiCrop face{0.5f, 0.5f, 0.42f}, hair{0.5f, 0.49f, 0.44f}, brows{0.5f, 0.43f, 0.2f},
        eyes{0.5f, 0.47f, 0.2f}, nose{0.5f, 0.55f, 0.17f}, mouth{0.5f, 0.63f, 0.19f}, glasses{0.5f, 0.49f, 0.27f},
        mustache{0.5f, 0.61f, 0.19f}, beard{0.5f, 0.62f, 0.31f};
    // The labels several sections share.
    const char* type = texts::T("launcher.mii_parts.rows.type");
    const char* colour = texts::T("launcher.mii_parts.rows.colour");
    const char* size = texts::T("launcher.mii_parts.rows.size");
    const char* rotation = texts::T("launcher.mii_parts.rows.rotation");
    const char* spacing = texts::T("launcher.mii_parts.rows.spacing");
    const char* height = texts::T("launcher.mii_parts.rows.height");
    return {
        {"face", texts::T("launcher.mii_parts.sections.face"),
         {{texts::T("launcher.mii_parts.rows.shape"), "face_type", C::Parts, face},
          {texts::T("launcher.mii_parts.rows.skin"), "face_color", C::Colors},
          {texts::T("launcher.mii_parts.rows.makeup"), "face_texture", C::Parts, face}}},
        {"hair", texts::T("launcher.mii_parts.sections.hair"),
         {{texts::T("launcher.mii_parts.rows.style"), "hair_type", C::Parts, hair}, {colour, "hair_color", C::Colors},
          {texts::T("launcher.mii_parts.rows.parted"), "hair_flip", C::Toggle}}},
        {"eyebrows", texts::T("launcher.mii_parts.sections.eyebrows"),
         {{type, "eyebrow_type", C::Parts, brows}, {colour, "eyebrow_color", C::Colors},
          {size, "eyebrow_scale", C::Slider}, {rotation, "eyebrow_rotate", C::Slider},
          {spacing, "eyebrow_x", C::Slider}, {height, "eyebrow_y", C::Height}}},
        {"eyes", texts::T("launcher.mii_parts.sections.eyes"),
         {{type, "eye_type", C::Parts, eyes}, {colour, "eye_color", C::Colors}, {size, "eye_scale", C::Slider},
          {rotation, "eye_rotate", C::Slider}, {spacing, "eye_x", C::Slider}, {height, "eye_y", C::Height}}},
        {"nose", texts::T("launcher.mii_parts.sections.nose"),
         {{type, "nose_type", C::Parts, nose}, {size, "nose_scale", C::Slider}, {height, "nose_y", C::Height}}},
        {"mouth", texts::T("launcher.mii_parts.sections.mouth"),
         {{type, "mouth_type", C::Parts, mouth}, {colour, "mouth_color", C::Colors}, {size, "mouth_scale", C::Slider},
          {height, "mouth_y", C::Height}}},
        {"glasses", texts::T("launcher.mii_parts.sections.glasses"),
         {{type, "glasses_type", C::Parts, glasses}, {colour, "glasses_color", C::Colors, {}, "glasses_type"},
          {size, "glasses_scale", C::Slider, {}, "glasses_type"},
          {height, "glasses_y", C::Height, {}, "glasses_type"}}},
        {"facial_hair", texts::T("launcher.mii_parts.sections.facial_hair"),
         {{texts::T("launcher.mii_parts.rows.mustache"), "mustache_type", C::Parts, mustache},
          {texts::T("launcher.mii_parts.rows.beard"), "beard_type", C::Parts, beard},
          {colour, "beard_color", C::Colors},
          {texts::T("launcher.mii_parts.rows.mustache_size"), "beard_scale", C::Slider, {}, "mustache_type"},
          {texts::T("launcher.mii_parts.rows.mustache_height"), "beard_y", C::Height, {}, "mustache_type"}}},
        {"mole", texts::T("launcher.mii_parts.sections.mole"),
         {{texts::T("launcher.mii_parts.rows.mole"), "mole_type", C::Toggle},
          {size, "mole_scale", C::Slider, {}, "mole_type"},
          {texts::T("launcher.mii_parts.rows.across"), "mole_x", C::Slider, {}, "mole_type"},
          {height, "mole_y", C::Height, {}, "mole_type"}}},
        {"name_colour", texts::T("launcher.mii_parts.sections.name_colour"),
         {{texts::T("launcher.mii_parts.rows.name"), nullptr, C::Name},
          {texts::T("launcher.mii_parts.rows.favourite_colour"), "favorite_color", C::Colors}}},
    };
}

const mscharged::platform::mii::MiiFaceField& FaceField(std::string_view name)
{
    for (const auto& field : mscharged::platform::mii::kMiiFaceFields)
        if (name == field.name) return field;
    throw std::logic_error("No Mii face field " + std::string(name));
}

bool SameFace(const mscharged::platform::mii::MiiFace& a, const mscharged::platform::mii::MiiFace& b)
{
    for (const auto& field : mscharged::platform::mii::kMiiFaceFields)
        if (a.*field.value != b.*field.value) return false;
    return true;
}

// Leaning boxes that wrap within `width`, the selected one lit; true when
// another is chosen.
bool Pills(const char* id, const std::vector<const char*>& labels, int* selected, float width, ImFont* font,
           float height)
{
    bool changed = false;
    auto* draw = ImGui::GetWindowDrawList();
    ImGui::PushID(id);
    const float lean = Lean(height), gap = Dp(7) - lean;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    float x = 0.0f, y = 0.0f;
    for (int n = 0; n < int(labels.size()); ++n)
    {
        const ImVec2 text = TextSize(font, labels[std::size_t(n)]);
        const float pill = text.x + Dp(20) + lean;
        if (x > 0.0f && x + pill > width)
        {
            x = 0.0f;
            y += height + Dp(6);
        }
        ImGui::SetCursorScreenPos({start.x + x, start.y + y});
        ImGui::PushID(n);
        if (ClickArea("##pill", {pill, height}) && *selected != n)
        {
            *selected = n;
            changed = true;
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float hover = Animate(ImGui::GetItemID(), hovered, 14.0f);
        const float on = Animate(ImGui::GetID("##on"), *selected == n, 14.0f);
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        FillLeaning(draw, min, max, Col(Mix(Mix(color::raised, color::border, hover), color::accent, on)));
        const ImVec2 at{std::floor(min.x + (pill - text.x) * 0.5f), min.y + (height - text.y) * 0.5f};
        if (on > 0.0f) DrawLabel(draw, font, {at.x + Dp(1), at.y + Dp(1)}, Col(color::ink, on), labels[std::size_t(n)]);
        DrawLabel(draw, font, at, Col(Mix(Mix(color::soft, color::text, hover), color::text, on)),
                  labels[std::size_t(n)]);
        ImGui::PopID();
        x += pill + gap;
    }
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({width, y + height});
    ImGui::PopID();
    return changed;
}

// A profile name as the server takes it (POST /api/v1/sign-in/mii): `name`
// without emoji and spaces around it; valid for 1 to 32 characters, none a
// control character.
std::string TrimmedProfileName(const std::string& typed)
{
    const std::string name = mscharged::platform::PlainText(typed);
    const auto first = name.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    return name.substr(first, name.find_last_not_of(" \t") - first + 1);
}

// For the fields a name is typed or pasted into: emoji and the like don't come
// into them.
int NameCharacters(ImGuiInputTextCallbackData* data)
{
    return data->EventFlag == ImGuiInputTextFlags_CallbackCharFilter
        && !mscharged::platform::PlainCharacter(data->EventChar);
}

bool ValidProfileName(const std::string& name)
{
    const std::string trimmed = TrimmedProfileName(name);
    std::size_t characters = 0;
    for (std::size_t n = 0; n < trimmed.size(); ++characters)
    {
        const auto decoded = mscharged::platform::NextCodepoint(trimmed, n);
        if (!decoded) return false;
        const char32_t c = *decoded;
        // Control characters, and the invisible format ones (soft hyphen,
        // zero-width and direction marks, word joiners, BOM, tags).
        if (c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0xAD || (c >= 0x600 && c <= 0x605) || c == 0x61C
            || c == 0x6DD || c == 0x70F || c == 0x180E || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E)
            || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF || (c >= 0xFFF9 && c <= 0xFFFB)
            || (c >= 0xE0000 && c <= 0xE007F))
            return false;
    }
    return characters >= 1 && characters <= 32;
}

// In the sidebar's order. The pages of a group (kNavGroups) follow each other.
// The leaderboards and events are the Recharged Game Menu's (its Ranked and
// Events tabs); the settings that change while the game runs (the display
// and sound, the gameplay options, the rumble...) are its OPTIONS.
// The warm colour of mariostrikers.gg's profile card (1V1, SEASON REWARD LEVEL).
constexpr ImVec4 kSeasonColour{0.976f, 0.784f, 0.627f, 1.0f}; // #F9C8A0

enum Page { PagePlay, PageOnlineSettings, PageRules, PageSidekicks, PageGame, PageGraphics,
            PageExtras, PageAdvanced, PageLive, PageReplays, PageAbout, PageCount };
constexpr const char* page_ids[] = {"play",   "online-settings", "rules", "sidekicks", "game",   "graphics",
                                    "extras", "advanced",        "live",  "replays",   "about"};
constexpr Icon page_icons[] = {Icon::Play,   Icon::Person,  Icon::Clipboard, Icon::Pitch, Icon::Nut, Icon::Display,
                               Icon::Target, Icon::Sliders, Icon::Live,      Icon::Film,  Icon::Info};
static_assert(std::size(page_ids) == PageCount && std::size(page_icons) == PageCount);
// --page's names of the pages that were merged into others or went into the
// game (controls: OPTIONS > SETTINGS > CONTROLS).
constexpr std::pair<const char*, int> kOldPageIds[] = {{"display", PageGraphics}, {"audio", PageGame},
                                                       {"gameplay", PageExtras}, {"controls", PageGame}};

// A page's name in the sidebar.
const char* PageName(int page)
{
    switch (page)
    {
    case PagePlay: return texts::T("launcher.pages.play");
    case PageGraphics: return texts::T("launcher.pages.graphics");
    case PageGame: return texts::T("launcher.pages.game");
    case PageOnlineSettings: return texts::T("launcher.pages.player_profile");
    case PageRules: return texts::T("launcher.pages.match_rules");
    case PageSidekicks: return texts::T("launcher.pages.sidekicks");
    case PageLive: return texts::T("launcher.pages.live");
    case PageReplays: return texts::T("launcher.pages.replays");
    case PageExtras: return texts::T("launcher.pages.extras");
    case PageAdvanced: return texts::T("launcher.pages.advanced");
    case PageAbout: return texts::T("launcher.pages.about");
    default: return "";
    }
}

// The sidebar's groups of pages: one row that opens the last of its pages
// shown, and shows their rows while one of them is open.
struct NavGroupInfo
{
    Icon icon;
    int first;
    int count;
};
constexpr NavGroupInfo kNavGroups[] = {{Icon::Globe, PageOnlineSettings, 3}, {Icon::Gear, PageGraphics, 3}};
// A group's name in the sidebar (kNavGroups order).
const char* NavGroupName(int group)
{
    return group == 0 ? texts::T("launcher.pages.online") : group == 1 ? texts::T("launcher.pages.configuration") : "";
}
constexpr int NavGroupOf(int page)
{
    for (int group = 0; group < int(std::size(kNavGroups)); ++group)
        if (page >= kNavGroups[group].first && page < kNavGroups[group].first + kNavGroups[group].count) return group;
    return -1;
}
// Pages that share a group's row, and the most pages one group has.
constexpr int NavGroupedRows()
{
    int rows = 0;
    for (const auto& group : kNavGroups) rows += group.count - 1;
    return rows;
}
constexpr int NavGroupMostPages()
{
    int most = 0;
    for (const auto& group : kNavGroups) most = group.count > most ? group.count : most;
    return most;
}
static_assert(NavGroupOf(PageOnlineSettings) == 0 && NavGroupOf(PageRules) == 0 && NavGroupOf(PageSidekicks) == 0
              && NavGroupOf(PageLive) == -1 && NavGroupOf(PageReplays) == -1 && NavGroupOf(PageGame) == -1 && NavGroupOf(PageGraphics) == 1
              && NavGroupOf(PageExtras) == 1 && NavGroupOf(PageAdvanced) == 1);
constexpr bool OnlinePage(int page) { return NavGroupOf(page) == 0; }

// The captains (eTeamID order) and the sidekicks (eSidekickID order), as the
// game names them, in the launcher's language (LoadTableTexts).
const char* kCaptainNames[mscharged::platform::kCaptainCount] = {};
const char* kSidekickNames[mscharged::platform::kSidekickCount] = {};
static_assert(std::size(kCaptainNames) == mscharged::kTrainingCaptains.size());

// Where the Teams page's pitch puts each player of the team, which attacks to
// the right: x from its own goal line (0) to the other one (1), y from its
// left touchline (0) to its right one (1). kSidekickSpots is by slot, the
// order of the lineup in the save; which slot plays where is yet to be
// checked in the game.
struct PitchSpot
{
    const char* role; // in the launcher's language (LoadTableTexts)
    float x, y;
};
PitchSpot kSidekickSpots[] = {{"", 0.44f, 0.22f}, {"", 0.44f, 0.78f}, {"", 0.27f, 0.50f}};
PitchSpot kCaptainSpot{"", 0.76f, 0.50f};
static_assert(std::size(kSidekickSpots) == mscharged::platform::kSidekickSlots);

// The tint that draws a picture in its own colours (Col dims it on a disabled page).
constexpr ImVec4 kOpaque{1.0f, 1.0f, 1.0f, 1.0f};

// The game's sidekick icons look left: drawn mirrored (these texture
// corners), they look right like the captains' heads, towards the attack.
constexpr ImVec2 kMirrorUv0{1.0f, 0.0f}, kMirrorUv1{0.0f, 1.0f};

// `names` over a table of the same size.
template <std::size_t Size>
void SetNames(const char* (&table)[Size], const char* const (&names)[Size])
{
    std::copy(names, names + Size, table);
}

// The tables above in the launcher's language: when it loads its texts
// (LoadTexts), at the start and when the menu language changes.
void LoadTableTexts()
{
    SetNames(kMiiColorNames,
             {texts::T("launcher.mii_colors.red"), texts::T("launcher.mii_colors.orange"),
              texts::T("launcher.mii_colors.yellow"), texts::T("launcher.mii_colors.light_green"),
              texts::T("launcher.mii_colors.green"), texts::T("launcher.mii_colors.blue"),
              texts::T("launcher.mii_colors.light_blue"), texts::T("launcher.mii_colors.pink"),
              texts::T("launcher.mii_colors.purple"), texts::T("launcher.mii_colors.brown"),
              texts::T("launcher.mii_colors.white"), texts::T("launcher.mii_colors.black")});
    g_mii_editor_sections = MakeMiiEditorSections();
    SetNames(kCaptainNames,
             {texts::T("launcher.names.captains.mario"), texts::T("launcher.names.captains.bowser"),
              texts::T("launcher.names.captains.daisy"), texts::T("launcher.names.captains.donkey_kong"),
              texts::T("launcher.names.captains.luigi"), texts::T("launcher.names.captains.peach"),
              texts::T("launcher.names.captains.waluigi"), texts::T("launcher.names.captains.wario"),
              texts::T("launcher.names.captains.yoshi"), texts::T("launcher.names.captains.bowser_jr"),
              texts::T("launcher.names.captains.diddy_kong"), texts::T("launcher.names.captains.petey_piranha")});
    SetNames(kSidekickNames,
             {texts::T("launcher.names.sidekicks.toad"), texts::T("launcher.names.sidekicks.koopa"),
              texts::T("launcher.names.sidekicks.hammer_bro"), texts::T("launcher.names.sidekicks.birdo"),
              texts::T("launcher.names.sidekicks.boo"), texts::T("launcher.names.sidekicks.dry_bones"),
              texts::T("launcher.names.sidekicks.monty_mole"), texts::T("launcher.names.sidekicks.shy_guy")});
    kSidekickSpots[0].role = texts::T("launcher.names.positions.left_wing");
    kSidekickSpots[1].role = texts::T("launcher.names.positions.right_wing");
    kSidekickSpots[2].role = texts::T("launcher.names.positions.defender");
    kCaptainSpot.role = texts::T("launcher.names.positions.captain");
}

// The sparks that crackle over the Recharged logo now and then are off for
// now: the logo stays still. Set to true to bring them back.
constexpr bool kLogoSparks = false;

struct Options
{
    fs::path config;
    LaunchOptions launch;
    fs::path screenshot;
    bool launcher = false;
    bool smoke_test = false;
    bool experimental_startup = false;
    bool experimental_scene = false;
    bool experimental_frontend = false;
    bool experimental_options = false;
    bool direct_game = false;  // --disc without a runtime mode: the game, to play
    bool play = false;         // --play: the game with the INI's disc, without the launcher
    bool frame_arguments = false;
    bool scene_arguments = false;
    bool standalone_assets = false;
    bool page_selected = false;
    SceneOptions scene;
    int page = PagePlay;
};

void Require(bool ok, const char* context)
{
    if (!ok) throw std::runtime_error(std::string(context) + ": " + SDL_GetError());
}

fs::path DefaultConfig(const fs::path& executable_directory)
{
    return DefaultConfigPath(executable_directory);
}

// Whether a Recharged that is open took the replay or watch ticket this one was
// started for. Not one it was started again for by a game that closed
// (platform::Reopened), nor one with an image of its own (--disc).
bool HandedOver(const Options& options)
{
    const bool reopened = platform::Reopened();
    if (reopened || !options.launch.replay || options.launch.disc || options.launcher || options.smoke_test
        || !options.screenshot.empty() || options.page_selected || options.experimental_startup
        || options.experimental_scene || options.experimental_frontend || options.experimental_options)
        return false;
    try
    {
        const char* base = SDL_GetBasePath();
        if (!base) return false;
        const fs::path folder = PathFromUtf8(base);
        const auto config = LoadConfig(options.launch.config.empty() ? DefaultConfig(folder) : options.launch.config, true);
        return !config.settings.WatchInNewWindow(false)
            && platform::HandOver(DataFolder(folder), fs::absolute(*options.launch.replay));
    }
    catch (const std::exception&)
    {
        return false; // the launcher says what is wrong with the settings
    }
}

struct DialogResult
{
    std::mutex mutex;
    bool active = false;
    bool ready = false;
    std::string path;
    std::string error;
};

void SDLCALL DiscChosen(void* data, const char* const* files, int)
{
    // The callback can outlive the window or run on a different thread.
    std::unique_ptr<std::shared_ptr<DialogResult>> owner(static_cast<std::shared_ptr<DialogResult>*>(data));
    auto& result = **owner;
    std::lock_guard<std::mutex> lock(result.mutex);
    result.path = files && files[0] ? files[0] : "";
    result.error = files ? "" : SDL_GetError();
    result.ready = true;
    result.active = false;
}

// A check of one image: the pinned one, or one chosen with Browse, a drop or
// Locate, before it is pinned.
struct DiscCheck
{
    std::optional<DiscInfo> info;
    std::string error;
    std::string selection;
    std::string missing; // why the file cannot be found (MissingImageReason); empty when it exists
    bool folder_missing = false; // its folder (or drive) is gone too
    std::uintmax_t size = 0;
    std::int64_t modified = 0;
    std::vector<std::uint8_t> banner; // the release's banner (RGBA), when it was not known yet
    bool banner_read = false;         // a banner read was tried
};

DiscCheck RunDiscCheck(const fs::path& path, std::string selection, const std::set<std::string>& banners_known)
{
    DiscCheck result;
    result.selection = std::move(selection);
    result.missing = MissingImageReason(path);
    if (!result.missing.empty())
    {
        std::error_code error;
        result.folder_missing = !fs::is_directory(path.parent_path(), error);
        result.error = result.missing;
        return result;
    }
    std::error_code error;
    result.size = launcher::DiscImageSize(path, error);
    const auto time = fs::last_write_time(path, error);
    if (!error) result.modified = std::int64_t(time.time_since_epoch().count());
    try { result.info = InspectDisc(path); }
    catch (const std::exception& e)
    {
        result.error = e.what();
        return result;
    }
    if (!banners_known.count(result.info->game_id))
    {
        result.banner_read = true;
        try { result.banner = ReadReleaseBanner(path, result.info->game_id); }
        catch (const std::exception&) {}
    }
    return result;
}

// "USA, revision 1": the region and revision, always both (the launcher's
// own labels leave out a revision where a region has only one).
std::string RegionRevision(const DiscInfo& info)
{
    return texts::T("launcher.image.region_revision",
                    {{"region", DiscRegionName(info.game_id)}, {"revision", std::to_string(unsigned(info.revision))}});
}

// The release's title, or the disc header's for a release Recharged does not know.
std::string ReleaseTitle(const DiscInfo& info)
{
    LibraryImage image;
    image.probe.kind = DiscProbe::Kind::Charged;
    image.probe.info = info;
    return ImageTitle(image);
}

char RegionLetter(const std::string& game_id) { return game_id.size() == 6 ? game_id[3] : '?'; }

// A disc ID usable as a file name.
bool SafeGameId(const std::string& id)
{
    return id.size() == 6 && std::all_of(id.begin(), id.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)); });
}

enum class NoticeKind { Info, Success, Warning, Error };
enum class FolderPurpose { SaveFolder, DolphinSave, DolphinMiis, GameFolder, TextureFolder, PackDownload, ProfileImport };

// What the import prompt copies from Dolphin.
enum class ImportKind { Save, Miis };

// The save a release keeps: its title and the identity the runtime gives its
// storage (InitializeNativeFilesystemForDisc in original_game.cpp).
mscharged::platform::SaveTitle SaveTitleOf(const GameRelease& release)
{
    return {release.title_id, 0x1001, release.title_group};
}
constexpr const char* kSaveFile = "Strikers2";

using SurfacePtr = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

// An RGBA32 image at half the size, each pixel the alpha-weighted mean of four:
// linear filtering alone flickers when it shrinks an image several times.
SurfacePtr HalfSize(const SDL_Surface* source)
{
    SurfacePtr half(SDL_CreateSurface(source->w / 2, source->h / 2, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    if (!half) return half;
    for (int y = 0; y < half->h; ++y)
    {
        const auto* top = static_cast<const Uint8*>(source->pixels) + std::size_t(y) * 2 * std::size_t(source->pitch);
        const auto* bottom = top + source->pitch;
        auto* out = static_cast<Uint8*>(half->pixels) + std::size_t(y) * std::size_t(half->pitch);
        for (int x = 0; x < half->w; ++x, out += 4)
        {
            const Uint8* p[] = {top + x * 8, top + x * 8 + 4, bottom + x * 8, bottom + x * 8 + 4};
            const unsigned alpha = unsigned(p[0][3]) + p[1][3] + p[2][3] + p[3][3];
            for (int c = 0; c < 3; ++c)
            {
                const unsigned sum = unsigned(p[0][c]) * p[0][3] + unsigned(p[1][c]) * p[1][3]
                    + unsigned(p[2][c]) * p[2][3] + unsigned(p[3][c]) * p[3][3];
                out[c] = Uint8(alpha ? (sum + alpha / 2) / alpha : 0);
            }
            out[3] = Uint8((alpha + 2) / 4);
        }
    }
    return half;
}

class Launcher
{
public:
    const std::optional<ResolvedLaunch>& FrontendLaunch() const { return frontend_launch_; }
    // The replay or match it was opened for did not start: its exit code, with
    // the game that comes back armed (platform::ReopenLauncher).
    const std::optional<int>& Done() const { return done_; }
    // An update was installed: main() starts the updated launcher.
    bool RestartRequested() const { return restart_; }
    fs::path RestartExecutable() const { return InstalledLauncher(base_); }

    ResolvedLaunch EffectiveLaunch() const { return ResolveLaunch(file_, options_.launch, &draft_); }
    // The chosen image's path, as the game gets it. Asked many times a frame:
    // computed from the draft directly (a whole ResolvedLaunch copies the
    // settings file); a --disc on the command line goes through its rules.
    std::string DiscSelection() const
    {
        if (options_.launch.disc) return PathUtf8(EffectiveLaunch().disc_path);
        return draft_.disc.empty() ? std::string() : PathUtf8(ResolveDiscPath(draft_, file_.path).lexically_normal());
    }

    ~Launcher()
    {
        wii_probes_.reset();    // a probe in progress closes its devices
        remote_lights_.reset(); // a remote that still rumbles stops first
        mii_faces_.reset();     // its textures, before the renderer goes
        if (renderer_ui_ready_) ImGui_ImplSDLRenderer3_Shutdown();
        if (window_ui_ready_) ImGui_ImplSDL3_Shutdown();
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        for (auto* pad : pads_) SDL_CloseGamepad(pad);
        // A running library scan stops at its next image; its future waits for it.
        if (library_progress_) library_progress_->cancel = true;
        for (auto& [id, texture] : banners_)
            if (texture) SDL_DestroyTexture(texture);
        ClearPictureTextures();
        ClearHdTextures();
        stadium_stop_ = true;
        ClearStadiumTextures();
        if (header_back_) SDL_DestroyTexture(header_back_);
        if (header_front_) SDL_DestroyTexture(header_front_);
        if (header_strokes_) SDL_DestroyTexture(header_strokes_);
        for (const auto& level : logo_) SDL_DestroyTexture(level.texture);
        for (const auto& level : logo_sizzle_) SDL_DestroyTexture(level.texture);
        if (aurora_logo_) SDL_DestroyTexture(aurora_logo_);
        if (flags_) SDL_DestroyTexture(flags_);
        if (ranks_) SDL_DestroyTexture(ranks_);
        SetTextGlows(nullptr);
        for (SDL_Texture* texture : glow_textures_) SDL_DestroyTexture(texture);
        alert_sound_.reset(); // before SDL's audio goes
        set_presence_.reset();
        SetTextureMaker(nullptr, nullptr); // its textures go with the renderer
        if (renderer_) SDL_DestroyRenderer(renderer_);
        if (window_) SDL_DestroyWindow(window_);
        SDL_Quit();
    }

    int Run(Options options)
    {
        options_ = std::move(options);
        platform::WatchGameCubePorts();
        Require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "Cannot initialize SDL");
        const char* base_path = SDL_GetBasePath();
        Require(base_path != nullptr, "Cannot locate launcher resources");
        base_ = PathFromUtf8(base_path);
        if (options_.config.empty()) options_.config = DefaultConfig(base_);
        file_.path = fs::absolute(options_.config);
        Reload();
        // The image library's cache and the banners read from the player's images.
        library_data_ = DataFolder(base_) / "launcher";
        image_cache_ = LoadImageCache(library_data_ / "library.json");
        page_ = options_.page;
        capture_ = options_.smoke_test || !options_.screenshot.empty();
        if (const char* page = std::getenv(kPageVariable); page && *page)
        {
            const auto id = std::find(std::begin(page_ids), std::end(page_ids), std::string_view(page));
            if (id != std::end(page_ids) && !capture_ && !options_.page_selected) page_ = int(id - std::begin(page_ids));
            SetEnvironment(kPageVariable, "");
        }
        // The WFC server's Watch button opens this program (recharged:// links).
        if (!capture_ && !StartedByRecompLauncher())
            if (const auto line = platform::RegisterWatchLinks(InstalledLauncher(base_)); !line.empty())
                platform::SessionLogLine(line);
        // --replay: the launcher starts it once it found the image it needs;
        // other starts from this launcher play as usual.
        if (options_.launch.replay)
        {
            opened_for_replay_ = !capture_ && config_ok_;
            if (opened_for_replay_) AskReplay(fs::absolute(*options_.launch.replay));
            options_.launch.replay.reset();
        }
        // Back from the game, which could not show the replay or match it was started for.
        not_shown_ = platform::TakeLauncherNotice();
        // Development captures of a replay's match stats (--page replays):
        // RECHARGED_CAPTURE_STATS names the replay.
        if (const char* stats = capture_ ? std::getenv("RECHARGED_CAPTURE_STATS") : nullptr; stats && *stats)
            OpenReplayStats(PathFromUtf8(stats));
        StartUpdates();
        StartCompetitive();
        // Back from a set's game: that set's game does not start again by itself.
        if (const char* set = std::getenv(kCompetitiveSetVariable); set && *set && !capture_)
            competitive_started_go_ = std::strtoll(set, nullptr, 10);
        StartPlayersOnline();
        StartServerMessage();
#if !defined(__APPLE__)
        // The PC's graphics cards, for Advanced -> Graphics card and the log.
        graphics_cards_scan_.Start(platform::ListGraphicsCards);
#endif

        // Created at the design size, then fitted once the window knows its
        // display's pixel density and content scale.
        window_ = SDL_CreateWindow(GameTitle().c_str(), int(kDefaultDesignWidth),
                                   int(kDefaultDesignHeight),
                                   SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        Require(window_ != nullptr, "Cannot create launcher window");
        platform::SetApplicationIcon(window_);
        renderer_ = SDL_CreateRenderer(window_, nullptr);
        Require(renderer_ != nullptr, "Cannot create launcher renderer");
        SDL_SetRenderVSync(renderer_, 1);
        StartMiiFaces();
        metrics_ = CurrentMetrics();
        ApplyWindowMetrics(true);

        const auto resources = base_ / "assets/launcher";
        // The header's three layers, the same proportions: the scene, gold strokes
        // bursting behind Mario, and Mario with the ball over them.
        for (const auto& [texture, name] :
             {std::pair{&header_back_, "header_back.png"}, std::pair{&header_strokes_, "header_strokes.png"},
              std::pair{&header_front_, "header_front.png"}})
        {
            SurfacePtr surface(SDL_LoadPNG(PathUtf8(resources / name).c_str()), SDL_DestroySurface);
            Require(surface != nullptr, "Cannot load launcher header; rebuild to restore resources");
            header_width_ = float(surface->w);
            header_height_ = float(surface->h);
            *texture = SDL_CreateTextureFromSurface(renderer_, surface.get());
            Require(*texture != nullptr, "Cannot create header texture");
            SDL_SetTextureScaleMode(*texture, SDL_SCALEMODE_LINEAR);
        }
        SDL_SetTextureBlendMode(header_strokes_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureBlendMode(header_front_, SDL_BLENDMODE_BLEND);
        // The Recharged logo and the same logo with sparks, which sizzles over
        // it, each with halved copies down to 128 pixels wide for small sizes.
        const auto load_levels = [&](const char* name, std::vector<LogoLevel>& levels) {
            SurfacePtr level(SDL_LoadPNG(PathUtf8(resources / name).c_str()), SDL_DestroySurface);
            if (level) level.reset(SDL_ConvertSurface(level.get(), SDL_PIXELFORMAT_RGBA32));
            Require(level != nullptr, "Cannot load launcher logo; rebuild to restore resources");
            while (level)
            {
                SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer_, level.get());
                Require(texture != nullptr, "Cannot create logo texture");
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
                levels.push_back({texture, float(level->w), float(level->h)});
                if (level->w < 256) break;
                level = HalfSize(level.get());
            }
        };
        load_levels("logo.png", logo_);
        logo_aspect_ = logo_.front().width / logo_.front().height;
        // tools/launcher_art.py cuts both out alike; another picture is left out.
        if (kLogoSparks) load_levels("logo_sizzle.png", logo_sizzle_);
        if (!logo_sizzle_.empty() && (logo_sizzle_.front().width != logo_.front().width ||
                                      logo_sizzle_.front().height != logo_.front().height))
        {
            for (const auto& level : logo_sizzle_) SDL_DestroyTexture(level.texture);
            logo_sizzle_.clear();
        }
        // Aurora's logo (from its pinned source) is optional decoration.
        if (auto logo = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>(
                SDL_LoadPNG(PathUtf8(resources / "aurora.png").c_str()), SDL_DestroySurface))
        {
            aurora_logo_width_ = float(logo->w);
            aurora_logo_height_ = float(logo->h);
            aurora_logo_ = SDL_CreateTextureFromSurface(renderer_, logo.get());
            if (aurora_logo_) SDL_SetTextureScaleMode(aurora_logo_, SDL_SCALEMODE_LINEAR);
        }
        // The flags beside players' names (overlay/flags.h); without them the
        // Flag row goes by names alone.
        if (SurfacePtr flags{SDL_LoadPNG(PathUtf8(base_ / "assets/flags/flags.png").c_str()), SDL_DestroySurface})
        {
            flags_ = SDL_CreateTextureFromSurface(renderer_, flags.get());
            if (flags_) SDL_SetTextureScaleMode(flags_, SDL_SCALEMODE_LINEAR);
        }
        // The rank icons of mariostrikers.gg's ladder (overlay/ranks.h);
        // without them the profile's ranks go by names alone.
        if (SurfacePtr ranks{SDL_LoadPNG(PathUtf8(base_ / "assets/ranks/ranks.png").c_str()), SDL_DestroySurface})
        {
            ranks_ = SDL_CreateTextureFromSurface(renderer_, ranks.get());
            if (ranks_) SDL_SetTextureScaleMode(ranks_, SDL_SCALEMODE_LINEAR);
        }
        // The welcome guide opens at the first start (never in development captures).
        LoadWelcome(resources / "welcome.md");
        welcome_pending_ = config_ok_ && file_.settings.show_welcome && !welcome_.empty() && !capture_;
        const fs::path font = MenuFont(resources);
        font_path_ = PathUtf8(font);
        if (!fs::exists(font))
            throw std::runtime_error("Missing launcher font; rebuild to restore resources");

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        // Escape and a gamepad's B keep the focus (they close dialogs and
        // menus): a pad would otherwise lose its place on the page.
        io.ConfigNavEscapeClearFocusItem = false;
        io.IniFilename = nullptr; // UI state must not create a public imgui.ini.
        io.LogFilename = nullptr;
        RebuildScale();
        Require(ImGui_ImplSDL3_InitForSDLRenderer(window_, renderer_), "Cannot initialize window UI");
        // The launcher hands the gamepads to ImGui itself (FeedGamepads): the
        // backend's own takes only the first one.
        ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
        window_ui_ready_ = true;
        Require(ImGui_ImplSDLRenderer3_Init(renderer_), "Cannot initialize UI renderer");
        renderer_ui_ready_ = true;
        // Pictures the UI kit draws itself (icons, labels' edges) become this renderer's textures.
        SetTextureMaker(
            [](void* context, int width, int height, const unsigned char* rgba) -> ImTextureID
            {
                SDL_Texture* texture = SDL_CreateTexture(static_cast<SDL_Renderer*>(context), SDL_PIXELFORMAT_RGBA32,
                                                         SDL_TEXTUREACCESS_STATIC, width, height);
                if (!texture) return ImTextureID{};
                SDL_UpdateTexture(texture, nullptr, rgba, width * 4);
                SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
                return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture));
            },
            renderer_,
            [](void*, ImTextureID texture) {
                SDL_DestroyTexture(reinterpret_cast<SDL_Texture*>(static_cast<std::uintptr_t>(texture)));
            });
        // The titles' glows (mariostrikers.gg's blur), a texture each.
        title_glows_ = std::make_unique<ui::TextGlows>([this](int width, int height, const void* rgba) {
            SDL_Texture* texture =
                SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, width, height);
            if (!texture) return ImTextureID(0);
            SDL_UpdateTexture(texture, nullptr, rgba, width * 4);
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            glow_textures_.push_back(texture);
            return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture));
        });
        SetTextGlows(title_glows_.get());
        RefreshGamepad();
        RefreshDisplays();
        // Screenshots on a real video driver map the window so it learns its
        // display scale; headless drivers render the hidden window directly.
        const char* video = SDL_GetCurrentVideoDriver();
        const bool headless = video && (std::string(video) == "dummy" || std::string(video) == "offscreen");
        if (!capture_ || (!options_.screenshot.empty() && !headless)) SDL_ShowWindow(window_);
#ifdef _WIN32
        // Reopened by a game that closed (launcher.reopen_after_game) or
        // restarted after an update: come to the front, which the previous
        // process allowed, rather than behind other windows.
        if (!capture_) SDL_RaiseWindow(window_);
#endif
        if (config_ok_ && !EffectiveLaunch().disc_path.empty() && !options_.smoke_test) CheckDisc();
        StartDiscSearch();

        bool quit = false;
        unsigned frame = 0;
        // Frames in a row with nothing on its way: a capture waits for three, so
        // that cards sized by their contents have measured them.
        unsigned settled_frames = 0;
        const unsigned smoke_frames = unsigned(PageCount) * 4 + 2;
        while (!quit)
        {
            const Uint64 frame_start = SDL_GetTicks();
            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                ImGui_ImplSDL3_ProcessEvent(&event);
                if (event.type == SDL_EVENT_QUIT || (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED
                    && event.window.windowID == SDL_GetWindowID(window_)))
                    close_requested_ = true;
                if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED)
                    RefreshGamepad();
                if (event.type == SDL_EVENT_DISPLAY_ADDED || event.type == SDL_EVENT_DISPLAY_REMOVED)
                    RefreshDisplays();
                // A dropped replay is asked about; on the Extras page a dropped texture
                // pack is added; anything else is a game image or folder, as
                // on the other pages.
                // A watch link the system hands over (macOS: the Watch button
                // of the WFC server's dashboard): its ticket plays like a replay.
                if (event.type == SDL_EVENT_DROP_FILE && event.drop.data && IsWatchLink(event.drop.data))
                {
                    std::string error;
                    const auto ticket = WriteWatchLinkTicket(event.drop.data, fs::temp_directory_path(), error);
                    if (ticket.empty())
                        Notice(texts::T("launcher.replay.unreadable", {{"error", error}}), NoticeKind::Error);
                    else if (config_ok_)
                        AskReplay(ticket);
                }
                else if (event.type == SDL_EVENT_DROP_FILE && event.drop.data
                    && replay::IsReplayFile(PathFromUtf8(event.drop.data)))
                {
                    if (!config_ok_) continue;
                    // (A watch ticket, which has no match of its own to tell, starts.)
                    replay::Listing dropped{PathFromUtf8(event.drop.data), {}, {}};
                    if (replay::ReadReplayInfo(dropped.path, dropped.info, dropped.error)) PromptReplay(dropped);
                    else AskReplay(dropped.path);
                }
                else if (event.type == SDL_EVENT_DROP_FILE && event.drop.data
                    && !(page_ == PageExtras && config_ok_ && pack_library_.Add(PathFromUtf8(event.drop.data), TextureFolder())))
                    SelectDisc(event.drop.data);
            }
            auto& io = ImGui::GetIO();
            PollResults();
            SyncLibrary();
            // Moving between displays or changing the interface size rebuilds
            // fonts and style before the frame starts.
            const auto metrics = CurrentMetrics();
            if (std::fabs(metrics.ui - metrics_.ui) > 0.005f || std::fabs(metrics.density - metrics_.density) > 0.005f)
            {
                metrics_ = metrics;
                RebuildScale();
                ApplyWindowMetrics(false);
            }
            // A name with characters the fonts lack arrived: they are added.
            else if (platform::NameGlyphsVersion() != NameGlyphsBuilt())
                RebuildScale();
            SetUiScale(metrics_.ui);
            UpdateMiiFaces();
            ImGui_ImplSDLRenderer3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            FeedGamepads();
            ImGui::NewFrame();
            if (options_.smoke_test) page_ = int(frame / 4) % PageCount;
            hero_visible_ = false;
            Draw(quit);
            ImGui::Render();
            // ImGui works in window units; the renderer targets framebuffer
            // pixels. Without this scale a retina display shows the UI in one
            // corner while input arrives in window units.
            SDL_SetRenderScale(renderer_, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
            SDL_SetRenderDrawColorFloat(renderer_, color::window.x, color::window.y, color::window.z, 1.0f);
            SDL_RenderClear(renderer_);
            RenderHero();
            ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
            const bool update_settled = update_preview_ || (!UpdateBusy() && !(update_capture_install_ && update_.offer));
            const bool settled = !disc_check_.Busy() && !search_.Busy() && !library_scan_.Busy() && !candidate_.Busy()
                && !pack_library_.Scanning() && !pack_download_.Asking() && update_settled && CompetitiveSettled() && !server_message_fetch_
                && (!mii_faces_ || mii_faces_->Settled()) && !picture_job_.Busy() && !hd_job_.Busy()
                && !replay_stats_job_.Busy() && !StadiumPicturesBusy();
            settled_frames = settled ? settled_frames + 1 : 0;
            if (!options_.screenshot.empty() && frame >= 12 && (settled_frames >= 3 || frame > 600))
            {
                SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
                auto pixels = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>(
                    SDL_RenderReadPixels(renderer_, nullptr), SDL_DestroySurface);
                Require(pixels != nullptr, "Cannot capture launcher");
                Require(SDL_SavePNG(pixels.get(), PathUtf8(options_.screenshot).c_str()), "Cannot save screenshot");
                quit = true;
            }
            SDL_RenderPresent(renderer_);
            ++frame;
            if (options_.smoke_test && frame >= smoke_frames) quit = true;
            const auto elapsed = SDL_GetTicks() - frame_start;
            if (elapsed < 16) SDL_Delay(Uint32(16 - elapsed));
        }
        // Closed for good (not for the game, nor to restart after an update):
        // the player's place in the RANKED queue goes with the launcher.
        if (competitive_ && !capture_ && !frontend_launch_ && !restart_)
            competitive_->LeaveQueueForExit(std::chrono::seconds(2));
        if (options_.smoke_test)
            std::cout << "Launcher rendered all " << int(PageCount) << " pages and loaded its resources.\n";
        if (options_.smoke_test && mii_editor_frames_)
            std::cout << "The Mii editor was drawn in " << mii_editor_frames_ << " frames.\n";
        return 0;
    }

private:
    // ---------------------------------------------------------------- scale
    UiMetrics CurrentMetrics() const
    {
        const DisplayScale scale{SDL_GetWindowDisplayScale(window_), SDL_GetWindowPixelDensity(window_)};
        float user = ParseUiScaleSetting(draft_.ui_scale);
        if (user < 0.0f) user = 0.0f;
        SDL_Rect usable{};
        float width = 0.0f, height = 0.0f;
        if (!capture_ && SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window_), &usable))
        { width = float(usable.w); height = float(usable.h); }
        return ComputeUiMetrics(scale, user, width, height);
    }

    void ApplyWindowMetrics(bool initial)
    {
        SDL_Rect usable{};
        float width = 0.0f, height = 0.0f;
        if (!capture_ && SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window_), &usable))
        { width = float(usable.w); height = float(usable.h); }
        const auto minimum = FitWindow(kMinimumDesignWidth, kMinimumDesignHeight, metrics_.ui, width, height);
        SDL_SetWindowMinimumSize(window_, minimum.width, minimum.height);
        if (initial)
        {
            float design_width = kDefaultDesignWidth, design_height = kDefaultDesignHeight;
            // Development captures of another window size: RECHARGED_CAPTURE_SIZE=1912x1004.
            if (const char* wanted = capture_ ? std::getenv("RECHARGED_CAPTURE_SIZE") : nullptr)
                if (float w = 0.0f, h = 0.0f; std::sscanf(wanted, "%fx%f", &w, &h) == 2 && w >= 320.0f && h >= 240.0f)
                    design_width = w, design_height = h;
            const auto size = FitWindow(design_width, design_height, metrics_.ui, width, height);
            SDL_SetWindowSize(window_, size.width, size.height);
            SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
    }

    void RebuildScale()
    {
        SetUiScale(metrics_.ui);
        LoadFonts(font_path_, metrics_.font_raster, metrics_.density);
        ApplyTheme(metrics_.ui);
        if (renderer_ui_ready_) ImGui_ImplSDLRenderer3_DestroyFontsTexture(); // recreated by NewFrame
    }

    void RenderHero()
    {
        // The artwork is drawn through SDL (also avoiding large textured
        // triangles in the software renderer), cropped like CSS "cover";
        // ImGui then paints its gradients and text over it. Each time the
        // Play page opens, the artwork makes an entrance, the shot coming in:
        // it fades in from the page colour while its layers glide from
        // the top right towards the bottom left and grow about Mario's face,
        // Mario and the ball further than the gold strokes behind them and
        // those further than the scene, slowing down until
        // Mario rests in that crop. He starts smaller, so his layer starts
        // shifted up and right at least as far as keeps its top and right
        // edges, where the art cuts his raised hand and his fist, beyond the
        // window's (its other edges are transparent). The scene, which must
        // cover every edge, grows from a little closer than the crop instead.
        if (!hero_visible_ || hero_.w <= 0 || hero_.h <= 0)
        {
            hero_shown_ = false;
            return;
        }
        constexpr float glide_seconds = 8.125f, fade_seconds = 0.8f;
        const float scale = std::max(hero_.w / header_width_, hero_.h / header_height_);
        const float width = header_width_ * scale, height = header_height_ * scale;
        const SDL_FRect art{hero_.x + (hero_.w - width) * 0.5f, hero_.y + (hero_.h - height) * 0.40f, width, height};
        // The entrance's own clock: a slow frame (the first ones upload the
        // fonts) holds it back rather than skipping part of it.
        if (capture_) hero_time_ = glide_seconds;
        else if (!hero_shown_) hero_time_ = 0;
        else hero_time_ += std::min(ImGui::GetIO().DeltaTime, 1.0f / 30);
        hero_shown_ = true;
        // The part of the glide still to come, easing out (quintic) from 1 to 0.
        const float rest = 1 - std::min(hero_time_ / glide_seconds, 1.0f);
        const float remaining = rest * rest * rest * rest * rest;
        // Mario's face, 76 % across and 37 % down the artwork.
        const float cx = art.x + art.w * 0.76f, cy = art.y + art.h * 0.37f;
        // A layer grown by `grow` about the face and shifted `dx` right (and 0.6 dx up).
        const auto layer = [&](SDL_Texture* texture, float grow, float dx) {
            const SDL_FRect target{cx + (art.x - cx) * grow + dx, cy + (art.y - cy) * grow - dx * 0.6f,
                                   art.w * grow, art.h * grow};
            SDL_RenderTexture(renderer_, texture, nullptr, &target);
        };
        constexpr float front_zoom = 0.08f;
        const float lift = std::max({0.025f * hero_.w, front_zoom * (art.x + art.w - cx),
                                     front_zoom * (cy - art.y) / 0.6f});
        const SDL_Rect clip{int(std::floor(hero_.x)), int(std::floor(hero_.y)), int(std::ceil(hero_.w)),
                            int(std::ceil(hero_.h))};
        SDL_SetRenderClipRect(renderer_, &clip);
        layer(header_back_, 1.025f + 0.04f * (1 - remaining), 0.010f * hero_.w * remaining);
        // The strokes, further back than Mario, glide the same way but less (both the
        // growth and the shift, so that their top and right edges stay out too).
        constexpr float strokes_depth = 0.6f;
        layer(header_strokes_, 1 - front_zoom * strokes_depth * remaining, lift * strokes_depth * remaining);
        layer(header_front_, 1 - front_zoom * remaining, lift * remaining);
        // The fade: the page colour over the whole picture, not each layer
        // faded on its own, which would show the scene through Mario.
        const float shown = std::min(hero_time_ / fade_seconds, 1.0f);
        if (shown < 1)
        {
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColorFloat(renderer_, color::window.x, color::window.y, color::window.z,
                                        1 - shown * shown * (3 - 2 * shown));
            SDL_RenderFillRect(renderer_, &hero_);
        }
        SDL_SetRenderClipRect(renderer_, nullptr);
    }

    // The logo with its top left corner at `pos`, `height` tall, the sparked
    // logo sizzling over it (with kLogoSparks); returns its width.
    float DrawLogo(ImDrawList* draw, ImVec2 pos, float height)
    {
        const float width = height * logo_aspect_;
        // The smallest copy still as wide as the pixels it covers.
        std::size_t level = 0;
        for (std::size_t i = 0; i < logo_.size(); ++i)
            if (logo_[i].width >= width * metrics_.density) level = i;
        const ImVec2 max{pos.x + width, pos.y + height};
        draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(logo_[level].texture)), pos, max);
        if (const float sizzle = Sizzle(); sizzle > 0.0f && level < logo_sizzle_.size())
            draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(logo_sizzle_[level].texture)),
                           pos, max, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, int(sizzle * 255.0f + 0.5f)));
        return width;
    }

    // How much of the sparked logo shows over the plain one now. At random
    // moments, 1.5 to 6 seconds apart, the sparks crackle for 0.35 to 0.9
    // seconds (now and then striking again at once), flickering to another
    // strength every few hundredths of a second, rising fast and fading out.
    // Nothing in screenshots, so that they stay the same, nor without kLogoSparks.
    float Sizzle()
    {
        if (capture_ || logo_sizzle_.empty()) return 0.0f;
        const double now = ImGui::GetTime();
        std::uniform_real_distribution<double> random(0.0, 1.0);
        if (now >= sizzle_.next)
        {
            sizzle_.start = now;
            sizzle_.length = 0.35 + 0.55 * random(sizzle_.rng);
            const double pause = random(sizzle_.rng) < 0.3 ? 0.12 + 0.25 * random(sizzle_.rng)
                                                             : 1.5 + 4.5 * random(sizzle_.rng);
            sizzle_.next = now + sizzle_.length + pause;
            sizzle_.flicker_until = now;
        }
        const double t = now - sizzle_.start;
        if (t >= sizzle_.length) return 0.0f;
        if (now >= sizzle_.flicker_until)
        {
            sizzle_.flicker = float(0.25 + 0.75 * random(sizzle_.rng));
            sizzle_.flicker_until = now + 0.03 + 0.06 * random(sizzle_.rng);
        }
        const float u = float(t / sizzle_.length);
        const float fall = std::clamp((u - 0.4f) / 0.6f, 0.0f, 1.0f);
        return std::min(u / 0.12f, 1.0f) * (1 - fall * fall * (3 - 2 * fall)) * sizzle_.flicker;
    }

    // ------------------------------------------------------------ settings
    void Notice(std::string text, NoticeKind kind)
    {
        notice_ = std::move(text);
        notice_kind_ = kind;
    }

    // Recharged's texts in the menu language ([interface] language): at the
    // start, before the fonts are built, and again when the setting changes
    // (the Advanced page, Revert). Their characters are noted for the fonts,
    // which the next frame builds again when some are new to them.
    void LoadTexts()
    {
        if (texts_language_ == draft_.interface_language) return;
        const fs::path folder = base_ / "assets" / "lang";
        const bool first = !texts_language_;
        // The languages there are, each by its own name (read once: a new
        // folder shows at the next start).
        if (first)
        {
            menu_languages_ = texts::Languages(folder);
            for (const auto& choice : menu_languages_) platform::NoteNameGlyphs(choice.name);
        }
        texts_language_ = draft_.interface_language;
        const std::string loaded = texts::Load(folder, *texts_language_, pc_languages_);
        platform::NoteNameGlyphs(texts::AllTexts());
        LoadTableTexts();
        platform::SessionLogLine("Interface language: " + loaded);
        // The display list's names ("primary").
        if (!first) RefreshDisplays();
    }

    // Saves one choice at once (the update channel, the welcome seen, the Mii
    // sign-in and online Mii), without the other unsaved changes: `change`
    // goes into the draft and into the saved settings. A save that fails
    // leaves it among the unsaved changes, so the bottom bar offers it again.
    void SaveNow(const std::function<void(Settings&)>& change)
    {
        change(draft_);
        if (!config_ok_) return;
        try
        {
            Settings saved = file_.settings;
            change(saved);
            SaveConfig(file_, saved);
        }
        catch (const std::exception& error)
        {
            dirty_ = true;
            Notice(error.what(), NoticeKind::Error);
        }
    }

    void Reload()
    {
        try
        {
            file_ = LoadConfig(file_.path, true);
            draft_ = file_.settings;
            LoadTexts();
            mscharged::platform::SetVerboseConsole(file_.settings.verbose_console);
            mscharged::platform::SetLogWindow(file_.settings.log_window);
            dirty_ = false;
            config_ok_ = true;
            // The pinned image's check stays while the image is the same (a
            // reverted library choice brings the old one back: check it).
            if (check_.selection != DiscSelection())
            {
                check_ = {};
                if (renderer_ && !disc_check_.Busy()) CheckDisc();
            }
            Notice(file_.exists ? texts::T("launcher.notices.settings_loaded")
                                : texts::T("launcher.notices.first_start"),
                   NoticeKind::Info);
        }
        catch (const std::exception& e)
        {
            LoadTexts();
            Notice(e.what(), NoticeKind::Error);
            config_ok_ = false;
        }
    }

    bool Save()
    {
        try
        {
            SaveConfig(file_, draft_);
            mscharged::platform::SetVerboseConsole(draft_.verbose_console);
            mscharged::platform::SetLogWindow(draft_.log_window);
            dirty_ = false;
            Notice(texts::T("launcher.notices.settings_saved"), NoticeKind::Success);
            return true;
        }
        catch (const std::exception& e) { Notice(e.what(), NoticeKind::Error); return false; }
    }

    // ------------------------------------------------------ server message
    // The profile server's message for the Play page (ServerMessageFetch),
    // asked once at the start. Development captures show a made-up one with
    // RECHARGED_CAPTURE_MESSAGE (its Markdown, "warning:" first for a
    // warning), or ask the server with RECHARGED_CAPTURE_MESSAGE=server.
    void StartServerMessage()
    {
        const char* preview = capture_ ? std::getenv("RECHARGED_CAPTURE_MESSAGE") : nullptr;
        if (capture_ && (!preview || std::string_view(preview) != "server"))
        {
            if (!preview || !*preview) return;
            ServerMessage message;
            message.id = 1;
            message.markdown = preview;
            if (message.markdown.rfind("warning:", 0) == 0)
            {
                message.warning = true;
                message.markdown.erase(0, 8);
            }
            ShowServerMessage(std::move(message));
            return;
        }
        if (!config_ok_ || !platform::HttpUnavailable().empty()) return;
        const auto server = platform::ProfileServerAddress(file_.settings.profile_server);
        if (!server) return;
        server_message_fetch_ = std::make_unique<ServerMessageFetch>(
            *server, [](const std::string& line) { platform::SessionLogLine(line); });
    }

    // Every frame: the answer, once it came.
    void PollServerMessage()
    {
        if (!server_message_fetch_) return;
        std::optional<ServerMessage> message;
        if (!server_message_fetch_->Done(&message)) return;
        server_message_fetch_.reset();
        if (message) ShowServerMessage(std::move(*message));
    }

    void ShowServerMessage(ServerMessage message)
    {
        server_message_blocks_ = ParseReleaseNotes(message.markdown);
        server_message_ = std::move(message);
    }

    // Whether the Play page shows it now: until it is over.
    bool ServerMessageShown() const
    {
        return server_message_ && ServerMessageCurrent(*server_message_, std::int64_t(std::time(nullptr)));
    }

    // The current path: a convex polygon with corners rounded to `radius`.
    static void PathRoundedPolygon(ImDrawList* draw, const ImVec2* corners, int count, float radius)
    {
        constexpr float pi = 3.14159265f;
        for (int i = 0; i < count; ++i)
        {
            const ImVec2 corner = corners[i], before = corners[(i + count - 1) % count],
                         after = corners[(i + 1) % count];
            const auto unit = [](ImVec2 v) {
                const float length = std::sqrt(v.x * v.x + v.y * v.y);
                return ImVec2{v.x / length, v.y / length};
            };
            const ImVec2 u = unit({before.x - corner.x, before.y - corner.y});
            const ImVec2 w = unit({after.x - corner.x, after.y - corner.y});
            const float angle = std::acos(std::clamp(u.x * w.x + u.y * w.y, -1.0f, 1.0f));
            const float along = radius / std::tan(angle * 0.5f), out = radius / std::sin(angle * 0.5f);
            const ImVec2 middle = unit({u.x + w.x, u.y + w.y});
            const ImVec2 centre{corner.x + middle.x * out, corner.y + middle.y * out};
            const float from = std::atan2(corner.y + u.y * along - centre.y, corner.x + u.x * along - centre.x);
            float turn = std::atan2(corner.y + w.y * along - centre.y, corner.x + w.x * along - centre.x) - from;
            while (turn > pi) turn -= 2 * pi;
            while (turn < -pi) turn += 2 * pi;
            draw->PathArcTo(centre, radius, from, from + turn, 10);
        }
    }

    // The message's sign, solid (as road signs are), its mark cut out in
    // `cut`: a rounded triangle with "!" for a warning, a disc with "i" for
    // information.
    static void DrawMessageSign(ImDrawList* draw, bool warning, ImVec2 c, float s, ImU32 ink, ImU32 cut)
    {
        const auto p = [&](float x, float y) { return ImVec2{c.x + x * s, c.y + y * s}; };
        const float bar = 0.06f * s;
        if (warning)
        {
            const ImVec2 corners[] = {p(0.0f, -0.47f), p(0.53f, 0.43f), p(-0.53f, 0.43f)};
            PathRoundedPolygon(draw, corners, 3, 0.11f * s);
            draw->PathFillConvex(ink);
            draw->AddRectFilled(p(-0.06f, -0.17f), p(0.06f, 0.13f), cut, bar);
            draw->AddCircleFilled(p(0.0f, 0.27f), 0.07f * s, cut, 16);
        }
        else
        {
            draw->AddCircleFilled(c, 0.48f * s, ink, 40);
            draw->AddCircleFilled(p(0.0f, -0.24f), 0.07f * s, cut, 16);
            draw->AddRectFilled(p(-0.06f, -0.08f), p(0.06f, 0.27f), cut, bar);
        }
    }

    // Across the Play page under its top line: the message on a light card,
    // its tone's colour and sign in a strip on its left, as tall as its text
    // up to a limit past which the text scrolls. Returns its height, which
    // the next frame's layout keeps room for (message_height_).
    float ServerMessageBanner(ImVec2 pos, float width)
    {
        const bool warning = server_message_->warning;
        const ImVec4 tint = warning ? color::warning : color::info;
        const ImVec4 ink{0.063f, 0.075f, 0.098f, 1.0f};
        const float strip = Dp(46), pad_x = Dp(18), pad_y = Dp(13);
        const float text_width = std::max(Dp(80), width - strip - pad_x * 2);
        // The text first, in a child as tall as it is (up to the limit); the
        // card is drawn after it into this window, which ImGui draws under
        // its children.
        ImGui::SetCursorScreenPos({pos.x + strip + pad_x, pos.y + pad_y});
        ImGui::SetNextWindowSizeConstraints({text_width, 0.0f}, {text_width, Dp(150)});
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
        ImGui::BeginChild("##message", {text_width, 0.0f}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened);
        const float notes = ImGui::GetContentRegionAvail().x - (ImGui::GetScrollMaxY() > 0 ? Dp(10) : 0);
        DrawReleaseNotes(server_message_blocks_, notes, LightNotePalette());
        ImGui::EndChild();
        ImGui::PopStyleColor();
        const float height = std::max(Dp(50), ImGui::GetItemRectSize().y + pad_y * 2);
        const ImVec2 max{pos.x + width, pos.y + height};
        auto* draw = ImGui::GetWindowDrawList();
        // Lifted off the artwork by the buttons' hard shadow.
        const float shadow = Dp(4);
        draw->AddRectFilled({pos.x + shadow, pos.y + shadow}, {max.x + shadow, max.y + shadow}, Col(color::ink));
        draw->AddRectFilled(pos, max, Col(ImVec4{0.965f, 0.969f, 0.976f, 1.0f}));
        draw->AddRectFilled(pos, {pos.x + strip, max.y}, Col(tint));
        DrawMessageSign(draw, warning, {std::floor(pos.x + strip * 0.5f), std::floor(pos.y + height * 0.5f)}, Dp(26),
                        Col(ink), Col(tint));
        message_height_ = height;
        return height;
    }

    // ------------------------------------------------------ players online
    // How many players are online on the WFC server (online.server), for the
    // Play page's top bar, asked every minute. Development captures stay
    // offline; RECHARGED_CAPTURE_ONLINE=<online>[/<in a match>] shows a
    // made-up count. Hidden for now (kShowPlayersOnline): neither asked nor
    // shown.
    static constexpr bool kShowPlayersOnline = false;
    void StartPlayersOnline()
    {
        if (!kShowPlayersOnline) return;
        if (capture_)
        {
            const char* preview = std::getenv("RECHARGED_CAPTURE_ONLINE");
            if (!preview || !*preview) return;
            char* end = nullptr;
            PlayersOnline::Count count;
            count.online = std::max<long long>(0, std::strtoll(preview, &end, 10));
            if (*end == '/') count.playing = std::clamp<long long>(std::strtoll(end + 1, nullptr, 10), 0, count.online);
            online_count_ = count;
            return;
        }
        if (!config_ok_ || file_.settings.online_server.empty()) return;
        players_online_ = std::make_unique<PlayersOnline>(
            file_.settings.online_server, [](const std::string& line) { platform::SessionLogLine(line); });
    }

    // ------------------------------------------------------------- updates
    void StartUpdates()
    {
        // RecompLauncher installs the releases itself: no update button, and only
        // a signed-in player's check for online play (CheckOnlineGate).
        if (StartedByRecompLauncher()) return;
        updates_ = std::make_unique<UpdateService>(CurrentBuild(), base_);
        // Development captures stay offline unless RECHARGED_CAPTURE_UPDATES
        // asks for the real check: "dialog" also opens an offered update,
        // "install" installs it and restarts (the screenshot comes from the
        // restarted launcher), "preview-..." shows a made-up state.
        const char* capture_updates = std::getenv("RECHARGED_CAPTURE_UPDATES");
        if (!capture_updates) capture_updates = std::getenv("MSCHARGED_CAPTURE_UPDATES"); // before the rename (#64)
        if (capture_ && !(capture_updates && *capture_updates)) return;
        if (capture_)
        {
            // "preview-<state>[-dialog|-menu]" shows a made-up state offline
            // (UpdateService::Preview), optionally with the update dialog or
            // the Test menu open.
            std::string mode = capture_updates;
            if (mode.rfind("preview-", 0) == 0)
            {
                mode.erase(0, 8);
                auto suffix = [&mode](const std::string& text) {
                    const bool found = mode.size() > text.size()
                        && mode.compare(mode.size() - text.size(), text.size(), text) == 0;
                    if (found) mode.resize(mode.size() - text.size());
                    return found;
                };
                const bool dialog = suffix("-dialog"), menu = !dialog && suffix("-menu");
                // "problem-failed|cancelled|check|blocked": the box after an
                // enforced update that did not come in, as a release shows it.
                if (mode.rfind("problem-", 0) == 0)
                {
                    const std::string problem = mode.substr(8);
                    const UpdateProblem kind = problem == "failed" ? UpdateProblem::Failed
                        : problem == "cancelled"                   ? UpdateProblem::Cancelled
                        : problem == "check"                       ? UpdateProblem::CheckFailed
                        : problem == "blocked"                     ? UpdateProblem::Blocked
                                                                   : UpdateProblem::None;
                    update_preview_ = kind != UpdateProblem::None
                        && updates_->Preview(kind == UpdateProblem::Failed      ? "installfailed"
                                             : kind == UpdateProblem::CheckFailed ? "failed"
                                             : kind == UpdateProblem::Blocked     ? "blocked"
                                                                                  : "available");
                    if (update_preview_)
                    {
                        const auto preview = updates_->Snapshot();
                        ShowUpdateProblem(kind, kind == UpdateProblem::Blocked ? preview.install_blocker
                                                                               : preview.error);
                        update_problem_online_ = true;
                    }
                    return;
                }
                update_preview_ = updates_->Preview(mode);
                update_dialog_ = update_preview_ && dialog;
                test_menu_ = update_preview_ && menu;
                // The switch shows the previewed channel and choice (not saved).
                if (update_preview_)
                {
                    const auto preview = updates_->Snapshot();
                    draft_.update_channel = preview.channel == UpdateChannel::Test ? "test" : "release";
                    draft_.test_build = preview.chosen;
                }
                return;
            }
            update_capture_dialog_ = mode == "dialog";
            update_capture_install_ = mode == "install";
        }
        if (!capture_)
        {
            try
            {
                // What the last update left behind; say once that it worked.
                const auto replaced = FinishUpdates(base_);
                if (const auto text = replaced.empty() ? std::string() : DescribeReplacement(replaced, CurrentBuild());
                    !text.empty())
                    Notice(text, NoticeKind::Success);
            }
            catch (const std::exception& error) { Notice(error.what(), NoticeKind::Warning); }
            // The tested version is released and runs now: the switch goes back to Release.
            if (config_ok_ && TestChannelOver(draft_.update_channel, updates_->Build())) SaveUpdateChoice("release", 0);
        }
        // Every start looks for a newer build: updates are enforced (StartEnforcedUpdate).
        if (config_ok_) CheckForUpdates(UpdatePrompt::Newer, UpdateChannelSetting());
    }

    // The update dialog opens by itself when a check finds a build: after the
    // start only for a newer one; after the Release / Test switch or a click on
    // the status also for the way back to the release. After the switch to
    // Test with several test builds and none followed, the Test menu opens.
    // Reveal: a Ctrl+click on Test, which then opens the menu with the hidden test builds.
    enum class UpdatePrompt { None, Newer, Any, Switch, Reveal };

    void CheckForUpdates(UpdatePrompt prompt, UpdateChannel channel)
    {
        update_prompt_ = capture_ ? UpdatePrompt::None : prompt;
        updates_->Check(channel, draft_.test_build, show_hidden_tests_);
    }

    bool UpdateBusy() const
    {
        using State = UpdateService::State;
        return update_.state == State::Checking || update_.state == State::Downloading
            || update_.state == State::Installing || update_.state == State::Installed;
    }

    UpdateChannel UpdateChannelSetting() const
    {
        return ResolveChannel(draft_.update_channel, updates_ ? updates_->Build() : CurrentBuild());
    }

    // The Play page's Release / Test switch and the Test menu's choice are
    // saved at once, without other unsaved changes, so they never hold an
    // update back.
    void SaveUpdateChoice(const std::string& channel, int test_build)
    {
        SaveNow([&](Settings& settings) {
            settings.update_channel = channel;
            settings.test_build = test_build;
        });
    }

    // Release leaves the test builds; Test asks which one when several are open.
    void SelectUpdateChannel(UpdateChannel channel)
    {
        BeginSwitch();
        const bool test = channel == UpdateChannel::Test;
        SaveUpdateChoice(test ? "test" : "release", test ? draft_.test_build : 0);
        CheckForUpdates(test ? UpdatePrompt::Switch : UpdatePrompt::Any, channel);
    }

    // A test build chosen in the Test menu: followed from now on, offered
    // with its notes when it is not the running build.
    void SelectTestBuild(int pull_request)
    {
        BeginSwitch();
        SaveUpdateChoice("test", pull_request);
        CheckForUpdates(UpdatePrompt::Any, UpdateChannel::Test);
    }

    // A switch (Release / Test, or a test build from the menu) holds only
    // when something gets installed: Later in the update dialog, or closing
    // the menu without a choice, brings the previous choice back, since
    // nothing changed. Test also goes back when there is no test build to go
    // to; Release, a menu choice with nothing to install and a check that
    // failed (no network, GitHub's limit) stay.
    void BeginSwitch()
    {
        if (!switch_from_) switch_from_ = UpdateChoice{draft_.update_channel, draft_.test_build};
    }

    void CancelSwitch()
    {
        if (!switch_from_) return;
        const UpdateChoice previous = *switch_from_;
        switch_from_.reset();
        SaveUpdateChoice(previous.channel, previous.test_build);
        CheckForUpdates(UpdatePrompt::None, UpdateChannelSetting());
    }

    // Later (or Escape / B) in the update dialog.
    void DismissUpdateDialog()
    {
        ImGui::CloseCurrentPopup();
        CancelSwitch();
    }

    // Enforced updates (owner 2026-11-12): releases and test builds install an
    // update of their own line by themselves, after the start's check and
    // after Check for updates; the dialog shows the download. A release that
    // stays behind plays offline: the game's main menu keeps Online closed
    // (launcher/online_gate.h). Local builds keep the choice.
    bool EnforcedUpdates() const { return updates_ && !update_preview_ && EnforcesUpdates(updates_->Build()); }

    // With RecompLauncher, which installs the releases: the game keeps Online
    // closed in an outdated release, so a signed-in player's launcher makes
    // that check first and takes no challenge or RANKED match the game would
    // then leave waiting. The game takes over the answer (UpdateVerified).
    void CheckOnlineGate()
    {
        if (!StartedByRecompLauncher() || capture_
            || competitive_status_.state != CompetitiveService::State::SignedIn)
            return;
        if (!online_gate_)
        {
            online_gate_at_ = std::time(nullptr);
            online_gate_ = std::make_unique<OnlineGate>(CurrentBuild(), base_, 0,
                [](OnlineGateState, const std::string& line) { platform::SessionLogLine(line); });
        }
        // The RANKED button goes then: say why, once.
        if (const auto blocker = GateBlocker(false); !blocker.empty() && !online_gate_told_)
        {
            online_gate_told_ = true;
            Notice(blocker, NoticeKind::Warning);
        }
    }

    // What that check found against online play, or empty. `running`: also
    // while it still runs.
    std::string GateBlocker(bool running) const
    {
        if (!online_gate_) return {};
        switch (online_gate_->State())
        {
        case OnlineGateState::Open: return {};
        case OnlineGateState::Checking:
            return running ? std::string(texts::T("launcher.play.blocker.checking_updates")) : std::string();
        case OnlineGateState::Outdated: return texts::T("launcher.challenge.update_outdated_recomplauncher");
        case OnlineGateState::Unchecked: return texts::T("launcher.challenge.update_unchecked_recomplauncher");
        }
        return {};
    }

    // Why an enforced update did not come in (DrawUpdateProblem).
    enum class UpdateProblem { None, CheckFailed, Failed, Cancelled, Blocked };

    void StartEnforcedUpdate()
    {
        if (!update_.install_blocker.empty())
        {
            ShowUpdateProblem(UpdateProblem::Blocked, update_.install_blocker);
            return;
        }
        // A test build's pull request is followed from now on, also after it is released.
        if (update_.offer->test && draft_.test_build != update_.offer->pull_request)
            SaveUpdateChoice(draft_.update_channel, update_.offer->pull_request);
        updates_->Install();
        update_ = updates_->Snapshot();
        if (update_.state != UpdateService::State::Downloading) return;
        enforced_install_ = true;
        update_dialog_ = true;
    }

    // An installation the launcher started by itself: a failure or a
    // cancelled download opens the problem box; a finished one restarts.
    void FollowEnforcedInstall()
    {
        using State = UpdateService::State;
        if (!enforced_install_) return;
        if (update_.state == State::InstallFailed || update_.state == State::Available)
        {
            ShowUpdateProblem(update_.state == State::InstallFailed ? UpdateProblem::Failed : UpdateProblem::Cancelled,
                              update_.state == State::InstallFailed ? update_.error : std::string());
            // Nothing got installed: a switch that led here goes back (BeginSwitch).
            CancelSwitch();
        }
        else if (update_.state != State::Downloading && update_.state != State::Installing
                 && update_.state != State::Installed)
            enforced_install_ = false;
    }

    void ShowUpdateProblem(UpdateProblem problem, std::string reason)
    {
        enforced_install_ = false;
        update_problem_ = problem;
        update_problem_reason_ = std::move(reason);
        update_problem_open_ = true;
        update_problem_online_ = updates_ && GatesOnline(updates_->Build());
    }

    // When the update did not work out: what happened, that online play waits
    // for it (releases), and how it comes: Check for updates, or the next start.
    void DrawUpdateProblem()
    {
        if (update_problem_open_ && !ImGui::IsPopupOpen("Update") && !ImGui::IsPopupOpen("Welcome"))
        {
            ImGui::OpenPopup("Update problem");
            update_problem_open_ = false;
        }
        const auto& fonts = CurrentFonts();
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({std::min(Dp(520), viewport->Size.x - Dp(48)), 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Update problem"))
        {
            const bool online = update_problem_online_;
            const char* heading = texts::T(
                update_problem_ == UpdateProblem::CheckFailed ? "launcher.update.problem.check_failed"
                : update_problem_ == UpdateProblem::Cancelled ? "launcher.update.problem.cancelled"
                : update_problem_ == UpdateProblem::Blocked   ? "launcher.update.problem.blocked"
                                                              : "launcher.update.problem.failed");
            SectionTitle(heading);
            if (!update_problem_reason_.empty())
            {
                ImGui::Dummy({0, Dp(4)});
                TextWrappedColored(fonts.body, color::muted, update_problem_reason_.c_str());
            }
            ImGui::Dummy({0, Dp(12)});
            std::string text;
            if (online)
                text = std::string(texts::T(update_problem_ == UpdateProblem::CheckFailed
                                                ? "launcher.update.problem.online_off_check"
                                                : "launcher.update.problem.online_off_update"))
                    + " ";
            text += texts::T(update_problem_ == UpdateProblem::Blocked ? "launcher.update.problem.download_over"
                                                                       : "launcher.update.problem.try_later");
            if (online) Callout(text, color::warning, Icon::Warning);
            else TextWrappedColored(fonts.body, color::text, text.c_str());
            ImGui::Dummy({0, Dp(16)});
            const PackageAsset* asset = update_.offer && updates_ ? update_.offer->PackageFor(updates_->Build().package)
                                                                  : nullptr;
            const bool download = update_problem_ == UpdateProblem::Blocked && asset;
            const bool again = update_problem_ != UpdateProblem::Blocked;
            const char* action = download ? texts::T("launcher.update.dialog.download")
                : again                   ? texts::T("launcher.update.dialog.try_again")
                                          : nullptr;
            const float height = Dp(42);
            const float ok_width = Dp(100), action_width = action ? ButtonWidth(action, Icon::None, height) : 0.0f;
            const float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
            ImGui::SetCursorScreenPos({right - ok_width - (action ? Dp(10) + action_width : 0.0f),
                                       ImGui::GetCursorScreenPos().y});
            if (SecondaryButton("update_problem_ok", texts::T("launcher.update.problem.ok"), {ok_width, height}) || CancelPressed())
                ImGui::CloseCurrentPopup();
            if (action)
            {
                ImGui::SameLine(0, Dp(10));
                if (PrimaryButton("update_problem_action", action, {action_width, height}, true))
                {
                    ImGui::CloseCurrentPopup();
                    if (download) SDL_OpenURL(asset->url.c_str());
                    else CheckForUpdates(UpdatePrompt::Any, UpdateChannelSetting());
                }
                ImGui::SetItemDefaultFocus();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // When the launcher's last check found this build up to date (seconds
    // since 1970), for the game it starts (ResolvedLaunch::update_verified):
    // the release channel's answer only, which knows every newer release.
    std::int64_t UpdateVerified() const
    {
        if (online_gate_) return online_gate_->State() == OnlineGateState::Open ? online_gate_at_ : 0;
        if (!updates_ || update_preview_ || update_.channel != UpdateChannel::Release) return 0;
        return update_.state == UpdateService::State::UpToDate ? update_.checked : 0;
    }

    // On the test channel, test builds are published but none is followed
    // (several pull requests are open, or the one followed has closed).
    bool ChooseTestBuild() const
    {
        return update_.channel == UpdateChannel::Test && update_.state == UpdateService::State::UpToDate
            && !update_.track && !update_.test_builds.empty();
    }

    // Test gets its menu when there is a choice to make.
    bool TestMenuAvailable() const
    {
        using State = UpdateService::State;
        if (update_.channel != UpdateChannel::Test || update_.state == State::Downloading
            || update_.state == State::Installing || update_.state == State::Installed)
            return false;
        return update_.test_builds.size() >= 2 || ChooseTestBuild();
    }

    // The update status: a leaning box over the artwork, its icon's tile in
    // the offer's colour when a check found a build. A click checks again or
    // opens what was found.
    enum class PillAction { None, Check, Open };
    struct PillLook
    {
        Icon icon = Icon::None;
        bool spinner = false;
        std::string text, tooltip;
        ImVec4 tint = color::muted;
        bool filled = false; // tinted and glowing: a check found a build
        PillAction action = PillAction::None;
        float progress = -1.0f; // a download's progress, 0..1
    };

    // Blue for updates, amber for test builds, violet for the way back to the release.
    static ImVec4 OfferTint(OfferKind kind, const PublishedBuild& offer)
    {
        if (kind == OfferKind::BackToRelease) return color::info;
        return offer.test ? color::warning : color::accent;
    }

    static Icon OfferIcon(OfferKind kind, const PublishedBuild& offer)
    {
        // What gets installed: a release (its tag, also for the way back), a test build or an update.
        if (kind == OfferKind::BackToRelease) return Icon::Tag;
        return offer.test ? Icon::Flask : Icon::Download;
    }

    std::string LastChecked() const
    {
        return update_.checked
            ? texts::T("launcher.update.checked_at", {{"time", LocalTime(update_.checked).substr(11)}})
            : std::string();
    }

    // On Test with no test build published (and this build no test build).
    bool NoTestBuilds() const
    {
        return update_.channel == UpdateChannel::Test && update_.test_builds.empty()
            && updates_->Build().origin != BuildOrigin::Test;
    }

    PillLook UpdatePillLook() const
    {
        using State = UpdateService::State;
        const bool test = update_.channel == UpdateChannel::Test;
        const std::string again = std::string("\n") + texts::T("launcher.update.pill.check_again");
        const std::string checked = update_.checked ? "\n" + LastChecked() : std::string();
        PillLook look;
        switch (update_.state)
        {
        case State::Idle:
            look = {Icon::Refresh, false, texts::T("launcher.update.pill.check"),
                    texts::T("launcher.update.pill.check_about"), color::muted};
            break;
        case State::Checking:
            look = {Icon::None, true, texts::T("launcher.update.pill.checking"), "", color::info};
            break;
        case State::UpToDate:
            if (ChooseTestBuild())
            {
                // Test builds to choose from: the click opens the Test menu.
                const auto count = update_.test_builds.size();
                look = {Icon::Flask, false,
                        count == 1 ? texts::T("launcher.update.pill.test_build_available")
                                   : texts::T("launcher.update.pill.choose_test_build"),
                        texts::Count("launcher.update.pill.test_builds_published", static_cast<long long>(count)) + "\n"
                            + texts::T("launcher.update.pill.choose_which"),
                        color::warning};
                look.filled = true;
                look.action = PillAction::Open;
                return look;
            }
            // Switched to Test while no test build is published: say why nothing changes.
            if (NoTestBuilds())
                look = {Icon::Check, false, texts::T("launcher.update.pill.no_test_builds"),
                        texts::T("launcher.update.pill.no_test_builds_about") + checked + again, color::warning};
            else
                look = {Icon::Check, false, texts::T("launcher.update.pill.up_to_date"),
                        (test ? texts::T("launcher.update.pill.no_newer_release_or_test")
                              : texts::T("launcher.update.pill.no_newer_release"))
                            + checked + again,
                        color::success};
            look.action = PillAction::Check;
            break;
        case State::CheckFailed:
            // Often just offline: shown quietly, the reason in the tooltip. On
            // Test it stands out: new test builds do not come in.
            look = {Icon::Warning, false, texts::T("launcher.update.pill.check_failed"), update_.error + again,
                    test ? color::warning : color::muted};
            look.action = PillAction::Check;
            break;
        case State::Available:
        {
            const OfferKind kind = ClassifyOffer(updates_->Build(), *update_.offer);
            look.icon = OfferIcon(kind, *update_.offer);
            look.tint = OfferTint(kind, *update_.offer);
            look.filled = true;
            look.action = PillAction::Open;
            switch (kind)
            {
            case OfferKind::Update:
                look.text = update_.offer->test
                    ? std::string(texts::T("launcher.update.pill.new_test_build"))
                    : texts::T("launcher.update.pill.version_available",
                               {{"version", VersionNumber(update_.offer->version)}});
                look.tooltip = texts::T("launcher.update.pill.update_about");
                break;
            case OfferKind::TestBuild:
                look.text = texts::T("launcher.update.pill.test_build_available");
                look.tooltip = texts::T("launcher.update.pill.test_build_about");
                break;
            case OfferKind::BackToRelease:
                look.text = texts::T("launcher.update.pill.back_to_release",
                                     {{"version", VersionNumber(update_.offer->version)}});
                look.tooltip = texts::T("launcher.update.pill.back_to_release_about");
                break;
            }
            break;
        }
        case State::Downloading:
        {
            const auto percent = update_.total ? update_.received * 100 / update_.total : 0;
            look = {Icon::Download, false,
                    texts::T("launcher.update.pill.downloading", {{"percent", std::to_string(percent)}}),
                    texts::T("launcher.update.pill.downloading_about"), color::accent};
            look.progress = update_.total ? float(double(update_.received) / double(update_.total)) : 0.0f;
            break;
        }
        case State::Installing:
            look = {Icon::None, true, texts::T("launcher.update.installing"), "", color::info};
            break;
        case State::Installed:
            look = {Icon::None, true, texts::T("launcher.update.restarting"), "", color::accent};
            break;
        case State::InstallFailed:
            look = {Icon::Error, false, texts::T("launcher.update.pill.failed"), update_.error, color::danger};
            look.action = PillAction::Open;
            break;
        }
        return look;
    }

    // The update status as the menus' information strip: a tile with its icon,
    // then the text (in `size` as tall as the switch beside it).
    static constexpr float kPillTile = 38.0f; // the tile's width, in dp
    static float PillWidth(const PillLook& look)
    {
        return Dp(kPillTile + 12.0f) + TextSize(CurrentFonts().body, look.text.c_str()).x
            + (look.action == PillAction::None ? Dp(20) : Dp(42));
    }

    bool DrawUpdatePill(const PillLook& look, ImVec2 size)
    {
        const auto& fonts = CurrentFonts();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool pressed = ClickArea("##update_status", size);
        const bool held = ImGui::IsItemActive();
        const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 12.0f);
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 max{pos.x + size.x, pos.y + size.y};
        const float middle = pos.y + size.y * 0.5f, tile = Dp(kPillTile) + Lean(size.y);
        LeaningBox(draw, pos, max, Col(Mix(Mix(color::bar, color::raised, held ? 1.0f : 0.7f * hover), look.tint,
                                           look.filled ? 0.12f : 0.0f)), 4.0f);
        // A download fills it from the left.
        if (look.progress >= 0.0f)
            FillLeaning(draw, pos, {pos.x + tile + (size.x - tile) * std::min(look.progress, 1.0f), max.y},
                        Col(Mix(color::bar, look.tint, 0.35f)));
        FillLeaning(draw, pos, {pos.x + tile, max.y}, Col(look.filled ? look.tint : color::raised));
        const ImVec2 icon{pos.x + tile * 0.5f, middle};
        const ImU32 ink = Col(look.filled ? color::text : look.tint);
        if (look.spinner) Spinner(icon, Dp(7), ink);
        else DrawIconEdged(draw, look.icon, icon, Dp(16), ink, look.filled ? kOnAccent : kShadowed);
        const ImVec2 text = TextSize(fonts.body, look.text.c_str());
        DrawLabel(draw, fonts.body, {pos.x + tile + Dp(4), middle - text.y * 0.5f}, Col(color::text),
                  look.text.c_str());
        // What a click does: check again, or open what was found.
        const ImVec2 end{max.x - Dp(24), middle};
        const ImU32 mark = Col(Mix(color::muted, color::text, hover));
        if (look.action == PillAction::Check) DrawIcon(draw, Icon::Refresh, end, Dp(14), mark);
        else if (look.action == PillAction::Open) DrawChevron(draw, {end.x + Dp(2) * hover, end.y}, Dp(12), mark);
        return pressed;
    }

    // The update status while it only offers a check (none yet, checking, up
    // to date, or the check failed): a button with the refresh arrow alone,
    // the status in its tooltip. What a check found, a download and the
    // reason Test shows nothing (none published, or the check failed) stay a
    // wide box with their text.
    bool SmallUpdateButton(const PillLook& look) const
    {
        using State = UpdateService::State;
        const bool check = update_.state == State::Idle || update_.state == State::Checking
            || update_.state == State::UpToDate || update_.state == State::CheckFailed;
        const bool test_failed = update_.state == State::CheckFailed && update_.channel == UpdateChannel::Test;
        return check && !look.filled && !test_failed && !(update_.state == State::UpToDate && NoTestBuilds());
    }

    bool DrawRefreshButton(const PillLook& look, ImVec2 size)
    {
        if (!look.spinner) return PrimaryButton("update_status", "", size, true, Icon::Refresh);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const bool pressed = PrimaryButton("update_status", "", size, true);
        Spinner({pos.x + size.x * 0.5f, pos.y + size.y * 0.5f}, Dp(7), Col(color::text));
        return pressed;
    }

    // "12 players online, 4 in a match"
    static std::string PlayersOnlineTooltip(const PlayersOnline::Count& count)
    {
        return texts::Count("launcher.play.online.about", count.online, {{"playing", std::to_string(count.playing)}});
    }

    // Top left of the Play page, while the WFC server tells: how many
    // players are online there (PlayersOnline). `left`: where it begins.
    void DrawPlayersOnline(float left, float y, float height)
    {
        if (!online_count_) return;
        const auto& fonts = CurrentFonts();
        const std::string text = texts::Count("launcher.play.online.count", online_count_->online);
        const ImVec2 label = TextSize(fonts.body, text.c_str());
        const float lean = Lean(height), width = lean + Dp(30) + label.x + Dp(12) + lean * 0.5f;
        const ImVec2 pos{left, y}, max{left + width, y + height};
        ImGui::SetCursorScreenPos(pos);
        ImGui::InvisibleButton("##players_online", {width, height});
        const bool hovered = ImGui::IsItemHovered();
        const float hover = Animate(ImGui::GetItemID(), hovered, 12.0f);
        auto* draw = ImGui::GetWindowDrawList();
        const float middle = y + height * 0.5f;
        LeaningBox(draw, pos, max, Col(Mix(color::bar, color::raised, 0.7f * hover)), 4.0f);
        // Green while anybody is online.
        DrawStatus(draw, {pos.x + lean + Dp(14), middle}, online_count_->online > 0 ? color::success : color::muted);
        DrawLabel(draw, fonts.body, {pos.x + lean + Dp(30), middle - label.y * 0.5f}, Col(color::text), text.c_str());
        if (hovered) ImGui::SetTooltip("%s", PlayersOnlineTooltip(*online_count_).c_str());
    }

    // Top right of the Play page's artwork: the update status and the
    // Release / Test switch.
    void DrawUpdateBar(ImVec2 origin, float width, float pad)
    {
        if (!updates_) return;
        using State = UpdateService::State;
        const float height = Dp(38), switch_width = Dp(218);
        const PillLook look = UpdatePillLook();
        const float y = origin.y + Dp(18);
        float x = origin.x + width - pad - switch_width;
        ImGui::SetCursorScreenPos({x, y});
        int channel = UpdateChannelSetting() == UpdateChannel::Test ? 1 : 0;
        const bool busy = update_.state == State::Downloading || update_.state == State::Installing
            || update_.state == State::Installed;
        const bool menu = TestMenuAvailable();
        int pressed = -1;
        ImGui::BeginDisabled(busy || !config_ok_);
        const bool switched = SegmentedIcons("##update_channel", &channel,
                                             {{texts::T("launcher.update.channel.release"), Icon::Tag, color::accent},
                                              {texts::T("launcher.update.channel.test"), Icon::Flask, color::accent,
                                               menu}},
                                             {switch_width, height}, &pressed);
        // Ctrl+click (Cmd+click on a Mac) on Test, a hidden switch: the test
        // builds their pull request hides (ShownBuilds) show until the
        // launcher closes, or hide again.
        const bool reveal = pressed == 1 && (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper);
        if (reveal)
        {
            show_hidden_tests_ = !show_hidden_tests_;
            Notice(show_hidden_tests_ ? texts::T("launcher.update.channel.hidden_shown")
                                      : texts::T("launcher.update.channel.hidden_hidden"),
                   NoticeKind::Info);
        }
        if (switched) SelectUpdateChannel(channel ? UpdateChannel::Test : UpdateChannel::Release);
        else if (reveal) CheckForUpdates(UpdatePrompt::Reveal, UpdateChannel::Test);
        // Test again, with a choice: the menu, unless this mouse click closed it.
        else if (pressed == 1 && menu
                 && !(ImGui::GetIO().MouseReleased[0] && test_menu_closed_ >= ImGui::GetIO().MouseClickedTime[0]))
            test_menu_ = true;
        ImGui::EndDisabled();
        const ImVec2 menu_anchor{ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y + Dp(8)};
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", menu ? texts::T("launcher.update.channel.about_with_menu")
                                         : texts::T("launcher.update.channel.about"));
        const bool small = SmallUpdateButton(look);
        const float pill_width = small ? Dp(42) : PillWidth(look);
        x -= Dp(8) + pill_width;
        ImGui::SetCursorScreenPos({x, y});
        if (small ? DrawRefreshButton(look, {pill_width, height}) : DrawUpdatePill(look, {pill_width, height}))
        {
            if (ChooseTestBuild()) test_menu_ = true;
            else if (update_.state == State::Idle || update_.state == State::UpToDate
                     || update_.state == State::CheckFailed)
                CheckForUpdates(UpdatePrompt::Any, UpdateChannelSetting());
            else if (update_.offer)
                update_dialog_ = true;
        }
        if (ImGui::IsItemHovered())
        {
            const std::string tooltip
                = small ? look.text + (look.tooltip.empty() ? "" : "\n" + look.tooltip) : look.tooltip;
            if (!tooltip.empty()) ImGui::SetTooltip("%s", tooltip.c_str());
        }
        DrawTestBuildMenu(menu_anchor);
    }

    // What a test build's title says besides its version: CI names them
    // "Test build: <pull request title> (#N)", release pull requests are
    // titled "Release 1.1.0 – NetCode!".
    static std::string TestBuildSubtitle(const PublishedBuild& build)
    {
        std::string rest;
        TitleVersion(build, &rest);
        return ReleaseSubtitle(rest, build.version);
    }

    // The version a test build's title starts with ("Release 1.0.x – Nintendo
    // Switch build" gives "1.0.x"), and the title's rest; empty when it names
    // none. A pull request that never raised its version builds packages with
    // the last release's number, which would pass it off as that release.
    static std::string TitleVersion(const PublishedBuild& build, std::string* rest = nullptr)
    {
        std::string title = build.title;
        const std::string prefix = "Test build: ", suffix = " (#" + std::to_string(build.pull_request) + ")";
        if (title.rfind(prefix, 0) == 0) title.erase(0, prefix.size());
        if (title.size() > suffix.size() && title.compare(title.size() - suffix.size(), suffix.size(), suffix) == 0)
            title.resize(title.size() - suffix.size());
        if (title.rfind("Release ", 0) == 0) title.erase(0, 8);
        if (rest) *rest = title;
        // Digits, then dotted parts of digits or x, then the title's end or a separator.
        auto part = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == 'x' || c == 'X'; };
        std::size_t end = 0;
        while (end < title.size() && std::isdigit(static_cast<unsigned char>(title[end]))) ++end;
        bool dotted = false;
        while (end > 0 && end + 1 < title.size() && title[end] == '.' && part(title[end + 1]))
        {
            for (++end; end < title.size() && part(title[end]); ++end) {}
            dotted = true;
        }
        if (!dotted || (end < title.size() && title[end] != ' ' && title[end] != ':' && title[end] != '-')) return {};
        if (rest) *rest = title.substr(end);
        return title.substr(0, end);
    }

    // What a test build shows as its version: its title's, else its packages'.
    static std::string TestBuildNumber(const PublishedBuild& build)
    {
        const std::string titled = TitleVersion(build);
        return titled.empty() ? VersionNumber(build.version) : titled;
    }

    // `text` cut to `width` with an ellipsis, at a UTF-8 character boundary.
    static std::string Elide(ImFont* font, std::string text, float width)
    {
        if (TextSize(font, text.c_str()).x <= width) return text;
        const std::string ellipsis = "\xE2\x80\xA6";
        while (!text.empty() && TextSize(font, (text + ellipsis).c_str()).x > width)
        {
            do text.pop_back();
            while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80);
            while (!text.empty() && text.back() == ' ') text.pop_back();
        }
        return text + ellipsis;
    }

    // The Test menu below the switch: the newest test build of each open
    // pull request. A click follows that one and offers it in the update
    // dialog; the running build's own is marked as installed.
    void DrawTestBuildMenu(ImVec2 anchor)
    {
        if (test_menu_)
        {
            test_menu_ = false;
            if (!update_.test_builds.empty()) ImGui::OpenPopup("##test_builds");
        }
        const auto& fonts = CurrentFonts();
        const float width = Dp(392);
        ImGui::SetNextWindowPos(anchor, ImGuiCond_Always, {1.0f, 0.0f});
        ImGui::SetNextWindowSize({width, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(10, 14));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4{0, 0, 0, 0});
        const bool open = ImGui::BeginPopup("##test_builds", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if (!open)
        {
            if (test_menu_open_)
            {
                test_menu_closed_ = ImGui::GetTime();
                // Closed without a choice: a switch to Test that waited for one is undone.
                if (!test_menu_chose_) CancelSwitch();
            }
            test_menu_open_ = test_menu_chose_ = false;
            return;
        }
        test_menu_open_ = true;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {Dp(10), 0.0f});
        DrawDialogCard(color::warning);
        auto* draw = ImGui::GetWindowDrawList();
        const float left = ImGui::GetCursorScreenPos().x;
        DrawTracked(draw, fonts.caption, {left + Dp(8), ImGui::GetCursorScreenPos().y}, Col(color::dim),
                    texts::T("launcher.update.test_menu.title"), Dp(1.2f));
        ImGui::Dummy({0, FontSize(fonts.caption) + Dp(10)});
        const BuildIdentity self = updates_->Build();
        const PortVersion mine = ParsePortVersion(self.version);
        const float row_width = width - Dp(20), row_height = Dp(56);
        int choice = 0;
        for (const auto& build : update_.test_builds)
        {
            const bool followed = build.pull_request == update_.track;
            const bool running = self.origin == BuildOrigin::Test && build.pull_request == self.pull_request;
            const bool current = running && !mine.commit.empty() && build.version.commit.rfind(mine.commit, 0) == 0;
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::PushID(build.pull_request);
            if (ClickArea("##test_build", {row_width, row_height})) choice = build.pull_request;
            if (followed) ImGui::SetItemDefaultFocus();
            const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered() || ImGui::IsItemFocused(), 14.0f);
            ImGui::PopID();
            const ImVec2 max{pos.x + row_width, pos.y + row_height};
            if (followed || hover > 0.01f)
                draw->AddRectFilled(pos, max,
                                    Col(Mix(color::card, color::warning, followed ? 0.12f + 0.06f * hover : 0.08f),
                                        followed ? 1.0f : hover));
            // The one followed has a bar at its left. A flask, then the version and
            // title over the pull request and date.
            const ImVec2 icon{pos.x + Dp(26), pos.y + row_height * 0.5f};
            if (followed) draw->AddRectFilled(pos, {pos.x + Dp(4), max.y}, Col(color::warning));
            DrawIcon(draw, Icon::Flask, icon, Dp(18), Col(color::warning, followed ? 1.0f : 0.8f));
            const float text_left = pos.x + Dp(52), text_right = max.x - Dp(36);
            const std::string number = TestBuildNumber(build);
            const float line1 = pos.y + Dp(9);
            DrawLabel(draw, fonts.label, {text_left, line1}, Col(color::text), number.c_str());
            const float title_left = text_left + TextSize(fonts.label, number.c_str()).x + Dp(9);
            const std::string subtitle = Elide(fonts.body, TestBuildSubtitle(build), text_right - title_left);
            DrawLabel(draw, fonts.body,
                      {title_left, line1 + (FontSize(fonts.label) - FontSize(fonts.body)) * 0.5f + Dp(1)},
                      Col(Mix(color::muted, color::text, 0.55f + 0.45f * hover)), subtitle.c_str());
            std::string detail =
                texts::T("launcher.update.test_build_number", {{"number", std::to_string(build.pull_request)}});
            if (build.published) detail += "  \xC2\xB7  " + LocalTime(build.published);
            if (build.hidden) detail += std::string("  \xC2\xB7  ") + texts::T("launcher.update.test_menu.hidden");
            const float line2 = pos.y + row_height - Dp(9) - FontSize(fonts.caption);
            DrawLabel(draw, fonts.caption, {text_left, line2}, Col(color::dim), detail.c_str());
            // Installed, or the running build's pull request has a newer build.
            if (running)
            {
                const char* tag = current ? texts::T("launcher.update.test_menu.installed")
                                          : texts::T("launcher.update.test_menu.update");
                const ImVec4 tint = current ? color::muted : color::accent;
                const float tag_x = text_left + TextSize(fonts.caption, detail.c_str()).x + Dp(10);
                DrawTracked(draw, fonts.caption, {tag_x, line2}, Col(tint), tag, Dp(0.8f));
            }
            if (followed) DrawIcon(draw, Icon::Check, {max.x - Dp(18), pos.y + row_height * 0.5f}, Dp(15), Col(color::warning));
            ImGui::Dummy({0, Dp(2)});
        }
        ImGui::Dummy({0, Dp(8)});
        TextWrappedColored(fonts.caption, color::dim, texts::T("launcher.update.test_menu.about"));
        ImGui::PopStyleVar();
        if (choice)
        {
            ImGui::CloseCurrentPopup();
            test_menu_chose_ = true;
            SelectTestBuild(choice);
        }
        else if (CancelPressed()) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // One line on the Advanced page: what the last check found.
    std::string UpdateSummary() const
    {
        using State = UpdateService::State;
        const std::string checked = update_.checked ? " " + LastChecked() : std::string();
        switch (update_.state)
        {
        case State::Idle: return texts::T("launcher.update.summary.not_checked");
        case State::Checking: return texts::T("launcher.update.summary.checking");
        case State::UpToDate:
            if (ChooseTestBuild()) return texts::T("launcher.update.summary.choose_test_build") + checked;
            return texts::T("launcher.update.summary.up_to_date") + checked;
        case State::CheckFailed: return texts::T("launcher.update.summary.check_failed", {{"error", update_.error}});
        case State::Available:
            switch (ClassifyOffer(updates_->Build(), *update_.offer))
            {
            case OfferKind::Update:
                return (update_.offer->test ? std::string(texts::T("launcher.update.summary.new_test_build"))
                                            : texts::T("launcher.update.summary.version_available",
                                                       {{"version", VersionNumber(update_.offer->version)}}))
                    + checked;
            case OfferKind::TestBuild: return texts::T("launcher.update.summary.test_build_available") + checked;
            case OfferKind::BackToRelease:
                return texts::T("launcher.update.summary.back_to_release",
                                {{"version", VersionNumber(update_.offer->version)}})
                    + checked;
            }
            break;
        case State::Downloading:
        case State::Installing:
        case State::Installed: return texts::T("launcher.update.summary.installing");
        case State::InstallFailed: return texts::T("launcher.update.summary.failed", {{"error", update_.error}});
        }
        return {};
    }

    // What the offered build changes, and its download and installation: a
    // card over the dimmed launcher. Where the launcher fills the screen
    // (Steam's Game Mode) the card keeps its size.
    void DrawUpdateDialog()
    {
        if (update_dialog_ && !ImGui::IsPopupOpen("Welcome"))
        {
            ImGui::OpenPopup("Update");
            update_dialog_ = false;
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float width = std::min(Dp(640), viewport->Size.x - Dp(48));
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({width, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(30, 26));
        if (BeginDialog("Update", false))
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {Dp(10), 0.0f});
            if (update_.offer && !update_problem_open_) DrawUpdateDialogContents(*update_.offer);
            else ImGui::CloseCurrentPopup();
            ImGui::PopStyleVar();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // A dialog over the dimmed launcher, true while it is open (then
    // EndPopup): the contents' own card in place of ImGui's window; `card`
    // false when they draw it with a tint of their own.
    static bool BeginDialog(const char* title, bool card = true)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4{0, 0, 0, 0});
        const bool open = ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize
                                                     | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        if (open && card) DrawDialogCard(color::accent);
        return open;
    }

    // A dialog's card: the launcher's cards' cut corner, their hard shadow,
    // and `tint` along the top.
    static void DrawDialogCard(const ImVec4& tint)
    {
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 min = ImGui::GetWindowPos();
        const ImVec2 max{min.x + ImGui::GetWindowWidth(), min.y + ImGui::GetWindowHeight()};
        const float cut = Dp(22), shadow = Dp(6), line = std::max(1.0f, Dp(1));
        draw->PushClipRectFullScreen();
        FillCut(draw, {min.x + shadow, min.y + shadow}, {max.x + shadow, max.y + shadow}, Col(color::ink), cut);
        FillCut(draw, min, max, Col(color::border), cut);
        FillCut(draw, {min.x + line, min.y + line}, {max.x - line, max.y - line}, Col(color::card), cut);
        draw->AddRectFilled(min, {max.x - cut, min.y + Dp(4)}, Col(tint));
        draw->PopClipRect();
    }

    // A hairline across the whole card at the cursor.
    static void DialogDivider()
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float left = ImGui::GetWindowPos().x, right = left + ImGui::GetWindowWidth();
        const float thickness = std::max(1.0f, Dp(1));
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushClipRectFullScreen();
        draw->AddRectFilled({left + thickness, at.y}, {right - thickness, at.y + thickness}, Col(color::line));
        draw->PopClipRect();
        ImGui::Dummy({1.0f, thickness});
    }

    // A dialog's icon on its leaning tile, `size` wide.
    static void DialogBadge(ImDrawList* draw, ImVec2 center, float size, Icon icon, const ImVec4& tint)
    {
        DrawIconTile(draw, center, {size, size * 0.92f}, icon, Dp(19), tint);
    }

    // Notes in a dialog, at most `height` tall: no frame, the right stick
    // scrolls them and the text fades out where it scrolls.
    static void DrawNotesPane(const std::vector<NoteBlock>& notes, float height, const char* empty)
    {
        ImGui::SetNextWindowSizeConstraints({0, Dp(24)}, {FLT_MAX, height});
        ImGui::BeginChild("##notes", {ImGui::GetContentRegionAvail().x, 0},
                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened);
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {Dp(10), 0.0f});
            const float text_width = ImGui::GetContentRegionAvail().x - (ImGui::GetScrollMaxY() > 0 ? Dp(10) : 0);
            if (notes.empty()) TextWrappedColored(CurrentFonts().body, color::muted, empty);
            else DrawReleaseNotes(notes, text_width);
            ImGui::PopStyleVar();
            const float stick = ImGui::GetKeyData(ImGuiKey_GamepadRStickDown)->AnalogValue
                - ImGui::GetKeyData(ImGuiKey_GamepadRStickUp)->AnalogValue;
            if (std::fabs(stick) > 0.15f)
                ImGui::SetScrollY(ImGui::GetScrollY() + stick * Dp(700) * ImGui::GetIO().DeltaTime);
            const float scroll = ImGui::GetScrollY(), scroll_max = ImGui::GetScrollMaxY();
            if (scroll_max > 0.0f)
            {
                auto* draw = ImGui::GetWindowDrawList();
                const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
                const float fade = Dp(30), right = at.x + size.x - ImGui::GetStyle().ScrollbarSize;
                const ImU32 solid = Col(color::card), clear = Col(color::card, 0.0f);
                if (scroll < scroll_max - 0.5f)
                    draw->AddRectFilledMultiColor({at.x, at.y + size.y - fade}, {right, at.y + size.y}, clear, clear,
                                                  solid, solid);
                if (scroll > 0.5f) draw->AddRectFilledMultiColor(at, {right, at.y + fade}, solid, solid, clear, clear);
            }
        }
        ImGui::EndChild();
    }

    // A release's title without what the headline already says: CI names
    // releases "Recharged <version>" (build.yml), before the rename (#64)
    // "Mario Strikers Charged Native Port <version>".
    static std::string ReleaseSubtitle(std::string title, const PortVersion& version)
    {
        const std::string number = VersionNumber(version);
        for (const std::string& part : {"Recharged v" + number, "Recharged " + number, "v" + number, number,
                                        std::string("Mario Strikers Charged Native Port")})
            if (const auto at = title.find(part); at != std::string::npos) title.erase(at, part.size());
        const auto separator = [](char c) { return c == ' ' || c == '-' || c == ':' || c == '|'; };
        while (!title.empty() && separator(title.front())) title.erase(title.begin());
        while (!title.empty() && separator(title.back())) title.pop_back();
        // An en dash ("1.0.11 – Mirror matches") leaves its UTF-8 bytes in front.
        if (title.rfind("\xE2\x80\x93", 0) == 0) title = ReleaseSubtitle(title.substr(3), version);
        return title;
    }

    // Escape, or B on a gamepad.
    static bool CancelPressed()
    {
        return ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    }

    void DrawUpdateDialogContents(const PublishedBuild& offer)
    {
        using State = UpdateService::State;
        const auto& fonts = CurrentFonts();
        const auto& status = update_;
        const BuildIdentity self = updates_->Build();
        const OfferKind kind = ClassifyOffer(self, offer);
        const ImVec4 tint = OfferTint(kind, offer);
        const PackageAsset* asset = offer.PackageFor(self.package);
        auto* draw = ImGui::GetWindowDrawList();
        DrawDialogCard(tint);
        const float right_edge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;

        // Header: the offer's icon in a soft halo, what kind of build it is, which one and its title.
        const char* overline = "";
        std::string headline;
        const std::string pull_request_line =
            texts::T("launcher.update.dialog.pull_request", {{"number", std::to_string(offer.pull_request)}});
        const std::string version_line =
            texts::T("launcher.update.dialog.version", {{"version", VersionNumber(offer.version)}});
        switch (kind)
        {
        case OfferKind::Update:
            overline = offer.test ? texts::T("launcher.update.dialog.new_test_build")
                                  : texts::T("launcher.update.dialog.update_available");
            headline = offer.test ? pull_request_line : version_line;
            break;
        case OfferKind::TestBuild:
            overline = texts::T("launcher.update.dialog.install_test_build");
            headline = pull_request_line;
            break;
        case OfferKind::BackToRelease:
            overline = texts::T("launcher.update.dialog.install_release");
            headline = version_line;
            break;
        }
        const std::string title = offer.test ? (status.pull && !status.pull->title.empty() ? status.pull->title
                                                                                           : offer.title)
                                             : ReleaseSubtitle(offer.title, offer.version);
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float disc = Dp(46);
        const ImVec2 center{top.x + disc * 0.5f, top.y + Dp(2) + disc * 0.5f};
        DialogBadge(draw, center, disc, OfferIcon(kind, offer), tint);
        const float column = top.x + disc + Dp(20);
        ImGui::SetCursorScreenPos({column, top.y});
        ImGui::BeginGroup();
        DrawTracked(draw, fonts.caption, ImGui::GetCursorScreenPos(), Col(tint, 0.95f), overline, Dp(1.4f));
        ImGui::Dummy({0, FontSize(fonts.caption) + Dp(5)});
        SectionTitle(headline.c_str());
        if (!title.empty())
        {
            ImGui::Dummy({0, Dp(3)});
            TextWrappedColored(fonts.body, Mix(color::muted, color::text, 0.45f), title.c_str());
        }
        ImGui::Dummy({0, Dp(10)});

        // From the running build to the offered one (equal numbers differ in
        // their commits), then the date and the download's size.
        const PortVersion mine = ParsePortVersion(self.version);
        const bool same_number = CompareVersions(mine, offer.version) == 0;
        auto describe = [same_number](const PortVersion& version, const std::string& what) {
            std::string text = VersionNumber(version);
            if (same_number && !version.commit.empty()) text += " (" + version.commit.substr(0, 8) + ")";
            return text + "  \xC2\xB7  " + what;
        };
        const auto test_build = [](int number) {
            return texts::T("launcher.update.test_build_number", {{"number", std::to_string(number)}});
        };
        const std::string mine_what = self.origin == BuildOrigin::Release ? texts::T("launcher.update.dialog.release")
            : self.origin == BuildOrigin::Test ? test_build(self.pull_request)
                                               : texts::T("launcher.update.dialog.local_build");
        const std::string from = describe(mine, mine_what);
        const std::string titled = offer.test ? TitleVersion(offer) : std::string();
        const std::string to = !titled.empty()
            ? titled + "  \xC2\xB7  " + test_build(offer.pull_request)
            : describe(offer.version,
                       offer.test ? test_build(offer.pull_request) : texts::T("launcher.update.dialog.release"));
        const float caption = FontSize(fonts.caption);
        TextColored(fonts.caption, color::muted, from.c_str());
        ImGui::SameLine(0, Dp(10));
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::Dummy({Dp(8), caption});
            DrawChevron(draw, {at.x + Dp(4), at.y + caption * 0.55f}, Dp(10), Col(color::dim));
        }
        ImGui::SameLine(0, Dp(10));
        TextColored(fonts.caption, Mix(color::text, tint, 0.3f), to.c_str());
        std::string meta;
        if (offer.published) meta = LocalTime(offer.published);
        if (asset && asset->size) meta += (meta.empty() ? "" : "  \xC2\xB7  ") + Megabytes(asset->size);
        if (!meta.empty())
        {
            const float meta_width = TextSize(fonts.caption, meta.c_str()).x;
            ImGui::SameLine(0, 0);
            if (ImGui::GetCursorScreenPos().x + Dp(20) + meta_width > right_edge)
            {
                ImGui::NewLine();
                ImGui::Dummy({0, Dp(3)});
            }
            else ImGui::SetCursorScreenPos({right_edge - meta_width, ImGui::GetCursorScreenPos().y});
            TextColored(fonts.caption, color::dim, meta.c_str());
        }
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos({top.x, std::max(top.y + disc + Dp(4), ImGui::GetItemRectMax().y)});
        ImGui::Dummy({0, Dp(20)});

        // A switch between test builds and releases says what it means.
        bool callout = false;
        if (kind != OfferKind::Update)
        {
            std::string meaning;
            if (kind == OfferKind::TestBuild && self.origin == BuildOrigin::Test)
                meaning = texts::T("launcher.update.dialog.replaces_test_build",
                                   {{"from", std::to_string(self.pull_request)},
                                    {"to", std::to_string(offer.pull_request)}});
            else if (kind == OfferKind::TestBuild)
                meaning = texts::T("launcher.update.dialog.about_test_builds");
            else
                meaning = texts::T("launcher.update.dialog.replaces_with_release");
            if (kind == OfferKind::BackToRelease && !UpdatesItself(offer.version))
                meaning += " "
                    + texts::T("launcher.update.dialog.cannot_update_itself",
                               {{"version", VersionNumber(offer.version)}});
            Callout(meaning, tint, kind == OfferKind::TestBuild ? Icon::Warning : Icon::Info);
            ImGui::Dummy({0, Dp(20)});
            callout = true;
        }

        // The release notes, or the test build's pull request description:
        // no frame, the text fades out where it scrolls.
        DrawTracked(draw, fonts.caption, ImGui::GetCursorScreenPos(), Col(color::dim),
                    offer.test ? texts::T("launcher.update.dialog.pull_request_notes")
                               : texts::T("launcher.update.dialog.release_notes"),
                    Dp(1.2f));
        ImGui::Dummy({0, caption + Dp(10)});
        const std::string& source = offer.test && status.pull ? status.pull->body : offer.notes;
        if (source != notes_source_)
        {
            notes_source_ = source;
            notes_ = WithoutNotesFooter(ParseReleaseNotes(source));
        }
        float notes_height = ImGui::GetMainViewport()->Size.y * 0.36f;
        if (callout) notes_height -= Dp(64);
        if (status.state == State::InstallFailed || !status.install_blocker.empty()) notes_height -= Dp(56);
        DrawNotesPane(notes_, std::clamp(notes_height, Dp(90), Dp(340)), texts::T("launcher.update.dialog.no_notes"));
        ImGui::Dummy({0, Dp(18)});

        // Progress or problems, above the footer.
        const bool busy = status.state == State::Downloading || status.state == State::Installing
            || status.state == State::Installed;
        if (status.state == State::Downloading)
        {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const float bar = ImGui::GetContentRegionAvail().x;
            const float fraction = status.total ? std::min(1.0f, float(double(status.received) / double(status.total)))
                                                : 0.0f;
            const float thickness = Dp(10);
            FillLeaning(draw, pos, {pos.x + bar, pos.y + thickness}, Col(color::raised));
            if (fraction > 0.0f)
                FillLeaning(draw, pos, {pos.x + std::max(thickness, bar * fraction), pos.y + thickness},
                            Col(color::accent));
            ImGui::Dummy({bar, thickness});
            ImGui::Dummy({0, Dp(8)});
            const std::string progress = status.total
                ? texts::T("launcher.update.dialog.downloading_of",
                           {{"received", Megabytes(status.received)}, {"total", Megabytes(status.total)}})
                : texts::T("launcher.update.dialog.downloading", {{"received", Megabytes(status.received)}});
            const float line = ImGui::GetCursorScreenPos().y;
            TextColored(fonts.caption, color::muted, progress.c_str());
            if (status.total)
            {
                const std::string done = std::to_string(status.received * 100 / status.total);
                const std::string percent = texts::T("launcher.update.dialog.percent", {{"percent", done}});
                DrawLabel(draw, fonts.caption, {pos.x + bar - TextSize(fonts.caption, percent.c_str()).x, line},
                          Col(color::text), percent.c_str());
            }
            ImGui::Dummy({0, Dp(18)});
        }
        else if (status.state == State::InstallFailed)
        {
            Callout(status.error, color::danger, Icon::Error);
            ImGui::Dummy({0, Dp(18)});
        }
        else if (!status.install_blocker.empty() && !busy)
        {
            Callout(texts::T("launcher.update.dialog.download_instead", {{"reason", status.install_blocker}}),
                    color::muted, Icon::Info);
            ImGui::Dummy({0, Dp(18)});
        }
        const bool ask_to_save = status.state == State::Installed && dirty_;
        if (ask_to_save)
        {
            // The launcher restarts into the new version; settings first.
            TextWrappedColored(fonts.body, color::text, texts::T("launcher.update.dialog.save_before_restart"));
            ImGui::Dummy({0, Dp(18)});
        }

        // Footer: the build's page on GitHub on the left, the actions on the right.
        DialogDivider();
        ImGui::Dummy({0, Dp(18)});
        const float row = ImGui::GetCursorScreenPos().y, height = Dp(40);
        auto align_right = [&](float width) { ImGui::SetCursorScreenPos({right_edge - width, row}); };
        if (ask_to_save)
        {
            const char *discard = texts::T("launcher.update.dialog.discard_restart"),
                       *save = texts::T("launcher.update.dialog.save_restart");
            align_right(ButtonWidth(discard, Icon::None, height) + Dp(10) + ButtonWidth(save, Icon::None, height));
            if (GhostButton("update_discard_restart", discard, MinSize{{0.0f, height}})) Reload();
            ImGui::SameLine(0, Dp(10));
            if (PrimaryButton("update_save_restart", save, MinSize{{0.0f, height}}, true)) Save();
            ImGui::SetItemDefaultFocus();
        }
        else if (status.state == State::Downloading)
        {
            const char* cancel = texts::T("launcher.update.dialog.cancel_download");
            align_right(ButtonWidth(cancel, Icon::None, height));
            if (GhostButton("update_cancel", cancel, MinSize{{0.0f, height}})) updates_->Cancel();
        }
        else if (busy)
        {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            Spinner({pos.x + Dp(8), pos.y + height * 0.5f}, Dp(7), Col(tint));
            DrawLabel(draw, fonts.body, {pos.x + Dp(26), pos.y + (height - FontSize(fonts.body)) * 0.5f},
                      Col(color::text),
                      status.state == State::Installing ? texts::T("launcher.update.installing")
                                                        : texts::T("launcher.update.restarting"));
            ImGui::Dummy({1.0f, height});
        }
        else
        {
            const std::string page = offer.test && status.pull && !status.pull->page.empty() ? status.pull->page
                                                                                             : offer.page;
            const char* github = texts::T("launcher.update.dialog.view_on_github");
            if (!page.empty())
            {
                if (GhostButton("update_github", github, MinSize{{0.0f, height}}, true,
                                Icon::GitHub))
                    SDL_OpenURL(page.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", page.c_str());
            }
            const char* action = nullptr;
            if (status.install_blocker.empty())
                action = status.state == State::InstallFailed ? texts::T("launcher.update.dialog.try_again")
                    : kind == OfferKind::Update               ? texts::T("launcher.update.dialog.update_now")
                                                              : texts::T("launcher.update.dialog.switch_now");
            else if (asset) action = texts::T("launcher.update.dialog.download");
            const char* later = texts::T("launcher.update.dialog.later");
            const float later_width = ButtonWidth(later, Icon::None, height);
            const float action_width = action ? ButtonWidth(action, Icon::Download, height) : 0.0f;
            align_right(later_width + (action ? Dp(10) + action_width : 0.0f));
            if (GhostButton("update_later", later, {later_width, height}) || CancelPressed())
                DismissUpdateDialog();
            if (action)
            {
                ImGui::SameLine(0, Dp(10));
                if (PrimaryButton("update_now", action, {action_width, height}, true, Icon::Download))
                {
                    if (status.install_blocker.empty())
                    {
                        // Its pull request is followed from now on, also after it is released.
                        if (offer.test && draft_.test_build != offer.pull_request)
                            SaveUpdateChoice(draft_.update_channel, offer.pull_request);
                        updates_->Install();
                    }
                    else SDL_OpenURL(asset->url.c_str());
                }
                if (ImGui::IsItemHovered() && status.install_blocker.empty())
                {
                    const std::string package = asset ? asset->name : texts::T("launcher.update.dialog.the_package");
                    const std::string tip = texts::T("launcher.update.dialog.update_now_about", {{"package", package}});
                    ImGui::SetTooltip("%s", tip.c_str());
                }
                ImGui::SetItemDefaultFocus();
            }
        }
    }

    // ------------------------------------------------------------- welcome
    // The welcome guide, assets/launcher/welcome.md: its first "#" heading is
    // the dialog's title, the rest its text. Without the file there is no guide.
    void LoadWelcome(const fs::path& path)
    {
        std::size_t size = 0;
        void* data = SDL_LoadFile(PathUtf8(path).c_str(), &size);
        if (!data) return;
        welcome_ = ParseReleaseNotes({static_cast<const char*>(data), size});
        SDL_free(data);
        if (!welcome_.empty() && welcome_.front().kind == NoteBlock::Kind::Heading && welcome_.front().level == 1)
        {
            for (const auto& span : welcome_.front().spans) welcome_title_ += span.text;
            welcome_.erase(welcome_.begin());
        }
    }

    // The guide as a card over the dimmed launcher, like the update dialog. It
    // opens when no other dialog or menu is open (an update found at the start
    // waits for it), and opens again after one that took its place.
    void DrawWelcome()
    {
        if (welcome_pending_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            ImGui::OpenPopup("Welcome");
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float width = std::min(Dp(640), viewport->Size.x - Dp(48));
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({width, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(30, 26));
        if (BeginDialog("Welcome", false))
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {Dp(10), 0.0f});
            DrawWelcomeContents();
            ImGui::PopStyleVar();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    void DrawWelcomeContents()
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec4 tint = color::accent;
        DrawDialogCard(tint);
        const float right_edge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;

        // Header: the badge, then the guide's title.
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float disc = Dp(46);
        DialogBadge(draw, {top.x + disc * 0.5f, top.y + Dp(2) + disc * 0.5f}, disc, Icon::Bulb, tint);
        ImGui::SetCursorScreenPos({top.x + disc + Dp(20), top.y});
        ImGui::BeginGroup();
        DrawTracked(draw, fonts.caption, ImGui::GetCursorScreenPos(), Col(tint, 0.95f),
                    texts::T("launcher.welcome.overline"), Dp(1.4f));
        ImGui::Dummy({0, FontSize(fonts.caption) + Dp(5)});
        // Without a heading in the guide: the launcher's own title.
        SectionTitle(welcome_title_.empty() ? texts::T("launcher.welcome.title") : welcome_title_.c_str());
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos({top.x, std::max(top.y + disc + Dp(4), ImGui::GetItemRectMax().y)});
        ImGui::Dummy({0, Dp(20)});

        DrawNotesPane(welcome_, std::clamp(ImGui::GetMainViewport()->Size.y * 0.5f, Dp(120), Dp(440)), "");
        ImGui::Dummy({0, Dp(18)});

        DialogDivider();
        ImGui::Dummy({0, Dp(18)});
        const char* start = texts::T("launcher.welcome.get_started");
        const float start_width = ButtonWidth(start, Icon::Check, Dp(40));
        ImGui::SetCursorScreenPos({right_edge - start_width, ImGui::GetCursorScreenPos().y});
        if (PrimaryButton("welcome_start", start, {start_width, Dp(40)}, true, Icon::Check) || CancelPressed())
            CloseWelcome();
        ImGui::SetItemDefaultFocus();
    }

    // Closed, the guide no longer opens by itself: saved at once, without the
    // other changes not saved yet (as the update choice is).
    void CloseWelcome()
    {
        ImGui::CloseCurrentPopup();
        welcome_pending_ = false;
        if (file_.settings.show_welcome) SaveNow([](Settings& settings) { settings.show_welcome = false; });
        else draft_.show_welcome = false;
    }

    // A path as the settings keep it: relative inside the settings folder (it
    // moves along with it), absolute elsewhere; links stay as they are.
    std::string SettingsPath(const fs::path& path) const
    {
        std::error_code error;
        const auto absolute = fs::absolute(path, error).lexically_normal();
        const auto folder = fs::absolute(file_.path, error).parent_path().lexically_normal();
        const auto relative = absolute.lexically_relative(folder);
        const bool inside = !error && !relative.empty() && *relative.begin() != "..";
        return PathUtf8(inside ? relative : absolute);
    }

    // A file chosen with Choose file or Locate, or dropped onto the window: an
    // image is checked and chosen only when this build plays it; a dropped
    // folder becomes the game folder.
    void SelectDisc(const std::string& path)
    {
        std::error_code error;
        if (fs::is_directory(PathFromUtf8(path), error))
        {
            SelectGameFolder(PathFromUtf8(path));
            return;
        }
        if (options_.launch.disc)
        {
            Notice(texts::T("launcher.image.command_line"), NoticeKind::Info);
            return;
        }
        candidate_.Start([path, known = KnownBanners()] { return RunDiscCheck(PathFromUtf8(path), path, known); });
    }

    void CandidateChecked(DiscCheck result)
    {
        const auto path = PathFromUtf8(result.selection);
        const std::string name = PathUtf8(path.filename());
        KeepCheck(path, result);
        if (result.info && SupportedRelease(*result.info)) UseImage(path, *result.info, result.size);
        else if (result.info)
        {
            // Recognised, but this build cannot run it: the chosen image stays.
            region_prompt_info_ = *result.info;
            region_prompt_ = true;
            Notice(texts::T("launcher.image.unplayable", {{"name", name}, {"reason", UnplayableReason(*result.info)}}),
                   NoticeKind::Warning);
        }
        else Notice(texts::T("launcher.image.unusable", {{"name", name}, {"error", result.error}}), NoticeKind::Error);
    }

    // Makes this playable image the one Play starts. Only an explicit choice
    // pins an image: scans, sorting and searches never do.
    void Pin(const fs::path& path, const DiscInfo& info, std::uintmax_t size = 0)
    {
        if (options_.launch.disc)
        {
            Notice(texts::T("launcher.image.command_line"), NoticeKind::Info);
            return;
        }
        draft_.disc = SettingsPath(path);
        dirty_ = true;
        check_ = {};
        check_.info = info;
        check_.size = size;
        check_.selection = DiscSelection();
    }

    // Remembers what a check found (the cache keeps a pinned image's release
    // for when it goes missing) and the banner it read.
    void KeepCheck(const fs::path& path, DiscCheck& result)
    {
        if (result.info)
        {
            DiscProbe probe;
            probe.kind = DiscProbe::Kind::Charged;
            probe.info = *result.info;
            image_cache_.Put(path, result.size, result.modified, probe);
            SaveImageCache(image_cache_, library_data_ / "library.json");
            if (!result.banner.empty()) StoreBanner(result.info->game_id, result.banner);
            else if (result.banner_read) banner_failures_.insert(result.info->game_id);
        }
    }

    void CheckDisc()
    {
        try
        {
            const auto launch = EffectiveLaunch();
            const auto path = launch.disc_path;
            if (path.empty())
            {
                // Nothing chosen yet is not a read error; the card asks for a disc.
                disc_check_.Drop();
                check_ = {};
                return;
            }
            const auto selection = PathUtf8(path);
            check_ = {};
            disc_check_.Start([path, selection, known = KnownBanners()] { return RunDiscCheck(path, selection, known); });
        }
        catch (const std::exception& e)
        {
            disc_check_.Drop();
            check_.error = e.what();
        }
    }

    // Nothing chosen yet (a first start): the game folder's scan chooses its
    // first playable image (AutoChoose); without one, the usual places are
    // searched. A chosen image that has gone is never replaced without asking.
    void StartDiscSearch()
    {
        if (!config_ok_ || options_.launch.disc || options_.smoke_test || !draft_.disc.empty()) return;
        autochoose_ = AutoChoice::FirstStart;
    }

    // Looks for the game in the settings folder, Games, Emulation/roms/wii,
    // Downloads and removable drives, in the background (each image is opened
    // to check it).
    void SearchUsualPlaces()
    {
        if (search_.Busy()) return;
        std::error_code error;
        const auto user_folder = [](SDL_Folder which) {
            const char* path = SDL_GetUserFolder(which);
            return path ? PathFromUtf8(path) : fs::path();
        };
        const auto settings = fs::absolute(file_.path, error).parent_path();
        const auto home = user_folder(SDL_FOLDER_HOME), downloads = user_folder(SDL_FOLDER_DOWNLOADS);
        search_from_ = draft_.disc;
        search_folder_from_ = draft_.folder;
        search_.Start([settings, home, downloads] {
            try
            {
                std::vector<fs::path> drives;
#if defined(__linux__)
                const char* user = std::getenv("USER");
                drives = launcher::RemovableDrives("/run/media", user ? user : "");
#endif
                const auto folders = launcher::DiscSearchFolders(settings, home, downloads, drives);
                return launcher::PickDisc(launcher::FindDiscImages(folders),
                                          [](const fs::path& path) { return InspectDisc(path); });
            }
            catch (const std::exception&) { return launcher::DiscSearchResult{}; }
        });
    }

    void DiscSearchDone(const launcher::DiscSearchResult& result)
    {
        // A disc the player chose meanwhile stays.
        if (draft_.disc != search_from_ || options_.launch.disc) return;
        const bool clean = !dirty_;
        // A game folder without the game takes the folder it was found in.
        std::string moved;
        const bool folder_has_game = std::any_of(library_.begin(), library_.end(), [](const LibraryImage& image) {
            return image.probe.kind == DiscProbe::Kind::Charged;
        });
        const fs::path found = !result.disc.empty() ? result.disc : result.charged.empty() ? fs::path()
                                                                                           : result.charged.front();
        // (Not when the player chose a game folder meanwhile: its scan decides.)
        if (!found.empty() && !folder_has_game && draft_.folder == search_folder_from_ && !library_scan_.Busy())
        {
            draft_.folder = SettingsPath(found.parent_path());
            dirty_ = true;
            moved = std::string(" ") + texts::T("launcher.image.folder_moved");
        }
        if (result.disc.empty())
        {
            if (!result.other.empty())
            {
                const DiscInfo other{"", result.other_id, "", result.other_revision, 0};
                Notice(texts::T("launcher.image.found_other", {{"path", PathUtf8(result.other)},
                                                               {"reason", UnplayableReason(other)},
                                                               {"releases", PlayableReleasesText()}})
                           + moved,
                       NoticeKind::Warning);
            }
            if (clean && !moved.empty()) Save();
            return;
        }
        draft_.disc = SettingsPath(result.disc);
        dirty_ = true;
        check_ = {};
        if (!disc_check_.Busy()) CheckDisc();
        std::string text = texts::T("launcher.image.found", {{"name", PathUtf8(result.disc.filename())}}) + moved;
        if (result.supported > 1) text += std::string(" ") + texts::T("launcher.image.found_more");
        // Nothing else changed yet: keep it, so Play starts without asking first.
        if (clean) Save();
        Notice(text, NoticeKind::Success);
    }

    // ------------------------------------------------------- image library
    LibraryFolder GameFolder() const
    {
        auto path = ResolveGameFolder(draft_, file_.path).lexically_normal();
        if (path.filename().empty() && path.has_parent_path()) path = path.parent_path(); // "folder/" or "folder/."
        return {path, draft_.folder_subfolders};
    }

    void SelectGameFolder(const fs::path& folder)
    {
        const auto before = GameFolder();
        draft_.folder = SettingsPath(folder);
        Notice(texts::T("launcher.image.game_folder", {{"path", PathUtf8(folder)}}), NoticeKind::Info);
        GameFolderChanged(before);
    }

    // The player selected a game folder (the same one too) or switched
    // Subfolders: the folder is read again from scratch. An image chosen in
    // the old folder that the new rules leave out gives way to the new
    // folder's first playable image, or to none; a file added with Choose file
    // (outside the old folder) stays chosen.
    void GameFolderChanged(const LibraryFolder& before)
    {
        dirty_ = true;
        const auto chosen = PathFromUtf8(DiscSelection());
        if (!options_.launch.disc && !chosen.empty() && InFolder(chosen, before) && !InFolder(chosen, GameFolder()))
        {
            draft_.disc.clear();
            check_ = {};
        }
        if (!options_.launch.disc && draft_.disc.empty()) autochoose_ = AutoChoice::NewFolder;
        StartLibraryScan();
    }

    // Reads the game folder again from scratch: the list is empty until the
    // scan has opened every image. A scan already running is told to stop,
    // and the new one follows it.
    void StartLibraryScan()
    {
        scanned_folder_ = draft_.folder;
        scanned_subfolders_ = draft_.folder_subfolders;
        library_ = {};
        library_available_ = {};
        library_other_games_ = 0;
        library_limited_ = false;
        library_strikers_ = {};
        if (library_scan_.Busy())
        {
            library_rescan_ = true;
            library_progress_->cancel = true;
            return;
        }
        library_rescan_ = false;
        const std::vector<LibraryFolder> folders{GameFolder()};
        std::vector<fs::path> keep;
        if (!DiscSelection().empty()) keep.push_back(PathFromUtf8(DiscSelection()));
        library_progress_ = std::make_shared<ScanProgress>();
        library_scan_folders_ = folders;
        library_scan_.Start([folders, cache = image_cache_, known = KnownBanners(), keep, progress = library_progress_] {
            try
            {
                return ScanLibrary(folders, cache, known, keep, *progress, ProbeDisc, ReadReleaseBanner);
            }
            catch (const std::exception&)
            {
                LibraryScan failed;
                failed.cancelled = true;
                return failed;
            }
        });
    }

    void LibraryScanDone(LibraryScan scan)
    {
        if (!scan.cancelled)
        {
            // Keep what the pinned image's own check found meanwhile.
            const auto pinned_path = PathFromUtf8(DiscSelection());
            std::optional<ImageCache::Entry> pinned;
            if (!pinned_path.empty())
                if (const auto* entry = image_cache_.Last(pinned_path)) pinned = *entry;
            image_cache_ = std::move(scan.cache);
            if (pinned && !image_cache_.Last(pinned_path))
                image_cache_.Put(pinned_path, pinned->size, pinned->modified, pinned->probe);
            SaveImageCache(image_cache_, library_data_ / "library.json");
            library_ = std::move(scan.images);
            library_available_ = std::move(scan.available);
            library_folders_ = library_scan_folders_;
            library_other_games_ = scan.other_games;
            library_strikers_ = std::move(scan.strikers);
            PrefillGameCubeDisc();
            library_limited_ = scan.limited;
            for (auto& [id, rgba] : scan.banners) StoreBanner(id, rgba);
            banner_failures_.insert(scan.banner_failures.begin(), scan.banner_failures.end());
            if (autochoose_ != AutoChoice::None && !library_rescan_) AutoChoose();
        }
        if (library_rescan_) StartLibraryScan();
    }

    // Nothing chosen (a first start, or a new folder): the first playable
    // image of the game folder, in release order. Without one, a first start
    // searches the usual places; a new folder leaves nothing chosen.
    void AutoChoose()
    {
        const auto reason = autochoose_;
        autochoose_ = AutoChoice::None;
        if (!draft_.disc.empty() || options_.launch.disc) return;
        for (const auto* image : ArrangeImages(library_, LibrarySort::Release, false))
            if (StateOf(*image) == ImageState::Playable)
            {
                const bool clean = !dirty_;
                Pin(image->path, image->probe.info, image->size);
                if (clean) Save();
                Notice(texts::T("launcher.image.chosen_from_folder", {{"name", PathUtf8(image->path.filename())},
                                                                      {"release", RegionRevision(image->probe.info)}}),
                       NoticeKind::Success);
                return;
            }
        if (reason == AutoChoice::FirstStart) SearchUsualPlaces();
        else
            Notice(texts::T("launcher.image.none_in_folder"), NoticeKind::Warning);
    }

    // Once a frame: scan when the game folder changes or when it was
    // not available comes back, and notice when a missing pinned image comes
    // back (a drive plugged in again).
    void SyncLibrary()
    {
        if (!config_ok_) return;
        if (draft_.folder != scanned_folder_ || draft_.folder_subfolders != scanned_subfolders_) StartLibraryScan();
        if (!library_scan_.Busy() && SDL_GetTicks() - folders_probe_ > 3000)
        {
            folders_probe_ = SDL_GetTicks();
            for (std::size_t n = 0; n < library_available_.size() && n < library_folders_.size(); ++n)
            {
                std::error_code error;
                if (!library_available_[n] && fs::is_directory(library_folders_[n].path, error))
                {
                    StartLibraryScan();
                    break;
                }
            }
        }
        if (!disc_check_.Busy() && !check_.missing.empty() && check_.selection == DiscSelection()
            && SDL_GetTicks() - missing_probe_ > 2000)
        {
            missing_probe_ = SDL_GetTicks();
            std::error_code error;
            if (fs::exists(PathFromUtf8(check_.selection), error)) CheckDisc();
        }
    }

    // ------------------------------------------------------------ banners
    fs::path BannerFile(const std::string& id) const { return library_data_ / "banners" / (id + ".png"); }

    // Disc IDs whose banner is cached, or could not be read in this session.
    std::set<std::string> KnownBanners() const
    {
        std::set<std::string> ids = banner_failures_;
        for (const auto& [id, texture] : banners_)
            if (texture) ids.insert(id);
        std::error_code error;
        for (fs::directory_iterator it(library_data_ / "banners", error), end; !error && it != end; it.increment(error))
            if (it->path().extension() == ".png") ids.insert(PathUtf8(it->path().stem()));
        return ids;
    }

    void SetBannerTexture(const std::string& id, SDL_Surface* surface)
    {
        auto& slot = banners_[id];
        if (slot) SDL_DestroyTexture(slot);
        slot = SDL_CreateTextureFromSurface(renderer_, surface);
        if (slot) SDL_SetTextureScaleMode(slot, SDL_SCALEMODE_LINEAR);
    }

    // Caches a banner read from a player's image (data/launcher/banners).
    void StoreBanner(const std::string& id, std::vector<std::uint8_t>& rgba)
    {
        if (!SafeGameId(id) || rgba.size() != std::size_t(kBannerWidth) * kBannerHeight * 4) return;
        banner_missing_.erase(id);
        auto* surface = SDL_CreateSurfaceFrom(kBannerWidth, kBannerHeight, SDL_PIXELFORMAT_RGBA32, rgba.data(),
                                              kBannerWidth * 4);
        if (!surface) return;
        std::error_code error;
        fs::create_directories(BannerFile(id).parent_path(), error);
        SDL_SavePNG(surface, PathUtf8(BannerFile(id)).c_str());
        if (renderer_) SetBannerTexture(id, surface);
        SDL_DestroySurface(surface);
    }

    // A release's banner: from the cache folder the first time it is drawn;
    // null while there is none.
    SDL_Texture* Banner(const std::string& id)
    {
        if (!SafeGameId(id)) return nullptr;
        if (const auto it = banners_.find(id); it != banners_.end() && it->second) return it->second;
        if (banner_missing_.count(id)) return nullptr;
        if (auto* surface = SDL_LoadPNG(PathUtf8(BannerFile(id)).c_str()))
        {
            if (surface->w == kBannerWidth && surface->h == kBannerHeight) SetBannerTexture(id, surface);
            SDL_DestroySurface(surface);
        }
        const auto it = banners_.find(id);
        if (it == banners_.end() || !it->second)
        {
            banner_missing_.insert(id); // until a scan or check reads it
            return nullptr;
        }
        return it->second;
    }

    // The banner of a release in [min, max] (3:1), or a placeholder with a disc.
    void DrawBanner(ImDrawList* draw, ImVec2 min, ImVec2 max, const std::string& id, float alpha = 1.0f)
    {
        if (auto* texture = Banner(id))
        {
            draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture)), min, max, {0, 0},
                           {1, 1},
                           Col({1, 1, 1, 1}, alpha));
            return;
        }
        draw->AddRectFilled(min, max, Col(color::raised, alpha));
        DrawIcon(draw, Icon::Disc, {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f}, (max.y - min.y) * 0.46f,
                 Col(color::dim, alpha));
    }

    void Browse(const fs::path& start = {})
    {
        // "All files" too: a system that does not know the .rvz type (macOS) may
        // grey such files out under the first filter. The check reads the content.
        // The dialog may read them until it closes, so they stay.
        static SDL_DialogFileFilter filters[] = {{"", "iso;rvz;wbfs;ISO;RVZ;WBFS"}, {"", "*"}};
        filters[0].name = texts::T("launcher.image.filter_disc_images");
        filters[1].name = texts::T("launcher.image.filter_all_files");
        {
            std::lock_guard<std::mutex> lock(dialog_->mutex);
            dialog_->active = true;
        }
        const std::string location = start.empty() ? std::string() : PathUtf8(start);
        SDL_ShowOpenFileDialog(DiscChosen, new std::shared_ptr<DialogResult>(dialog_), window_, filters,
                               int(std::size(filters)), location.empty() ? nullptr : location.c_str(), false);
    }

    void PollResults()
    {
        if (auto cards = graphics_cards_scan_.Take())
        {
            graphics_cards_ = std::move(*cards);
            platform::SessionLogLine(platform::DescribeGraphicsCards(graphics_cards_));
        }
        UpdateCompetitive();
        if (players_online_) online_count_ = players_online_->Snapshot();
        UpdateLiveGames();
        PollServerMessage();
        if (updates_)
        {
            update_ = updates_->Snapshot();
            FollowEnforcedInstall();
            if (update_prompt_ != UpdatePrompt::None && update_.state != UpdateService::State::Checking)
            {
                // After the hidden switch: the menu, with whatever test builds there are.
                if (update_prompt_ == UpdatePrompt::Reveal)
                {
                    if (!update_.test_builds.empty()) test_menu_ = true;
                }
                else if (update_.state == UpdateService::State::Available && update_.offer)
                {
                    // An update of the own line installs by itself (enforced
                    // updates); after the start the dialog offers only newer
                    // builds: an update or a newer test build.
                    const OfferKind kind = ClassifyOffer(updates_->Build(), *update_.offer);
                    if (kind == OfferKind::Update && EnforcedUpdates()) StartEnforcedUpdate();
                    else if (update_prompt_ != UpdatePrompt::Newer || kind == OfferKind::Update
                        || (kind == OfferKind::TestBuild && IsNewer(updates_->Build(), *update_.offer)))
                        update_dialog_ = true;
                }
                // A release that cannot check plays offline: say so.
                else if (update_.state == UpdateService::State::CheckFailed && EnforcedUpdates()
                         && GatesOnline(updates_->Build()))
                    ShowUpdateProblem(UpdateProblem::CheckFailed, update_.error);
                else if (update_prompt_ == UpdatePrompt::Switch && ChooseTestBuild())
                    test_menu_ = true;
                // A failed check says nothing about the test builds: the switch
                // stays on Test, and the status tries again.
                else if (update_prompt_ == UpdatePrompt::Switch && update_.state == UpdateService::State::CheckFailed)
                    Notice(texts::T("launcher.update.channel.check_failed", {{"error", update_.error}}),
                           NoticeKind::Warning);
                // Test without a test build to go to (none for this system): the
                // switch goes back to what it was. A warning, as the Play page
                // does not show plain information.
                else if (update_prompt_ == UpdatePrompt::Switch && update_.test_builds.empty())
                {
                    Notice(texts::T("launcher.update.channel.no_test_build"), NoticeKind::Warning);
                    CancelSwitch();
                }
                // Nothing to install or choose: the switch stands.
                if (!update_dialog_ && !test_menu_) switch_from_.reset();
                update_prompt_ = UpdatePrompt::None;
            }
            if (update_.state == UpdateService::State::Available && update_capture_dialog_)
            {
                update_capture_dialog_ = false;
                update_dialog_ = true;
            }
            if (update_.state == UpdateService::State::Available && update_capture_install_)
            {
                if (update_.install_blocker.empty()) updates_->Install();
                else update_capture_install_ = false;
            }
            if (update_.state == UpdateService::State::InstallFailed) update_capture_install_ = false;
        }
        {
            std::lock_guard<std::mutex> lock(dialog_->mutex);
            if (dialog_->ready)
            {
                dialog_->ready = false;
                if (!dialog_->error.empty()) Notice(dialog_->error, NoticeKind::Error);
                else if (!dialog_->path.empty()) SelectDisc(dialog_->path);
            }
        }
        {
            std::lock_guard<std::mutex> lock(folder_dialog_->mutex);
            if (folder_dialog_->ready)
            {
                folder_dialog_->ready = false;
                if (!folder_dialog_->error.empty()) Notice(folder_dialog_->error, NoticeKind::Error);
                else if (!folder_dialog_->path.empty()) FolderChosen(folder_dialog_->path);
            }
        }
        if (auto taken = disc_check_.Take())
        {
            DiscCheck result = std::move(*taken);
            if (result.selection == DiscSelection())
            {
                KeepCheck(PathFromUtf8(result.selection), result);
                check_ = std::move(result);
                if (check_.info && !SupportedRelease(*check_.info))
                {
                    region_prompt_info_ = *check_.info;
                    region_prompt_ = true;
                }
            }
            // The disc changed during the check: check the new one.
            else CheckDisc();
        }
        if (auto result = candidate_.Take()) CandidateChecked(std::move(*result));
        // Texture packs: read while the Extras page is open; a dropped pack's
        // result also arrives on another page.
        for (const auto& event : pack_library_.Poll(TextureFolder(), page_ == PageExtras && config_ok_))
            TexturePackEvent(event);
        PollPackDownload();
        if (auto scan = library_scan_.Take()) LibraryScanDone(std::move(*scan));
        if (auto found = search_.Take()) DiscSearchDone(std::move(*found));
    }

    // Graphics -> Graphics card (display.gpu): Automatic or one of the PC's cards.
    void GraphicsCardRow()
    {
#if defined(_WIN32)
        Row(texts::T("launcher.graphics_card.label"), texts::T("launcher.graphics_card.about_windows"));
#else
        Row(texts::T("launcher.graphics_card.label"), texts::T("launcher.graphics_card.about"));
#endif
        std::optional<GraphicsCardId> chosen;
        try { chosen = ParseGraphicsCard(draft_.gpu); }
        catch (const std::invalid_argument&) {}
        const char* automatic = texts::T("launcher.graphics_card.automatic");
        std::string preview = automatic;
        if (chosen)
        {
            preview = graphics_cards_scan_.Busy() ? draft_.gpu
                                              : texts::T("launcher.graphics_card.not_found", {{"card", draft_.gpu}});
            for (const auto& card : graphics_cards_)
                if (card.id == *chosen) preview = card.name;
        }
        ImGui::SetNextItemWidth(-1);
        if (BeginCombo("##graphics_card", preview.c_str()))
        {
            if (ImGui::Selectable((std::string(automatic) + "###auto").c_str(), !chosen))
            { draft_.gpu = "auto"; dirty_ = true; }
            for (const auto& card : graphics_cards_)
            {
                // Two cards of one name (some laptops list the same model twice) show their IDs.
                bool twin = false;
                for (const auto& other : graphics_cards_) twin = twin || (other.id != card.id && other.name == card.name);
                const std::string label = card.name + (twin ? " (" + GraphicsCardSetting(card.id) + ")" : "")
                    + "##" + GraphicsCardSetting(card.id);
                if (ImGui::Selectable(label.c_str(), chosen && *chosen == card.id))
                { draft_.gpu = GraphicsCardSetting(card.id); dirty_ = true; }
            }
            if (graphics_cards_scan_.Busy()) ImGui::TextDisabled("%s", texts::T("launcher.graphics_card.looking"));
            ImGui::EndCombo();
        }
    }

    // How many gamepads the game numbers (gamepad1-4), and the ones in a
    // GameCube adapter by port (gamecube1-4). Wii Remotes have their own
    // driver and are left out.
    void RefreshGamepad()
    {
        // Every pad stays open: any of them drives the launcher.
        for (auto* pad : pads_) SDL_CloseGamepad(pad);
        pads_.clear();
        numbered_gamepads_ = 0;
        int count = 0;
        auto* ids = SDL_GetGamepads(&count);
        platform::UpdateGameCubePorts(gamecube_ports_, ids, ids ? count : 0);
        for (int n = 0; ids && n < count; ++n)
        {
            const auto vendor = SDL_GetGamepadVendorForID(ids[n]), product = SDL_GetGamepadProductForID(ids[n]);
            if (vendor == 0x057e && (product == 0x0306 || product == 0x0330)) continue;
            if (!platform::IsGameCubeAdapterPad(vendor, product)) ++numbered_gamepads_;
            pads_.push_back(SDL_OpenGamepad(ids[n]));
        }
        SDL_free(ids);
    }

    // The gamepads drive the launcher as they drive the game's own menus
    // (#147): every one of them (ImGui's SDL backend takes the first only),
    // the left stick as the D-pad, the right stick scrolling (KeepNavFocus).
    void FeedGamepads()
    {
        auto& io = ImGui::GetIO();
        const bool on = (io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) != 0;
        const float sticks = on ? 1.0f : 0.0f;
        if (on && std::any_of(pads_.begin(), pads_.end(), [](SDL_Gamepad* pad) { return pad != nullptr; }))
            io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        const auto held = [&](SDL_GamepadButton button) {
            return on && std::any_of(pads_.begin(), pads_.end(),
                                     [&](SDL_Gamepad* pad) { return pad && SDL_GetGamepadButton(pad, button); });
        };
        // How far an axis is pushed one way past `dead` (of 32767), 0 to 1.
        const auto push = [&](SDL_GamepadAxis axis, float sign, float dead) {
            float most = 0.0f;
            for (auto* pad : pads_)
                if (on && pad)
                    most = std::max(most, std::clamp((float(SDL_GetGamepadAxis(pad, axis)) * sign - dead)
                                                         / (32767.0f - dead), 0.0f, 1.0f));
            return most;
        };
        // The left stick presses one D-pad direction at a time: pushed past
        // half way, until it comes back under a third (no flicker between
        // two directions on a diagonal).
        constexpr float dead = 8000.0f; // as SDL_gamepad.h suggests
        const float x = sticks * (push(SDL_GAMEPAD_AXIS_LEFTX, 1.0f, dead) - push(SDL_GAMEPAD_AXIS_LEFTX, -1.0f, dead));
        const float y = sticks * (push(SDL_GAMEPAD_AXIS_LEFTY, 1.0f, dead) - push(SDL_GAMEPAD_AXIS_LEFTY, -1.0f, dead));
        const float along[4] = {-x, x, -y, y}; // left, right, up, down
        if (stick_direction_ >= 0 && along[stick_direction_] < 0.33f) stick_direction_ = -1;
        for (int d = 0; d < 4 && stick_direction_ < 0; ++d)
            if (along[d] > 0.5f && along[d] >= std::fabs(along[(d + 2) % 4])) // the other axis's push
                stick_direction_ = d;
        io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, held(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || stick_direction_ == 0);
        io.AddKeyEvent(ImGuiKey_GamepadDpadRight, held(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || stick_direction_ == 1);
        io.AddKeyEvent(ImGuiKey_GamepadDpadUp, held(SDL_GAMEPAD_BUTTON_DPAD_UP) || stick_direction_ == 2);
        io.AddKeyEvent(ImGuiKey_GamepadDpadDown, held(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || stick_direction_ == 3);
        constexpr std::pair<ImGuiKey, SDL_GamepadButton> buttons[] = {
            {ImGuiKey_GamepadStart, SDL_GAMEPAD_BUTTON_START},
            {ImGuiKey_GamepadBack, SDL_GAMEPAD_BUTTON_BACK},
            {ImGuiKey_GamepadFaceLeft, SDL_GAMEPAD_BUTTON_WEST},
            {ImGuiKey_GamepadFaceRight, SDL_GAMEPAD_BUTTON_EAST},
            {ImGuiKey_GamepadFaceUp, SDL_GAMEPAD_BUTTON_NORTH},
            {ImGuiKey_GamepadFaceDown, SDL_GAMEPAD_BUTTON_SOUTH},
            {ImGuiKey_GamepadL1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
            {ImGuiKey_GamepadR1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
            {ImGuiKey_GamepadL3, SDL_GAMEPAD_BUTTON_LEFT_STICK},
            {ImGuiKey_GamepadR3, SDL_GAMEPAD_BUTTON_RIGHT_STICK}};
        for (const auto& [key, button] : buttons) io.AddKeyEvent(key, held(button));
        const auto analog = [&](ImGuiKey key, float value) { io.AddKeyAnalogEvent(key, value > 0.1f, value); };
        analog(ImGuiKey_GamepadL2, push(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1.0f, 0.0f));
        analog(ImGuiKey_GamepadR2, push(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1.0f, 0.0f));
        analog(ImGuiKey_GamepadRStickLeft, sticks * push(SDL_GAMEPAD_AXIS_RIGHTX, -1.0f, dead));
        analog(ImGuiKey_GamepadRStickRight, sticks * push(SDL_GAMEPAD_AXIS_RIGHTX, 1.0f, dead));
        analog(ImGuiKey_GamepadRStickUp, sticks * push(SDL_GAMEPAD_AXIS_RIGHTY, -1.0f, dead));
        analog(ImGuiKey_GamepadRStickDown, sticks * push(SDL_GAMEPAD_AXIS_RIGHTY, 1.0f, dead));
        // (No GamepadLStick keys: ImGui would scroll the page with them while
        // the stick moves the focus.)
    }

    void RefreshDisplays()
    {
        displays_.clear();
        display_ids_.clear();
        int count = 0;
        SDL_DisplayID* ids = SDL_GetDisplays(&count);
        const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        for (int i = 0; ids && i < count; ++i)
        {
            const char* name = SDL_GetDisplayName(ids[i]);
            const char* shown = name && *name ? name : texts::T("launcher.devices.unnamed_display");
            std::string label = std::to_string(i + 1) + "  " + shown;
            if (const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(ids[i]))
                label += "  (" + std::to_string(mode->w) + " x " + std::to_string(mode->h) + ")";
            if (ids[i] == primary) label += std::string("  - ") + texts::T("launcher.devices.primary_display");
            displays_.push_back(std::move(label));
            display_ids_.push_back(ids[i]);
        }
        SDL_free(ids);
    }

    bool OpenPath(const fs::path& path)
    {
        if (!SDL_OpenURL(FileUrl(path).c_str()))
        {
            Notice(texts::T("launcher.notices.cannot_open_folder", {{"error", SDL_GetError()}}), NoticeKind::Error);
            return false;
        }
        return true;
    }

    // What keeps this computer from a set: whatever keeps it from playing,
    // and an update it lacks (enforced updates, launcher/online_gate.h): an
    // official release whose check failed, or with a newer release it has not
    // installed, finds Online closed in its game. Empty when a set can start.
    // `running`: RecompLauncher's check holds it up while it runs (else the
    // game, which then checks itself, waits for the answer).
    std::string SetBlocker(bool running = false) const
    {
        if (std::string blocker = PlayBlocker(); !blocker.empty()) return blocker;
        if (std::string blocker = GateBlocker(running); !blocker.empty()) return blocker;
        if (!updates_ || update_preview_ || !GatesOnline(updates_->Build())
            || update_.channel != UpdateChannel::Release)
            return {};
        using State = UpdateService::State;
        if (update_.state == State::CheckFailed) return texts::T("launcher.challenge.update_unchecked");
        if (update_.state == State::Available || update_.state == State::InstallFailed)
            return texts::T("launcher.challenge.update_outdated");
        return {};
    }

    // Why Play is unavailable, or empty when the game can start.
    std::string PlayBlocker() const
    {
#ifndef MSCHARGED_HAS_ORIGINAL_FRONTEND
        return texts::T("launcher.play.blocker.no_game");
#else
        // The installed files belong to the next launcher: never start them from this one.
        if (update_.state == UpdateService::State::Installing || update_.state == UpdateService::State::Installed)
            return texts::T("launcher.play.blocker.updating");
        // Enforced updates: the check comes first, and an update it found.
        if (EnforcedUpdates() && update_.state == UpdateService::State::Checking)
            return texts::T("launcher.play.blocker.checking_updates");
        if (enforced_install_) return texts::T("launcher.play.blocker.installing_update");
        if (folder_in_use_) return texts::T("launcher.play.blocker.game_running");
        if (!config_ok_) return texts::T("launcher.play.blocker.settings_problem");
        if (search_.Busy()) return texts::T("launcher.play.blocker.searching");
        if (disc_check_.Busy()) return texts::T("launcher.play.blocker.checking");
        if (DiscSelection().empty())
            return autochoose_ != AutoChoice::None && library_scan_.Busy()
                ? texts::T("launcher.play.blocker.reading_folder")
                : texts::T("launcher.play.blocker.choose_image");
        if (!PinnedMissing().empty())
            return texts::T("launcher.play.blocker.image_missing", {{"reason", PinnedMissing()}});
        if (!check_.info || check_.selection != DiscSelection())
            return check_.error.empty() ? std::string(texts::T("launcher.play.blocker.check_image")) : check_.error;
        if (!SupportedRelease(*check_.info)) return UnplayableReason(*check_.info);
        const auto settings = EffectiveLaunch().settings;
        try { ResolveGraphicsBackend(settings.backend); }
        catch (const std::invalid_argument& error) { return error.what(); }
        // The values the game takes (an older settings file's auto too).
        if (settings.aspect != "auto" && settings.aspect != "4:3" && settings.aspect != "16:9"
            && settings.aspect != "stretch")
            return texts::T("launcher.play.blocker.aspect");
        // A language this release does not have starts as Automatic (the Game page says so).
        return {};
#endif
    }

    // Online needs the game image: the game plays online, and the image's Mii
    // parts draw the Miis. While the chosen image is still being checked it
    // counts as there.
    std::string OnlineBlocker() const
    {
        // Development captures and smoke tests of the made-up online states
        // (RECHARGED_CAPTURE_DISCORD=preview...) show the pages without one.
        if (const char* preview = capture_ ? std::getenv("RECHARGED_CAPTURE_DISCORD") : nullptr;
            preview && std::string(preview).rfind("preview", 0) == 0)
            return {};
        if (DiscSelection().empty())
            return texts::T("launcher.online_blocker.choose_image");
        if (check_.selection == DiscSelection())
        {
            if (!check_.info && !check_.error.empty())
                return texts::T("launcher.online_blocker.unreadable", {{"error", check_.error}});
            if (check_.info && !SupportedRelease(*check_.info)) return UnplayableReason(*check_.info);
        }
        return {};
    }

    void Play(bool& quit)
    {
        if (!PlayBlocker().empty()) return;
        // The launcher closes for the game: a texture pack's download would stop.
        if (pack_download_.Busy() && !std::exchange(play_over_download_, false)) { download_prompt_ = true; return; }
        // Unsaved changes: ask whether to start with or without them.
        if (dirty_) { play_prompt_ = true; return; }
        Start(quit);
    }

    // The game's launch from the launcher's choices, for Play and a set's go.
    ResolvedLaunch GameLaunch() const
    {
        ResolvedLaunch launch = EffectiveLaunch();
        launch.update_verified = UpdateVerified();
        launch.discord_friends = discord_asked_;
        return launch;
    }

    // Play while the launcher still resumes the online session: the player's
    // own Mii comes with the sign-in, and a game started before it has none
    // (RANKED then asks for a Mii). The start waits for the sign-in, at most
    // kSignInWait (a server out of reach answers only after its timeout).
    bool StartWaitsForSignIn() const
    {
        return !ReplayReady() && competitive_ && competitive_status_.state == CompetitiveService::State::Connecting
            && (!start_after_sign_in_ || std::chrono::steady_clock::now() - *start_after_sign_in_ < kSignInWait);
    }

    void Start(bool& quit)
    {
        if (StartWaitsForSignIn())
        {
            if (!start_after_sign_in_) start_after_sign_in_ = std::chrono::steady_clock::now();
            return;
        }
        start_after_sign_in_.reset();
        // (The TAKE IT of someone in the game's own RANKED search: this
        // start goes there. That of someone who waits in the queue: the
        // player's yes to the match.)
        const bool ranked = std::exchange(start_ranked_, false);
        const bool took = std::exchange(queue_took_, false);
        frontend_launch_ = GameLaunch();
        // A replay starts with the image it found: in a window of its own, or
        // in the launcher's place (the game closes after it), as always in
        // that of a launcher that was opened for it alone.
        if (ReplayReady() && WatchesInNewWindow() && !opened_for_replay_)
        {
            frontend_launch_.reset();
            OpenWatchWindow();
            return;
        }
        if (ReplayReady())
        {
            frontend_launch_->disc_path = pending_replay_->image;
            frontend_launch_->replay_path = pending_replay_->path;
            // A kept game of a match: the game shows its players and the set
            // over it, then follows the match's next one.
            if (pending_replay_->path == kept_file_)
            {
                frontend_launch_->replay_next_link = kept_next_link_;
                frontend_launch_->replay_match = kept_ticket_.match;
                frontend_launch_->replay_game = kept_ticket_.game;
                frontend_launch_->replay_ticket = kept_ticket_.ticket;
            }
            kept_file_.clear();
            kept_next_link_.clear();
            kept_ticket_ = {};
            platform::SessionLogLine("Replay: starting with " + PathUtf8(pending_replay_->image));
            pending_replay_.reset();
            if (!opened_for_replay_) SetEnvironment(kPageVariable, page_ids[page_]);
            quit = true;
            return;
        }
        // A set that goes while the game runs uses the player's own Mii: the
        // chosen one, or the one made from the account (made now if it isn't
        // there yet). Without it the game takes the Mii online last in it (or
        // its first Mii), so Play goes on.
        if (ChosenOwnMii())
        {
            if (const auto own = PlayerOwnMii(); own && own->here) frontend_launch_->competitive_mii = own->id;
        }
        else if (const auto key = PlayerMiiKey(); !key.empty())
        {
            try
            {
                EnsurePlayerMii();
                frontend_launch_->competitive_mii = mscharged::platform::KeyedMiiCreateId(key);
            }
            catch (const std::exception& e)
            {
                platform::SessionLogLine(std::string("Your Mii for online sets could not be made: ") + e.what());
                Notice(texts::T("launcher.notices.set_mii_failed", {{"error", e.what()}}), NoticeKind::Warning);
            }
        }
        frontend_launch_->start_ranked = ranked;
        frontend_launch_->queue_took = took;
        quit = true;
    }

    // A replay to play (--replay, a .msc file dropped on the window, or
    // the Replays page). It needs an image of the release and revision it was
    // recorded with: the chosen image when it is one, otherwise one of the
    // game folder; the game then starts with it, without changing the chosen
    // image. Unsaved changes are asked about first, as Play does.
    struct PendingReplay
    {
        fs::path path;
        DiscInfo needs;
        fs::path image; // once found
        bool any_revision = false; // a watch ticket: any image of the release
        std::uint32_t network_rules = 0; // a network match's rules (ReplayPlaysOn)
    };
    std::optional<PendingReplay> pending_replay_;
    // Matches open in windows of their own beside the launcher ([replays]
    // new_window, the box where one is watched from); not in Steam's Game
    // Mode, which shows one window.
    std::vector<std::unique_ptr<platform::WatchWindow>> watch_windows_;
    // Watch links and replays opened while the launcher is open.
    std::unique_ptr<platform::OpenHere> open_here_;

    bool WatchesInNewWindow() const { return file_.settings.WatchInNewWindow(false) && !UnderGamescope(); }

    void NewWindowBox()
    {
        if (UnderGamescope()) return;
        bool on = file_.settings.WatchInNewWindow(false);
        ImGui::BeginDisabled(!config_ok_);
        if (Checkbox("##new_window", &on, texts::T("settings.replays.new_window.name"), CurrentFonts().caption))
            SaveNow([on](Settings& settings) { settings.replays_new_window = on; });
        ImGui::EndDisabled();
    }

    void OpenWatchWindow()
    {
        const auto replay = std::exchange(pending_replay_, std::nullopt);
        platform::WatchWindow::Environment environment{{platform::kWatchBesideVariable, "1"}};
        if (replay->path == kept_file_)
            environment.emplace_back(platform::kKeptGameVariable,
                                     platform::WriteKeptGame({kept_ticket_.match, kept_ticket_.game,
                                                              kept_ticket_.ticket, kept_next_link_}));
        kept_file_.clear();
        kept_next_link_.clear();
        kept_ticket_ = {};
        auto window = std::make_unique<platform::WatchWindow>();
        std::string error;
        if (window->Open(platform::ThisProgram(),
                         {"--disc", PathUtf8(fs::absolute(replay->image)), "--config", PathUtf8(file_.path), "--window",
                          "--replay", PathUtf8(fs::absolute(replay->path))},
                         {}, error, std::move(environment)))
        {
            platform::SessionLogLine("Replay: " + PathUtf8(replay->path.filename()) + " in a window of its own");
            watch_windows_.push_back(std::move(window));
            Notice(texts::T("settings.replays.new_window.opening"), NoticeKind::Info);
        }
        else
            Notice(texts::T("launcher.replay.unreadable", {{"error", error}}), NoticeKind::Error);
    }

    void PollWatchWindows()
    {
        for (auto window = watch_windows_.begin(); window != watch_windows_.end();)
        {
            const auto code = (*window)->Ended();
            // (Or it goes on with a match that needs another image, or a kept one.)
            const auto next = code == platform::kWatchOtherExit ? platform::TakeFromWindow(DataFolder(base_))
                                                                : std::nullopt;
            if (next) AskReplay(*next);
            else if (code && *code) Notice(texts::T("menus.live.failed"), NoticeKind::Error);
            if (code) window = watch_windows_.erase(window);
            else ++window;
        }
        // (Not while the player waits for an opponent or plays a set: the
        // match would take the launcher's place.)
        if (!open_here_)
            open_here_ = std::make_unique<platform::OpenHere>(DataFolder(base_), platform::OpenHere::Order::Launcher);
        open_here_->Accept(!capture_ && config_ok_ && !pending_replay_ && !frontend_launch_ && !kept_download_.Busy()
                           && (WatchesInNewWindow() || (!competitive_status_.match && !competitive_status_.queue)));
        if (const auto file = open_here_->Take())
        {
            platform::SessionLogLine("Replay: opened from outside: " + PathUtf8(file->filename()));
            SDL_RaiseWindow(window_);
            AskReplay(*file);
        }
    }

    // Another game of this folder runs: Play waits until it closed (the game
    // would stop at once); a replay or a Watch link starts anyway and watches
    // beside it (platform/game_folder_lock.h). Looked at once a second.
    bool folder_in_use_ = false;
    std::chrono::steady_clock::time_point folder_checked_{};

    void PollFolderInUse()
    {
        const auto now = std::chrono::steady_clock::now();
        if (folder_checked_ != std::chrono::steady_clock::time_point{} && now - folder_checked_ < std::chrono::seconds(1))
            return;
        folder_checked_ = now;
        folder_in_use_ = platform::GameFolderInUse(DataFolder(base_));
    }
    // A game the WFC server kept (a ticket naming it, from the dashboard's
    // Replay button): its file comes from the server first, then it plays as
    // any replay; next_link is the match's next kept game, for the game to
    // follow once the replay ended.
    struct KeptDownload
    {
        fs::path file; // empty when it failed
        std::string next_link;
        replay::WatchTicket ticket;
        std::string error;
    };
    BackgroundJob<KeptDownload> kept_download_;
    fs::path kept_file_;
    std::string kept_next_link_;
    replay::WatchTicket kept_ticket_; // the kept game's

    // This launcher was opened for one match or replay (--replay), and is done
    // with it: 1 when the game whose window it is should say that it failed.
    bool opened_for_replay_ = false;
    std::optional<int> done_;

    // A match or replay that does not start: said here, or by the game that
    // made room for it, which comes back, or whose window this is.
    void RefuseReplay(const std::string& text)
    {
        Notice(text, NoticeKind::Error);
        if (!std::exchange(opened_for_replay_, false)) return;
        if (auto back = platform::TakeGameReturn())
        {
            back->notice = text;
            platform::ReopenAs(back->arguments);
            platform::LeaveGameReturn(*back);
            done_ = 0;
        }
        else if (platform::OpenedAsWatchWindow())
            done_ = 1;
        if (done_) platform::SessionLogLine("Replay: not shown: " + text);
    }

    void FetchKept(const replay::WatchTicket& ticket)
    {
        const std::string server = file_.settings.online_server;
        if (server.empty())
        {
            RefuseReplay(texts::T("launcher.replay.unreadable",
                                  {{"error", "Watching a match needs the online server that made the ticket: set it "
                                             "in the launcher's Online page."}}));
            return;
        }
        const std::string name =
            "game " + std::to_string(ticket.game) + " of match " + std::to_string(ticket.match);
        platform::SessionLogLine("Watch ticket: " + name + " (" + ticket.release + ") from " + server);
        Notice(texts::T("launcher.replay.starting", {{"name", name}}), NoticeKind::Info);
        kept_download_.Start([server, ticket] {
            KeptDownload result;
            result.ticket = ticket;
            std::vector<std::uint8_t> bytes;
            int next = 0;
            if (!platform::FetchKeptReplay(server, ticket, bytes, next, result.error)) return result;
            const fs::path folder = fs::temp_directory_path() / "recharged-watch";
            const fs::path target = folder
                / ("match-" + std::to_string(ticket.match) + "-game-" + std::to_string(ticket.game) + ".msc");
            std::error_code failure;
            fs::create_directories(folder, failure);
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            out.close();
            if (!out)
            {
                result.error = "The replay could not be written to " + PathUtf8(folder) + ".";
                return result;
            }
            result.file = target;
            if (next > 0)
                result.next_link = "recharged://replay/" + std::to_string(ticket.match) + "?game="
                    + std::to_string(next) + "&ticket=" + ticket.ticket + "&release=" + ticket.release;
            return result;
        });
    }

    // The kept game's file, once it came: it plays as any replay.
    void PollKept()
    {
        auto kept = kept_download_.Take();
        if (!kept) return;
        if (kept->file.empty())
        {
            platform::SessionLogLine("Watch ticket: " + kept->error);
            RefuseReplay(texts::T("launcher.replay.unreadable", {{"error", kept->error}}));
            return;
        }
        kept_file_ = kept->file;
        kept_next_link_ = kept->next_link;
        kept_ticket_ = kept->ticket;
        AskReplay(kept->file);
    }

    bool ReplayReady() const { return pending_replay_ && !pending_replay_->image.empty(); }

    void AskReplay(const fs::path& path)
    {
        if (pending_replay_) return;
        // The whole file is checked here: a damaged one does not start the game.
        std::vector<std::uint8_t> bytes, stream;
        std::string error;
        replay::FileInfo info;
        replay::Setup setup;
        // A watch ticket from the WFC server's dashboard: the game watches the
        // match live, with any image of its release.
        replay::WatchTicket ticket;
        if (replay::ReadReplayFile(path, bytes, error) && replay::ReadWatchTicket(bytes, ticket, error))
        {
            // A game the server kept: its file first, whose release and
            // revision then choose the image.
            if (ticket.game > 0)
            {
                FetchKept(ticket);
                return;
            }
            DiscInfo needs{};
            needs.game_id = ticket.release;
            pending_replay_ = PendingReplay{path, needs, {}, true};
            platform::SessionLogLine("Watch ticket: " + (ticket.set ? "tournament set " + std::to_string(ticket.set)
                                                                     : "match " + std::to_string(ticket.match))
                                     + " (" + ticket.release + ")");
            Notice(texts::T("launcher.replay.starting", {{"name", PathUtf8(path.filename())}}), NoticeKind::Info);
            return;
        }
        if (!error.empty() || !replay::DecodeFile(bytes.data(), bytes.size(), info, stream, error)
            || !replay::ReadSetup(stream.data(), stream.size(), setup, error))
        {
            RefuseReplay(texts::T("launcher.replay.unreadable", {{"error", error}}));
            return;
        }
        DiscInfo needs{};
        needs.game_id = info.game_id;
        needs.revision = std::uint8_t(info.revision);
        pending_replay_ = PendingReplay{path, needs, {}, false, setup.online ? setup.sim_profile : 0u};
        platform::SessionLogLine("Replay asked: " + PathUtf8(path) + " (" + info.game_id + " revision "
                                 + std::to_string(info.revision) + ", recorded by " + info.build + ")");
        Notice(texts::T("launcher.replay.starting", {{"name", PathUtf8(path.filename())}}), NoticeKind::Info);
    }

    void PollReplay(bool& quit)
    {
        if (!pending_replay_ || ReplayReady() || frontend_launch_) return;
        const auto& wanted = pending_replay_->needs;
        const bool ticket = pending_replay_->any_revision;
        // Best first: a replay file's own image, then one of the same game
        // code (either European revision), then any whose game runs the rules
        // its network match played by (every RANKED match's run on all). A
        // watch ticket: an image of its release, else any (the game checks
        // the rules of the stream).
        const auto fits = [&](const DiscInfo& info, int pass) {
            if (!SupportedRelease(info)) return false;
            if (ticket) return pass == 2 || info.game_id.compare(0, 4, wanted.game_id) == 0;
            if (pass == 0) return info.game_id == wanted.game_id && info.revision == wanted.revision;
            return ReplayPlaysOn(wanted.game_id, wanted.revision, pass == 2 ? pending_replay_->network_rules : 0,
                                 info);
        };
        // The chosen image's check first.
        if (disc_check_.Busy() || search_.Busy()) return;
        fs::path image;
        const bool chosen = check_.info && check_.selection == DiscSelection() && PinnedMissing().empty();
        // Any other image than the best one waits for the game folder's scan,
        // which may still find that (a Watch link opens the launcher anew).
        if (!(chosen && fits(*check_.info, 0)) && !FolderScanned()) return;
        for (const int pass : {0, 1, 2})
        {
            if (chosen && fits(*check_.info, pass)) image = EffectiveLaunch().disc_path;
            else
                for (const auto& entry : library_)
                    if (entry.probe.kind == DiscProbe::Kind::Charged && fits(entry.probe.info, pass))
                    {
                        image = entry.path;
                        break;
                    }
            if (!image.empty()) break;
        }
        if (image.empty())
        {
            // The region alone: a release's revisions all play its replays (a
            // watch ticket names its release by the first 4 characters).
            const std::string id = wanted.game_id.size() == 4 ? wanted.game_id + "01" : wanted.game_id;
            RefuseReplay(texts::T("launcher.replay.no_image", {{"release", DiscRegionName(id)}, {"id", id}}));
            pending_replay_.reset();
            return;
        }
        pending_replay_->image = image;
        if (dirty_) play_prompt_ = true;
        else Start(quit);
    }

    // What keeps the game from starting: a replay only needs the image it found.
    std::string StartBlocker() const { return ReplayReady() ? std::string() : PlayBlocker(); }

    // ------------------------------------------------------------- layout
    void Draw(bool& quit)
    {
        PollKept();
        PollFolderInUse();
        PollWatchWindows();
        PollReplay(quit);
        if (done_) quit = true;
        auto& io = ImGui::GetIO();
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false) && config_ok_ && dirty_) Save();
        const ImVec2 size = io.DisplaySize;
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        ImGui::Begin("##launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
            | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground
            | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        TurnPageWithShoulders();
        nav_play_ = {};
        queue_in_place_ = false;
        const float sidebar = Dp(240);
        DrawSidebar(sidebar, size.y);
        PrepareNavEnter();
        DrawMain({sidebar, 0}, {size.x - sidebar, size.y}, quit);
        if (competitive_go_)
        {
            competitive_go_ = false;
            StartSet(quit);
        }
        // A Play that waits for the sign-in starts once it is done; a change
        // made meanwhile (or something now in the way) takes the Play back.
        else if (start_after_sign_in_)
        {
            if (dirty_ || !StartBlocker().empty())
            {
                start_after_sign_in_.reset();
                start_ranked_ = queue_took_ = false;
            }
            else Start(quit);
        }
        else UpdateQueue(quit);
        DrawQueueFlyout();
        DrawClosePrompt(quit);
        DrawPlayPrompt(quit);
        DrawDownloadPrompt(quit);
        DrawPackDownloadDialog();
        DrawImportPrompt();
        DrawSignOutPrompt();
        DrawWatchPrompt();
        DrawDiscordChoice();
        DrawProfileImport();
        DrawImportedProfiles();
        DrawDisconnectPrompt();
        DrawRegionPrompt();
        DrawNotShown();
        DrawChallengeDialog();
        DrawQueueOffer();
        DrawWelcome();
        DrawUpdateDialog();
        DrawUpdateProblem();
        // The new files are in place: restart into them (unsaved settings are
        // saved or dropped in the update dialog first).
        if (update_.state == UpdateService::State::Installed && !dirty_ && !restart_)
        {
            restart_ = true;
            quit = true;
        }
        KeepNavFocus();
        ImGui::End();
    }

    // ---------------------------------------------------- keyboard and gamepad focus (#147)
    // ImGui moves the focus between the items; these keep it useful on a
    // launcher driven by a gamepad alone (a Steam Deck in Gaming Mode).

    static bool DialogOpen()
    {
        return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    }

    // Where the focus goes home to: the Play button on the Play page, else the
    // page's row in the sidebar.
    NavTarget NavHome() const { return page_ == PagePlay && nav_play_.id ? nav_play_ : nav_rows_[page_]; }

    bool NavOnSidebar(ImGuiID id) const
    {
        return id && std::any_of(std::begin(nav_rows_), std::end(nav_rows_),
                                 [&](const NavTarget& row) { return row.id == id; });
    }

    // Puts the focus on `target` (an item of the launcher window drawn this
    // frame), shown if it was shown or `show`; any move or init on its way is
    // dropped.
    static void FocusNav(const NavTarget& target, bool show)
    {
        ImGuiContext& g = *GImGui;
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const bool shown = g.NavCursorVisible;
        ImGui::SetFocusID(target.id, window);
        window->NavRectRel[ImGuiNavLayer_Main] = ImGui::WindowRectAbsToRel(window, ImRect(target.min, target.max));
        g.NavInitRequest = false;
        g.NavInitResult.ID = 0;
        ImGui::NavMoveRequestCancel();
        if (shown || show) ImGui::SetNavCursorVisibleAfterMove();
    }

    // LB and RB turn to the previous and next page, as the sidebar lists them
    // (the Online pages only when they can open), and the focus follows
    // (NavHome).
    void TurnPageWithShoulders()
    {
        const bool back = ImGui::IsKeyPressed(ImGuiKey_GamepadL1), next = ImGui::IsKeyPressed(ImGuiKey_GamepadR1);
        if (back == next || GImGui->ActiveId != 0 || DialogOpen()) return;
        const bool online = OnlineBlocker().empty();
        int page = page_;
        do page = (page + (next ? 1 : PageCount - 1)) % PageCount;
        while (!online && OnlinePage(page) && page != page_);
        page_ = page;
        nav_follow_ = 0;
        nav_follow_until_ = ImGui::GetTime() + 0.6;
    }

    // Right from a sidebar row finds nothing beside it when the page's items
    // are all higher or lower (a short page): ImGui then also looks for the
    // page's first item (KeepNavFocus takes it).
    void PrepareNavEnter()
    {
        ImGuiContext& g = *GImGui;
        nav_enter_ = g.NavMoveScoringItems && g.NavMoveDir == ImGuiDir_Right && !g.NavInitRequest
            && NavOnSidebar(g.NavId) && !DialogOpen();
        if (!nav_enter_) return;
        g.NavInitRequest = g.NavInitRequestFromMove = true;
        g.NavInitResult.ID = 0;
    }

    void KeepNavFocus()
    {
        ImGuiContext& g = *GImGui;
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const bool was_active = nav_last_active_ != 0;
        nav_last_active_ = g.ActiveId;
        const int drawn = nav_drawn_page_, before = nav_page_;
        nav_page_ = drawn;
        nav_drawn_page_ = -1;
        ImGuiWindow* page_window = nav_page_window_;
        nav_page_window_ = nullptr;
        // ImGui keeps where moves came from (to stay in a column or row)
        // relative to the window the focus was in, and reads it relative to
        // the one it is in: across the sidebar and the cards (each its own
        // window) a move then aims far off and finds nothing. Start afresh
        // in each window.
        if (g.NavWindow != nav_window_)
        {
            nav_window_ = g.NavWindow;
            if (nav_window_)
            {
                ImGui::NavClearPreferredPosForAxis(ImGuiAxis_X);
                ImGui::NavClearPreferredPosForAxis(ImGuiAxis_Y);
            }
        }
        // B (or Escape) not taken by the page (ReplayStatsView).
        const bool cancel = (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)
                             || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) && !nav_cancel_taken_;
        nav_cancel_taken_ = false;
        if (nav_enter_)
        {
            nav_enter_ = false;
            if (g.NavMoveResultLocal.ID == 0 && g.NavMoveResultOther.ID == 0 && g.NavInitResult.ID != 0)
                g.NavMoveResultLocal = g.NavInitResult;
            g.NavInitRequest = g.NavInitRequestFromMove = false;
            g.NavInitResult.ID = 0;
        }

        // A (or Space) while the focus is hidden shows it, in sight: ImGui
        // acts only on a shown focus, so the next press acts.
        if (g.ActiveId == 0 && g.NavId != 0 && !g.NavCursorVisible && g.NavWindow
            && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false) || ImGui::IsKeyPressed(ImGuiKey_Space, false)))
        {
            ImGui::SetNavCursorVisibleAfterMove();
            ImGui::ScrollToRectEx(g.NavWindow,
                                  ImGui::WindowRectRelToAbs(g.NavWindow, g.NavWindow->NavRectRel[ImGuiNavLayer_Main]));
            nav_scrolled_ = nullptr;
        }

        // (A dialog closed: ImGui puts the focus back where it was.)
        const bool dialog = nav_dialog_;
        nav_dialog_ = DialogOpen();
        if (nav_dialog_ || dialog || g.ActiveId != 0 || was_active) return;
        if (g.NavWindow && g.NavWindow->RootWindowForNav != window) return;

        // The right stick scrolls what has the focus (a list), else the page.
        // The focus stays, hidden (its tooltip too); the next move starts
        // from the part in sight, as ImGui does within one window.
        const float stick = ImGui::GetKeyData(ImGuiKey_GamepadRStickDown)->AnalogValue
            - ImGui::GetKeyData(ImGuiKey_GamepadRStickUp)->AnalogValue;
        if (std::fabs(stick) > 0.15f)
        {
            ImGuiWindow* scrolled = g.NavWindow;
            while (scrolled && scrolled != window && scrolled->ScrollMax.y <= 0.0f) scrolled = scrolled->ParentWindow;
            if (!scrolled || scrolled == window) scrolled = page_window;
            if (scrolled)
            {
                ImGui::SetScrollY(scrolled, scrolled->Scroll.y + stick * Dp(700) * ImGui::GetIO().DeltaTime);
                g.NavCursorVisible = false;
                nav_scrolled_ = scrolled;
            }
        }
        if (g.NavJustMovedToId) nav_scrolled_ = nullptr;
        if (ImGuiWindow* nav = g.NavWindow;
            nav_scrolled_ && nav && ImGui::IsWindowChildOf(nav, nav_scrolled_, false, false))
        {
            ImRect sight = nav_scrolled_->InnerClipRect;
            const float pad = std::min(sight.GetHeight() * 0.5f, nav->FontRefSize * 0.5f);
            sight.Min.y += pad;
            sight.Max.y -= pad;
            ImRect item = ImGui::WindowRectRelToAbs(nav, nav->NavRectRel[ImGuiNavLayer_Main]);
            if (!sight.Contains(item))
            {
                item.ClipWithFull({{-FLT_MAX, sight.Min.y}, {FLT_MAX, sight.Max.y}});
                nav->NavRectRel[ImGuiNavLayer_Main] = ImGui::WindowRectAbsToRel(nav, item);
            }
        }

        const NavTarget home = NavHome();
        if (!home.id) return;
        // The start: the focus goes home, shown once a gamepad is there.
        if (!nav_started_)
        {
            const bool pad = std::any_of(pads_.begin(), pads_.end(), [](SDL_Gamepad* p) { return p != nullptr; });
            nav_started_ = pad || ImGui::GetTime() > 2.0;
            if (g.NavId == 0 || (pad && g.NavId == home.id && !g.NavCursorVisible))
            {
                FocusNav(home, pad);
                nav_home_ = home.id;
                return;
            }
        }
        // LB or RB: the new page's home.
        if (ImGui::GetTime() < nav_follow_until_ && (nav_follow_ == 0 || g.NavId == nav_follow_))
        {
            if (home.id != g.NavId) FocusNav(home, true);
            nav_follow_ = home.id;
            return;
        }
        // No focus, or its item went with the page it was on, or B (or
        // Escape) on the page: home. Home moved while the focus was put
        // there (the Play button came on): along.
        if (g.NavId != nav_home_) nav_home_ = 0;
        if (g.NavId == 0 || (drawn != before && !g.NavIdIsAlive) || (cancel && g.NavId != home.id)
            || (nav_home_ && nav_home_ != home.id))
        {
            FocusNav(home, cancel);
            nav_home_ = home.id;
        }
    }

    void DrawSidebar(float width, float height)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled({0, 0}, {width, height}, Col(color::sidebar));
        draw->AddLine({width - 1, 0}, {width - 1, height}, Col(color::line), 1.0f);
        const float pad = Dp(22);
        // The name in plain letters: the logo itself is on the Play and About
        // pages. Over it, on a leaning tag, what it is.
        const std::string overline = texts::Upper(texts::T("launcher.sidebar.overline"));
        const ImVec2 tag = Dp(22, 27);
        const float tag_h = Dp(18), tracking = Dp(2.4f);
        LeaningBox(draw, tag, {tag.x + TrackedWidth(fonts.tag, overline.c_str(), tracking) + Dp(24), tag.y + tag_h},
                   Col(color::accent), 3.0f);
        DrawTracked(draw, fonts.tag, {tag.x + Dp(10), std::floor(tag.y + tag_h * 0.55f - FontSize(fonts.tag) * 0.49f)},
                    Col(color::text), overline.c_str(), tracking);
        DrawCaps(draw, fonts.brand, {pad, std::floor(Dp(68.5f) - FontSize(fonts.brand) * 0.49f)}, Col(color::text),
                 "RECHARGED", 0.0f, {0.0f, 3.0f});
        DrawLabel(draw, fonts.caption, {pad, std::floor(Dp(97) - FontSize(fonts.caption) * 0.49f)}, Col(color::muted),
                  "Mario Strikers Charged");
        const float y = Dp(126);

        // A group's row opens the last of its pages shown (kNavGroups).
        const int open_group = NavGroupOf(page_);
        if (open_group >= 0) group_page_[open_group] = page_;
        // The pages above the version line: their rows get lower when the
        // window is too low for all of them at the usual height, with room
        // for the open group's panel (each group's pages share its row).
        const float badge = height - Dp(34);
        const float rows = float(PageCount - NavGroupedRows());
        const float row = std::clamp((badge - Dp(8) - y - NavGroupPagesHeight(NavGroupMostPages())) / rows, Dp(34),
                                     Dp(51));
        const float button = std::min(Dp(40), row - Dp(6)), button_w = width - Dp(24);
        ImGui::SetCursorPos({0.0f, y});
        for (int i = 0; i < PageCount; ++i)
        {
            ImGui::SetCursorPosX(0.0f);
            if (const int group = NavGroupOf(i); group >= 0)
            {
                const NavGroupInfo& info = kNavGroups[group];
                if (i != info.first) continue;
                // Online: its button's end tells the sign-in (green signed in, white
                // on its way, red not). Its pages show signed out too: Match rules,
                // Sidekicks and the Miis need no sign-in.
                using State = CompetitiveService::State;
                const auto online = competitive_status_.state;
                const ImVec4 dot = online == State::SignedIn ? color::success
                    : online == State::SigningIn || online == State::Connecting ? color::text
                    : color::danger;
                const bool is_online = group == NavGroupOf(PageOnlineSettings);
                // Without a usable game image Online is greyed out, its pages folded.
                const std::string blocker = is_online ? OnlineBlocker() : std::string();
                std::vector<NavPage> pages;
                if (blocker.empty())
                    for (int p = i; p < i + info.count; ++p) pages.push_back({PageName(p), page_icons[p], page_ == p});
                ImGui::BeginDisabled(!blocker.empty());
                std::vector<NavTarget> rows(1 + pages.size());
                const int clicked = NavGroup(NavGroupName(group), info.icon, open_group == group, pages, button_w,
                                             button, is_online && competitive_ ? &dot : nullptr, rows.data());
                ImGui::EndDisabled();
                // A folded group's pages are reached through its row.
                for (int p = i; p < i + info.count; ++p)
                {
                    const std::size_t at = std::size_t(1 + p - i);
                    nav_rows_[p] = !blocker.empty() ? NavTarget{}
                                 : at < rows.size() && rows[at].id ? rows[at]
                                                                   : rows[0];
                }
                if (!blocker.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", blocker.c_str());
                if (clicked == 0) page_ = group_page_[group];
                if (clicked > 0) page_ = i + clicked - 1;
            }
            else
            {
                // Live: its icon pulses while there are games to watch, until
                // its page is open.
                const bool pulse = i == PageLive && page_ != PageLive && live_state_.Playing();
                if (NavItem(PageName(i), page_icons[i], button_w, button, pulse)) page_ = i;
                nav_rows_[i] = LastNavTarget();
            }
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + row - button);
        }

        // Version at the bottom of the sidebar; test builds show a badge above
        // it that opens their pull request.
        const float nav_end = ImGui::GetCursorPosY();
        if (nav_end < badge - Dp(34) && std::string_view(build::channel) == "test")
        {
            ImGui::SetCursorPos({pad, badge - Dp(34)});
            const std::string number = std::to_string(build::pull_request);
            if (TestBuildBadge(texts::T("launcher.sidebar.test_build", {{"number", number}})))
                SDL_OpenURL(BuildNotesUrl(CurrentBuild()).c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", texts::T("launcher.sidebar.test_build_about", {{"number", number}}).c_str());
        }
        if (nav_end < badge)
        {
            ImGui::SetCursorPos({pad, badge});
            ImGui::PushFont(fonts.caption);
            ImGui::PushStyleColor(ImGuiCol_Text, color::muted);
            ImGui::TextUnformatted(build::version);
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
    }

    bool TestBuildBadge(const std::string& label)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float tracking = Dp(0.6f);
        const ImVec2 size{Dp(42) + TrackedWidth(fonts.caption, label.c_str(), tracking), Dp(24)};
        const bool pressed = ClickArea("##test_build", size);
        const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 12.0f);
        LeaningBox(draw, pos, {pos.x + size.x, pos.y + size.y}, Col(Mix(color::warning, color::text, 0.25f * hover)),
                   3.0f);
        const float middle = pos.y + size.y * 0.5f;
        DrawIcon(draw, Icon::Flask, {pos.x + Dp(18), middle}, Dp(13), Col(color::window));
        DrawTracked(draw, fonts.caption, {pos.x + Dp(31), std::floor(middle - FontSize(fonts.caption) * 0.49f)},
                    Col(color::window), label.c_str(), tracking);
        return pressed;
    }

    void DrawMain(ImVec2 origin, ImVec2 size, bool& quit)
    {
        if (page_ != PageRules) preset_delete_ = -1;
        // Which Wii Remotes answer: for the Play page when a player uses a
        // remote (their lights show who they play).
        if (page_ == PagePlay && RemotePlayer()) PollWiimotes();
        // The Play page has the bottom bar only for unsaved changes or a problem.
        const bool bar_shown = page_ != PagePlay || dirty_ || !config_ok_ || notice_kind_ == NoticeKind::Warning
            || notice_kind_ == NoticeKind::Error;
        const float bar = bar_shown ? Dp(67) : 0.0f;
        bottom_bar_ = bar;
        const ImVec2 content{size.x, size.y - bar};
        // An Online page without a usable game image (it went away): the Game page.
        if (OnlinePage(page_) && !OnlineBlocker().empty()) page_ = PageGame;
        nav_drawn_page_ = page_;
        ImGui::SetCursorPos(origin);
        if (page_ == PagePlay) DrawPlayPage(origin, content, quit);
        else
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(36, 24));
            ImGui::BeginChild("##page", content, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
            nav_page_window_ = ImGui::GetCurrentWindow();
            // The Mii editor opened or closed: the page from its top.
            if (page_scroll_top_)
            {
                ImGui::SetScrollY(0.0f);
                page_scroll_top_ = false;
            }
            const float available = ImGui::GetContentRegionAvail().x;
            const float column = std::min(available, Dp(900));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (available - column) * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
            ImGui::BeginChild("##column", {column, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened);
            ImGui::BeginDisabled(!config_ok_ && page_ != PageAbout);
            if (mii_editor_.open && mii_editor_.page == page_) MiiEditorPage();
            else if (preset_edit_ && page_ == PageRules) PresetEditorPage();
            else switch (page_)
            {
            case PageGraphics: GraphicsPage(); break;
            case PageGame: GamePage(); break;
            case PageSidekicks: SidekicksPage(); break;
            case PageRules: MatchRulesPage(); break;
            case PageOnlineSettings: OnlineSettingsPage(); break;
            case PageExtras: ExtrasPage(); break;
            case PageLive: LivePage(); break;
            case PageReplays: ReplaysPage(); break;
            case PageAdvanced: AdvancedPage(); break;
            default: AboutPage(); break;
            }
            ImGui::EndDisabled();
            ImGui::EndChild();
            ImGui::PopStyleVar();
            // Development captures: RECHARGED_CAPTURE_SCROLL=bottom shows the
            // page's end, a number scrolls that far down (in window units; the
            // mouse wheel does nothing without a real window).
            if (const char* scroll = capture_ ? std::getenv("RECHARGED_CAPTURE_SCROLL") : nullptr; scroll && *scroll)
                ImGui::SetScrollY(std::string_view(scroll) == "bottom"
                                      ? ImGui::GetScrollMaxY()
                                      : std::min(Dp(std::strtof(scroll, nullptr)), ImGui::GetScrollMaxY()));
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
        if (bar_shown) DrawBottomBar({origin.x, origin.y + content.y}, {size.x, bar}, quit);
    }

    // How much of the room above the Play page's logo goes under its tagline,
    // and how far (in Dp) the title then comes down again, its tagline still
    // above the Play row.
    static constexpr float kTitleLift = 0.4f;
    static constexpr float kTitleDrop = 80.0f;

    void DrawPlayPage(ImVec2 origin, ImVec2 size, bool& quit)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const float pad = Dp(44);
        // The tagline under the logo, the game in white, the rest softer; on
        // two lines where one does not fit (broken at the first space after
        // the game).
        const std::string game = "Mario Strikers Charged";
        const std::string tagline = texts::T("launcher.play.tagline", {{"game", game}});
        const std::size_t game_at = tagline.find(game);
        const bool named = game_at != std::string::npos;
        const std::string before = named ? tagline.substr(0, game_at) : tagline;
        const std::string rest = named ? tagline.substr(game_at + game.size()) : std::string();
        const float before_width = TextSize(fonts.heading, before.c_str()).x;
        // The game's name in a heavier face: drawn twice, with room between the letters.
        const float game_tracking = Dp(1.2f);
        const float game_width = named ? TrackedWidth(fonts.heading, game.c_str(), game_tracking) : 0.0f;
        const std::size_t break_at = rest.find(' ');
        const float line_width = before_width + game_width + TextSize(fonts.heading, rest.c_str()).x;
        const float two_width = std::max(
            before_width + game_width + TextSize(fonts.heading, rest.substr(0, break_at).c_str()).x,
            break_at == std::string::npos ? 0.0f : TextSize(fonts.heading, rest.c_str() + break_at + 1).x);

        // From the page's corners: on the top line the players online (when
        // shown) and the update controls; in the bottom right corner the Play
        // button with the status at its left, both ending on the bottom line;
        // at the bottom left the title: the tagline on that line when it fits
        // beside the status, otherwise above that row, lifted into the
        // artwork (kTitleLift), the logo above the tagline, as large as the
        // room allows under the server's message, which runs across the page
        // under the top line.
        const float margin = Dp(37), button = Dp(66), button_width = Dp(276);
        const float title_gap = Dp(14), row_gap = Dp(28), message_gap = Dp(22);
        const float smallest = Dp(201) / logo_aspect_, largest = Dp(385) / logo_aspect_;
        const float left = origin.x + pad, right = origin.x + size.x - Dp(38);
        const float bottom = origin.y + size.y - margin;
        const float button_x = right - button_width, button_y = bottom - button;
        const float status_right = button_x - Dp(14.5f);
        const std::string blocker = PlayBlocker();
        const ImVec2 status = DrawPlayStatus(blocker, status_right, bottom, left, false);
        const bool message = ServerMessageShown();
        const float top = origin.y + Dp(84); // under the top line (which ends at 56), with air
        const float above = message ? message_height_ + message_gap : Dp(4);
        // The cards stand over the Play button, as wide as it or narrower,
        // clear of the title (its narrowest, the tagline on two lines); none
        // where too little room is left.
        const float cards_gap = Dp(24);
        const float title_width = std::max(smallest * logo_aspect_, std::min(line_width, two_width));
        const float cards_width = std::min(button_width, right - left - title_width - cards_gap);
        // Right over the Play button, as wide as the cards: the RANKED queue's
        // button (DrawRankedSlot), the cards over it.
        const bool ranked = RankedSlotShown() && cards_width >= Dp(kCardNarrowest);
        const float ranked_y = button_y - Dp(kRankedGap + kRankedHeight);
        const float cards_bottom = (ranked ? ranked_y : button_y) - Dp(16);
        const auto cards = cards_width < Dp(kCardNarrowest)
            ? std::vector<PlayCard>{}
            : PlayCards(std::size_t(std::max(0.0f, cards_bottom - top - above + Dp(kCardPitch - kCardHeight))
                                    / Dp(kCardPitch)));
        const float cards_left = right - cards_width;
        const bool column = ranked || !cards.empty(); // the title keeps clear of it
        // Room beside the status on the bottom line, for the tagline (and the
        // logo where the status reaches up beside it).
        const float beside = (status.x < status_right ? status.x : button_x) - Dp(32) - left;
        const auto logo_for = [&](float logo_bottom) {
            return std::clamp(logo_bottom - top - above, smallest, largest);
        };
        bool low = false, one_line = line_width <= size.x * 0.75f - pad
            && (!column || line_width <= cards_left - cards_gap - left);
        for (const bool one : {true, false})
        {
            const float width = one ? line_width : two_width;
            if (width > beside) continue;
            const float subtitle = one ? FontSize(fonts.heading) : FontSize(fonts.heading) * 2 + Dp(2);
            const float logo_bottom = bottom - subtitle - title_gap;
            if (status.y < logo_bottom && logo_for(logo_bottom) * logo_aspect_ > beside + Dp(8)
                && smallest * logo_aspect_ > beside + Dp(8))
                continue;
            low = true;
            one_line = one;
            break;
        }
        const float subtitle = one_line ? FontSize(fonts.heading) : FontSize(fonts.heading) * 2 + Dp(2);
        const float title_bottom = low ? bottom : std::min(button_y, status.y) - row_gap;
        const float logo_bottom = title_bottom - subtitle - title_gap;
        float logo = logo_for(logo_bottom);
        // On the bottom line a logo reaching down beside the status keeps left of it.
        if (low && status.y < logo_bottom) logo = std::max(smallest, std::min(logo, (beside + Dp(8)) / logo_aspect_));
        if (column)
            logo = std::max(smallest, std::min(logo, (cards_left - cards_gap - left + Dp(8)) / logo_aspect_));
        float y = logo_bottom - logo;
        // Above the Play row the title stands higher, in the artwork rather
        // than on its fading foot: part of the room above the logo goes under
        // the tagline; then it comes down by kTitleDrop, as far as its tagline
        // stays clear of the Play row (never higher than lifted).
        if (!low)
        {
            y -= std::floor(std::max(0.0f, y - top - above) * kTitleLift);
            const float lowest = std::min(button_y, status.y) - Dp(12) - subtitle - title_gap - logo;
            y = std::max(y, std::min(y + Dp(kTitleDrop), lowest));
        }
        // The artwork covers the top of the page and fades out at about two
        // thirds of it (the logo and the Play row stand on the page below).
        const float art = std::floor(size.y * 0.7f);
        hero_ = {origin.x, origin.y, size.x, art};
        hero_visible_ = true;
        const ImVec2 art_max{origin.x + size.x, origin.y + art};
        // Shades of the page colour over the artwork, eased in eight bands so that no
        // edge shows: the logo's side dark, the lower part dissolving into the page
        // towards the bottom, a little shade under the top line.
        const auto fade = [&](ImVec2 min, ImVec2 max, float from, float to, bool across) {
            constexpr int bands = 8;
            const auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
            for (int i = 0; i < bands; ++i)
            {
                const float t0 = float(i) / bands, t1 = float(i + 1) / bands;
                const ImU32 a = Col(color::window, from + (to - from) * ease(t0));
                const ImU32 b = Col(color::window, from + (to - from) * ease(t1));
                if (across)
                    draw->AddRectFilledMultiColor({min.x + (max.x - min.x) * t0, min.y},
                                                  {min.x + (max.x - min.x) * t1, max.y}, a, b, b, a);
                else
                    draw->AddRectFilledMultiColor({min.x, min.y + (max.y - min.y) * t0},
                                                  {max.x, min.y + (max.y - min.y) * t1}, a, a, b, b);
            }
        };
        const float dark = origin.x + size.x * 0.18f;
        draw->AddRectFilled(origin, {dark, art_max.y}, Col(color::window, 0.94f));
        fade({dark, origin.y}, {origin.x + size.x * 0.66f, art_max.y}, 0.94f, 0.0f, true);
        fade({origin.x, origin.y + art * 0.46f}, {art_max.x, art_max.y - Dp(8)}, 0.0f, 1.0f, false);
        draw->AddRectFilled({origin.x, art_max.y - Dp(8)}, art_max, Col(color::window));
        fade(origin, {art_max.x, origin.y + Dp(90)}, 0.35f, 0.0f, false);

        // A soft glow from the logo's lit ball while the sparks crackle.
        const ImVec2 ball{origin.x + pad - Dp(8) + logo * logo_aspect_ * 0.852f, y + logo * 0.232f};
        const float glow = 0.006f * Sizzle();
        for (int i = glow > 0.0f ? 20 : 0; i >= 1; --i)
            draw->AddCircleFilled(ball, logo * 0.055f * float(i), Col(color::logo, glow), 48);
        DrawLogo(draw, {origin.x + pad - Dp(8), y}, logo);
        y += logo + title_gap;
        const ImU32 soft = Col(color::soft);
        const std::size_t space = one_line ? std::string::npos : break_at;
        if (!before.empty()) DrawLabelShadowed(draw, fonts.heading, {left, y}, soft, before.c_str(), 1.2f);
        if (named)
            for (const float heavier : {0.0f, Dp(0.8f)})
                DrawTracked(draw, fonts.heading, {left + before_width + heavier, y}, IM_COL32_WHITE, game.c_str(),
                            game_tracking);
        DrawLabelShadowed(draw, fonts.heading, {left + before_width + game_width, y}, soft,
                          rest.substr(0, space).c_str(), 1.2f);
        if (space != std::string::npos)
            DrawLabelShadowed(draw, fonts.heading, {left, y + FontSize(fonts.heading) + Dp(2)}, soft,
                              rest.c_str() + space + 1, 1.2f);
        DrawUpdateBar(origin, size.x, Dp(37.5f));
        // How many play online, opposite the update controls (as tall, on their line).
        DrawPlayersOnline(left, origin.y + Dp(18), Dp(38));

        // The Play button and, at its left, the status.
        ImGui::SetCursorScreenPos({button_x, button_y});
        if (PlayButton("play", texts::T("launcher.play.button"), {button_width, button},
                       blocker.empty() && !start_after_sign_in_))
            Play(quit);
        nav_play_ = blocker.empty() ? LastNavTarget() : NavTarget{};
        if (!blocker.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", blocker.c_str());
        DrawPlayStatus(blocker, status_right, bottom, left);
        if (ranked) DrawRankedSlot({cards_left, ranked_y}, cards_width);
        DrawPlayCards(cards, {cards_left, cards_bottom}, cards_width);

        // The server's message under the top line, as wide as the page (in a
        // wide window no wider than a line reads well).
        if (message) ServerMessageBanner({left, top}, std::min(right - left, Dp(900)));
        else
            message_height_ = 0.0f;
    }

    // A box over the Play button that opens a page in the browser.
    struct PlayCard
    {
        const char* id;
        Icon icon;
        std::string title;
        std::string text; // what is there, on up to two lines
        std::string url;
    };
    static constexpr float kCardHeight = 72.0f, kCardPitch = 84.0f, kCardNarrowest = 220.0f;

    // The cards from the top down, the most important one first: at most
    // `room` of them. Events and the season belong here too.
    std::vector<PlayCard> PlayCards(std::size_t room) const
    {
        std::vector<PlayCard> cards;
        cards.push_back({"quick_guide", Icon::Bulb, texts::T("launcher.play.cards.quick_guide.title"),
                         texts::T("launcher.play.cards.quick_guide.text"), platform::kQuickGuide});
        cards.push_back({"manual", Icon::Clipboard, texts::T("launcher.play.cards.manual.title"),
                         texts::T("launcher.play.cards.manual.text"), platform::kManual});
        if (cards.size() > room) cards.resize(room);
        return cards;
    }

    // The cards, the last one's bottom left corner at `foot`.
    void DrawPlayCards(const std::vector<PlayCard>& cards, ImVec2 foot, float width)
    {
        ImGui::PushID("play_cards");
        ImVec2 pos{std::floor(foot.x),
                   std::floor(foot.y - Dp(kCardHeight) - Dp(kCardPitch) * std::max(float(cards.size()) - 1.0f, 0.0f))};
        for (const auto& card : cards)
        {
            ImGui::SetCursorScreenPos(pos);
            if (LinkCard(card.id, card.icon, card.title.c_str(), card.text.c_str(), {width, Dp(kCardHeight)}))
                SDL_OpenURL(card.url.c_str());
            pos.y += Dp(kCardPitch);
        }
        ImGui::PopID();
    }

    // Something to know before playing, beside the Play button: a strip that
    // opens the page where it is changed.
    struct StatusNote
    {
        Icon icon;
        ImVec4 tint;
        bool alert;            // a warning: the text takes the tint, the icon is dark
        std::string text;      // what is so
        std::string secondary; // what follows from it; left out when the strip would be too wide
        std::string tooltip;
        int page; // the page it opens, -1 for none
    };

    // A note's strip at most `max_width` wide: its text (elided when needed),
    // whether the secondary part fits too, and its width.
    struct StripLayout
    {
        std::string text;
        std::string secondary; // empty when left out
        float width = 0.0f;
    };
    static constexpr float kStripHeight = 28.0f, kStripPitch = 34.0f, kStripLean = 7.0f, kStripTile = 34.0f;
    StripLayout MeasureStrip(const StatusNote& note, float max_width) const
    {
        ImFont* font = CurrentFonts().caption;
        const float sides = Dp(44.5f) + Dp(note.page >= 0 ? 33.5f : 13.5f);
        const float room = std::max(Dp(40), max_width - sides);
        const std::string secondary = note.secondary.empty() ? std::string() : "  \xC2\xB7  " + note.secondary;
        const bool both = !secondary.empty() && TextSize(font, (note.text + secondary).c_str()).x <= room;
        StripLayout layout{Elide(font, note.text, room), both ? secondary : std::string(), 0.0f};
        layout.width = std::ceil(sides + TextSize(font, (layout.text + layout.secondary).c_str()).x);
        return layout;
    }

    // At the cursor: the icon's tile, the text, and a chevron when it opens a
    // page; true when clicked.
    bool StatusStrip(const char* id, const StatusNote& note, const StripLayout& layout)
    {
        ImFont* font = CurrentFonts().caption;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImVec2 size{layout.width, Dp(kStripHeight)};
        const bool pressed = ClickArea(id, size);
        const bool hovered = ImGui::IsItemHovered();
        const float hover = Animate(ImGui::GetItemID(), hovered, 12.0f);
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 max{pos.x + size.x, pos.y + size.y};
        const float middle = pos.y + size.y * 0.5f, lean = Dp(kStripLean), tile = Dp(kStripTile);
        FillLeaning(draw, {pos.x + tile - lean, pos.y}, max, Col(Mix(color::card, color::raised, hover)), lean);
        FillLeaning(draw, pos, {pos.x + tile, max.y}, Col(note.tint), lean);
        DrawIcon(draw, note.icon, {pos.x + tile * 0.5f, middle}, Dp(14), Col(note.alert ? color::window : color::text));
        const ImVec2 text{pos.x + Dp(44.5f), std::floor(middle - FontSize(font) * 0.49f)};
        DrawLabel(draw, font, text, Col(note.alert ? note.tint : color::text), layout.text.c_str());
        if (!layout.secondary.empty())
            DrawLabel(draw, font, {text.x + TextSize(font, layout.text.c_str()).x, text.y},
                      Col(Mix(color::muted, color::soft, hover)), layout.secondary.c_str());
        if (note.page >= 0)
            DrawChevron(draw, {max.x - Dp(20) + Dp(2) * hover, middle}, Dp(10),
                        Col(Mix(color::muted, color::text, hover)));
        if (hovered) ImGui::SetTooltip("%s", note.tooltip.c_str());
        return pressed;
    }

    // Left of the Play button, ending on its bottom line (its right edge at
    // `right`, its bottom at `bottom`, never left of `leftmost`): what keeps
    // the game from starting, if anything, and under that what to know first,
    // a strip each that opens its page: the image it starts, a controller that is not connected and who
    // plays instead, the gameplay tweaks that are on. Returns its top left
    // corner; `paint` false only measures.
    ImVec2 DrawPlayStatus(const std::string& blocker, float right, float bottom, float leftmost, bool paint = true)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        ImVec4 tint = color::success;
        Icon icon = Icon::Check;
        bool spinner = false;
        std::string headline; // none when ready: the button says it
        std::string detail;
        const bool missing = !PinnedMissing().empty() && !disc_check_.Busy() && !search_.Busy();
        if (disc_check_.Busy() || search_.Busy())
        {
            tint = color::info;
            icon = Icon::None;
            spinner = true;
            headline = search_.Busy() ? texts::T("launcher.play.status.searching")
                                  : texts::T("launcher.play.status.checking");
            detail = search_.Busy() ? texts::T("launcher.play.status.searching_where")
                                : texts::T("launcher.play.status.checking_what");
        }
        else if (missing)
        {
            // Never another image instead: the player decides.
            tint = color::warning;
            icon = Icon::Warning;
            const auto info = PinnedInfo();
            headline = texts::T("launcher.play.status.missing");
            const std::string name = PathUtf8(PathFromUtf8(DiscSelection()).filename());
            detail = (info ? RegionRevision(*info) + "  \xC2\xB7  " : std::string())
                + (check_.folder_missing ? texts::T("launcher.play.status.drive_missing", {{"name", name}})
                                         : texts::T("launcher.play.status.file_missing", {{"name", name}}));
        }
        else if (!blocker.empty())
        {
            tint = DiscSelection().empty() ? color::info : color::warning;
            icon = DiscSelection().empty() ? Icon::Disc : Icon::Warning;
            headline = DiscSelection().empty() ? texts::T("launcher.play.status.choose_image")
                                               : texts::T("launcher.play.status.not_ready");
            detail = blocker;
        }
        // Play pressed: the game starts once the online sign-in is done.
        else if (start_after_sign_in_)
        {
            tint = color::info;
            icon = Icon::None;
            spinner = true;
            headline = texts::T("launcher.play.status.signing_in");
            detail = texts::T("launcher.play.status.signing_in_what");
        }
        const bool ready = !disc_check_.Busy() && !search_.Busy() && !missing && blocker.empty() && check_.info;
        std::vector<StatusNote> notes;
        if (blocker.empty())
        {
            // The image it starts, which the Game page changes.
            if (ready)
                notes.push_back({Icon::Pin, color::accent, false, RegionRevision(*check_.info),
                                 check_.info->game_id,
                                 ReleaseTitle(*check_.info) + "\n" + PathUtf8(PathFromUtf8(DiscSelection()).filename()),
                                 PageGame});
            // A player's controller that is not connected, and who plays instead.
            const auto lineup = StartLineup();
            const auto brief = MissingControllersBrief(draft_.players, lineup);
            if (!brief.missing.empty())
            {
                const auto missing_count = std::count(lineup.missing.begin(), lineup.missing.end(), true);
                notes.push_back({Icon::Gamepad, color::warning, true, brief.missing, brief.instead,
                                 MissingControllersNote(draft_.players, lineup) + "\n"
                                     + texts::Count("launcher.play.notes.connect_controllers", missing_count),
                                 -1});
            }
            // Gameplay tweaks change the original game: never silently (the
            // development switch for the menus changes no gameplay).
            std::string names;
            int count = 0;
            for (std::size_t n = 0; n < kGameTweaks.size(); ++n)
                if (draft_.tweaks[n] && kGameTweaks[n].tweak != GameTweak::OverrideRetailMenus)
                {
                    names += std::string("\n\xE2\x80\xA2 ") + texts::TweakName(kGameTweaks[n]);
                    ++count;
                }
            if (count)
                notes.push_back({Icon::Sliders, color::accent, false,
                                 texts::Count("launcher.play.notes.tweaks_on", count), "",
                                 texts::T("launcher.play.notes.tweaks_on_list") + names, -1});
        }
        // The strips under each other, right-aligned, and over them (unless
        // ready) a box with the headline and its detail, at most `most` wide.
        const float most = std::max(Dp(160), std::min(right - leftmost, Dp(460)));
        const float inset = Dp(46), pad = Dp(14);
        const float caption = FontSize(fonts.caption), wrap = most - inset - pad;
        const bool quiet = blocker.empty() && !disc_check_.Busy() && !search_.Busy() && !missing
            && !start_after_sign_in_;
        std::vector<StripLayout> strips;
        float width = 0.0f, strips_height = 0.0f;
        for (const auto& note : notes)
        {
            strips.push_back(MeasureStrip(note, most));
            width = std::max(width, strips.back().width);
            strips_height += Dp(kStripPitch);
        }
        if (!notes.empty()) strips_height -= Dp(kStripPitch - kStripHeight);
        const auto actions = missing ? MissingImageActions() : std::vector<MissingAction>{};
        const float actions_height = missing ? DrawMissingActions(actions, {}, most, false) : 0.0f;
        ImVec2 box{};
        if (!quiet)
        {
            const ImVec2 detail_size =
                detail.empty() ? ImVec2{} : fonts.caption->CalcTextSizeA(caption, FLT_MAX, wrap, detail.c_str());
            box.x = std::min(most, inset + std::max(TextSize(fonts.label, headline.c_str()).x, detail_size.x) + pad);
            box.y = Dp(12) + FontSize(fonts.label) + (detail.empty() ? 0.0f : Dp(3) + detail_size.y) + Dp(12);
            if (missing) box = {most, box.y + actions_height};
            width = std::max(width, box.x);
        }
        const float gap = quiet || notes.empty() ? 0.0f : Dp(kStripPitch - kStripHeight);
        const ImVec2 pos{std::floor(right - width), std::floor(bottom - Dp(1) - strips_height - gap - box.y)};
        if (!paint) return pos;

        if (!quiet)
        {
            const ImVec2 at{std::floor(right - box.x), pos.y};
            draw->AddRectFilled(at, {right, at.y + box.y}, Col(color::card));
            draw->AddRectFilled(at, {at.x + Dp(4), at.y + box.y}, Col(tint));
            const ImVec2 text{at.x + inset, at.y + Dp(12)};
            const ImVec2 mark{at.x + Dp(26), text.y + FontSize(fonts.label) * 0.5f};
            if (spinner) Spinner(mark, Dp(8), Col(tint));
            else DrawIcon(draw, icon, mark, Dp(18), Col(tint));
            DrawLabel(draw, fonts.label, text, Col(color::text), headline.c_str());
            if (!detail.empty())
                draw->AddText(fonts.caption, caption, {text.x, text.y + FontSize(fonts.label) + Dp(3)},
                              Col(color::soft),
                              detail.c_str(), nullptr, wrap);
            if (missing)
                DrawMissingActions(actions, {at.x + Dp(12), at.y + box.y - actions_height - Dp(4)}, most, true);
        }
        float y = std::floor(bottom - Dp(1) - strips_height);
        ImGui::PushID("play_status");
        for (std::size_t i = 0; i < notes.size(); ++i, y += Dp(kStripPitch))
        {
            ImGui::SetCursorScreenPos({std::floor(right - strips[i].width), y});
            ImGui::PushID(int(i));
            if (StatusStrip("##note", notes[i], strips[i]) && notes[i].page >= 0) page_ = notes[i].page;
            ImGui::PopID();
        }
        ImGui::PopID();
        return pos;
    }

    // What to do about a game image that has gone: locate it, use a copy of
    // the same release from the game folder, or choose another image.
    struct MissingAction
    {
        const char* label;
        Icon icon;
        bool enabled;
        std::string tooltip;
        std::function<void()> run;
    };
    std::vector<MissingAction> MissingImageActions()
    {
        std::vector<MissingAction> actions;
        actions.push_back({texts::T("launcher.play.missing.locate"), Icon::Folder, !DialogActive(),
                           texts::T("launcher.play.missing.locate_about"), [this] { Locate(); }});
        const auto info = PinnedInfo();
        const auto copies = info ? SameRelease(library_, info->game_id, info->revision, PathFromUtf8(DiscSelection()))
                                 : std::vector<const LibraryImage*>{};
        if (!copies.empty())
        {
            const auto& copy = *copies.front();
            actions.push_back({texts::T("launcher.play.missing.use_copy"), Icon::Check, true,
                               texts::T("launcher.play.missing.use_copy_about",
                                        {{"release", RegionRevision(copy.probe.info)}, {"path", PathUtf8(copy.path)}}),
                               [this, path = copy.path, info = copy.probe.info, size = copy.size] {
                                   UseImage(path, info, size);
                               }});
        }
        actions.push_back({texts::T("launcher.play.missing.choose_another"), Icon::Disc, true,
                           texts::T("launcher.play.missing.choose_another_about"), [this] { page_ = PageGame; }});
        return actions;
    }

    // Their buttons from `at`, wrapped within `width`; returns their height
    // (`paint` false only measures).
    float DrawMissingActions(const std::vector<MissingAction>& actions, ImVec2 at, float width, bool paint)
    {
        const float height = Dp(32), gap = Dp(4);
        ImVec2 place{};
        ImGui::PushID("missing_image");
        for (const auto& action : actions)
        {
            const float wide = ButtonWidth(action.label, action.icon, height);
            if (place.x > 0.0f && place.x + wide > width - Dp(16)) place = {0.0f, place.y + height + Dp(2)};
            if (paint)
            {
                ImGui::SetCursorScreenPos({at.x + place.x, at.y + place.y});
                if (GhostButton(action.label, action.label, {wide, height}, action.enabled, action.icon)) action.run();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", action.tooltip.c_str());
            }
            place.x += wide + gap;
        }
        ImGui::PopID();
        return place.y + height;
    }

    bool DialogActive() const
    {
        std::lock_guard<std::mutex> lock(dialog_->mutex);
        return dialog_->active;
    }

    // Browse for the pinned image where it is now, starting in its old folder
    // (or the nearest folder above it that is still there).
    void Locate() { Browse(ExistingFolder(PathFromUtf8(DiscSelection()).parent_path())); }

    void DrawBottomBar(ImVec2 origin, ImVec2 size, bool& quit)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, Col(color::bar));
        draw->AddRectFilled(origin, {origin.x + size.x, origin.y + std::max(1.0f, Dp(1))}, Col(color::line, 0.8f));
        const float button_h = Dp(40), gap = Dp(16);
        const float button_y = std::floor(origin.y + (size.y - button_h) * 0.5f) + Dp(1);

        // Right-aligned actions: Revert, Save, Play.
        float x = origin.x + size.x - Dp(30) + gap;
        const auto place = [&](const char* label, Icon icon, float least) {
            const ImVec2 button{std::max(Dp(least), ButtonWidth(label, icon, button_h)), button_h};
            x -= gap + button.x;
            ImGui::SetCursorScreenPos({x, button_y});
            return button;
        };
        if (page_ != PagePlay)
        {
            const char* play = texts::T("launcher.bottom_bar.play");
            const std::string blocker = PlayBlocker();
            if (PrimaryButton("bar_play", play, place(play, Icon::Play, 124), blocker.empty() && !start_after_sign_in_,
                              Icon::Play))
                Play(quit);
            if (!blocker.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", blocker.c_str());
        }
        const char* save = dirty_ ? texts::T("launcher.bottom_bar.save") : texts::T("launcher.bottom_bar.saved");
        if (PrimaryButton("save", save, place(save, Icon::None, 106), config_ok_ && (dirty_ || !file_.exists))) Save();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s",
                              texts::T("launcher.bottom_bar.save_about", {{"path", PathUtf8(file_.path)}}).c_str());
        // (In a small window Revert's icon alone, so the message keeps its room.)
        const char* revert = size.x < Dp(700) ? "" : texts::T("launcher.bottom_bar.revert");
        if (PrimaryButton("revert", revert, place(revert, Icon::Undo, *revert ? 124.0f : 0.0f), true, Icon::Undo)) Reload();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("launcher.bottom_bar.revert_about"));
        // The welcome guide again, as an icon beside the settings' actions.
        if (!welcome_.empty())
        {
            x -= Dp(15) + button_h;
            ImGui::SetCursorScreenPos({x, button_y});
            if (GhostButton("welcome", "", {button_h, button_h}, true, Icon::Bulb)) welcome_pending_ = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("launcher.bottom_bar.welcome_guide"));
        }
        const float text_x = origin.x + Dp(57);
        float right = x - Dp(16);
        const char* unsaved = texts::T("launcher.bottom_bar.unsaved");
        if (const float chip = TextSize(fonts.caption, unsaved).x + Dp(20); dirty_ && right - chip - text_x > Dp(120))
        {
            right -= chip;
            ImGui::SetCursorScreenPos({right, origin.y + (size.y - Dp(26)) * 0.5f});
            Chip(unsaved, color::warning);
            right -= Dp(14);
        }

        // Status message on the left.
        ImVec4 tint = color::soft;
        Icon icon = Icon::Info;
        switch (notice_kind_)
        {
        case NoticeKind::Success: tint = color::success; icon = Icon::Check; break;
        case NoticeKind::Warning: tint = color::warning; icon = Icon::Warning; break;
        case NoticeKind::Error: tint = color::danger; icon = Icon::Error; break;
        default: break;
        }
        const float center = origin.y + size.y * 0.5f;
        DrawIcon(draw, icon, {origin.x + Dp(37.5f), center}, Dp(17), Col(tint));
        const float limit = std::max(Dp(60), right - text_x);
        const ImVec2 text = TextSize(fonts.body, notice_.c_str());
        DrawLabel(draw, fonts.body, {text_x, center - text.y * 0.5f},
                  Col(notice_kind_ == NoticeKind::Info ? color::soft : Mix(tint, color::text, 0.35f)),
                  Elide(fonts.body, notice_, limit).c_str());
        ImGui::SetCursorScreenPos({text_x, center - text.y * 0.5f});
        ImGui::InvisibleButton("##notice", {std::min(text.x, limit), text.y});
        if (text.x > limit && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", notice_.c_str());
    }

    // Shown once after a check finds a readable but unsupported image: the
    // pinned one, or one chosen to be pinned (which then is not).
    void DrawRegionPrompt()
    {
        if (region_prompt_)
        {
            ImGui::OpenPopup("Unsupported version");
            region_prompt_ = false;
        }
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({Dp(520), 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Unsupported version"))
        {
            SectionTitle(texts::T("launcher.region_prompt.title"));
            ImGui::Dummy({0, Dp(4)});
            TextWrappedColored(fonts.body, color::muted, UnplayableReason(region_prompt_info_).c_str());
            ImGui::Dummy({0, Dp(4)});
            const std::string runs =
                texts::T("launcher.region_prompt.releases", {{"releases", PlayableReleasesText()}});
            TextWrappedColored(fonts.body, color::text, runs.c_str());
            ImGui::Dummy({0, Dp(10)});
            if (PrimaryButton("region_ok", texts::T("launcher.region_prompt.ok"), MinSize{Dp(120, 42)}, true)
                || CancelPressed()
                || ImGui::IsKeyPressed(ImGuiKey_Enter))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // Why the game came back instead of showing a replay or a match.
    void DrawNotShown()
    {
        if (not_shown_.empty()) return;
        if (!DialogOpen()) ImGui::OpenPopup("Not shown"); // again after one that took its place
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({Dp(520), 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Not shown"))
        {
            SectionTitle(texts::T("launcher.replay.not_shown"));
            ImGui::Dummy({0, Dp(4)});
            TextWrappedColored(fonts.body, color::text, not_shown_.c_str());
            ImGui::Dummy({0, Dp(10)});
            if (PrimaryButton("not_shown_ok", texts::T("launcher.region_prompt.ok"), MinSize{Dp(120, 42)}, true)
                || CancelPressed()
                || ImGui::IsKeyPressed(ImGuiKey_Enter))
            {
                ImGui::CloseCurrentPopup();
                not_shown_.clear();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    void DrawPlayPrompt(bool& quit)
    {
        if (play_prompt_)
        {
            ImGui::OpenPopup("Start with changes?");
            play_prompt_ = false;
        }
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Start with changes?"))
        {
            SectionTitle(texts::T("launcher.play_prompt.title"));
            TextColored(fonts.body, color::muted, texts::T("launcher.play_prompt.unsaved"));
            ImGui::Dummy({0, Dp(8)});
            if (PrimaryButton("save_play", texts::T("launcher.play_prompt.save_play"), MinSize{Dp(170, 42)}, true,
                              Icon::Play))
            {
                ImGui::CloseCurrentPopup();
                if (Save() && StartBlocker().empty()) Start(quit);
                pending_replay_.reset(); // a replay that did not start is not kept for the next Play
            }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("discard_play", texts::T("launcher.play_prompt.discard_play"), MinSize{Dp(170, 42)}))
            {
                ImGui::CloseCurrentPopup();
                // Back to the saved settings; start only if they can still play.
                Reload();
                if (config_ok_ && StartBlocker().empty()) Start(quit);
                else
                    Notice(texts::T("launcher.play_prompt.not_started",
                                    {{"reason", config_ok_ ? StartBlocker() : std::string(texts::T("launcher.play_prompt.settings_problem"))}}),
                           NoticeKind::Warning);
                pending_replay_.reset();
            }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("cancel_play", texts::T("launcher.play_prompt.cancel"), MinSize{Dp(100, 42)})
                || CancelPressed())
            {
                ImGui::CloseCurrentPopup();
                pending_replay_.reset();
            }
            ImGui::EndPopup();
        }
        // Another dialog closed the question unanswered (ImGui keeps one modal
        // at a time): its replay doesn't wait for the next Play.
        else if (ReplayReady() && !play_prompt_)
            pending_replay_.reset();
        ImGui::PopStyleVar();
    }

    // Play while a texture pack downloads: later, or now with the rest of it afterwards.
    void DrawDownloadPrompt(bool& quit)
    {
        if (std::exchange(download_prompt_, false)) ImGui::OpenPopup("Still downloading?");
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({std::min(Dp(500), ImGui::GetMainViewport()->Size.x - Dp(48)), 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Still downloading?"))
        {
            SectionTitle(texts::T("settings.gameplay.mods.download.play_title"));
            TextWrappedColored(fonts.body, color::muted, texts::T("settings.gameplay.mods.download.play_about"));
            ImGui::Dummy({0, Dp(8)});
            if (PrimaryButton("download_wait", texts::T("settings.gameplay.mods.download.play_wait"), MinSize{Dp(150, 42)},
                              true, Icon::Download)
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::SetItemDefaultFocus();
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("download_play", texts::T("settings.gameplay.mods.download.play_now"),
                                MinSize{Dp(130, 42)}, true, Icon::Play))
            {
                ImGui::CloseCurrentPopup();
                play_over_download_ = true;
                Play(quit);
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    void DrawClosePrompt(bool& quit)
    {
        if (close_requested_)
        {
            if (!dirty_) quit = true;
            else ImGui::OpenPopup("Save changes?");
            close_requested_ = false;
        }
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Save changes?"))
        {
            SectionTitle(texts::T("launcher.close_prompt.title"));
            TextColored(fonts.body, color::muted, texts::T("launcher.close_prompt.unsaved"));
            ImGui::Dummy({0, Dp(8)});
            if (PrimaryButton("save_close", texts::T("launcher.close_prompt.save_close"), MinSize{Dp(170, 42)}, true))
            { if (Save()) quit = true; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("discard", texts::T("launcher.close_prompt.discard"), MinSize{Dp(110, 42)}))
            { quit = true; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("cancel", texts::T("launcher.close_prompt.cancel"), MinSize{Dp(100, 42)})
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // -------------------------------------------------------------- pages
    // The game itself: its images, its language and its saves.
    void GamePage()
    {
        PageHeader(texts::T("launcher.game.title"), texts::T("launcher.game.about"));
        if (options_.launch.disc)
        {
            Chip(texts::T("launcher.game.command_line"), color::info, Icon::Info);
            ImGui::Dummy({0, Dp(2)});
        }

        GameImagesCard();

        BeginCard("##language", texts::T("launcher.game.language.title"), texts::T("launcher.game.language.about"),
                  Icon::Globe);
        if (BeginRows("##language_rows"))
        {
            Row(texts::T("launcher.game.language.text_language"),
                texts::T("launcher.game.language.text_language_about"));
            LanguageControl();
            EndRows();
        }
        EndCard();

        SaveDataCard();
    }

    // How the game opens and what draws it. The picture's own settings (VSync,
    // frame rate, picture style...) change while the game runs, in its
    // OPTIONS > SETTINGS > DISPLAY.
    void GraphicsPage()
    {
        PageHeader(texts::T("launcher.graphics.title"), texts::T("launcher.graphics.about"));
        if (options_.launch.size || options_.launch.fullscreen || options_.launch.aspect || options_.launch.frame_rate)
        {
            Chip(texts::T("launcher.game.command_line"), color::info, Icon::Info);
            ImGui::Dummy({0, Dp(2)});
        }
        ScreenCard();
        RendererCard();
    }

    // What the game opens with: the window's size, the fullscreen resolution,
    // the display and the antialiasing.
    void ScreenCard()
    {
        BeginCard("##screen", texts::T("launcher.graphics.screen.title"), texts::T("launcher.graphics.screen.about"),
                  Icon::Display);
        if (BeginRows("##screen_rows"))
        {
            Row(texts::T("launcher.graphics.screen.window_size.name"),
                draft_.remember_window ? texts::T("launcher.graphics.screen.window_size.about_remembered")
                                       : texts::T("launcher.graphics.screen.window_size.about"));
            WindowSizeControl();
            Row(texts::T("launcher.graphics.screen.fullscreen_resolution.name"),
                texts::T("launcher.graphics.screen.fullscreen_resolution.about"));
            FullscreenResolutionControl();
            if (displays_.size() > 1 || draft_.monitor > 0)
            {
                Row(texts::T("launcher.graphics.screen.display.name"),
                    texts::T("launcher.graphics.screen.display.about"));
                DisplayChoice();
            }
            Row(texts::T("launcher.graphics.screen.antialiasing.name"),
                texts::T("launcher.graphics.screen.antialiasing.about"));
            AntialiasingKindChoice();
            EndRows();
        }
        EndCard();
    }

    // What draws the game: the graphics API (a choice on Windows only), the
    // graphics card (macOS has one) and the shaders compiled for them. What
    // helps when the game does not start or shows glitches.
    void RendererCard()
    {
        BeginCard("##renderer", texts::T("launcher.graphics.renderer.title"),
                  texts::T("launcher.graphics.renderer.about"), Icon::Layers);
        if (BeginRows("##renderer_rows"))
        {
#if defined(_WIN32)
            // Automatic is its own choice: only it may switch to DirectX 12.
            Row(texts::T("launcher.graphics.api.name"), texts::T("launcher.graphics.api.about"));
            const char* automatic = texts::T("launcher.graphics.api.automatic");
            const char* preview = draft_.backend == "auto" ? automatic : texts::T("launcher.graphics.api.choose");
            for (const auto& choice : kGraphicsBackends)
                if (draft_.backend == choice.value) preview = choice.label;
            ImGui::SetNextItemWidth(-1);
            if (BeginCombo("##graphics_api", preview))
            {
                if (ImGui::Selectable(StableLabel(automatic, "auto").c_str(), draft_.backend == "auto"))
                { draft_.backend = "auto"; dirty_ = true; }
                for (const auto& choice : kGraphicsBackends)
                    if (ImGui::Selectable(choice.label, draft_.backend == choice.value))
                    { draft_.backend = choice.value; dirty_ = true; }
                ImGui::EndCombo();
            }
#endif
#if !defined(__APPLE__)
            GraphicsCardRow();
#endif
            Row(texts::T("launcher.graphics.shader_cache.name"), texts::T("launcher.graphics.shader_cache.about"));
            if (SecondaryButton("clear_shader_cache", texts::T("launcher.graphics.shader_cache.clear"),
                                {ImGui::GetContentRegionAvail().x, Dp(40)}, true, Icon::Refresh))
            {
                try
                {
                    const auto cleared = platform::ClearShaderCache(platform::ShaderCacheDirectory(base_));
                    Notice(cleared.removed_files ? texts::T("launcher.graphics.shader_cache.cleared")
                                                 : texts::T("launcher.graphics.shader_cache.empty"),
                           NoticeKind::Success);
                }
                catch (const std::exception& error) { Notice(error.what(), NoticeKind::Error); }
            }
            EndRows();
        }
        EndCard();
    }

    // Advanced -> Menu language ([interface] language): Automatic or one of
    // the languages of assets/lang, each by its own name. The launcher changes
    // to it at once.
    void MenuLanguageControl()
    {
        const char* automatic = texts::T("settings.advanced.interface.menu_language.automatic");
        const auto named = [this](const std::string& code) -> const texts::LanguageChoice* {
            for (const auto& choice : menu_languages_)
                if (choice.code == code) return &choice;
            return nullptr;
        };
        const auto* chosen = named(draft_.interface_language);
        const std::string preview = draft_.interface_language == "auto" ? std::string(automatic)
            : chosen                                                     ? chosen->name
                                                                         : draft_.interface_language;
        std::string picked;
        ImGui::SetNextItemWidth(-1);
        if (BeginCombo("##menu_language", preview.c_str()))
        {
            if (ImGui::Selectable((std::string(automatic) + "###auto").c_str(), draft_.interface_language == "auto"))
                picked = "auto";
            for (const auto& choice : menu_languages_)
                if (ImGui::Selectable((choice.name + "###" + choice.code).c_str(),
                                      choice.code == draft_.interface_language))
                    picked = choice.code;
            ImGui::EndCombo();
        }
        if (!picked.empty() && picked != draft_.interface_language)
        {
            draft_.interface_language = picked;
            dirty_ = true;
            LoadTexts();
        }
        const auto& fonts = CurrentFonts();
        if (draft_.interface_language == "auto")
        {
            const auto* found = named(texts::Language());
            const std::string text = texts::T("settings.advanced.interface.menu_language.automatic_is",
                                              {{"language", found ? found->name : texts::Language()}});
            TextWrappedColored(fonts.caption, color::muted, text.c_str());
        }
        else if (!named(draft_.interface_language))
        {
            const std::string text =
                texts::T("settings.advanced.interface.menu_language.missing", {{"language", draft_.interface_language}});
            TextWrappedColored(fonts.caption, color::warning, text.c_str());
        }
    }

    // Where the game keeps its Wii storage, and importing a save from Dolphin.
    void SaveDataCard()
    {
        const auto& fonts = CurrentFonts();
        BeginCard("##data", texts::T("launcher.game.saves.title"), texts::T("launcher.game.saves.about"), Icon::Folder);
        bool browsing;
        { std::lock_guard<std::mutex> lock(folder_dialog_->mutex); browsing = folder_dialog_->active; }
        const float buttons = Dp(118) + Dp(10) + Dp(118);
        const std::string default_folder = PathUtf8(DefaultSaveFolder(base_));
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - buttons - Dp(10));
        const std::string hint = texts::T("launcher.game.saves.default_hint", {{"folder", default_folder}});
        if (ImGui::InputTextWithHint("##save_folder", hint.c_str(), &draft_.save_folder)) dirty_ = true;
        ImGui::SameLine(0, Dp(10));
        if (SecondaryButton("browse_saves", texts::T("launcher.game.saves.browse"), {Dp(118), ImGui::GetFrameHeight()},
                            !browsing && config_ok_, Icon::Folder))
            BrowseFolder(FolderPurpose::SaveFolder);
        ImGui::SameLine(0, Dp(10));
        if (SecondaryButton("default_saves", texts::T("launcher.game.saves.default"),
                            {Dp(118), ImGui::GetFrameHeight()}, config_ok_ && !draft_.save_folder.empty(),
                            Icon::Refresh))
        {
            draft_.save_folder.clear();
            dirty_ = true;
        }
        if (draft_.save_folder != file_.settings.save_folder)
        {
            ImGui::Dummy({0, Dp(2)});
            TextWrappedColored(fonts.caption, color::warning, texts::T("launcher.game.saves.new_folder"));
        }

        const fs::path folder = SaveFolder();
        if (BeginRows("##data_rows"))
        {
            const std::string path = PathUtf8(folder);
            Row(texts::T("launcher.game.saves.folder_in_use"), path.c_str());
            if (SecondaryButton("open_data", texts::T("launcher.game.saves.open_folder"),
                                {ImGui::GetContentRegionAvail().x, Dp(40)}, fs::exists(folder), Icon::Folder))
                OpenPath(folder);
            if (!fs::exists(folder) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", texts::T("launcher.game.saves.created_later"));

            const auto found = mscharged::platform::FindDolphinSaves(Release().title_id);
            const std::string description = found.empty()
                ? std::string(texts::T("launcher.game.saves.import_about"))
                : texts::T("launcher.game.saves.import_found", {{"path", PathUtf8(found.front())}});
            Row(texts::T("launcher.game.saves.import"), description.c_str());
            const float width = ImGui::GetContentRegionAvail().x;
            if (!found.empty())
            {
                if (SecondaryButton("import_dolphin", texts::T("launcher.game.saves.import_dolphin"), {width, Dp(40)},
                                    config_ok_, Icon::Copy))
                    AskImport(found.front(), ImportKind::Save);
                ImGui::Dummy({0, Dp(2)});
            }
            if (SecondaryButton("import_choose",
                                found.empty() ? texts::T("launcher.game.saves.choose_folder")
                                              : texts::T("launcher.game.saves.choose_another_folder"),
                                {width, Dp(40)}, !browsing && config_ok_, Icon::Folder))
                BrowseFolder(FolderPurpose::DolphinSave);
            EndRows();
        }
        EndCard();
    }

    // ------------------------------------------------------------- Mii heads
    // The Miis' heads: the game image's Mii parts read and heads drawn on a
    // worker (MiiFaces), shown as SDL textures.
    void StartMiiFaces()
    {
        MiiFaces::Hooks hooks;
        hooks.make = [renderer = renderer_](const platform::mii::RgbaImage& image) -> MiiFaces::Texture {
            SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                                     image.width, image.height);
            if (!texture) return nullptr;
            if (!SDL_UpdateTexture(texture, nullptr, image.pixels.data(), image.width * 4))
            {
                SDL_DestroyTexture(texture);
                return nullptr;
            }
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            return texture;
        };
        hooks.free = [](MiiFaces::Texture texture) { SDL_DestroyTexture(static_cast<SDL_Texture*>(texture)); };
        mii_faces_ = std::make_unique<MiiFaces>(std::move(hooks));
    }

    // Every frame, before drawing: the game image in use (its parts draw the
    // heads, read when the first head is asked for) and the heads drawn since.
    // An image without parts is logged once; its Miis keep their figures.
    void UpdateMiiFaces()
    {
        if (!mii_faces_) return;
        // Miis show on the Online pages only.
        if (OnlinePage(page_)) mii_faces_->SetImage(config_ok_ ? EffectiveLaunch().disc_path : fs::path());
        mii_faces_->Update();
        const bool failed = mii_faces_->PartsState() == MiiFaces::Parts::Failed;
        if (failed && !mii_faces_failed_)
            platform::SessionLogLine("Mii faces: the game image's Mii parts can't be read: " + mii_faces_->Error());
        mii_faces_failed_ = failed;
    }

    // The pixel size a head is drawn at for `size` window units: 64, 128 or
    // 256, whichever covers it on this display.
    static int HeadPixels(float size)
    {
        const float pixels = size * std::max(1.0f, ImGui::GetIO().DisplayFramebufferScale.x);
        return pixels <= 64.5f ? 64 : pixels <= 128.5f ? 128 : 256;
    }

    static ImTextureID TextureId(MiiFaces::Texture texture)
    {
        return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture));
    }

    // A Mii in a disc `size` wide: its head on its favourite colour, drawn
    // from its 74-byte record with the game image's Mii parts as the Wii draws
    // its Mii icons; until the head is drawn (or without the parts, or a
    // record) its figure on that colour.
    void DrawMii(ImDrawList* draw, ImVec2 center, float size, int favorite_color, const std::string& record,
                 int priority = 1)
    {
        const MiiFaces::Texture head = mii_faces_ && record.size() == platform::mii::kMiiRecordBytes
            ? mii_faces_->Head(record, {HeadPixels(size)}, priority)
            : nullptr;
        if (!head)
        {
            DrawMiiFigure(draw, center, size, favorite_color);
            return;
        }
        const float half = size * 0.5f;
        draw->AddImageRounded(TextureId(head), {center.x - half, center.y - half}, {center.x + half, center.y + half},
                              {0, 0}, {1, 1}, IM_COL32_WHITE, half);
        draw->AddCircle(center, half, Col(color::border), 0, Dp(1));
    }

    // ---------------------------------------------------------- competitive
    void StartCompetitive()
    {
        competitive_ = std::make_unique<CompetitiveService>(
            platform::ProfileSessionFile(DataFolder(base_), file_.path),
            platform::DiscordLinkFile(DataFolder(base_), file_.path));
        // The profile server trades the Discord SDK's tokens.
        discord_friends_ = std::make_unique<DiscordFriends>(
            base_, platform::DiscordLinkFile(DataFolder(base_), file_.path),
            [service = competitive_.get()](DiscordFriends::TradeRequest request,
                                           std::function<void(DiscordFriends::TradeResult)> done) {
                service->TradeDiscordToken(
                    std::move(request.code), std::move(request.verifier), std::move(request.redirect_uri),
                    std::move(request.refresh_token),
                    [done = std::move(done)](const platform::DiscordTokens& tokens, const std::string& error,
                                             bool refused) {
                        done({tokens.access_token, tokens.refresh_token, error, refused});
                    });
            });
    }

    // Every frame: the service follows online.profile_server (the settings
    // file's, the launcher never changes it); a new sign-in
    // opens its page in the browser, and a failure on the page is told.
    void UpdateCompetitive()
    {
        if (!competitive_) return;
        // What keeps this computer from playing a set (no game image, an
        // update it lacks...), for the buttons that would start one.
        set_blocker_ = SetBlocker(true);
        // The game this computer's sets play (the checked image's version).
        platform::ProfileService::SetPlayedGame(check_.info ? check_.info->game_id.substr(0, 4) : std::string());
        competitive_->SetServer(platform::ProfileServerAddress(draft_.profile_server).value_or(std::string()));
        competitive_status_ = competitive_->Snapshot();
        CheckOnlineGate();
        if (competitive_status_.state != CompetitiveService::State::SignedIn) signing_out_ = false;
        AdoptCodedMii();
        UpdateSignIns();
        UpdateRestore();
        UpdateProfileMaker();
        UpdateRenames();
        if (!capture_)
        {
            if (competitive_status_.state == CompetitiveService::State::SignedIn) RememberProfile();
            else if (competitive_status_.state == CompetitiveService::State::SignedOut) LookUpSaveMiis();
        }
        const auto& status = competitive_status_;
        if (status.sign_in != competitive_opened_)
        {
            competitive_opened_ = status.sign_in;
            if (!status.url.empty() && !capture_) SDL_OpenURL(status.url.c_str());
        }
        if (status.error_serial != competitive_errors_)
        {
            competitive_errors_ = status.error_serial;
            if (OnlinePage(page_) && !status.error.empty()) Notice(status.error, NoticeKind::Error);
        }
        // A challenge or set seen open that ends without a result: told once
        // as it ends.
        if (status.match && status.match->Open())
        {
            watched_match_ = status.match->id;
            watched_invite_ = status.match->state == "challenged";
        }
        else if (status.match && status.match->id == watched_match_)
        {
            watched_match_ = 0;
            const auto& match = *status.match;
            const std::string& them = match.opponent.name;
            const bool sent = match.side == "challenger";
            std::string text;
            if (match.state == "declined")
                text = sent ? texts::T("launcher.challenge.ended.declined", {{"name", them}}) : std::string();
            else if (match.state == "expired")
                text = sent ? texts::T("launcher.challenge.ended.no_answer", {{"name", them}})
                            : texts::T("launcher.challenge.ended.ran_out", {{"name", them}});
            else if (match.stage == "dissolved" || match.state == "dissolved")
                text = texts::T("launcher.challenge.ended.closed", {{"name", them}});
            else if (match.state == "cancelled")
                text = watched_invite_ && !sent ? texts::T("launcher.challenge.ended.withdrawn", {{"name", them}})
                                                : texts::T("launcher.challenge.ended.cancelled", {{"name", them}});
            if (!text.empty() && !capture_) Notice(text, NoticeKind::Info);
        }
        // A challenge to the player, and their challenge accepted (now their
        // Ready to play! is due): a chime, and the window flashes while it is
        // in the background. Once each.
        if (status.match && status.match->Open() && !capture_)
        {
            const auto& match = *status.match;
            const bool to_you = match.side == "challenged" && match.state == "challenged";
            // The set goes (the countdown starts); servers before sets: the
            // challenge accepted.
            const bool go = match.stage == "go"
                || (match.stage.empty() && match.side == "challenger" && match.state == "accepted");
            // (Not for a challenge accepted here: that Accept was just pressed.)
            const bool accepted_here = challenge_accepted_ == match.id;
            const std::int64_t alert = to_you ? match.id * 2 : go && !accepted_here ? GoKey(match) * 2 + 1 : 0;
            if (alert && alert != alerted_)
            {
                alerted_ = alert;
                Alert();
            }
        }
        UpdateSetPresence();
        UpdateDiscordFriends();
        // Both pressed Ready to play!: this launcher starts the set's game.
        // Both are ready: 3, 2, 1, then this launcher starts the set's game.
        // Each go once: a set that waited for both again and goes again
        // starts the games again.
        if (status.match && status.match->stage == "go" && GoKey(*status.match) != competitive_started_go_ && !capture_)
        {
            const std::int64_t key = GoKey(*status.match);
            const std::uint64_t now = SDL_GetTicks();
            if (countdown_go_ != key)
            {
                countdown_go_ = key;
                countdown_end_ = now + kSetCountdownMs;
            }
            if (now >= countdown_end_)
            {
                competitive_started_go_ = key;
                competitive_go_ = true;
            }
        }
        else if (!capture_)
            countdown_go_ = 0;
    }

    // A challenge's chime at the master volume (not when muted, nor with the
    // notification sound off: the queue's bell), and the window flashes while
    // it is in the background.
    void Alert()
    {
        if (!draft_.mute && draft_.notification_sound)
        {
            if (!alert_sound_) alert_sound_.emplace();
            alert_sound_->Play(float(draft_.master_volume) / 100.0f);
        }
        if (window_ && !(SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS))
            SDL_FlashWindow(window_, SDL_FLASH_UNTIL_FOCUSED);
    }

    // The Discord status while a set waits in the launcher ([discord]
    // rich_presence): against whom, and what for. Nothing otherwise: the
    // game shows its own, and a challenge to the player stays private until
    // they accept.
    void UpdateSetPresence()
    {
        if (capture_) return;
        const auto& status = competitive_status_;
        std::optional<platform::discord::Activity> activity;
        if (status.state == CompetitiveService::State::SignedIn && status.match && status.match->Open()
            && !(status.match->side == "challenged" && status.match->state == "challenged"))
        {
            const auto& match = *status.match;
            const std::string& them = match.opponent.name;
            activity.emplace();
            activity->details = texts::T("launcher.challenge.presence.set_against", {{"name", them}});
            activity->state = match.state == "challenged"
                ? texts::T("launcher.challenge.presence.waiting_accept", {{"name", them}})
                : match.stage == "go"     ? std::string(texts::T("launcher.challenge.presence.starting"))
                : !match.you_ready        ? std::string(texts::T("launcher.challenge.presence.getting_ready"))
                : !match.opponent_ready   ? texts::T("launcher.challenge.presence.waiting_ready", {{"name", them}})
                                          : std::string(texts::T("launcher.challenge.presence.starting"));
            activity->large_image = "logo";
            activity->large_text = "Recharged";
            activity->start = match.created_at;
        }
        if (!set_presence_)
        {
            if (!activity || !draft_.discord_status) return;
            const std::string application = !draft_.discord_application_id.empty()
                ? draft_.discord_application_id
                : std::string(mscharged::build::discord_application_id);
            if (application.empty()) return;
            platform::DiscordPresence::Options options;
            options.application_id = application;
            options.log = [](const std::string& text) { platform::SessionLogLine(text); };
            set_presence_.emplace(std::move(options));
        }
        set_presence_->Show(draft_.discord_status ? activity : std::nullopt);
    }

    // The Discord friends follow the sign-in and the server's Discord
    // application; their accounts go to the service, which finds those who
    // play Recharged.
    void UpdateDiscordFriends()
    {
        if (!discord_friends_) return;
        const auto& status = competitive_status_;
        DiscordFriends::Account account;
        if (status.state == CompetitiveService::State::SignedIn && !status.info.discord_application.empty()
            && !status.player.MiiAccount())
        {
            account.server = status.server;
            account.application = std::strtoull(status.info.discord_application.c_str(), nullptr, 10);
        }
        discord_friends_->SetAccount(account);
        discord_status_ = discord_friends_->Snapshot();
        // Development captures: RECHARGED_CAPTURE_DISCORD=preview shows made-up
        // Discord friends while signed in, and asks the server nothing.
        const char* preview = capture_ ? std::getenv("RECHARGED_CAPTURE_DISCORD") : nullptr;
        if (preview && std::string(preview).rfind("preview", 0) == 0)
        {
            PreviewDiscordFriends(preview);
            return;
        }
        std::vector<std::string> ids;
        if (discord_status_.state == DiscordFriends::State::Ready)
            for (const auto& entry : discord_status_.friends) ids.push_back(entry.id);
        if (ids != discord_asked_)
        {
            discord_asked_ = ids;
            competitive_->SetDiscordFriends(std::move(ids));
        }
        if (discord_status_.error_serial != discord_errors_)
        {
            discord_errors_ = discord_status_.error_serial;
            if (OnlinePage(page_) && !discord_status_.error.empty())
                Notice(discord_status_.error, discord_status_.state == DiscordFriends::State::NotLinked
                                                  ? NoticeKind::Info
                                                  : NoticeKind::Error);
        }
    }

    // Made-up online data for a development capture: a profile and Discord
    // friends, and with "preview-challenge..." a challenge, with
    // "preview-queue..." the RANKED queue.
    void PreviewDiscordFriends(const std::string& mode)
    {
        using Presence = DiscordFriends::Presence;
        if (mode.rfind("preview-welcome", 0) == 0 || mode.rfind("preview-mii", 0) == 0
            || mode.rfind("preview-profile", 0) == 0 || mode == "preview-discord-choice")
        {
            PreviewMiiAccount(mode);
            return;
        }
        if (competitive_status_.state != CompetitiveService::State::SignedIn)
        {
            // Signed out: a made-up profile on the server, for the pages that need one.
            competitive_status_.state = CompetitiveService::State::SignedIn;
            competitive_status_.player.id = 900000;
            competitive_status_.player.name = "Anosch";
            competitive_status_.player.discord = ".anosch";
            competitive_status_.player.discord_id = "80351110224678912";
            competitive_status_.player.account = "discord";
            competitive_status_.player.wfc = {{1000000000, "R4QE", "0868-9934-5920", "Anosch"}};
            competitive_status_.player.country = competitive_status_.player.country_detected = "CH";
            competitive_status_.player.country_choice = "auto";
            competitive_status_.stadiums = platform::StadiumPreferences{{"the_palace", "thunder_island"},
                                                                        {"crystal_canyon", "the_dump"}};
            if (competitive_status_.info.version.empty()) competitive_status_.info.version = "1.2.1";
            if (competitive_status_.server.empty()) competitive_status_.server = draft_.profile_server;
            if (competitive_status_.rule_sets.empty())
            {
                platform::RuleSet set;
                set.id = 1;
                set.name = "Competitive";
                set.rules.skill = "rookie";
                set.rules.limit = "goals";
                set.rules.goals = 10;
                set.rules.games = 3;
                set.rules.stadium = "random";
                competitive_status_.rule_sets = {set};
            }
        }
        discord_status_.state = DiscordFriends::State::Ready;
        discord_status_.error.clear();
        discord_status_.friends = {{"900000000000000001", "Daisy", Presence::Idle, true},
                                   {"900000000000000002", "Peach", Presence::Online, true},
                                   {"900000000000000003", "Toad", Presence::Online, true},
                                   {"900000000000000004", "Luigi", Presence::Online, false},
                                   {"900000000000000005", "Wario", Presence::Idle, false},
                                   {"900000000000000006", "Bowser", Presence::Offline, false},
                                   {"900000000000000007", "Yoshi", Presence::DoNotDisturb, false},
                                   {"900000000000000008", "Waluigi", Presence::Offline, false}};
        const auto now = std::int64_t(std::time(nullptr));
        const auto make = [](std::int64_t id, const char* name, const char* discord, const char* discord_id) {
            platform::ProfilePlayer player;
            player.id = id;
            player.name = name;
            player.discord = discord;
            player.discord_id = discord_id;
            return player;
        };
        // The Discord friends who play Recharged (Player profile counts them).
        competitive_status_.discord_players = {make(900001, "Daisy", "daisy", "900000000000000001"),
                                               make(900002, "Peach", "peach", "900000000000000002"),
                                               make(900006, "Bowser", "bowser", "900000000000000006")};
        auto mario = make(900010, "Mario", "itsamario", "");
        mario.online = true;
        mario.activity = "launcher";
        // A challenge from Mario in the dialog: "preview-challenge", or
        // "preview-rematch" for a rematch; "preview-challenge-wait" after its
        // Accept while Mario takes his Ready to play! back, "preview-challenge-go"
        // its countdown.
        if (mode.rfind("preview-challenge", 0) == 0 || mode == "preview-rematch")
        {
            platform::ProfileMatch set;
            set.id = 77;
            set.state = "challenged";
            set.side = "challenged";
            set.stage = "invited";
            set.opponent = mario;
            set.rule_set = "Competitive";
            set.rules.skill = "rookie";
            set.rules.limit = "time";
            set.rules.time = 180;
            set.rules.games = 3;
            set.rules.stadium = "random";
            set.rules.tweaks = {"fast_terrain", "no_mega_strikes", "thunder_island_walls"};
            set.opponent_online = true;
            set.created_at = now;
            if (mode == "preview-rematch") set.rematch_of = 76;
            if (mode == "preview-challenge-wait" || mode == "preview-challenge-go")
            {
                set.state = "accepted";
                set.stage = mode == "preview-challenge-go" ? "go" : "open";
                set.you_ready = true;
                set.opponent_ready = mode == "preview-challenge-go";
                challenge_accepted_ = set.id;
            }
            if (mode == "preview-challenge-go")
            {
                set.go_at = now;
                countdown_go_ = set.go_at;
                countdown_end_ = SDL_GetTicks() + 2400; // a "3"
            }
            competitive_status_.match = set;
        }
        // The Play page's RANKED button with "preview-queue", the search under
        // way for 42 s with "preview-queued", the button greyed for a player
        // without a mariostrikers.gg profile with "preview-queue-noprofile";
        // someone in RANKED's search for 1:05 with "preview-queue-searcher",
        // beside the player's own wait with "preview-queued-searcher".
        if (mode.rfind("preview-queue", 0) == 0)
        {
            queue_preview_ = true;
            competitive_status_.queue_server = true;
            competitive_status_.needs_site_profile = mode == "preview-queue-noprofile";
            if (mode.find("-searcher") != std::string::npos)
            {
                competitive_status_.others_searching = 1;
                competitive_status_.searching_since = std::chrono::steady_clock::now() - std::chrono::seconds(65);
                competitive_status_.searching_since_at = 1;
            }
            if (mode == "preview-queued" || mode == "preview-queued-searcher")
            {
                platform::RankedQueueEntry entry;
                entry.via = "launcher";
                entry.state = "waiting";
                competitive_status_.queue = entry;
                competitive_status_.queue_since = std::chrono::steady_clock::now() - std::chrono::seconds(42);
            }
        }
    }

    // Made-up profile states for a development capture, offline:
    // "preview-welcome" (signed out: the ways to a profile; the save's Miis
    // that have been online show under Welcome back, the first remembered by
    // name), "preview-welcome-new" (none of them), "preview-profile-create" /
    // "-taken" (Create, its name free or taken), "preview-profile-import"
    // (Import's dialog), "preview-profile-finish" (a profile Discord just
    // made), "preview-mii-profile" / "-discord" / "-connect" / "-rename" /
    // "-signout" (a profile without Discord, with it, connecting it, its name
    // being changed, and Switch profile asked for one whose Mii has not been
    // online yet; "-discord-unranked": with Discord, still in its placement
    // matches on mariostrikers.gg), "preview-discord-choice" (Discord had a profile of its
    // own), the Mii editor on the profile's Mii with "preview-mii-editor" /
    // "-<section>" ("-hair": another hairstyle chosen), and on Create's new
    // Mii with "preview-mii-new-editor".
    void PreviewMiiAccount(const std::string& mode)
    {
        auto& status = competitive_status_;
        status.info.discord = status.info.mii = true;
        status.info.version = "1.3.0";
        if (status.server.empty()) status.server = draft_.profile_server;
        status.error.clear();
        status.busy = false;
        const bool first = !preview_applied_;
        preview_applied_ = true;
        const auto& miis = InstalledMiis().miis;
        const bool editor = mode.rfind("preview-mii-editor", 0) == 0;
        const bool creating = mode.rfind("preview-profile-create", 0) == 0 || mode == "preview-mii-new-editor";
        if (mode.rfind("preview-welcome", 0) == 0 || creating || mode == "preview-profile-import")
        {
            status.state = CompetitiveService::State::SignedOut;
            status.known_miis.clear();
            status.known_asked.clear();
            if (mode != "preview-welcome-new")
            {
                std::vector<const platform::InstalledMii*> coded;
                for (const auto& mii : miis)
                    if (mii.friend_code) coded.push_back(&mii);
                // One of them plays for a profile, as on most computers.
                for (const auto* mii : coded) status.known_asked.push_back(std::uint32_t(mii->friend_code));
                if (!coded.empty()) status.known_miis.emplace_back(std::uint32_t(coded.front()->friend_code), "game");
                if (first && !coded.empty())
                {
                    known_profiles_read_ = true;
                    known_profiles_ = {{status.server, 900020, "Bob the Builder", "mii",
                                        {platform::FriendCodeText(coded.front()->friend_code)}}};
                }
            }
            if (creating)
            {
                status.checked_name = "Bob the Builder";
                status.name_free = mode != "preview-profile-create-taken";
            }
            if (!first) return;
            if (mode == "preview-profile-import") profile_import_prompt_ = true;
            if (creating)
            {
                OpenProfileMaker(false);
                maker_.color = 5;
                RollMakerFace(7);
                maker_.name = maker_.asked_name = "Bob the Builder";
                maker_.typed_at = 1;
            }
            if (mode == "preview-mii-new-editor")
            {
                OpenMiiEditor(true, MakerNewRecord(maker_.created), false, true);
                mii_editor_.page = PageOnlineSettings;
            }
            return;
        }
        status.state = CompetitiveService::State::SignedIn;
        status.player = {};
        status.player.id = 900020;
        status.player.name = "Bob the Builder";
        status.player.account = "mii";
        status.player.friend_code = "0868-9934-5920";
        status.player.wfc = {{1000000000, "R4QE", "0868-9934-5920", miis.empty() ? "Bob" : miis.front().name}};
        if (mode == "preview-profile-finish")
        {
            status.player.account = "discord";
            status.player.discord = "bob";
            status.player.friend_code.clear();
            status.player.wfc.clear();
            if (first)
            {
                OpenProfileMaker(true);
                maker_.color = 5;
                RollMakerFace(7);
            }
            return;
        }
        if (mode.rfind("preview-mii-profile-discord", 0) == 0)
        {
            status.player.account = "discord";
            status.player.discord = "bob";
            // Their standing on mariostrikers.gg and the titles to pick;
            // "-unranked" while the placement matches are played.
            auto& standing = status.player.mariostrikers;
            const bool unranked = mode == "preview-mii-profile-discord-unranked";
            standing.rank = unranked ? "Unranked" : "Silver II";
            standing.tier = unranked ? "Unranked" : "Silver";
            standing.elo = unranked ? 1000 : 812;
            standing.placement_required = unranked ? 5 : 0;
            standing.season_reward = unranked ? platform::MarioStrikersSeasonReward{0, "Unranked", 0, 5}
                                              : platform::MarioStrikersSeasonReward{2, "Silver", 3, 5};
            status.stadiums = platform::StadiumPreferences{{"the_palace", "thunder_island"}, {"crystal_canyon"}};
            standing.title = "WFC 200-0 SEASON WORLD RECORD";
            standing.title_style = "special";
            status.player.country = "IT";
            status.titles = platform::MarioStrikersTitles{
                "wfc-200-0", {}, {{"wfc-200-0", "WFC 200-0 SEASON WORLD RECORD", "special"},
                                  {"tournament-winner-msc", "TOURNAMENT WINNER", "tournament"},
                                  {"three-ghosts", "3 GHOSTS", "free"}}};
        }
        if (mode == "preview-discord-choice")
        {
            platform::ProfilePlayer other;
            other.id = 900021;
            other.name = "Bob";
            other.account = "discord";
            other.discord = "bob";
            status.discord_choice = CompetitiveService::Status::DiscordChoice{other, "preview"};
        }
        if (mode == "preview-mii-profile-connect")
        {
            status.connecting_discord = true;
            status.code = "K7Q2";
            status.url = "https://example.invalid/sign-in";
        }
        if (mode == "preview-mii-profile-rename" && first)
        {
            profile_renaming_ = true;
            rename_text_ = "Bob B.";
        }
        if (mode == "preview-mii-profile-signout")
        {
            status.player.friend_code.clear();
            status.player.wfc.clear();
            if (first) sign_out_prompt_ = true;
        }
        if (first && !miis.empty()) draft_.online_mii = platform::MiiCreateIdText(miis.front().create_id);
        if (first && editor)
        {
            // The player's Mii, else a made-up one.
            const std::string record =
                !miis.empty() ? miis.front().record : platform::MakeRandomMii("Bob", 7, 1760000000, 5);
            OpenMiiEditor(false, record, miis.empty(), true);
            mii_editor_.page = PageOnlineSettings;
            // "-<section>" shows that section ("-facial" Facial hair, "-name" Name & colour).
            const std::string wanted = mode.size() > 19 ? mode.substr(19) : std::string();
            const auto& sections = MiiEditorSections();
            for (std::size_t n = 0; n < sections.size() && !wanted.empty(); ++n)
                if (std::string_view(sections[n].key).rfind(wanted, 0) == 0) mii_editor_.section = int(n);
            if (mode == "preview-mii-editor-hair")
            {
                mii_editor_.section = 1;
                mii_editor_.undo.push_back({mii_editor_.face, mii_editor_.name});
                mii_editor_.face.hair_type = 33;
                mii_editor_.face.hair_color = 7;
            }
        }
    }

    // The player's own Mii as the Online pages show it.
    struct OwnMii
    {
        std::string name;
        int color = 0;
        std::array<unsigned char, 8> id{};
        std::string record;            // empty while it isn't among this computer's Miis
        std::uint64_t friend_code = 0; // from the game's online save, once it logged in
        bool here = false;             // among this computer's Miis
    };

    // Whether the player's sets go with a Mii they chose (online.mii): a Mii
    // player, or one who connected Discord to their Mii profile here.
    // Otherwise a Discord (or test) player's Mii is made from the account.
    bool ChosenOwnMii() const
    {
        return !draft_.online_mii.empty() || competitive_status_.player.MiiAccount();
    }

    // The player's own Mii while signed in: the chosen one (nullopt when none
    // is chosen), else the one made from the account, whether or not it has
    // been made in the save folder yet.
    // A Mii player's Mii is the one with the profile's friend code (found
    // again on any computer, after Sign in through the game too): kept as
    // online.mii once it is found. Once a frame, not from the drawing.
    void AdoptCodedMii()
    {
        const auto& status = competitive_status_;
        if (status.state != CompetitiveService::State::SignedIn || !ChosenOwnMii() || !status.player.MiiAccount())
            return;
        const auto id = platform::ParseMiiCreateId(draft_.online_mii);
        if (const auto coded = ProfileCodedMii(id); coded && coded != id)
            ChooseOnlineMii(platform::MiiCreateIdText(*coded));
    }

    std::optional<OwnMii> PlayerOwnMii()
    {
        const auto& status = competitive_status_;
        if (status.state != CompetitiveService::State::SignedIn) return std::nullopt;
        OwnMii own;
        if (ChosenOwnMii())
        {
            // A profile has one Mii. A Mii player's is the Mii with the
            // profile's friend code, found again on any computer it is on
            // (after Sign in through the game, too), and kept as online.mii;
            // before its first online game, the Mii chosen with the profile.
            // (AdoptCodedMii keeps it as online.mii; this only reads.)
            auto id = platform::ParseMiiCreateId(draft_.online_mii);
            if (status.player.MiiAccount())
                if (const auto coded = ProfileCodedMii(id)) id = coded;
            if (!id) return std::nullopt;
            own.id = *id;
        }
        else
        {
            const std::string key = PlayerMiiKey();
            const auto& player = status.player;
            own.name = platform::FitMiiName(player.name, player.discord);
            if (keyed_mii_for_ != key + '\n' + own.name)
            {
                keyed_mii_for_ = key + '\n' + own.name;
                keyed_mii_record_ = platform::MakeKeyedMii(own.name, key);
            }
            own.id = platform::KeyedMiiCreateId(key);
            own.record = keyed_mii_record_;
            own.color = platform::MiiRecordFavoriteColor(own.record);
        }
        for (const auto& mii : InstalledMiis().miis)
            if (mii.create_id == own.id)
            {
                own.name = mii.name;
                own.color = mii.favorite_color;
                own.record = mii.record;
                own.friend_code = mii.friend_code;
                own.here = true;
            }
        return own;
    }

    // This computer's Mii with one of the profile's friend codes, preferring
    // `chosen`: nullopt when there is none, or when `chosen` is here and has
    // no friend code yet (its first online game gives it the profile's).
    std::optional<std::array<unsigned char, 8>> ProfileCodedMii(
        const std::optional<std::array<unsigned char, 8>>& chosen)
    {
        const auto digits = [](std::string_view text) {
            std::string out;
            for (const char c : text)
                if (c >= '0' && c <= '9') out += c;
            return out;
        };
        const auto& player = competitive_status_.player;
        std::vector<std::string> codes;
        if (!player.friend_code.empty()) codes.push_back(digits(player.friend_code));
        for (const auto& profile : player.wfc) codes.push_back(digits(profile.friend_code));
        const auto profiles = [&](const platform::InstalledMii& mii) {
            return mii.friend_code
                && std::find(codes.begin(), codes.end(), digits(platform::FriendCodeText(mii.friend_code)))
                != codes.end();
        };
        std::optional<std::array<unsigned char, 8>> found;
        for (const auto& mii : InstalledMiis().miis)
        {
            if (chosen && mii.create_id == *chosen && (!mii.friend_code || profiles(mii))) return std::nullopt;
            if (!found && profiles(mii)) found = mii.create_id;
        }
        return found;
    }

    // The key of the player's own Mii (made from their Discord account, the
    // same on every computer); empty when not signed in, and for a player
    // whose sets go with a Mii they chose.
    std::string PlayerMiiKey() const
    {
        const auto& status = competitive_status_;
        if (status.state != CompetitiveService::State::SignedIn || signing_out_ || ChosenOwnMii()) return {};
        const auto& player = status.player;
        return !player.discord_id.empty() ? "discord:" + player.discord_id
                                          : "player:" + status.server + "#" + std::to_string(player.id);
    }

    // The player's own Mii (made from their Discord account, the same on
    // every computer) in the save folder, added or renamed only when needed:
    // its key, or empty when not signed in. Throws when it can't be made.
    std::string EnsurePlayerMii()
    {
        const std::string key = PlayerMiiKey();
        if (key.empty()) return key;
        const auto& player = competitive_status_.player;
        const auto folder = SaveFolder();
        mscharged::platform::EnsureMii(
            mscharged::platform::MakeKeyedMii(mscharged::platform::FitMiiName(player.name, player.discord), key),
            folder, SaveTitleOf(Release()), folder / "backups");
        ForgetInstalledMiis();
        return key;
    }

    // A set's go: the player's own Mii (chosen, or EnsurePlayerMii), then the game,
    // which goes through the online login straight into RANKED against the
    // opponent. Anything in the way takes the player's Ready to play! back.
    void StartSet(bool& quit)
    {
        const auto& status = competitive_status_;
        if (!status.match) return;
        if (const auto blocker = SetBlocker(); !blocker.empty())
        {
            set_start_error_ = blocker;
            Notice(texts::T("launcher.challenge.cannot_start", {{"reason", blocker}}), NoticeKind::Error);
            competitive_->ReadyToPlay(status.match->id, false);
            return;
        }
        // The player's own Mii: the chosen one, which must be here, or the
        // one made from the account.
        std::array<unsigned char, 8> mii{};
        if (ChosenOwnMii())
        {
            const auto own = PlayerOwnMii();
            if (!own || !own->here)
            {
                set_start_error_ = texts::T("launcher.challenge.choose_mii");
                Notice(texts::T("launcher.challenge.cannot_start", {{"reason", set_start_error_}}), NoticeKind::Error);
                competitive_->ReadyToPlay(status.match->id, false);
                return;
            }
            mii = own->id;
        }
        else
        {
            try
            {
                mii = mscharged::platform::KeyedMiiCreateId(EnsurePlayerMii());
            }
            catch (const std::exception& e)
            {
                set_start_error_ = texts::T("launcher.challenge.mii_failed", {{"error", e.what()}});
                Notice(set_start_error_, NoticeKind::Error);
                competitive_->ReadyToPlay(status.match->id, false);
                return;
            }
        }
        // The set's go leaves no moment to ask about unsaved changes, and the
        // launcher closes: they are saved (as Play's Save and play).
        if (dirty_ && config_ok_) Save();
        frontend_launch_ = GameLaunch();
        frontend_launch_->start_competitive = true;
        frontend_launch_->competitive_set = status.match->id;
        frontend_launch_->competitive_mii = mii;
        // The game and the launcher it opens again afterwards see it.
        SetEnvironment(kCompetitiveSetVariable, std::to_string(GoKey(*status.match)));
        quit = true;
    }

    // What the challenge dialog shows: nothing, a challenge to answer, the
    // Accept on its way, an accepted set that waits (for the opponent's
    // Ready to play!, or after its game could not start), or the countdown
    // to the set's game.
    enum class ChallengeView { None, Invite, Accepting, Waiting, Starting };

    ChallengeView CurrentChallengeView() const
    {
        const auto& status = competitive_status_;
        if (status.state != CompetitiveService::State::SignedIn || !status.match || !status.match->Open())
            return ChallengeView::None;
        const auto& match = *status.match;
        if (match.stage == "go" && countdown_go_ == GoKey(match) && competitive_started_go_ != countdown_go_)
            return ChallengeView::Starting;
        if (match.state == "challenged" && match.side == "challenged")
        {
            if (challenge_declined_ == match.id) return ChallengeView::None;
            return challenge_accepted_ == match.id && status.busy ? ChallengeView::Accepting : ChallengeView::Invite;
        }
        if (challenge_accepted_ == match.id && match.state == "accepted" && match.stage != "playing")
            return ChallengeView::Waiting;
        return ChallengeView::None;
    }

    // A challenge to the player (or a rematch they are asked for), over any
    // page as a card over the dimmed launcher: Accept starts the game
    // straight into the set, Decline (Escape, B) answers no. After Accept it
    // stays until the game starts. It opens when no other dialog is open,
    // and once answered no it does not come back for that challenge.
    void DrawChallengeDialog()
    {
        const ChallengeView view = CurrentChallengeView();
        if (view != ChallengeView::None
            && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            ImGui::OpenPopup("Challenge");
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float width = std::min(Dp(560), viewport->Size.x - Dp(48));
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({width, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(30, 26));
        if (BeginDialog("Challenge", false))
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {Dp(10), 0.0f});
            if (view == ChallengeView::None) ImGui::CloseCurrentPopup();
            else DrawChallengeContents(view, *competitive_status_.match);
            ImGui::PopStyleVar();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    void DrawChallengeContents(ChallengeView view, const platform::ProfileMatch& match)
    {
        const auto& fonts = CurrentFonts();
        const auto& status = competitive_status_;
        const bool asked = view == ChallengeView::Invite || view == ChallengeView::Accepting;
        const bool rematch = match.rematch_of != 0;
        const ImVec4 tint = color::accent;
        auto* draw = ImGui::GetWindowDrawList();
        DrawDialogCard(tint);
        const float right_edge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;

        // Header: a trophy in a soft halo, what it is, who, and the rules.
        const std::string& them = match.opponent.name;
        const char* overline = rematch ? texts::T("launcher.challenge.overline.rematch")
            : asked ? (match.random ? texts::T("launcher.challenge.overline.random")
                                    : texts::T("launcher.challenge.overline.challenge"))
                    : texts::T("launcher.challenge.overline.set");
        const std::string headline = !asked ? texts::T("launcher.challenge.your_set", {{"name", them}})
            : rematch                       ? texts::T("launcher.challenge.wants_rematch", {{"name", them}})
                                            : texts::T("launcher.challenge.challenges_you", {{"name", them}});
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float disc = Dp(46);
        DialogBadge(draw, {top.x + disc * 0.5f, top.y + Dp(2) + disc * 0.5f}, disc, Icon::Trophy, tint);
        ImGui::SetCursorScreenPos({top.x + disc + Dp(20), top.y});
        ImGui::BeginGroup();
        DrawTracked(draw, fonts.caption, ImGui::GetCursorScreenPos(), Col(tint, 0.95f), overline, Dp(1.4f));
        ImGui::Dummy({0, FontSize(fonts.caption) + Dp(5)});
        SectionTitle(headline.c_str());
        if (match.opponent.MiiAccount())
        {
            // A Mii player: their name with their friend code.
            const std::string code = !match.opponent.friend_code.empty()
                ? match.opponent.friend_code
                : std::string(texts::T("launcher.challenge.no_friend_code"));
            TextColored(fonts.caption, color::muted, (them + "  ·  " + code).c_str());
        }
        ImGui::Dummy({0, Dp(3)});
        TextWrappedColored(fonts.body, Mix(color::muted, color::text, 0.45f),
                           match.rule_set.empty() ? texts::T("launcher.challenge.a_set") : match.rule_set.c_str());
        ImGui::Dummy({0, Dp(2)});
        TextWrappedColored(fonts.caption, color::muted, (platform::DescribeRules(match.rules) + ".").c_str());
        // Whose turn the set is: a rematch that is the player's picks its
        // stadium here (the ended set's to start with).
        const bool pick = asked && rematch && match.first_pick == "you" && match.tournament.id == 0;
        if (pick || (asked && match.first_pick == "opponent"))
        {
            ImGui::Dummy({0, Dp(2)});
            TextWrappedColored(fonts.caption, color::muted,
                               pick ? std::string(texts::T("launcher.challenge.your_pick")).c_str()
                                    : texts::T("launcher.challenge.their_pick", {{"name", them}}).c_str());
        }
        if (match.viewable)
        {
            ImGui::Dummy({0, Dp(2)});
            TextWrappedColored(fonts.caption, color::muted,
                               asked ? texts::T("menus.watchable.asks", {{"name", them}}).c_str()
                                     : texts::T("menus.watchable.agreed"));
        }
        if (pick && challenge_stadium_for_ != match.id)
        {
            challenge_stadium_for_ = match.id;
            challenge_stadium_ = match.rules.stadium;
        }
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos({top.x, std::max(top.y + disc + Dp(4), ImGui::GetItemRectMax().y)});
        ImGui::Dummy({0, Dp(18)});
        if (pick && view == ChallengeView::Invite)
        {
            const auto& stadiums = platform::StadiumChoices();
            std::vector<const char*> names;
            int chosen = 0;
            for (std::size_t n = 0; n < stadiums.size(); ++n)
            {
                names.push_back(stadiums[n].label);
                if (challenge_stadium_ == stadiums[n].key) chosen = int(n);
            }
            TextColored(fonts.body, color::text, texts::T("match_setup.preset_editor.stadium"));
            ImGui::Dummy({0, Dp(4)});
            CheatCombo("##rematch_stadium", chosen, names);
            challenge_stadium_ = stadiums[std::size_t(chosen)].key;
            ImGui::Dummy({0, Dp(18)});
        }

        // The challenge asks to let anyone watch: the accept says whether the
        // player does too ([online] challenge_viewable, as in the game).
        if (match.viewable && view == ChallengeView::Invite)
        {
            bool viewable = file_.settings.challenge_viewable;
            ImGui::BeginDisabled(!config_ok_);
            if (Checkbox("##challenge_viewable", &viewable, texts::T("menus.watchable.switch")))
                SaveNow([viewable](Settings& settings) { settings.challenge_viewable = viewable; });
            ImGui::EndDisabled();
            ImGui::Dummy({0, Dp(4)});
            TextWrappedColored(fonts.caption, color::muted, texts::T("menus.watchable.answer_about"));
            ImGui::Dummy({0, Dp(18)});
        }

        // What happens, or what holds it up.
        const bool blocked = !set_blocker_.empty();
        if (view == ChallengeView::Invite)
        {
            if (blocked)
                Callout(texts::T("launcher.challenge.blocked", {{"reason", set_blocker_}}), color::warning,
                        Icon::Warning);
            else TextWrappedColored(fonts.body, color::text, texts::T("launcher.challenge.accept_about"));
            if (challenge_accepted_ == match.id && status.error_serial != challenge_errors_ && !status.error.empty())
            {
                ImGui::Dummy({0, Dp(10)});
                Callout(status.error, color::danger, Icon::Error);
            }
            ImGui::Dummy({0, Dp(18)});
        }
        else if (view == ChallengeView::Waiting && !match.you_ready)
        {
            Callout(set_start_error_.empty()
                        ? std::string(texts::T("launcher.challenge.start_failed"))
                        : texts::T("launcher.challenge.start_failed_why", {{"reason", set_start_error_}}),
                    color::warning, Icon::Warning);
            ImGui::Dummy({0, Dp(18)});
        }
        else if (view == ChallengeView::Waiting && !match.opponent_online)
        {
            Callout(texts::T("launcher.challenge.opponent_closed", {{"name", them}}), color::warning, Icon::Warning);
            ImGui::Dummy({0, Dp(18)});
        }

        // Footer: the state at the left, the actions at the right.
        DialogDivider();
        ImGui::Dummy({0, Dp(18)});
        const float row = ImGui::GetCursorScreenPos().y, height = Dp(40);
        const auto align_right = [&](float width) { ImGui::SetCursorScreenPos({right_edge - width, row}); };
        const auto state_line = [&](const std::string& text) {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            Spinner({pos.x + Dp(8), pos.y + height * 0.5f}, Dp(7), Col(tint));
            DrawLabel(draw, fonts.body, {pos.x + Dp(26), pos.y + (height - FontSize(fonts.body)) * 0.5f},
                      Col(color::text), text.c_str());
        };
        const bool busy = status.busy;
        if (view == ChallengeView::Invite)
        {
            const char *decline = texts::T("launcher.challenge.decline"),
                       *accept = texts::T("launcher.challenge.accept");
            const float decline_width = ButtonWidth(decline, Icon::Close, height);
            const float accept_width = blocked ? 0.0f : ButtonWidth(accept, Icon::Play, height);
            align_right(decline_width + (blocked ? 0.0f : Dp(10) + accept_width));
            if (GhostButton("challenge_decline", decline, {decline_width, height}, !busy, Icon::Close)
                || (CancelPressed() && !busy))
            {
                challenge_declined_ = match.id;
                competitive_->Decline(match.id);
            }
            // The answer in focus, with its cursor shown, so the first Return
            // or A answers (without the cursor ImGui spends it on showing it).
            const auto focus = [] {
                ImGui::SetItemDefaultFocus();
                if (ImGui::IsWindowAppearing()) ImGui::SetNavCursorVisible(true);
            };
            if (blocked) focus();
            else
            {
                ImGui::SameLine(0, Dp(10));
                if (PrimaryButton("challenge_accept", accept, {accept_width, height}, !busy, Icon::Play))
                {
                    challenge_accepted_ = match.id;
                    challenge_errors_ = status.error_serial;
                    set_start_error_.clear();
                    competitive_->Accept(match.id, pick ? challenge_stadium_ : std::string(),
                                         file_.settings.challenge_viewable);
                }
                focus();
            }
        }
        else if (view == ChallengeView::Accepting) state_line(texts::T("launcher.challenge.accepting"));
        else if (view == ChallengeView::Starting)
        {
            const std::uint64_t now = SDL_GetTicks();
            const int seconds = int(((countdown_end_ > now ? countdown_end_ - now : 0) + 999) / 1000);
            state_line(seconds > 0 ? texts::T("launcher.challenge.starting_in", {{"seconds", std::to_string(seconds)}})
                                   : std::string(texts::T("launcher.challenge.starting")));
        }
        else
        {
            const char *cancel = texts::T("launcher.challenge.cancel_set"),
                       *again = texts::T("launcher.challenge.try_again");
            const bool retry = !match.you_ready && !blocked;
            if (match.you_ready) state_line(texts::T("launcher.challenge.waiting_ready", {{"name", them}}));
            const float cancel_width = ButtonWidth(cancel, Icon::Close, height);
            const float again_width = retry ? ButtonWidth(again, Icon::Play, height) : 0.0f;
            align_right(cancel_width + (retry ? Dp(10) + again_width : 0.0f));
            if (GhostButton("challenge_cancel", cancel, {cancel_width, height}, !busy, Icon::Close))
                competitive_->CancelMatch(match.id);
            if (retry)
            {
                ImGui::SameLine(0, Dp(10));
                if (PrimaryButton("challenge_again", again, {again_width, height}, !busy, Icon::Play))
                {
                    set_start_error_.clear();
                    competitive_->ReadyToPlay(match.id, true);
                }
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::SetCursorScreenPos({ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x, row});
        ImGui::Dummy({1.0f, height});
    }

    // ------------------------------------------------------- RANKED queue
    // Someone waits for RANKED (servers from 1.3.43): a flyout at the bottom
    // right says so, never who; TAKE IT joins the queue with the player's yes
    // to their match and starts the game, which takes the queue over and goes
    // to RANKED once the one who waits accepted too (or plays on while the
    // player still waits, when the opponent went). For a player who waits
    // themselves the offer is a dialog with its countdown; ACCEPT starts the
    // game the same way. Queued without an offer, the flyout has PLAY WHILE
    // YOU WAIT and LEAVE.
    bool QueueOpen() const
    {
        const auto& status = competitive_status_;
        return competitive_ && (!capture_ || queue_preview_) && status.state == CompetitiveService::State::SignedIn
            && status.queue_server && !(status.match && status.match->Open()) && check_.info && StartBlocker().empty()
            && GateBlocker(true).empty();
    }

    // Who RANKED is for (outside a set: Discord players with a profile on
    // mariostrikers.gg, where the server says so).
    bool RankedPlayable() const
    {
        const auto& status = competitive_status_;
        return (!status.info.ranked_needs_discord || status.player.account == "discord") && !status.needs_site_profile;
    }

    // There was no match for the queued player after all (the one who waited
    // is gone, the opponent left, no connection): they are asked whether they
    // stay in the queue; the server keeps the question until they say.
    bool QueueAsks() const
    {
        const auto& queue = competitive_status_.queue;
        return QueueOpen() && queue && queue->state == "waiting" && !queue->notice.empty();
    }

    // The longest waiter's flyout: someone waits, the player could take it and
    // hasn't just said no to them.
    bool QueueWaiterShown() const
    {
        const auto& status = competitive_status_;
        return QueueOpen() && RankedPlayable() && !status.queue && status.others_waiting > 0
            && status.others_since_at != queue_hidden_
            && !platform::RankedQueueWaiterRefused(status.others_since, status.queue_refused,
                                                   std::chrono::steady_clock::now());
    }

    // Someone in the game's own RANKED search (a game before the queue,
    // servers from 1.3.44) whom the player's game would meet there: the
    // flyout says someone wants to play RANKED, also while the player waits
    // in the queue themselves (the queue never offers them); its TAKE IT
    // leaves the queue and starts the game, which goes to RANKED's search.
    bool SearcherShown() const
    {
        const auto& status = competitive_status_;
        return QueueOpen() && RankedPlayable() && status.others_searching > 0
            && (!status.queue || (status.queue->state == "waiting" && !QueueAsks()))
            && status.searching_since_at != searcher_hidden_
            && !platform::RankedQueueWaiterRefused(status.searching_since, status.queue_refused,
                                                   std::chrono::steady_clock::now());
    }

    // "4:05": how long since `since`.
    static std::string QueueTime(std::chrono::steady_clock::time_point since)
    {
        const long long seconds = std::max<long long>(
            0, std::chrono::floor<std::chrono::seconds>(std::chrono::steady_clock::now() - since).count());
        return std::to_string(seconds / 60) + (seconds % 60 < 10 ? ":0" : ":") + std::to_string(seconds % 60);
    }

    // The Play page's RANKED button, right over its Play button, where the
    // queue is open to the player.
    static constexpr float kRankedHeight = 46.0f, kRankedGap = 14.0f;
    bool RankedSlotShown() const { return QueueOpen(); }

    // A tooltip over the RANKED button, its right edge at `right` and its
    // bottom just over `top`, as the pointer would put it over the Play button.
    static void TooltipOver(float right, float top, const char* text)
    {
        ImGui::SetNextWindowPos({right, top - Dp(8)}, ImGuiCond_Always, {1.0f, 1.0f});
        ImGui::SetTooltip("%s", text);
    }

    // At `pos`, `width` wide: PLAY RANKED, which joins the RANKED queue from
    // here (the launcher asks the player when an opponent is found; the game
    // does once PLAY under it started that), or the player's search with its
    // time and LEAVE, which the flyout leaves out then.
    void DrawRankedSlot(ImVec2 pos, float width)
    {
        const auto& fonts = CurrentFonts();
        const auto& status = competitive_status_;
        const float height = Dp(kRankedHeight);
        const bool busy = status.busy;
        ImGui::SetCursorScreenPos(pos);
        if (!status.queue)
        {
            const bool playable = RankedPlayable();
            if (SecondaryButton("play_ranked", texts::T("launcher.queue.play_ranked"), {width, height},
                                playable && !busy && !queue_start_ && !searcher_start_, Icon::Trophy))
                competitive_->JoinQueue(check_.info->game_id.substr(0, 4), "launcher");
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                TooltipOver(pos.x + width, pos.y,
                            texts::T(playable                    ? "launcher.queue.play_ranked_about"
                                     : status.needs_site_profile ? "launcher.queue.needs_site_profile"
                                                                 : "launcher.queue.needs_discord"));
            return;
        }
        queue_in_place_ = true;
        const bool searching = status.queue->state == "waiting";
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 max{pos.x + width, pos.y + height};
        const float lean = Lean(height), middle = pos.y + height * 0.5f;
        LeaningBox(draw, pos, max, Col(color::card), 4.0f);
        OutlineLeaning(draw, pos, max, Col(color::accent), Dp(2));
        Spinner({pos.x + lean + Dp(13), middle}, Dp(7), Col(color::accent));
        // LEAVE at the right end, inside the box's leaning side.
        const float left = pos.x + lean + Dp(31);
        float room = max.x - lean - Dp(10) - left;
        if (searching)
        {
            const char* leave = texts::T("launcher.queue.leave");
            const float leave_height = Dp(32), leave_width = ButtonWidth(leave, Icon::Close, leave_height);
            const ImVec2 at{std::floor(max.x - lean - Dp(4) - leave_width), std::floor(middle - leave_height * 0.5f)};
            room = at.x - Dp(4) - left;
            ImGui::SetCursorScreenPos(at);
            if (GhostButton("ranked_leave", leave, {leave_width, leave_height}, !busy, Icon::Close))
                competitive_->LeaveQueue();
            if (ImGui::IsItemHovered()) TooltipOver(max.x, pos.y, texts::T("launcher.queue.leave_about"));
        }
        // What goes on: the search and its time, or the offer (its dialog is over the page).
        const std::string label = texts::Upper(
            searching ? texts::T("launcher.queue.searching_time", {{"time", QueueTime(status.queue_since)}})
                      : std::string(texts::T("launcher.queue.found")));
        ImFont* font = TrackedWidth(fonts.caps, label.c_str(), Dp(0.5f)) <= room ? fonts.caps : fonts.small_caps;
        DrawCaps(draw, font, {left, std::floor(middle - FontSize(font) * 0.49f)}, Col(color::text), label.c_str(),
                 Dp(0.5f), kShadowed);
        if (ImGui::IsMouseHoveringRect(pos, {left + room, max.y}) && ImGui::IsWindowHovered())
            TooltipOver(max.x, pos.y, texts::T("launcher.queue.queued_note_auto"));
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy({width, height});
    }

    // Every frame: the queue's news as notices, a chime for a new waiter and
    // for an offer, and the game started once the player's answer is in.
    void UpdateQueue(bool& quit)
    {
        if (!competitive_ || capture_) return;
        const auto& status = competitive_status_;
        if (status.queue_ended_serial != queue_ends_)
        {
            queue_ends_ = status.queue_ended_serial;
            Notice(texts::T(("launcher.queue.ended_" + status.queue_ended).c_str()), NoticeKind::Warning);
        }
        if (status.queue_error_serial != queue_errors_)
        {
            queue_errors_ = status.queue_error_serial;
            queue_start_ = 0;
            Notice(texts::T("launcher.queue.not_joined", {{"error", status.queue_error}}), NoticeKind::Error);
        }
        // An offer: chimed for, accepted for the player, and the game starts
        // and goes to RANKED, where its connection screen asks them.
        const bool offered = status.queue && status.queue->state == "offered" && !status.queue->accepted;
        if (offered && !queue_offer_chimed_) Alert();
        queue_offer_chimed_ = offered;
        if (offered && QueueOpen() && !status.busy && !queue_start_)
        {
            platform::SessionLogLine("Online: an opponent found in the RANKED queue; accepted for the player");
            competitive_->AnswerQueue(true);
            queue_start_ = 2;
            queue_took_ = false;
        }
        if (QueueWaiterShown() && status.others_since_at != queue_chimed_)
        {
            queue_chimed_ = status.others_since_at;
            Alert();
        }
        if (SearcherShown() && status.searching_since_at != searcher_chimed_)
        {
            searcher_chimed_ = status.searching_since_at;
            Alert();
        }
        // The TAKE IT of someone in the game's own RANKED search: once out of
        // the queue (when the player was in it), the game starts and goes to
        // RANKED (not when the leave failed).
        if (searcher_start_ && !status.busy)
        {
            searcher_start_ = false;
            if (!status.queue && QueueOpen())
            {
                platform::SessionLogLine("Online: the game starts for someone in RANKED's search");
                if (dirty_ && config_ok_) Save();
                start_ranked_ = true;
                Start(quit);
            }
        }
        // The answer is in: the game starts (not when the queue was left, or
        // the offer or the player who waited was gone meanwhile).
        if (queue_start_ && !status.busy)
        {
            const bool accepted = queue_start_ == 2;
            queue_start_ = 0;
            if (status.queue && QueueOpen()
                && (!accepted || status.queue->accepted || status.queue->state == "going"))
            {
                platform::SessionLogLine("Online: the game starts for the RANKED queue");
                if (dirty_ && config_ok_) Save();
                Start(quit);
            }
        }
    }

    void DrawQueueFlyout()
    {
        const auto& status = competitive_status_;
        // Someone who waits or searches RANKED comes first. The player's own
        // wait not beside the queue's question whether to stay, nor where the
        // Play page shows the search over its Play button.
        const bool waiter = QueueWaiterShown();
        const bool searcher = !waiter && SearcherShown();
        const bool queued = !waiter && !searcher && QueueOpen() && status.queue && status.queue->state == "waiting"
            && !QueueAsks() && !queue_in_place_;
        if (!queued && !waiter && !searcher) return;
        const auto& fonts = CurrentFonts();
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float width = std::min(Dp(380), viewport->Size.x - Dp(48));
        // At the bottom right; on the Play page (whose PLAY is there) under
        // its Release / Test switch.
        if (page_ == PagePlay)
            ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x - Dp(38), viewport->Pos.y + Dp(78)},
                                    ImGuiCond_Always, {1.0f, 0.0f});
        else
            ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x - Dp(24),
                                     viewport->Pos.y + viewport->Size.y - bottom_bar_ - Dp(24)},
                                    ImGuiCond_Always, {1.0f, 1.0f});
        ImGui::SetNextWindowSize({width, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(22, 18));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {Dp(10), 0.0f});
        ImGui::Begin("##queue_flyout", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
            | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_AlwaysAutoResize
            | ImGuiWindowFlags_NoFocusOnAppearing);
        DrawDialogCard(color::accent);
        auto* draw = ImGui::GetWindowDrawList();
        const std::string time = QueueTime(queued     ? status.queue_since
                                           : searcher ? status.searching_since
                                                      : status.others_since);
        DrawQueueBell(draw, FontSize(fonts.caption));
        DrawTracked(draw, fonts.caption, ImGui::GetCursorScreenPos(), Col(color::accent, 0.95f),
                    texts::T(queued ? "launcher.queue.queued_overline" : "launcher.queue.overline"), Dp(1.4f));
        ImGui::Dummy({0, FontSize(fonts.caption) + Dp(6)});
        TextColored(fonts.body, color::text,
                    texts::T(queued ? "launcher.queue.searching" : "launcher.queue.someone_waits"));
        ImGui::Dummy({0, Dp(2)});
        TextColored(fonts.caption, color::muted, (queued ? time : texts::T("launcher.queue.waiting_for",
                                                                           {{"time", time}})).c_str());
        ImGui::Dummy({0, Dp(6)});
        TextWrappedColored(fonts.caption, color::muted,
                           texts::T(queued                      ? "launcher.queue.queued_note_auto"
                                    : searcher && status.queue ? "launcher.queue.take_search_note"
                                                               : "launcher.queue.take_note"));
        ImGui::Dummy({0, Dp(14)});
        const float height = Dp(36);
        const bool busy = status.busy;
        const char* go = texts::T(queued ? "launcher.queue.play_meanwhile" : "launcher.queue.take_it");
        const char* other = texts::T(queued ? "launcher.queue.leave" : "launcher.queue.hide");
        if (PrimaryButton("queue_go", go, {ButtonWidth(go, Icon::Play, height), height},
                          !busy && !queue_start_ && !searcher_start_, Icon::Play))
        {
            if (searcher)
            {
                searcher_start_ = true;
                if (status.queue) competitive_->LeaveQueue("ranked");
            }
            else
            {
                queue_start_ = queued ? 1 : 2;
                queue_took_ = !queued;
                if (!queued) competitive_->JoinQueue(check_.info->game_id.substr(0, 4), "notice");
            }
        }
        ImGui::SameLine(0, Dp(10));
        if (GhostButton("queue_other", other, {ButtonWidth(other, Icon::Close, height), height}, !busy, Icon::Close))
        {
            if (queued) competitive_->LeaveQueue();
            else if (searcher) searcher_hidden_ = status.searching_since_at;
            else queue_hidden_ = status.others_since_at;
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    // The bell at the flyout's top right, level with its overline (`line`
    // tall): a click turns the notification sound off or on (also on the
    // game's Options, Sound page). The cursor stays where it was.
    void DrawQueueBell(ImDrawList* draw, float line)
    {
        const float size = Dp(30);
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const ImVec2 center{std::floor(right - size * 0.5f + Dp(8)), std::floor(cursor.y + line * 0.5f)};
        const bool on = draft_.notification_sound;
        ImGui::SetCursorScreenPos({center.x - size * 0.5f, center.y - size * 0.5f});
        if (ClickArea("##queue_bell", {size, size}))
        {
            platform::SessionLogLine(std::string("Online: the notification sound turned ") + (on ? "off" : "on")
                                     + " (the queue's bell)");
            SaveNow([on](Settings& settings) { settings.notification_sound = !on; });
        }
        const bool hovered = ImGui::IsItemHovered();
        const float hover = Animate(ImGui::GetItemID(), hovered, 14.0f);
        if (hover > 0.0f)
            FillLeaning(draw, {center.x - size * 0.5f, center.y - Dp(13)}, {center.x + size * 0.5f, center.y + Dp(13)},
                        Col(color::accent, 0.16f * hover));
        DrawIcon(draw, on ? Icon::Bell : Icon::BellOff, center, Dp(17),
                 Col(Mix(on && !draft_.mute ? color::text : color::muted, color::accent, hover)));
        if (hovered)
            TooltipOver(center.x + size * 0.5f, center.y - size * 0.5f,
                        texts::T(!on           ? "launcher.queue.bell_off"
                                 : draft_.mute ? "launcher.queue.bell_muted"
                                               : "launcher.queue.bell_on"));
        ImGui::SetCursorScreenPos(cursor);
    }

    // The queue's offer, accepted for the player (UpdateQueue), over any page
    // as a card over the dimmed launcher while the game starts (a
    // challenge's dialog goes first). Or its question when there was no
    // match: whether the player stays in the queue (Escape and B too) or
    // leaves it.
    void DrawQueueOffer()
    {
        const auto& status = competitive_status_;
        const bool offered = QueueOpen() && status.queue && status.queue->state == "offered";
        const bool shown = (offered || QueueAsks()) && CurrentChallengeView() == ChallengeView::None;
        if (shown && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            ImGui::OpenPopup("RankedOffer");
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const float width = std::min(Dp(520), viewport->Size.x - Dp(48));
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({width, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(30, 26));
        if (BeginDialog("RankedOffer", false))
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {Dp(10), 0.0f});
            if (!shown) ImGui::CloseCurrentPopup();
            else DrawQueueOfferContents();
            ImGui::PopStyleVar();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    void DrawQueueOfferContents()
    {
        const auto& fonts = CurrentFonts();
        const auto& status = competitive_status_;
        const auto& entry = *status.queue;
        const bool asks = QueueAsks();
        const auto question = overlay::QueueQuestionFor(entry.notice);
        const ImVec4 tint = color::accent;
        auto* draw = ImGui::GetWindowDrawList();
        DrawDialogCard(tint);
        const float right_edge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float disc = Dp(46);
        DialogBadge(draw, {top.x + disc * 0.5f, top.y + Dp(2) + disc * 0.5f}, disc, Icon::Trophy, tint);
        ImGui::SetCursorScreenPos({top.x + disc + Dp(20), top.y});
        ImGui::BeginGroup();
        DrawTracked(draw, fonts.caption, ImGui::GetCursorScreenPos(), Col(tint, 0.95f),
                    texts::T("launcher.queue.overline"), Dp(1.4f));
        ImGui::Dummy({0, FontSize(fonts.caption) + Dp(5)});
        SectionTitle(asks ? question.title : texts::T("launcher.queue.found"));
        ImGui::Dummy({0, Dp(3)});
        TextWrappedColored(fonts.body, Mix(color::muted, color::text, 0.45f),
                           asks ? question.detail : texts::T("launcher.queue.going_detail"));
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos({top.x, std::max(top.y + disc + Dp(4), ImGui::GetItemRectMax().y)});
        ImGui::Dummy({0, Dp(18)});
        // Who didn't take the match with TAKE IT answers in the game.
        if (!asks && !queue_took_)
        {
            TextWrappedColored(fonts.caption, color::muted, texts::T("launcher.queue.screen_note"));
            ImGui::Dummy({0, Dp(18)});
        }
        DialogDivider();
        ImGui::Dummy({0, Dp(18)});
        const float row = ImGui::GetCursorScreenPos().y, height = Dp(40);
        const bool busy = status.busy;
        if (asks)
        {
            const char *leave = texts::T("launcher.queue.leave_queue"), *stay = texts::T("launcher.queue.stay");
            const float leave_width = ButtonWidth(leave, Icon::Close, height);
            const float stay_width = ButtonWidth(stay, Icon::Check, height);
            ImGui::SetCursorScreenPos({right_edge - leave_width - Dp(10) - stay_width, row});
            if (GhostButton("queue_leave", leave, {leave_width, height}, !busy, Icon::Close)) competitive_->LeaveQueue();
            ImGui::SameLine(0, Dp(10));
            if (PrimaryButton("queue_stay", stay, {stay_width, height}, !busy, Icon::Check)
                || (CancelPressed() && !busy))
                competitive_->JoinQueue(check_.info->game_id.substr(0, 4), "launcher");
            ImGui::SetItemDefaultFocus();
            if (ImGui::IsWindowAppearing()) ImGui::SetNavCursorVisible(true);
        }
        else
        {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            Spinner({pos.x + Dp(8), pos.y + height * 0.5f}, Dp(7), Col(tint));
            DrawLabel(draw, fonts.body, {pos.x + Dp(26), pos.y + (height - FontSize(fonts.body)) * 0.5f},
                      Col(color::text), texts::T("launcher.queue.starting_game"));
        }
        ImGui::SetCursorScreenPos({ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x, row});
        ImGui::Dummy({1.0f, height});
    }

    // Nothing on its way from the profile service or Discord (for
    // development captures).
    bool CompetitiveSettled() const
    {
        if (!competitive_) return true;
        const auto& status = competitive_status_;
        const bool discord_due = status.state == CompetitiveService::State::SignedIn
            && !status.info.discord_application.empty();
        const auto discord = discord_status_.state;
        const bool discord_settled = !discord_friends_ || discord == DiscordFriends::State::Missing
            || (discord != DiscordFriends::State::Connecting && (discord != DiscordFriends::State::Off || !discord_due));
        return status.state != CompetitiveService::State::Connecting && !status.busy && discord_settled;
    }

    // ------------------------------------------- profiles of this computer
    // A profile that signed in here is remembered (KnownProfile), so that
    // after signing out the launcher can offer it again by name for a Mii of
    // the game save that plays for it. Signed out, the server tells for which
    // of those Miis a profile exists and how it signs in again (LookUpMiis):
    // a new profile is not made for a Mii that has one, which would split a
    // player in two (on the leaderboard, too).
    const std::vector<platform::KnownProfile>& KnownProfiles()
    {
        if (!known_profiles_read_)
        {
            known_profiles_read_ = true;
            known_profiles_ = platform::LoadKnownProfiles(platform::KnownProfilesFile(DataFolder(base_), file_.path));
        }
        return known_profiles_;
    }

    static std::string FriendCodeDigits(std::string_view text)
    {
        std::string out;
        for (const char c : text)
            if (c >= '0' && c <= '9') out += c;
        return out;
    }

    // The signed-in profile, kept first in the remembered ones when it changes.
    void RememberProfile()
    {
        const auto& status = competitive_status_;
        if (status.serial == known_profiles_serial_) return;
        known_profiles_serial_ = status.serial;
        const auto& player = status.player;
        if (player.id <= 0 || status.server.empty()) return;
        platform::KnownProfile profile;
        profile.server = status.server;
        profile.player_id = player.id;
        profile.name = player.name;
        profile.account = player.account;
        const auto add = [&](const std::string& code) {
            if (!code.empty() && std::find(profile.friend_codes.begin(), profile.friend_codes.end(), code)
                                     == profile.friend_codes.end())
                profile.friend_codes.push_back(code);
        };
        add(player.friend_code);
        for (const auto& wfc : player.wfc) add(wfc.friend_code);
        auto profiles = KnownProfiles();
        const auto same = [&](const platform::KnownProfile& known) {
            return known.server == profile.server && known.player_id == profile.player_id;
        };
        if (!profiles.empty() && same(profiles.front()) && profiles.front().name == profile.name
            && profiles.front().account == profile.account && profiles.front().friend_codes == profile.friend_codes)
            return;
        profiles.erase(std::remove_if(profiles.begin(), profiles.end(), same), profiles.end());
        profiles.insert(profiles.begin(), std::move(profile));
        if (profiles.size() > 8) profiles.resize(8);
        try
        {
            platform::SaveKnownProfiles(platform::KnownProfilesFile(DataFolder(base_), file_.path), profiles);
            known_profiles_ = std::move(profiles);
        }
        catch (const std::exception& e)
        {
            platform::SessionLogLine(std::string("Online: the profiles of this computer are not kept: ") + e.what());
            known_profiles_ = std::move(profiles);
        }
    }

    // Signed out: the server is asked which of the game save's Miis play for
    // a profile (once for each list of them).
    void LookUpSaveMiis()
    {
        std::vector<std::uint32_t> ids;
        for (const auto& mii : InstalledMiis().miis)
            if (mii.friend_code && ids.size() < 32) ids.push_back(std::uint32_t(mii.friend_code));
        std::sort(ids.begin(), ids.end());
        competitive_->LookUpMiis(std::move(ids));
    }

    // The profile a Mii of the game save plays for, when one does: how it
    // signs in again ("game": that Mii's WFC login; "discord") and its name
    // when it signed in here. The server's answer counts; without one (an
    // older server, or none yet) what this computer remembers.
    struct MiiProfile
    {
        std::string sign_in;
        std::string name;
    };
    std::optional<MiiProfile> ProfileOfMii(const platform::InstalledMii& mii)
    {
        if (!mii.friend_code) return std::nullopt;
        const auto& status = competitive_status_;
        const std::string code = FriendCodeDigits(platform::FriendCodeText(mii.friend_code));
        MiiProfile profile;
        std::string remembered;
        for (const auto& known : KnownProfiles())
        {
            if (known.server != status.server) continue;
            for (const auto& own : known.friend_codes)
                if (FriendCodeDigits(own) == code && remembered.empty())
                {
                    profile.name = known.name;
                    remembered = known.account == "mii" ? "game" : known.account;
                }
        }
        const auto id = std::uint32_t(mii.friend_code);
        if (std::find(status.known_asked.begin(), status.known_asked.end(), id) != status.known_asked.end())
        {
            for (const auto& [known_id, sign_in] : status.known_miis)
                if (known_id == id) profile.sign_in = sign_in;
        }
        else profile.sign_in = remembered;
        if (profile.sign_in != "game" && profile.sign_in != "discord") return std::nullopt;
        return profile;
    }

    // ------------------------------------------------- Online player profile
    // Signed out, the page offers the ways to a profile, top to bottom: the
    // profiles this computer's game save brings back (Continue), Connect
    // Discord (a profile on any computer) and Create a profile, then Import
    // (an old save's Miis that have been online). Signing in shows its code;
    // what keeps the server from being used shows instead.
    void OnlineWelcome()
    {
        using State = CompetitiveService::State;
        const auto& status = competitive_status_;
        const auto& fonts = CurrentFonts();
        PageHeader(texts::T("match_setup.profile_page.title"), texts::T("match_setup.profile_page.about"));
        switch (status.state)
        {
        case State::SignedOut:
            WelcomeBackCard();
            ProfileChoices();
            break;
        case State::SigningIn:
        {
            BeginCard("##online_signing_in", nullptr);
            const float width = ImGui::GetContentRegionAvail().x, left = ImGui::GetCursorPosX();
            const auto centred = [&](ImFont* font, const ImVec4& tint, const std::string& text) {
                ImGui::SetCursorPosX(left + std::max(0.0f, (width - TextSize(font, text.c_str()).x) * 0.5f));
                TextColored(font, tint, text.c_str());
            };
            ImGui::Dummy({0, Dp(6)});
            centred(fonts.heading, color::text, texts::T("match_setup.welcome.finish_in_browser"));
            centred(fonts.body, color::muted, texts::T("match_setup.welcome.check_code"));
            ImGui::Dummy({0, Dp(4)});
            centred(fonts.title, color::accent, status.code);
            ImGui::Dummy({0, Dp(10)});
            const char *again = texts::T("match_setup.welcome.open_again"),
                *stop = texts::T("match_setup.buttons.cancel");
            const float again_w = ButtonWidth(again, Icon::Link, Dp(40)),
                stop_w = ButtonWidth(stop, Icon::None, Dp(40));
            ImGui::SetCursorPosX(left + std::max(0.0f, (width - again_w - Dp(10) - stop_w) * 0.5f));
            if (SecondaryButton("sign_in_again", again, {again_w, Dp(40)}, !status.url.empty(), Icon::Link))
                SDL_OpenURL(status.url.c_str());
            ImGui::SameLine(0, Dp(10));
            if (GhostButton("sign_in_stop", stop, {stop_w, Dp(40)}))
                competitive_->StopSignIn();
            ImGui::Dummy({0, Dp(6)});
            EndCard();
            break;
        }
        case State::Connecting:
        {
            BeginCard("##online_connecting", nullptr);
            auto* draw = ImGui::GetWindowDrawList();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            Spinner({at.x + Dp(10), at.y + Dp(12)}, Dp(8), Col(color::muted));
            DrawLabel(draw, fonts.body, {at.x + Dp(28), at.y + Dp(12) - FontSize(fonts.body) * 0.5f}, Col(color::muted),
                      texts::T("match_setup.welcome.connecting"));
            ImGui::Dummy({ImGui::GetContentRegionAvail().x, Dp(24)});
            EndCard();
            break;
        }
        case State::NoServer:
            Callout(texts::T("match_setup.welcome.no_server",
                             {{"key", "online.profile_server"}, {"file", PathUtf8(file_.path.filename())}}),
                    color::warning, Icon::Warning);
            break;
        default:
            Callout(status.error.empty()
                        ? std::string(texts::T("match_setup.welcome.no_answer"))
                        : texts::T("match_setup.welcome.error_retry",
                                   {{"error", status.error + (status.error.back() != '.' ? "." : "")}}),
                    color::warning, Icon::Warning);
            break;
        }

        // The server, for those who run their own.
        std::string host = status.server.empty() ? draft_.profile_server : status.server;
        if (const auto scheme = host.find("://"); scheme != std::string::npos) host.erase(0, scheme + 3);
        const std::string server = texts::T("match_setup.welcome.server", {{"host", host}})
            + (status.info.version.empty() ? std::string() : "  ·  " + status.info.version);
        ImGui::Dummy({0, Dp(2)});
        const float width = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX()
                             + std::max(0.0f, (width - TextSize(fonts.caption, server.c_str()).x) * 0.5f));
        TextColored(fonts.caption, color::dim, server.c_str());
        if (status.state == State::SignedOut && status.info.test) CompetitiveTestSignIn();
    }

    // The profiles this computer's game save brings back: its Miis that play
    // for one (ProfileOfMii), each with Continue. Its online slot signs in
    // (servers from 1.3.0), as the game's own WFC login would, without the game.
    void WelcomeBackCard()
    {
        std::vector<std::pair<const platform::InstalledMii*, MiiProfile>> back;
        for (const auto& mii : InstalledMiis().miis)
            if (const auto profile = ProfileOfMii(mii)) back.emplace_back(&mii, *profile);
        if (back.empty()) return;
        const auto& status = competitive_status_;
        const auto& fonts = CurrentFonts();
        BeginCard("##welcome_back", texts::T("match_setup.profile_page.back.title"),
                  texts::T("match_setup.profile_page.back.about"), Icon::Person);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x, height = Dp(58), figure = Dp(42), button = Dp(160);
        // A few at first: a family's computer may have many.
        constexpr std::size_t kShown = 3;
        const std::size_t shown = show_all_back_ ? back.size() : std::min(back.size(), kShown);
        for (std::size_t n = 0; n < shown; ++n)
        {
            const auto& [mii, profile] = back[n];
            ImGui::PushID(int(n));
            const ImVec2 at = ImGui::GetCursorScreenPos();
            draw->AddRectFilled(at, {at.x + width, at.y + height}, Col(color::field));
            draw->AddRect(at, {at.x + width, at.y + height}, Col(color::border, 0.8f));
            DrawMii(draw, {at.x + Dp(12) + figure * 0.5f, at.y + height * 0.5f}, figure, mii->favorite_color,
                    mii->record);
            const float left = at.x + Dp(12) + figure + Dp(14), room = at.x + width - button - Dp(24) - left;
            const float block = FontSize(fonts.label) + Dp(2) + FontSize(fonts.caption);
            const float top = at.y + (height - block) * 0.5f;
            DrawClipped(draw, fonts.label, {left, top}, room, color::text, profile.name.empty() ? mii->name : profile.name);
            DrawClipped(draw, fonts.caption, {left, top + FontSize(fonts.label) + Dp(2)}, room, color::muted,
                        texts::T("match_setup.profile_page.back.mii",
                                 {{"mii", mii->name}, {"code", platform::FriendCodeText(mii->friend_code)}}));
            ImGui::SetCursorScreenPos({at.x + width - button - Dp(12), at.y + (height - Dp(40)) * 0.5f});
            if (profile.sign_in == "discord")
            {
                // A server before 1.3.0: Discord brings that profile back.
                if (status.info.discord && DiscordButton("back_discord", texts::T("match_setup.discord.connect"),
                                                         {button, Dp(40)})
                    && !status.busy)
                    competitive_->SignIn();
            }
            else
            {
                const auto slot = platform::ReadOnlineSlot(mii->slot);
                const bool can = status.info.Profiles() && slot && !status.busy;
                const char* label = texts::T("match_setup.profile_page.back.continue");
                if (n == 0 ? PrimaryButton("back_continue", label, {button, Dp(40)}, can, Icon::Play)
                           : SecondaryButton("back_continue", label, {button, Dp(40)}, can, Icon::Play))
                {
                    continuing_ = mii->create_id;
                    competitive_->SaveSignIn(slot->user_id, slot->gsbrcd);
                }
                if (!status.info.Profiles() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", texts::T("match_setup.profile_page.back.old_server"));
            }
            ImGui::SetCursorScreenPos(at);
            ImGui::Dummy({width, height});
            if (n + 1 < shown) ImGui::Dummy({0, Dp(4)});
            ImGui::PopID();
        }
        if (shown < back.size())
        {
            ImGui::Dummy({0, Dp(4)});
            const std::string more = texts::Count("match_setup.profile_page.back.more", back.size() - shown);
            if (GhostButton("back_more", more.c_str(), MinSize{{0.0f, Dp(32)}}))
                show_all_back_ = true;
        }
        if (continuing_ && !status.mii_error.empty())
        {
            ImGui::Dummy({0, Dp(8)});
            Callout(status.mii_error + (status.mii_error.back() == '.' ? "" : "."), color::danger, Icon::Error);
        }
        EndCard();
    }

    // The two ways to a profile side by side: Connect Discord (the profile on
    // any computer: a known Discord account brings its profile back) and
    // Create a profile (a name and a face, no account), then Import.
    void ProfileChoices()
    {
        const auto& status = competitive_status_;
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        struct Choice
        {
            const char* title;
            const char* text;
            ImVec4 tint;
        };
        const Choice choices[] = {
            {texts::T("match_setup.discord.connect"), texts::T("match_setup.profile_page.discord_about"),
             color::discord},
            {texts::T("match_setup.profile_page.create.title"), texts::T("match_setup.profile_page.create.about"),
             color::accent},
        };
        const float width = ImGui::GetContentRegionAvail().x;
        const float gap = Dp(14), tile = (width - gap) * 0.5f, pad = Dp(22), band = Dp(68), button = Dp(44);
        const float text_width = tile - pad * 2;
        float text_height = 0.0f;
        for (const auto& choice : choices)
            text_height = std::max(text_height, fonts.body->CalcTextSizeA(FontSize(fonts.body), FLT_MAX, text_width,
                                                                          choice.text).y);
        // As the cards: the icon and title in the band, the text under it, the button at the bottom.
        const float height = band + pad + text_height + Dp(18) + button + pad;
        const ImVec2 top = ImGui::GetCursorScreenPos();
        for (int n = 0; n < 2; ++n)
        {
            const Choice& choice = choices[n];
            const ImVec2 at{top.x + n * (tile + gap), top.y};
            const ImVec2 end{at.x + tile, at.y + height};
            FillCut(draw, at, {end.x, at.y + band}, Col(color::card_head), Dp(22));
            draw->AddRectFilled({at.x, at.y + band}, end, Col(color::card));
            const ImVec2 icon{at.x + pad + Dp(20), at.y + band * 0.5f};
            DrawIconTile(draw, icon, Dp(40, 38), n == 0 ? Icon::None : Icon::Person, Dp(17), choice.tint);
            if (n == 0) DrawDiscordMark(draw, icon, Dp(22), IM_COL32_WHITE);
            ImGui::SetCursorScreenPos({at.x + pad + Dp(54), std::floor(icon.y - FontSize(fonts.section) * 0.49f)});
            SectionTitle(choice.title, color::text, tile - pad * 2 - Dp(54));
            draw->AddText(fonts.body, FontSize(fonts.body), {at.x + pad, at.y + band + pad}, Col(color::soft),
                          choice.text, nullptr, text_width);
            ImGui::SetCursorScreenPos({at.x + pad, end.y - pad - button});
            const auto unavailable = [&](const char* why) {
                ImGui::Dummy({text_width, (button - FontSize(fonts.body)) * 0.5f});
                ImGui::SetCursorScreenPos({at.x + pad, ImGui::GetCursorScreenPos().y});
                TextColored(fonts.body, color::dim, why);
            };
            if (n == 0)
            {
                if (!status.info.discord) unavailable(texts::T("match_setup.discord.not_offered"));
                else
                {
                    ImGui::BeginDisabled(status.busy);
                    if (DiscordButton("online_connect", texts::T("match_setup.discord.connect"), {text_width, button},
                                      true))
                        competitive_->SignIn();
                    ImGui::EndDisabled();
                }
            }
            else if (!status.info.mii) unavailable(texts::T("match_setup.choices.no_mii"));
            else if (PrimaryButton("online_create", texts::T("match_setup.profile_page.create.button"),
                                   {text_width, button}, !status.busy, Icon::Person))
                OpenProfileMaker(false);
        }
        ImGui::SetCursorScreenPos(top);
        ImGui::Dummy({width, height});
        ImGui::Dummy({0, Dp(2)});
        const char* import = texts::T("match_setup.profile_page.import.link");
        const float link = std::min(width, ButtonWidth(import, Icon::Copy, Dp(34)));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (width - link) * 0.5f));
        if (GhostButton("profile_import", import, {link, Dp(34)}, config_ok_, Icon::Copy)) profile_import_prompt_ = true;
    }

    // ------------------------------------------------------- profile maker
    // Create a profile (signed out), or finish one a Discord sign-in made (its
    // name and face chosen here): one name, which the game's Mii takes too,
    // and a face, a new one or that of a Mii of this computer.
    void OpenProfileMaker(bool finish)
    {
        maker_ = ProfileMaker{};
        maker_.open = true;
        maker_.finish = finish;
        maker_.created = std::int64_t(std::time(nullptr));
        const std::uint32_t seed = std::random_device{}();
        maker_.color = int(seed % 12);
        RollMakerFace(seed);
        if (finish) maker_.name = competitive_status_.player.name;
        page_ = PageOnlineSettings;
        page_scroll_top_ = true;
    }

    // A new random face for the maker's new Mii, from the Wii's own Mii
    // maker (its favourite colour stays the maker's).
    void RollMakerFace(std::uint32_t seed)
    {
        maker_.seed = seed;
        maker_.face = platform::mii::ReadMiiFace(platform::MakeRandomMii("Mii", seed, maker_.created));
    }

    // The Mii of this computer the maker took, if it is still there.
    const platform::InstalledMii* MakerChosenMii()
    {
        if (!maker_.chosen) return nullptr;
        for (const auto& mii : InstalledMiis().miis)
            if (mii.create_id == *maker_.chosen) return &mii;
        return nullptr;
    }

    // The name the Mii has in the game: the profile's, fitted to 10 characters.
    std::string MakerMiiName() const
    {
        const std::string name = TrimmedProfileName(maker_.name);
        return name.empty() ? std::string() : platform::FitMiiName(name);
    }

    // The maker's new Mii as its record (its create ID from `created`).
    // Throws for a name ValidMiiName refuses.
    std::string MakerNewRecord(std::int64_t created)
    {
        auto record = platform::MakeRandomMii(MakerMiiName(), maker_.seed, created, maker_.color);
        auto face = maker_.face;
        face.favorite_color = maker_.color;
        platform::mii::WriteMiiFace(face, record);
        return record;
    }

    // The Miis of this computer a new profile may start from: none that plays
    // for a profile, nor one with a friend code the server hasn't said about
    // (it asks only while signed out).
    std::vector<platform::InstalledMii> FreeMiis()
    {
        const auto& asked = competitive_status_.known_asked;
        std::vector<platform::InstalledMii> free;
        for (const auto& mii : InstalledMiis().miis)
        {
            const bool told = !mii.friend_code
                || std::find(asked.begin(), asked.end(), std::uint32_t(mii.friend_code)) != asked.end();
            if (told && !ProfileOfMii(mii)) free.push_back(mii);
        }
        return free;
    }

    // What keeps the maker from going on, told beside its button; empty when it can.
    std::string MakerBlocker()
    {
        const std::string name = TrimmedProfileName(maker_.name);
        if (!ValidProfileName(maker_.name))
            return name.empty() ? texts::T("match_setup.profile_page.create.choose_name")
                                : texts::T("match_setup.profile_page.create.name_rule");
        const auto& status = competitive_status_;
        const bool own = maker_.finish && name == status.player.name;
        if (!own && status.name_free && !*status.name_free && status.checked_name == name)
            return texts::T("match_setup.profile_page.create.name_taken");
        if (maker_.chosen) return MakerChosenMii() ? std::string() : texts::T("match_setup.profile_page.create.gone");
        if (!platform::ValidMiiName(MakerMiiName())) return texts::T("match_setup.profile_page.create.mii_name");
        const auto& miis = InstalledMiis();
        using platform::MiiDatabaseState;
        if (miis.state == MiiDatabaseState::Damaged) return texts::T("match_setup.wizard.blockers.damaged");
        if (miis.state == MiiDatabaseState::Unusable) return miis.error;
        if (miis.Full()) return texts::T("match_setup.wizard.blockers.full");
        return {};
    }

    void ProfileMakerPage()
    {
        const auto& status = competitive_status_;
        const auto& fonts = CurrentFonts();
        PageHeader(maker_.finish ? texts::T("match_setup.profile_page.finish.title")
                                 : texts::T("match_setup.profile_page.create.page_title"),
                   maker_.finish ? texts::T("match_setup.profile_page.finish.about")
                                 : texts::T("match_setup.profile_page.create.page_about"));
        BeginCard("##profile_maker", nullptr);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        if (BeginRows("##profile_maker_rows"))
        {
            Row(texts::T("match_setup.profile_page.create.name"), texts::T("match_setup.profile_page.create.name_about"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            if (ImGui::InputTextWithHint("##profile_name", texts::T("match_setup.profile_page.create.name_hint"),
                                         &maker_.name, ImGuiInputTextFlags_CallbackCharFilter, NameCharacters))
                maker_.typed_at = SDL_GetTicks();
            // Whether it is free, asked once the name rests a moment.
            const std::string name = TrimmedProfileName(maker_.name);
            const bool own = maker_.finish && name == status.player.name;
            if (status.info.Profiles() && ValidProfileName(maker_.name) && !own && name != maker_.asked_name
                && SDL_GetTicks() - maker_.typed_at >= 400)
            {
                maker_.asked_name = name;
                competitive_->CheckName(name);
            }
            if (!own && status.checked_name == name && status.name_free)
            {
                ImGui::Dummy({0, Dp(2)});
                TextColored(fonts.caption, *status.name_free ? color::success : color::warning,
                            *status.name_free ? texts::T("match_setup.profile_page.create.name_free")
                                              : texts::T("match_setup.profile_page.create.name_taken"));
            }

            EndRows();
        }
        {
            // The face, the whole width: the Mii, its colour, another face or the editor.
            ImGui::Dummy({0, Dp(6)});
            const ImVec2 line = ImGui::GetCursorScreenPos();
            draw->AddRectFilled(line, {line.x + width, line.y + Dp(1)}, Col(color::border));
            ImGui::Dummy({width, Dp(12)});
            TextColored(fonts.label, color::text, texts::T("match_setup.profile_page.create.face"));
            TextColored(fonts.caption, color::muted, texts::T("match_setup.profile_page.create.face_about"));
            ImGui::Dummy({0, Dp(8)});
            const auto* chosen = MakerChosenMii();
            const float figure = Dp(112);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            std::string preview(platform::mii::kMiiRecordBytes, '\0');
            int colour = maker_.color;
            if (chosen)
            {
                preview = chosen->record;
                colour = chosen->favorite_color;
            }
            else
            {
                auto face = maker_.face;
                face.favorite_color = maker_.color;
                platform::mii::WriteMiiFace(face, preview);
            }
            DrawMii(draw, {at.x + figure * 0.5f, at.y + figure * 0.5f}, figure, colour, preview, 2);
            ImGui::SetCursorScreenPos({at.x + figure + Dp(24), at.y});
            ImGui::BeginGroup();
            if (chosen)
            {
                TextColored(fonts.label, color::text,
                            texts::T("match_setup.profile_page.create.using", {{"mii", chosen->name}}).c_str());
                ImGui::Dummy({0, Dp(6)});
                const char* fresh = texts::T("match_setup.profile_page.create.new_face");
                if (SecondaryButton("maker_new_face", fresh, MinSize{{0.0f, Dp(36)}}, true,
                                    Icon::Refresh))
                    maker_.chosen.reset();
            }
            else
            {
                TextColored(fonts.label, color::text, texts::T("match_setup.mii.favourite_colour"));
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(4));
                TextColored(fonts.caption, color::muted, kMiiColorNames[maker_.color]);
                ImGui::Dummy({0, Dp(2)});
                const float swatches = ImGui::GetContentRegionAvail().x;
                MiiColorSwatches("##maker_colour", &maker_.color, Dp(30), swatches >= Dp(30 * 12 + 10 * 11) ? 12 : 6);
                ImGui::Dummy({0, Dp(6)});
                const char* another = texts::T("match_setup.wizard.another_face");
                if (SecondaryButton("maker_another_face", another, MinSize{{0.0f, Dp(36)}},
                                    true, Icon::Refresh))
                    RollMakerFace(std::random_device{}());
                ImGui::SameLine(0, Dp(10));
                const char* edit = texts::T("match_setup.wizard.edit_face");
                if (SecondaryButton("maker_edit_face", edit, MinSize{{0.0f, Dp(36)}}, true,
                                    Icon::Paint))
                    OpenMiiEditor(true, preview, false, true);
            }
            ImGui::EndGroup();
            const float bottom = std::max(ImGui::GetItemRectMax().y, at.y + figure);
            ImGui::SetCursorScreenPos({at.x, bottom});
            ImGui::Dummy({0, Dp(4)});
            // Or the face of a Mii this computer has (one that plays for no profile).
            const auto free = FreeMiis();
            if (!free.empty())
            {
                ImGui::Dummy({0, Dp(6)});
                TextColored(fonts.caption, color::muted, texts::T("match_setup.profile_page.create.or_mii"));
                ImGui::Dummy({0, Dp(2)});
                if (MiiGrid("##maker_miis", free, maker_.chosen) && !maker_.typed_at && maker_.name.empty())
                    if (const auto* mii = MakerChosenMii()) maker_.name = mii->name;
            }
        }
        ImGui::Dummy({0, Dp(10)});
        if (!maker_.finish)
            TextWrappedColored(fonts.caption, color::dim, texts::T("match_setup.profile_page.create.no_discord"));
        const std::string error = maker_.finish ? status.profile_error : status.mii_error;
        if (!error.empty() && maker_.tried)
        {
            ImGui::Dummy({0, Dp(8)});
            Callout(error + (error.back() == '.' ? "" : "."), color::danger, Icon::Error);
        }
        ImGui::Dummy({0, Dp(14)});
        const std::string blocker = MakerBlocker();
        const ImVec2 bar = ImGui::GetCursorScreenPos();
        const bool busy = status.busy || maker_.creating || maker_.saving;
        if (!maker_.finish && GhostButton("maker_back", texts::T("match_setup.buttons.back"), MinSize{Dp(110, 42)},
                                          !busy, Icon::Back))
            maker_ = ProfileMaker{};
        const float go = Dp(200);
        if (!blocker.empty() && (maker_.typed_at || maker_.chosen))
        {
            ImGui::SameLine(0, Dp(16));
            ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, bar.y + (Dp(42) - FontSize(fonts.caption)) * 0.5f});
            TextColored(fonts.caption, color::warning, blocker.c_str());
        }
        ImGui::SetCursorScreenPos({bar.x + width - go, bar.y});
        const bool ready = blocker.empty() && !busy
            && (maker_.finish ? status.state == CompetitiveService::State::SignedIn
                              : status.state == CompetitiveService::State::SignedOut);
        const char* label = busy ? texts::T("match_setup.profile_page.create.working")
            : maker_.finish     ? texts::T("match_setup.buttons.save")
                                : texts::T("match_setup.profile_page.create.button");
        if (PrimaryButton("maker_go", label, {go, Dp(42)}, ready, maker_.finish ? Icon::Check : Icon::Play))
            FinishProfileMaker();
        EndCard();
    }

    // The maker's Mii in this computer's game save: the chosen one, or the new
    // one made now (once: a second try uses it). Its record; empty after a failure, told.
    std::string MakeMakerMii()
    {
        if (const auto* mii = MakerChosenMii()) return mii->record;
        try
        {
            const auto folder = SaveFolder();
            std::string record;
            // A create ID already there is made again: another one, the same face.
            for (int attempt = 0;; ++attempt)
            {
                record = MakerNewRecord(std::int64_t(std::time(nullptr)) + 4 * attempt);
                try
                {
                    platform::AddMii(record, folder, SaveTitleOf(Release()), folder / "backups");
                    ForgetInstalledMiis();
                    break;
                }
                catch (const platform::MiiCreateIdTaken&) { if (attempt == 2) throw; }
            }
            maker_.chosen = platform::MiiRecordCreateId(record);
            return record;
        }
        catch (const std::exception& e)
        {
            Notice(texts::T("match_setup.mii.not_made", {{"error", e.what()}}), NoticeKind::Error);
            return {};
        }
    }

    // Create: the Mii, then the profile by its name; the Mii becomes the
    // profile's when it succeeds (UpdateProfileMaker). Finish: the Mii
    // becomes the profile's now, then the name it chose.
    void FinishProfileMaker()
    {
        maker_.tried = true;
        const std::string record = MakeMakerMii();
        if (record.empty()) return;
        const std::string name = TrimmedProfileName(maker_.name);
        if (!maker_.finish)
        {
            maker_.creating = true;
            competitive_->MiiSignIn(name);
            return;
        }
        const auto& status = competitive_status_;
        ChooseOnlineMii(platform::MiiCreateIdText(platform::MiiRecordCreateId(record)));
        maker_.serial = status.profile_serial;
        bool asked = false;
        if (status.info.Profiles())
        {
            competitive_->ChooseMii(record);
            asked = true;
        }
        if (name != status.player.name)
        {
            renaming_to_ = name;
            rename_serial_ = status.profile_serial;
            competitive_->Rename(name);
            asked = true;
        }
        if (asked) maker_.saving = true;
        else maker_ = ProfileMaker{};
    }

    // Every frame: the maker's Create or Save that ended. Created, the Mii is
    // the profile's own (online.mii) and its face the profile's; saved, the
    // maker closes unless the name was refused (the page tells why).
    void UpdateProfileMaker()
    {
        const auto& status = competitive_status_;
        if (!maker_.open || status.busy) return;
        if (maker_.creating)
        {
            maker_.creating = false;
            const auto* mii = MakerChosenMii();
            if (status.state != CompetitiveService::State::SignedIn || !mii) return;
            ChooseOnlineMii(platform::MiiCreateIdText(mii->create_id));
            if (status.info.Profiles()) competitive_->ChooseMii(mii->record);
            // A Mii made on a try whose name was taken has that name: it takes the profile's.
            RenameOwnMii();
            if (!capture_)
                Notice(texts::T("match_setup.wizard.online_as", {{"name", status.player.name}}), NoticeKind::Success);
            maker_ = ProfileMaker{};
            return;
        }
        if (maker_.saving && status.profile_serial != maker_.serial)
        {
            maker_.saving = false;
            if (status.profile_error.empty()) maker_ = ProfileMaker{};
        }
    }

    // Every frame: a new sign-in (Status::sign_ins). Continue's Mii is the
    // profile's own; a profile Discord just made gets its name and face
    // chosen (the maker, as Finish); a Discord account that brought its
    // profile back says so.
    void UpdateSignIns()
    {
        const auto& status = competitive_status_;
        if (status.sign_ins == seen_sign_ins_) return;
        seen_sign_ins_ = status.sign_ins;
        if (status.state != CompetitiveService::State::SignedIn) return;
        if (continuing_)
        {
            const auto id = *continuing_;
            continuing_.reset();
            ChooseOnlineMii(platform::MiiCreateIdText(id));
            for (const auto& mii : InstalledMiis().miis)
                if (mii.create_id == id && status.info.Profiles()) competitive_->ChooseMii(mii.record);
            if (!capture_)
                Notice(texts::T("match_setup.profile_page.welcome_back", {{"name", status.player.name}}),
                       NoticeKind::Success);
        }
        else if (status.created)
            OpenProfileMaker(true);
        else if (status.welcome_back && !capture_)
            Notice(texts::T("match_setup.profile_page.welcome_back", {{"name", status.player.name}}),
                   NoticeKind::Success);
    }

    // Every frame: what the server keeps to bring the signed-in profile back
    // (Status::restore), used when this computer's game save lacks it. The
    // slot of this game version's Mii, with its Mii (the profile's face when
    // it is that Mii, else the slot's own copy), goes into the save; without
    // one, the profile's face alone is added. That Mii is the profile's own.
    void UpdateRestore()
    {
        const auto& status = competitive_status_;
        if (status.restore_serial == seen_restore_ || status.state != CompetitiveService::State::SignedIn) return;
        seen_restore_ = status.restore_serial;
        if (capture_) return;
        const auto& restore = status.restore;
        const auto& miis = InstalledMiis().miis;
        const auto here = [&](const std::array<unsigned char, 8>& id) {
            return std::find_if(miis.begin(), miis.end(),
                                [&](const platform::InstalledMii& mii) { return mii.create_id == id; });
        };
        const auto title = SaveTitleOf(Release());
        std::string game;
        for (const int shift : {24, 16, 8, 0}) game += char(Release().title_id >> shift);
        const auto folder = SaveFolder();
        try
        {
            for (const auto& saved : restore.slots)
            {
                if (saved.game != game) continue;
                const auto slot = platform::ReadOnlineSlot(saved.bytes);
                if (!slot) continue;
                const auto mii = here(slot->create_id);
                // The save has it already: the game's own copy is newer.
                if (mii != miis.end() && !mii->slot.empty())
                {
                    if (draft_.online_mii.empty()) ChooseOnlineMii(platform::MiiCreateIdText(slot->create_id));
                    return;
                }
                std::string record;
                if (restore.mii.size() == platform::mii::kMiiRecordBytes
                    && platform::MiiRecordCreateId(restore.mii) == slot->create_id)
                    record = restore.mii;
                else if (mii != miis.end()) record = mii->record;
                else
                {
                    record = slot->bytes.substr(platform::kOnlineSlotMiiOffset, platform::mii::kMiiRecordBytes);
                    if (platform::MiiRecordCreateId(record) != slot->create_id) continue;
                }
                platform::RestoreOnlineSlot(*slot, record, folder, title, folder / "backups");
                ForgetInstalledMiis();
                ChooseOnlineMii(platform::MiiCreateIdText(slot->create_id));
                Notice(texts::T("match_setup.profile_page.restored", {{"name", status.player.name}}),
                       NoticeKind::Success);
                return;
            }
            // No slot for this game version: the profile's face, to go online with.
            if (restore.mii.size() == platform::mii::kMiiRecordBytes && draft_.online_mii.empty())
            {
                const auto id = platform::MiiRecordCreateId(restore.mii);
                if (here(id) == miis.end())
                {
                    platform::AddMii(restore.mii, folder, title, folder / "backups");
                    ForgetInstalledMiis();
                }
                ChooseOnlineMii(platform::MiiCreateIdText(id));
            }
        }
        catch (const std::exception& e)
        {
            Notice(texts::T("match_setup.profile_page.not_restored", {{"error", e.what()}}), NoticeKind::Error);
        }
    }

    // The player's own Mii (online.mii), saved at once without the other
    // changes not saved yet; empty: none chosen.
    void ChooseOnlineMii(const std::string& id)
    {
        SaveNow([&](Settings& settings) { settings.online_mii = id; });
    }

    // This computer's Miis as tiles, the one `chosen` marked; true when a
    // click chose one (into `chosen`).
    bool MiiGrid(const char* id, const std::vector<platform::InstalledMii>& miis,
                 std::optional<std::array<unsigned char, 8>>& chosen_id)
    {
        bool clicked = false;
        ImGui::PushID(id);
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x, gap = Dp(10);
        const int columns = width > Dp(640) ? 3 : 2;
        const float tile = (width - gap * float(columns - 1)) / float(columns), height = Dp(62), figure = Dp(40);
        for (std::size_t n = 0; n < miis.size(); ++n)
        {
            const auto& mii = miis[n];
            if (n % std::size_t(columns)) ImGui::SameLine(0, gap);
            ImGui::PushID(int(n));
            const ImVec2 min = ImGui::GetCursorScreenPos(), max{min.x + tile, min.y + height};
            if (ClickArea("##mii", {tile, height}))
            {
                chosen_id = mii.create_id;
                clicked = true;
            }
            const bool chosen = chosen_id && *chosen_id == mii.create_id;
            const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 14.0f);
            const float active = Animate(ImGui::GetID("##chosen"), chosen, 12.0f);
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            draw->AddRectFilled(min, max, Col(Mix(Mix(color::field, color::card_hover, hover), color::accent_dark,
                                                  active)));
            draw->AddRect(min, max, Col(Mix(color::border, color::accent, active), 0.6f + 0.4f * active), 0.0f, 0,
                          Dp(1.0f + 0.5f * active));
            DrawMii(draw, {min.x + Dp(12) + figure * 0.5f, min.y + height * 0.5f}, figure, mii.favorite_color,
                       mii.record);
            const float text = min.x + Dp(12) + figure + Dp(12);
            const float block = FontSize(fonts.label) + Dp(2) + FontSize(fonts.caption);
            const float top = min.y + (height - block) * 0.5f;
            DrawClipped(draw, fonts.label, {text, top}, max.x - text - Dp(30), Mix(color::text, color::accent_hi, active),
                        mii.name);
            DrawClipped(draw, fonts.caption, {text, top + FontSize(fonts.label) + Dp(2)}, max.x - text - Dp(30),
                        color::muted,
                        mii.friend_code ? texts::T("match_setup.mii.friend_code",
                                                   {{"code", platform::FriendCodeText(mii.friend_code)}})
                                        : std::string(texts::T("match_setup.mii.no_friend_code")));
            if (active > 0.0f)
                DrawIcon(draw, Icon::Check, {max.x - Dp(18), min.y + height * 0.5f}, Dp(16), Col(color::accent, active));
            ImGui::PopID();
        }
        ImGui::PopID();
        return clicked;
    }

    // ------------------------------------------------------------ Mii editor
    // A Mii's face, name and favourite colour edited on the page it was
    // opened from (MiiEditorPage, until Save or Cancel), drawn as the game
    // draws its Miis from the game image's Mii parts: no Mii Channel needed.
    // A new Mii of Play with a Mii's first step takes its face; one of this
    // computer's is saved in its own slot by its create ID (ReplaceMii), so
    // it stays who it is online.
    void OpenMiiEditor(bool for_wizard, const std::string& record, bool add, bool name_locked)
    {
        if (record.size() != platform::mii::kMiiRecordBytes) return;
        MiiEditor editor;
        editor.open = true;
        editor.page = page_;
        editor.target = for_wizard ? MiiEditor::Target::Maker : MiiEditor::Target::Database;
        if (!for_wizard)
        {
            editor.folder = SaveFolder();
            editor.title = SaveTitleOf(Release());
        }
        editor.record = record;
        editor.add = add;
        editor.name_locked = name_locked;
        editor.face = editor.original_face = platform::mii::ReadMiiFace(record);
        editor.name = editor.original_name = for_wizard ? MakerMiiName() : platform::MiiRecordName(record);
        mii_editor_ = std::move(editor);
        page_scroll_top_ = true;
    }

    void CloseMiiEditor()
    {
        mii_editor_ = MiiEditor{};
        page_scroll_top_ = true;
    }

    // What keeps Save from going: a name the Mii library refuses (a new Mii
    // of Play with a Mii may have none yet: its first step names it), or a
    // face it can't draw.
    std::string MiiEditorBlocker() const
    {
        const auto& editor = mii_editor_;
        const bool unnamed = editor.target == MiiEditor::Target::Maker && editor.name.empty();
        if (!unnamed && !platform::ValidMiiName(editor.name)) return texts::T("match_setup.editor.name_rule");
        if (!platform::mii::ValidMiiFace(editor.face)) return texts::T("match_setup.editor.face_blocked");
        return {};
    }

    bool MiiEditorChanged() const
    {
        return !SameFace(mii_editor_.face, mii_editor_.original_face) || mii_editor_.name != mii_editor_.original_name;
    }

    void SaveMiiEditor()
    {
        auto& editor = mii_editor_;
        if (!MiiEditorBlocker().empty()) return;
        if (editor.target == MiiEditor::Target::Maker)
        {
            maker_.face = editor.face;
            maker_.color = editor.face.favorite_color;
            CloseMiiEditor();
            return;
        }
        auto record = editor.record;
        platform::mii::WriteMiiFace(editor.face, record);
        try
        {
            if (!editor.name_locked) platform::SetMiiRecordName(record, editor.name);
            const auto& folder = editor.folder;
            const auto title = editor.title.value_or(SaveTitleOf(Release()));
            // The player's own Mii, not made here yet, is added with this face.
            bool added = false;
            if (editor.add)
                try
                {
                    platform::AddMii(record, folder, title, folder / "backups");
                    added = true;
                }
                catch (const platform::MiiCreateIdTaken&) {}
            if (!added) platform::ReplaceMii(record, folder, title, folder / "backups");
            ForgetInstalledMiis();
            // The profile's own Mii: its face is the profile's everywhere.
            if (const auto own = PlayerOwnMii(); own && own->id == platform::MiiRecordCreateId(record)
                && competitive_status_.info.Profiles())
                competitive_->ChooseMii(record);
            Notice(texts::T("match_setup.editor.saved", {{"mii", platform::MiiRecordName(record)}}),
                   NoticeKind::Success);
            CloseMiiEditor();
        }
        catch (const platform::MiiNotFound&)
        {
            Notice(texts::T("match_setup.editor.gone"), NoticeKind::Error);
        }
        catch (const std::exception& error)
        {
            Notice(texts::T("match_setup.editor.not_saved", {{"error", error.what()}}), NoticeKind::Error);
        }
    }

    // An editor's page header (the Mii editor, a match preset's): a back
    // button before the title, which leaves as Cancel does, and its text.
    // Whether back was pressed.
    bool EditorHeader(const char* id, const char* title, const char* text)
    {
        return EditorPageHeader(id, title, text, texts::T("match_setup.buttons.back_without_saving"));
    }

    // The editor: the Mii's head large with its expression, name and
    // favourite colour on the left; its parts by section on the right, the
    // types as thumbnails of the head with each; Cancel, Undo, Random, Start
    // over and Save under them.
    void MiiEditorPage()
    {
        auto& editor = mii_editor_;
        const auto& fonts = CurrentFonts();
        const bool wizard = editor.target == MiiEditor::Target::Maker;
        ++mii_editor_frames_;
        if (EditorHeader("##mii_editor_back",
                         wizard ? texts::T("match_setup.editor.title_new") : texts::T("match_setup.editor.title_edit"),
                         wizard ? texts::T("match_setup.editor.about_new") : texts::T("match_setup.editor.about_edit")))
        {
            CloseMiiEditor();
            return;
        }
        const MiiEditor::Step before{editor.face, editor.name};
        BeginCard("##mii_editor", nullptr);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        const float left = std::clamp(width * 0.32f, Dp(220), Dp(256)), gap = Dp(26);

        // Left: the head, with the expression it shows.
        const float top = ImGui::GetCursorScreenPos().y;
        ImGui::BeginGroup();
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float side = left;
            const platform::mii::Expression expression{editor.expression};
            const MiiHeadLook look{HeadPixels(side), MiiHeadBackground::Favorite, expression};
            MiiFaces::Texture head = mii_faces_ ? mii_faces_->Head(editor.face, look, 2) : nullptr;
            if (head)
            {
                editor.shown = editor.face;
                editor.shown_expression = editor.expression;
                editor.has_shown = true;
            }
            else if (editor.has_shown && mii_faces_)
                head = mii_faces_->Cached(editor.shown, {look.size, MiiHeadBackground::Favorite,
                                                         platform::mii::Expression{editor.shown_expression}});
            const ImVec2 max{at.x + side, at.y + side};
            if (head)
                draw->AddImage(TextureId(head), at, max);
            else
            {
                const ImVec4 fill = MiiColor(editor.face.favorite_color);
                draw->AddRectFilled(at, max, Col(fill));
                const bool light = 0.2126f * fill.x + 0.7152f * fill.y + 0.0722f * fill.z > 0.6f;
                const auto parts = mii_faces_ ? mii_faces_->PartsState() : MiiFaces::Parts::None;
                const bool loading = parts == MiiFaces::Parts::Loading || parts == MiiFaces::Parts::Ready;
                if (loading)
                    Spinner({at.x + side * 0.5f, at.y + side * 0.5f}, Dp(18), Col(light ? color::window : color::text));
                else
                    DrawIcon(draw, Icon::Person, {at.x + side * 0.5f, at.y + side * 0.5f}, side * 0.5f,
                             Col(light ? color::window : color::text));
            }
            draw->AddRect(at, max, Col(color::border), 0.0f, 0, Dp(1));
            ImGui::Dummy({side, side});
            if (mii_faces_ && mii_faces_->PartsState() == MiiFaces::Parts::Failed)
            {
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + side);
                TextWrappedColored(fonts.caption, color::warning, texts::T("match_setup.editor.parts_unreadable"));
                ImGui::PopTextWrapPos();
            }
            ImGui::Dummy({0, Dp(4)});
            Pills("##mii_expression",
                  {texts::T("match_setup.editor.expressions.normal"), texts::T("match_setup.editor.expressions.smile"),
                   texts::T("match_setup.editor.expressions.angry"), texts::T("match_setup.editor.expressions.sad"),
                   texts::T("match_setup.editor.expressions.surprised"),
                   texts::T("match_setup.editor.expressions.blink"),
                   texts::T("match_setup.editor.expressions.open_mouth")},
                  &editor.expression, side, fonts.caption, Dp(26));
        }
        ImGui::EndGroup();
        const float left_height = ImGui::GetItemRectSize().y;

        // Right: the sections, and the chosen one's parts.
        ImGui::SameLine(0, gap);
        ImGui::BeginGroup();
        const float right = ImGui::GetContentRegionAvail().x;
        const auto& sections = MiiEditorSections();
        std::vector<const char*> names;
        for (const auto& section : sections) names.push_back(section.name);
        Pills("##mii_sections", names, &editor.section, right, fonts.body, Dp(34));
        ImGui::Dummy({0, Dp(4)});
        // As tall as the left column: the head stays in view while the parts scroll.
        const float panel = std::max(Dp(300), top + left_height - ImGui::GetCursorScreenPos().y);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(2, 4));
        ImGui::BeginChild("##mii_parts", {right, panel},
                          ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
        if (editor.section_shown != editor.section)
        {
            ImGui::SetScrollY(0.0f);
            editor.section_shown = editor.section;
        }
        for (const auto& row : sections[std::size_t(std::clamp(editor.section, 0, int(sections.size()) - 1))].rows)
            MiiEditorRowControl(row, editor.face);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::EndGroup();

        // Under both: the steps (Undo, Start over, Random) at the left, Cancel
        // and Save Mii at the right, all of one height.
        ImGui::Dummy({0, Dp(14)});
        const float button = Dp(36);
        const ImVec2 bar = ImGui::GetCursorScreenPos();
        // Undo and Start over are steps of their own, not changes to note.
        bool stepped = false;
        // The steps share the left half, framed like Cancel and Save Mii.
        const float step = (width * 0.5f - Dp(8) * 2) / 3;
        if (SecondaryButton("mii_editor_undo", texts::T("match_setup.editor.undo"), {step, button},
                            !editor.undo.empty(), Icon::Back))
        {
            editor.face = editor.undo.back().face;
            editor.name = editor.undo.back().name;
            editor.undo.pop_back();
            stepped = true;
        }
        ImGui::SameLine(0, Dp(8));
        if (SecondaryButton("mii_editor_reset", texts::T("match_setup.editor.start_over"), {step, button},
                            MiiEditorChanged(), Icon::Refresh))
        {
            editor.undo.push_back({editor.face, editor.name});
            editor.face = editor.original_face;
            editor.name = editor.original_name;
            stepped = true;
        }
        ImGui::SameLine(0, Dp(8));
        // A whole new face from the Wii's own Mii maker; the name and the
        // favourite colour stay, and Undo takes it back.
        if (SecondaryButton("mii_editor_random", texts::T("match_setup.editor.random"), {step, button}, true,
                            Icon::Dice))
        {
            editor.undo.push_back({editor.face, editor.name});
            const int color = editor.face.favorite_color;
            try
            {
                const auto random = platform::MakeRandomMii("Random", std::random_device{}(),
                                                            std::int64_t(std::time(nullptr)), color);
                editor.face = platform::mii::ReadMiiFace(random);
                editor.face.favorite_color = color;
            }
            catch (const std::exception& error)
            {
                editor.undo.pop_back();
                Notice(texts::T("match_setup.editor.no_random_face", {{"error", error.what()}}), NoticeKind::Error);
            }
            stepped = true;
        }
        const std::string blocker = MiiEditorBlocker();
        const char* save = wizard ? texts::T("match_setup.editor.use_face") : texts::T("match_setup.editor.save_mii");
        const float end_button = Dp(wizard ? 150 : 124);
        const float right_start = bar.x + width - end_button * 2 - Dp(8);
        if (!blocker.empty())
        {
            const ImVec2 size = TextSize(fonts.caption, blocker.c_str());
            DrawLabel(draw, fonts.caption, {right_start - Dp(14) - size.x, bar.y + (button - size.y) * 0.5f},
                      Col(color::warning), blocker.c_str());
        }
        ImGui::SetCursorScreenPos({right_start, bar.y});
        if (SecondaryButton("mii_editor_cancel", texts::T("match_setup.buttons.cancel"), {end_button, button}, true,
                            Icon::Close))
            CloseMiiEditor();
        ImGui::SameLine(0, Dp(8));
        if (PrimaryButton("mii_editor_save", save, {end_button, button},
                          blocker.empty() && (wizard || MiiEditorChanged()), Icon::Check))
            SaveMiiEditor();
        EndCard();
        if (!editor.open) return;
        if (stepped)
        {
            editor.gesture.clear();
            return;
        }

        // A change after a pause, or to another value, is a step Undo takes back.
        std::string changed;
        if (editor.name != before.name) changed = "name";
        for (const auto& field : platform::mii::kMiiFaceFields)
            if (editor.face.*field.value != before.face.*field.value) changed = field.name;
        if (!changed.empty())
        {
            if (changed != editor.gesture || editor.released) editor.undo.push_back(before);
            if (editor.undo.size() > 200) editor.undo.erase(editor.undo.begin());
            editor.gesture = changed;
            editor.released = false;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive()) editor.released = true;
    }

    // One row of a section: its label, and its thumbnails, swatches, slider or switch.
    void MiiEditorRowControl(const MiiEditorRow& row, platform::mii::MiiFace& face)
    {
        const auto& fonts = CurrentFonts();
        const float width = ImGui::GetContentRegionAvail().x - Dp(8);
        if (row.control == MiiControl::Name)
        {
            auto& editor = mii_editor_;
            TextColored(fonts.label, color::text, row.label);
            ImGui::Dummy({0, Dp(2)});
            ImGui::SetNextItemWidth(std::min(width, Dp(320)));
            ImGui::BeginDisabled(editor.name_locked);
            ImGui::InputTextWithHint("##mii_editor_name", texts::T("match_setup.mii.name_hint"), &editor.name,
                                     ImGuiInputTextFlags_CallbackCharFilter, NameCharacters);
            ImGui::EndDisabled();
            if (editor.name_locked)
                TextWrappedColored(fonts.caption, color::dim, texts::T("match_setup.editor.discord_name"));
            else if (!platform::ValidMiiName(editor.name))
                TextWrappedColored(fonts.caption, color::warning, texts::T("match_setup.editor.name_rule"));
            else
                TextWrappedColored(fonts.caption, color::dim, texts::T("match_setup.editor.name_about"));
            ImGui::Dummy({0, Dp(14)});
            return;
        }
        const auto& field = FaceField(row.field);
        int& value = face.*field.value;
        ImGui::PushID(row.field);
        // Without its part (no glasses, no mole...) the row has nothing to change.
        const bool off = row.needs && face.*FaceField(row.needs).value == FaceField(row.needs).min;
        ImGui::BeginDisabled(off);
        switch (row.control)
        {
        case MiiControl::Parts:
            TextColored(fonts.label, color::text, row.label);
            ImGui::Dummy({0, Dp(2)});
            MiiPartGrid(row, face, width);
            ImGui::Dummy({0, Dp(12)});
            break;
        case MiiControl::Colors:
        {
            TextColored(fonts.label, color::text, row.label);
            ImGui::Dummy({0, Dp(2)});
            const std::string name = row.field;
            const auto colour = [name](int v) {
                const auto rgb = platform::mii::MiiFieldColor(name, v).value_or(std::array<std::uint8_t, 3>{});
                return ImVec4{rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f, 1.0f};
            };
            const int count = field.max - field.min + 1;
            const bool favourite = std::string_view(row.field) == "favorite_color";
            if (favourite)
            {
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(6));
                TextColored(fonts.caption, color::muted, kMiiColorNames[std::clamp(value, 0, 11)]);
                ImGui::Dummy({0, Dp(2)});
            }
            const float swatch = Dp(34);
            const int per_row = std::clamp(int((width + Dp(10)) / (swatch + Dp(10))), 1, count);
            ColorSwatches("##colours", &value, count, colour, favourite ? kMiiColorNames : nullptr, swatch,
                          per_row > 6 && per_row < count ? 6 : per_row, field.min);
            ImGui::Dummy({0, Dp(12)});
            break;
        }
        case MiiControl::Slider:
        case MiiControl::Height:
        {
            const bool height = row.control == MiiControl::Height;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float label = Dp(150);
            const float line = ImGui::GetFrameHeight();
            DrawLabel(ImGui::GetWindowDrawList(), fonts.body, {at.x, at.y + (line - FontSize(fonts.body)) * 0.5f},
                      Col(color::text), row.label);
            ImGui::SetCursorScreenPos({at.x + label, at.y});
            const int shown = height ? field.max - value + 1 : value - field.min + 1;
            const std::string text = std::to_string(shown);
            StepSlider("##slider", &value, field.min, field.max, width - label, text.c_str(), height);
            ImGui::Dummy({0, Dp(6)});
            break;
        }
        case MiiControl::Toggle:
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float line = ImGui::GetFrameHeight();
            DrawLabel(ImGui::GetWindowDrawList(), fonts.body, {at.x, at.y + (line - FontSize(fonts.body)) * 0.5f},
                      Col(color::text), row.label);
            ImGui::SetCursorScreenPos({at.x + Dp(150), at.y + (line - Dp(kCheckbox)) * 0.5f});
            bool on = value != field.min;
            if (Checkbox("##toggle", &on)) value = on ? field.max : field.min;
            ImGui::SetCursorScreenPos({at.x, at.y + line});
            ImGui::Dummy({0, Dp(10)});
            break;
        }
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }

    // A part's values as tiles, each the head with that value (the square
    // of the head the part is in), the chosen one ringed. The heads come from
    // the worker as the tiles show; a tile shows its number until then.
    void MiiPartGrid(const MiiEditorRow& row, platform::mii::MiiFace& face, float width)
    {
        const auto& field = FaceField(row.field);
        auto* draw = ImGui::GetWindowDrawList();
        const auto& fonts = CurrentFonts();
        const float gap = Dp(8);
        const int columns = std::max(3, int((width + gap) / (Dp(72) + gap)));
        const float tile = (width - gap * float(columns - 1)) / float(columns), pad = Dp(3);
        const MiiHeadLook look{HeadPixels((tile - 2 * pad) / (2.0f * row.crop.half)), MiiHeadBackground::Transparent};
        const ImVec2 uv0{row.crop.x - row.crop.half, row.crop.y - row.crop.half};
        const ImVec2 uv1{row.crop.x + row.crop.half, row.crop.y + row.crop.half};
        // Glasses, mustache and beard start with none.
        const bool none_first = std::string_view(row.field) == "glasses_type"
            || std::string_view(row.field) == "mustache_type" || std::string_view(row.field) == "beard_type";
        int& value = face.*field.value;
        for (int v = field.min; v <= field.max; ++v)
        {
            const int n = v - field.min;
            if (n % columns) ImGui::SameLine(0, gap);
            ImGui::PushID(v);
            const ImVec2 min = ImGui::GetCursorScreenPos(), max{min.x + tile, min.y + tile};
            if (ClickArea("##part", {tile, tile})) value = v;
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const float hover = Animate(ImGui::GetItemID(), hovered, 14.0f);
            const float chosen = Animate(ImGui::GetID("##chosen"), value == v, 14.0f);
            if (ImGui::IsRectVisible(min, max))
            {
                draw->AddRectFilled(min, max, Col(Mix(Mix(color::field, color::card_hover, hover), color::accent_dark,
                                                      0.6f * chosen)));
                auto variant = face;
                variant.*field.value = v;
                const MiiFaces::Texture head = mii_faces_ ? mii_faces_->Head(variant, look, 0) : nullptr;
                if (head)
                    draw->AddImage(TextureId(head), {min.x + pad, min.y + pad}, {max.x - pad, max.y - pad}, uv0, uv1);
                else
                {
                    const std::string number = std::to_string(n + 1);
                    const ImVec2 size = TextSize(fonts.body, number.c_str());
                    DrawLabel(draw, fonts.body, {min.x + (tile - size.x) * 0.5f, min.y + (tile - size.y) * 0.5f},
                              Col(color::dim), number.c_str());
                }
                if (none_first && v == field.min)
                {
                    const char* none = texts::T("match_setup.editor.part_none");
                    const ImVec2 size = TextSize(fonts.caption, none);
                    const ImVec2 at{min.x + (tile - size.x) * 0.5f, max.y - size.y - Dp(7)};
                    draw->AddRectFilled({at.x - Dp(7), at.y - Dp(2)}, {at.x + size.x + Dp(7), at.y + size.y + Dp(2)},
                                        Col(color::window, 0.85f));
                    DrawLabel(draw, fonts.caption, at, Col(color::text), none);
                }
                draw->AddRect(min, max, Col(Mix(color::border, color::accent, chosen), 0.6f + 0.4f * chosen), 0.0f, 0,
                              Dp(1.0f + chosen));
            }
            ImGui::PopID();
        }
    }

    // Online -> Player profile: one card with the player's profile (the
    // initial, or a Mii player's Mii; the name with what they are doing, how
    // they signed in, and Sign out) over rows for their Mii, the friend code,
    // Discord (its friends, or connecting it), the chime and the server.
    // Signed out: the ways to a profile, or Create's page.
    void OnlineSettingsPage()
    {
        using State = CompetitiveService::State;
        const auto& status = competitive_status_;
        if (status.state != State::SignedIn)
        {
            if (maker_.open && !maker_.finish && status.state != State::SigningIn) ProfileMakerPage();
            else OnlineWelcome();
            return;
        }
        // A profile Discord just made: its name and face first.
        if (maker_.open && maker_.finish)
        {
            ProfileMakerPage();
            return;
        }
        const auto& player = status.player;
        const bool mii_account = player.MiiAccount();
        PageHeader(texts::T("match_setup.profile_page.title"), texts::T("match_setup.profile_page.about"));
        const auto own = PlayerOwnMii();
        const auto& fonts = CurrentFonts();
        BeginCard("##online_profile", nullptr);
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        // The standing on mariostrikers.gg (Discord players with a profile
        // there): the title under the name, the rank in a box on the right.
        const auto& standing = player.mariostrikers;
        const bool ranked = !standing.rank.empty(), titled = !standing.title.empty();
        const int rank_cell = ranked ? overlay::RankCell(standing.rank, standing.tier) : -1;
        const float width = ImGui::GetContentRegionAvail().x, avatar = Dp(58);
        const float height = ranked ? Dp(92) : titled ? Dp(78) : Dp(64);
        const float box = ranked ? Dp(170) : 0.0f;
        const ImVec2 center{at.x + avatar * 0.5f, at.y + height * 0.5f};
        // The profile's face; an older profile without one shows its initial.
        if (own && own->record.size() == platform::mii::kMiiRecordBytes)
            DrawMii(draw, center, avatar, own->color, own->record);
        else
        {
            draw->AddCircleFilled(center, avatar * 0.5f, Col(color::accent, 0.16f));
            draw->AddCircle(center, avatar * 0.5f, Col(color::accent, 0.45f), 0, Dp(1.5f));
            std::string initial = player.name.empty() ? std::string("?") : player.name.substr(0, 1);
            if (const auto byte = static_cast<unsigned char>(initial[0]); byte >= 0x80)
                initial = player.name.substr(0, std::min<std::size_t>(byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3 : 2,
                                                                       player.name.size()));
            else
                initial[0] = char(std::toupper(byte));
            const ImVec2 letter = TextSize(fonts.title, initial.c_str());
            DrawLabel(draw, fonts.title, {center.x - letter.x * 0.5f, center.y - letter.y * 0.5f}, Col(color::accent),
                      initial.c_str());
        }
        // The rank of the season, as mariostrikers.gg's profile card: 1V1,
        // its icon, its name and the ELO.
        const float right = at.x + width;
        if (ranked)
        {
            const ImVec2 min{right - box, at.y}, max{right, at.y + height};
            draw->AddRectFilled(min, max, Col(color::window, 0.55f));
            draw->AddRect(min, max, Col(color::border), 0.0f, 0, Dp(1));
            const float pad = Dp(12);
            DrawLabel(draw, fonts.heading, {min.x + pad, min.y + pad - Dp(2)}, Col(kSeasonColour),
                      texts::T("menus.profile.one_v_one"));
            const float icon = Dp(44);
            DrawRankIcon(draw, {max.x - pad - icon * 0.5f, min.y + pad + icon * 0.5f - Dp(4)}, icon, rank_cell);
            // The rank, beside the icon, shrunk to fit there.
            const std::string name = texts::Upper(standing.rank);
            const float elo_top = max.y - pad - FontSize(fonts.body);
            const float room = box - pad * 2.0f - icon - Dp(8), full = TextSize(fonts.label, name.c_str()).x;
            const float size = FontSize(fonts.label) * (full > room ? room / full : 1.0f);
            draw->AddText(fonts.label, size, {min.x + pad, elo_top - Dp(4) - size}, Col(color::text), name.c_str());
            if (standing.elo)
            {
                const float mark = Dp(16);
                DrawIcon(draw, Icon::Podium, {min.x + pad + mark * 0.5f, elo_top + FontSize(fonts.body) * 0.5f}, mark,
                         Col(kSeasonColour));
                DrawLabel(draw, fonts.body, {min.x + pad + mark + Dp(6), elo_top}, Col(color::text),
                          std::to_string(*standing.elo).c_str());
            }
        }
        const float text_end = right - box - (ranked ? Dp(14) : 0.0f);
        const float text_left = at.x + avatar + Dp(18);
        // Under the name: its Discord account; then the title in its look.
        const std::string under = !player.discord.empty()
            ? texts::T("match_setup.profile.account_discord", {{"name", player.discord}})
            : player.test ? std::string(texts::T("match_setup.test_player.title"))
                          : std::string();
        const float under_height = under.empty() ? 0.0f : Dp(4) + FontSize(fonts.body);
        const float block = FontSize(fonts.heading) + under_height
            + (titled ? Dp(6) + FontSize(fonts.label) : 0.0f);
        const float top = center.y - block * 0.5f;
        draw->PushClipRect({text_left - TextGlowRoom(fonts.label), at.y}, {text_end - Dp(4), at.y + height}, true);
        DrawLabel(draw, fonts.heading, {text_left, top}, Col(color::text), player.name.c_str());
        {
            // The flag, then what the player is doing on a leaning tag, after the name.
            float x = text_left + TextSize(fonts.heading, player.name.c_str()).x + Dp(10);
            if (const float flag = DrawFlag(draw, {x, top + FontSize(fonts.heading) * 0.5f}, Dp(18), player.country);
                flag > 0.0f)
                x += flag + Dp(10);
            const auto [word, tint] = PlayerActivity(status.match);
            const ImVec2 size = TextSize(fonts.caption, word);
            const ImVec2 pill{x + Dp(2), top + (FontSize(fonts.heading) - Dp(22)) * 0.5f};
            FillLeaning(draw, pill, {pill.x + Dp(40) + size.x, pill.y + Dp(22)}, Col(Mix(color::card, tint, 0.16f)));
            DrawStatus(draw, {pill.x + Dp(16), pill.y + Dp(11)}, tint);
            DrawLabel(draw, fonts.caption, {pill.x + Dp(29), pill.y + (Dp(22) - size.y) * 0.5f}, Col(tint), word);
        }
        DrawLabel(draw, fonts.body, {text_left, top + FontSize(fonts.heading) + Dp(4)}, Col(color::muted),
                  under.c_str());
        if (titled)
            DrawTitle(draw, fonts.label,
                      {text_left + Dp(2), top + FontSize(fonts.heading) + under_height + Dp(6)},
                      standing.title, standing.title_style);
        draw->PopClipRect();
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy({width, height});
        // Below: the season reward level's label, then at the right the
        // level's icon, its name and its count (during the placement
        // matches, those played).
        if (const auto& reward = standing.season_reward; ranked && (reward || standing.placement_required > 0))
        {
            ImGui::Dummy({0, Dp(8)});
            const ImVec2 min = ImGui::GetCursorScreenPos(), max{min.x + width, min.y + Dp(40)};
            draw->AddRectFilled(min, max, Col(color::window, 0.55f));
            draw->AddRect(min, max, Col(color::border), 0.0f, 0, Dp(1));
            const float middle = (min.y + max.y) * 0.5f, line = middle - FontSize(fonts.label) * 0.5f;
            DrawLabel(draw, fonts.label, {min.x + Dp(12), line}, Col(kSeasonColour),
                      texts::T("menus.profile.season_reward_level"));
            const std::string count = overlay::SeasonRewardCount(standing), name = texts::Upper(reward ? reward->name : standing.rank);
            float x = max.x - Dp(12) - TextSize(fonts.label, count.c_str()).x;
            DrawLabel(draw, fonts.label, {x, line}, Col(color::text), count.c_str());
            x -= Dp(10) + TextSize(fonts.label, name.c_str()).x;
            DrawLabel(draw, fonts.label, {x, line}, Col(color::muted), name.c_str());
            const float icon = Dp(28);
            DrawRankIcon(draw, {x - Dp(8) - icon * 0.5f, middle}, icon, overlay::SeasonRewardCell(reward ? int(reward->number) : 0));
            ImGui::Dummy({width, Dp(40)});
        }
        ImGui::Dummy({0, Dp(8)});
        {
            const ImVec2 line = ImGui::GetCursorScreenPos();
            draw->AddRectFilled({line.x, line.y}, {line.x + width, line.y + Dp(1)}, Col(color::border));
            ImGui::Dummy({width, Dp(6)});
        }

        // A row's value: its state's mark, then the text.
        const auto value = [&](const std::string& text, const ImVec4& tint, const ImVec4* dot) {
            const ImVec2 start = ImGui::GetCursorScreenPos();
            const float line = FontSize(fonts.label);
            float x = start.x;
            if (dot)
            {
                DrawStatus(draw, {x + Dp(8), start.y + line * 0.5f}, *dot);
                x += Dp(23);
            }
            DrawLabel(draw, fonts.label, {x, start.y}, Col(tint), text.c_str());
            ImGui::Dummy({x - start.x + TextSize(fonts.label, text.c_str()).x, line});
        };
        if (BeginRows("##online_settings_rows"))
        {
            NameRow();
            OwnMiiRow(own);

            DiscordRow();

            // The title on mariostrikers.gg (servers from 1.3.28, for Discord
            // players): those they can pick, asked once a sign-in.
            if (!player.discord.empty() && (!standing.Empty() || status.titles))
            {
                if (titles_asked_ != status.sign_ins + 1)
                {
                    titles_asked_ = status.sign_ins + 1;
                    competitive_->LoadTitles();
                }
                Row(texts::T("menus.profile.title_row"), texts::T("menus.profile.title_about"));
                TitleCombo(status);
            }

            // The flag beside the name (servers from 1.2.11 on say the choice).
            if (!player.country_choice.empty())
            {
                Row(texts::T("match_setup.profile.flag"), texts::T("match_setup.profile.flag_about"));
                FlagCombo(player, status.busy);
            }

            // The server: only the settings file changes it.
            std::string host = status.server;
            if (const auto scheme = host.find("://"); scheme != std::string::npos) host.erase(0, scheme + 3);
            const std::string where
                = texts::T("match_setup.profile.server_about",
                           {{"key", "online.profile_server"}, {"file", PathUtf8(file_.path.filename())}});
            Row(texts::T("match_setup.profile.server"), where.c_str());
            value(host + (status.info.version.empty() ? std::string() : "  ·  " + status.info.version), color::text,
                  &color::success);
            EndRows();
        }
        // Switch profile (signing out), at the card's bottom right, which
        // also ends the Discord friends' link on this computer; a Mii player
        // is asked first (their Mii's Continue brings them back).
        {
            const char* switch_label = texts::T("match_setup.profile_page.switch");
            const ImVec2 sign_out{ButtonWidth(switch_label, Icon::Close, Dp(38)), Dp(38)};
            ImGui::Dummy({0, Dp(4)});
            ImGui::SetCursorScreenPos({right - sign_out.x, ImGui::GetCursorScreenPos().y});
            if (SecondaryButton("sign_out", switch_label, sign_out, !status.busy, Icon::Close))
            {
                if (mii_account) sign_out_prompt_ = true;
                else SignOutPlayer();
            }
        }
        EndCard();
        // A change of the profile the server refused (a taken name...).
        if (!status.profile_error.empty() && !profile_renaming_)
            Callout(status.profile_error + (status.profile_error.back() == '.' ? "" : "."), color::warning,
                    Icon::Warning);
        // Connecting Discord was refused (a server before 1.3.0: that
        // Discord account has a profile of its own).
        if (!status.connect_error.empty())
        {
            std::string text = status.connect_error;
            if (!text.empty() && text.back() != '.') text += '.';
            if (status.connect_error.find("This Discord account") != std::string::npos)
                text = texts::T("match_setup.profile.discord_taken", {{"error", text}});
            Callout(text, color::warning, Icon::Warning);
        }
        StadiumsCard();
    }

    // The stadium preferences for RANKED (issue #278): the game's stadiums in
    // its own order, a click each to like or dislike up to three.
    void StadiumsCard()
    {
        using platform::StadiumChoice;
        // Asked each time the page opens (the game's menus change them too).
        const int frame = ImGui::GetFrameCount();
        if (stadiums_frame_ + 1 != frame) competitive_->LoadStadiums();
        stadiums_frame_ = frame;
        if (!competitive_status_.stadiums) return;
        auto preferences = *competitive_status_.stadiums;
        const auto& fonts = CurrentFonts();
        BeginCard("##stadium_preferences", texts::T("match_setup.stadium_preferences.title"),
                  texts::T("match_setup.stadium_preferences.about"), Icon::Pitch);
        auto* draw = ImGui::GetWindowDrawList();
        constexpr int columns = 5; // as the game's stadium screen
        const float gap = Dp(8), width = (ImGui::GetContentRegionAvail().x - gap * (columns - 1)) / columns;
        const float height = std::round(width * 256.0f / 490.0f), strip = FontSize(fonts.caption) + Dp(8);
        const auto fitted = [&](ImVec2 at, float room, ImU32 tint, const char* text) {
            const float full = TextSize(fonts.caption, text).x;
            const float size = FontSize(fonts.caption) * (full > room ? room / full : 1.0f);
            draw->AddText(fonts.caption, size, {at.x, at.y + (strip - size) * 0.5f}, tint, text);
        };
        bool changed = false;
        const auto& stadiums = platform::PreferenceStadiums();
        for (std::size_t n = 0; n < stadiums.size(); ++n)
        {
            const auto& stadium = stadiums[n];
            if (n % columns) ImGui::SameLine(0, gap);
            ImGui::PushID(int(n));
            const ImVec2 min = ImGui::GetCursorScreenPos(), max{min.x + width, min.y + height};
            if (ClickArea("##stadium", {width, height}))
            {
                if (platform::SwitchStadium(preferences, std::string(stadium.key))) changed = true;
                else Notice(texts::T("match_setup.stadium_preferences.full"), NoticeKind::Info);
            }
            const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 14.0f);
            const auto choice = platform::ChoiceOf(preferences, stadium.key);
            const bool liked = choice == StadiumChoice::Liked;
            const ImVec4 tint = liked ? color::success : color::danger;
            draw->AddRectFilled(min, max, Col(color::field));
            if (SDL_Texture* picture = StadiumTexture(std::string(stadium.key)))
                draw->AddImage(PictureId(picture), min, max);
            if (choice != StadiumChoice::Neutral)
                draw->AddRectFilledMultiColor(min, max, Col(tint, 0.12f), Col(tint, 0.12f), Col(tint, 0.55f),
                                              Col(tint, 0.55f));
            draw->AddRectFilled(min, {max.x, min.y + strip}, Col(color::window, 0.72f));
            const float room = width - Dp(14);
            fitted({min.x + Dp(7), min.y}, room, Col(color::text), texts::T(stadium.name));
            draw->AddRect(min, max,
                          choice != StadiumChoice::Neutral ? Col(tint) : Col(Mix(color::border, color::text, hover)),
                          0.0f, 0, Dp(choice != StadiumChoice::Neutral ? 2.0f : 1.0f + hover));
            if (choice != StadiumChoice::Neutral)
            {
                const float size = std::min(Dp(26), height * 0.42f);
                ui::DrawThumb(draw, {max.x - size * 0.5f - Dp(8), max.y - size * 0.5f - Dp(7)}, size, liked,
                              Col(color::text), Col(color::window));
            }
            ImGui::PopID();
        }
        // How many of each, and Reset all.
        ImGui::Dummy({0, Dp(4)});
        const float line = Dp(38);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float right = at.x + ImGui::GetContentRegionAvail().x;
        const auto count = [&](float x, bool up, std::size_t chosen) {
            const float size = Dp(20);
            ui::DrawThumb(draw, {x + size * 0.5f, at.y + line * 0.5f}, size, up,
                          Col(up ? color::success : color::danger), Col(color::window));
            const std::string text = std::to_string(chosen) + "/" + std::to_string(platform::kStadiumPreferencesMost);
            DrawLabel(draw, fonts.label, {x + size + Dp(8), at.y + (line - FontSize(fonts.label)) * 0.5f},
                      Col(color::text), text.c_str());
            return x + size + Dp(26) + TextSize(fonts.label, text.c_str()).x;
        };
        count(count(at.x, true, preferences.liked.size()), false, preferences.disliked.size());
        const char* reset = texts::T("match_setup.stadium_preferences.reset");
        const ImVec2 button{ButtonWidth(reset, Icon::Refresh, line), line};
        ImGui::SetCursorScreenPos({right - button.x, at.y});
        if (SecondaryButton("reset_stadiums", reset, button,
                            !preferences.liked.empty() || !preferences.disliked.empty(), Icon::Refresh))
        {
            preferences = {};
            changed = true;
        }
        EndCard();
        if (changed) competitive_->ChooseStadiums(preferences);
    }

    // The profile's name, and Rename (servers from 1.3.0): one name, unique
    // on the server, which the game's Mii takes too (UpdateRenames).
    void NameRow()
    {
        const auto& status = competitive_status_;
        const auto& fonts = CurrentFonts();
        Row(texts::T("match_setup.profile_page.rows.name"), texts::T("match_setup.profile_page.rows.name_about"));
        if (profile_renaming_)
        {
            const char* save = texts::T("match_setup.buttons.save");
            const char* cancel = texts::T("match_setup.buttons.cancel");
            const float frame = ImGui::GetFrameHeight();
            const float buttons =
                ButtonWidth(save, Icon::Check, frame) + Dp(8) + ButtonWidth(cancel, Icon::None, frame) + Dp(8);
            ImGui::SetNextItemWidth(std::max(Dp(120), ImGui::GetContentRegionAvail().x - buttons));
            ImGui::InputTextWithHint("##rename", texts::T("match_setup.profile_page.create.name_hint"), &rename_text_,
                                     ImGuiInputTextFlags_CallbackCharFilter, NameCharacters);
            const std::string name = TrimmedProfileName(rename_text_);
            const bool changed = name != status.player.name;
            ImGui::SameLine(0, Dp(8));
            if (SecondaryButton("rename_save", save, MinSize{{0.0f, frame}},
                                ValidProfileName(rename_text_) && changed && !status.busy, Icon::Check))
            {
                renaming_to_ = name;
                rename_serial_ = status.profile_serial;
                competitive_->Rename(name);
            }
            ImGui::SameLine(0, Dp(8));
            if (GhostButton("rename_cancel", cancel, MinSize{{0.0f, frame}}))
                profile_renaming_ = false;
            if (!ValidProfileName(rename_text_))
                TextColored(fonts.caption, color::warning, texts::T("match_setup.profile_page.create.name_rule"));
            else if (!status.profile_error.empty() && renaming_to_.empty())
                TextColored(fonts.caption, color::warning, status.profile_error.c_str());
            return;
        }
        const auto name = [&](ImDrawList* draw, ImVec2 min, ImVec2 max) {
            DrawLabel(draw, fonts.label, {min.x, (min.y + max.y - FontSize(fonts.label)) * 0.5f}, Col(color::text),
                      status.player.name.c_str());
        };
        if (!status.info.Profiles()) PlainValue(name);
        else if (ValueButton("profile_rename", texts::T("match_setup.profile_page.rows.edit_name"), RowBoxWidth(),
                             !status.busy, name))
        {
            profile_renaming_ = true;
            rename_text_ = status.player.name;
        }
    }

    // The profile rows' boxes: as wide as its drop-downs, so all of them line up.
    static float RowBoxWidth() { return std::min(ImGui::GetContentRegionAvail().x, Dp(360)); }

    // A row's value that no click changes: without a box.
    template <typename Paint> static void PlainValue(Paint paint)
    {
        const ImVec2 at = ImGui::GetCursorScreenPos(), size{RowBoxWidth(), ImGui::GetFrameHeight()};
        paint(ImGui::GetWindowDrawList(), at, ImVec2{at.x + size.x, at.y + size.y});
        ImGui::Dummy(size);
    }

    // The row of the profile's face: its Mii (the one chosen with the profile,
    // or for an older profile the one made from its account), and Edit.
    void OwnMiiRow(const std::optional<OwnMii>& own)
    {
        const auto& fonts = CurrentFonts();
        const bool chosen_kind = ChosenOwnMii();
        Row(texts::T("match_setup.profile_page.rows.face"),
            own && (own->here || !chosen_kind) ? texts::T("match_setup.profile_page.rows.face_about")
                                               : texts::T("match_setup.profile.own_mii.elsewhere"));
        const bool shown = own && (own->here || !chosen_kind);
        const auto face = [&](ImDrawList* draw, ImVec2 min, ImVec2 max) {
            const float middle = (min.y + max.y) * 0.5f, figure = Dp(28);
            if (shown) DrawMii(draw, {min.x + figure * 0.5f, middle}, figure, own->color, own->record);
            else
                DrawLabel(draw, fonts.label, {min.x, middle - FontSize(fonts.label) * 0.5f}, Col(color::muted),
                          texts::T("match_setup.profile.no_mii"));
        };
        // Its face in the Mii editor (an older profile's Mii made from its
        // account is added with it when it isn't here yet). The name is the
        // profile's: the row above changes it.
        if (!shown || own->record.size() != platform::mii::kMiiRecordBytes) PlainValue(face);
        else if (ValueButton("own_mii_edit", texts::T("match_setup.wizard.edit_face"), RowBoxWidth(), true, face))
            OpenMiiEditor(false, own->record, !own->here, true);
    }

    // The profile's Discord row: one box that says as whom it is connected and
    // disconnects it (servers from 1.3.0 on), or Connect Discord (the sign-in with
    // the session joins Discord to this profile), and its code while it runs.
    void DiscordRow()
    {
        const auto& status = competitive_status_;
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        if (status.connecting_discord)
        {
            Row(texts::T("match_setup.profile.discord"), texts::T("match_setup.profile.discord_code"));
            TextColored(fonts.heading, color::accent, status.code.c_str());
            ImGui::SameLine(0, Dp(14));
            const float y = ImGui::GetCursorPosY() - Dp(4);
            ImGui::SetCursorPosY(y);
            const char* again = texts::T("match_setup.profile.open_again");
            if (GhostButton("connect_again", again, MinSize{{0.0f, Dp(32)}}, !status.url.empty(),
                            Icon::Link))
                SDL_OpenURL(status.url.c_str());
            ImGui::SameLine(0, Dp(6));
            ImGui::SetCursorPosY(y);
            const char* cancel = texts::T("match_setup.buttons.cancel");
            if (GhostButton("connect_stop", cancel, MinSize{{0.0f, Dp(32)}}))
                competitive_->StopSignIn();
            return;
        }
        const auto& player = status.player;
        if (player.discord.empty())
        {
            Row(texts::T("match_setup.profile.discord"), status.info.discord
                                                             ? texts::T("match_setup.profile_page.rows.discord_about")
                                                             : texts::T("match_setup.discord.not_offered"));
            if (status.info.discord && !player.test
                && DiscordButton("connect_discord", texts::T("match_setup.discord.connect"),
                                 {RowBoxWidth(), Dp(36)})
                && !status.busy)
                competitive_->SignIn();
            return;
        }
        // Under its name: how many Discord friends came with it, once they are linked.
        using DiscordState = DiscordFriends::State;
        const DiscordState discord = discord_friends_ ? discord_status_.state : DiscordState::Missing;
        const std::string friends = discord == DiscordState::Ready
            ? texts::T("match_setup.profile.discord_friends",
                       {{"friends", texts::Count("match_setup.profile.friends", discord_status_.friends.size())},
                        {"players", std::to_string(status.discord_players.size())}})
            : std::string(texts::T("match_setup.profile_page.rows.discord_connected_about"));
        Row(texts::T("match_setup.profile.discord"), friends.c_str());
        const auto account = [&](ImDrawList* list, ImVec2 min, ImVec2 max) {
            const float middle = (min.y + max.y) * 0.5f;
            DrawStatus(list, {min.x + Dp(6), middle}, color::success);
            DrawLabel(list, fonts.label, {min.x + Dp(21), middle - FontSize(fonts.label) * 0.5f}, Col(color::text),
                      player.discord.c_str());
        };
        if (!status.info.Profiles()) PlainValue(account);
        else if (ValueButton("discord_disconnect", texts::T("match_setup.profile_page.rows.disconnect"), RowBoxWidth(),
                             !status.busy, account, &color::discord))
            disconnect_prompt_ = true;
        // Linking them needs a click of its own, only until they are.
        if (discord == DiscordState::NotLinked || discord == DiscordState::Failed)
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const char* link = texts::T("match_setup.profile.link");
            const float button = ButtonWidth(link, Icon::Link, Dp(28));
            DrawLabel(ImGui::GetWindowDrawList(), fonts.caption,
                      {at.x, at.y + (Dp(28) - FontSize(fonts.caption)) * 0.5f}, Col(color::warning),
                      texts::T("match_setup.profile.friends_not_linked"));
            ImGui::SetCursorScreenPos({at.x + RowBoxWidth() - button, at.y});
            if (SecondaryButton("link_discord_friends", link, ImVec2{button, Dp(28)}, true, Icon::Link))
                discord_friends_->Connect();
        }
    }

    // Every frame: a rename that ended (the profile's Mii takes the new
    // name, its row closes), and an imported profile that went into this one
    // (its Mii is the profile's own now).
    void UpdateRenames()
    {
        const auto& status = competitive_status_;
        if (status.busy) return;
        if (!renaming_to_.empty() && status.profile_serial != rename_serial_)
        {
            if (status.player.name == renaming_to_)
            {
                profile_renaming_ = false;
                RenameOwnMii();
            }
            renaming_to_.clear();
        }
        if (taking_over_ && status.profile_serial != take_over_serial_)
        {
            const auto id = *taking_over_;
            taking_over_.reset();
            if (!status.profile_error.empty()) return;
            ChooseOnlineMii(platform::MiiCreateIdText(id));
            for (const auto& mii : InstalledMiis().miis)
                if (mii.create_id == id) competitive_->ChooseMii(mii.record);
            Notice(texts::T("match_setup.profile_page.imported.used", {{"name", status.player.name}}),
                   NoticeKind::Success);
        }
    }

    // The profile's Mii takes the profile's name (fitted to its 10 characters).
    void RenameOwnMii()
    {
        const auto own = PlayerOwnMii();
        if (!own || !own->here || own->record.size() != platform::mii::kMiiRecordBytes) return;
        const std::string name = platform::FitMiiName(competitive_status_.player.name);
        if (!platform::ValidMiiName(name) || platform::MiiRecordName(own->record) == name) return;
        auto record = own->record;
        try
        {
            platform::SetMiiRecordName(record, name);
            const auto folder = SaveFolder();
            platform::ReplaceMii(record, folder, SaveTitleOf(Release()), folder / "backups");
            ForgetInstalledMiis();
            if (competitive_status_.info.Profiles()) competitive_->ChooseMii(record);
        }
        catch (const std::exception& error)
        {
            Notice(texts::T("match_setup.editor.not_saved", {{"error", error.what()}}), NoticeKind::Error);
        }
    }

    // Connecting Discord found that the Discord account has a profile of its
    // own and the one signed in has played: put this one into it (its name,
    // face and friend code win, the sets of both stay), or not now.
    void DrawDiscordChoice()
    {
        constexpr const char* kTitle = "Discord has a profile";
        const auto& status = competitive_status_;
        if (status.discord_choice && status.discord_choice->takeover != discord_choice_seen_
            && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        {
            discord_choice_seen_ = status.discord_choice->takeover;
            ImGui::OpenPopup(kTitle);
        }
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSizeConstraints({Dp(480), 0}, {Dp(560), FLT_MAX});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog(kTitle))
        {
            if (!status.discord_choice) ImGui::CloseCurrentPopup();
            else
            {
                const auto& other = status.discord_choice->player;
                SectionTitle(texts::T("match_setup.profile_page.choice.title"));
                ImGui::Dummy({0, Dp(2)});
                TextWrappedColored(fonts.body, color::muted,
                                   texts::T("match_setup.profile_page.choice.text",
                                            {{"other", other.name}, {"this", status.player.name}})
                                       .c_str());
                ImGui::Dummy({0, Dp(12)});
                if (PrimaryButton("choice_take_over", texts::T("match_setup.profile_page.choice.yes"),
                                  MinSize{Dp(180, 42)},
                                  !status.busy, Icon::Check))
                {
                    ImGui::CloseCurrentPopup();
                    competitive_->TakeOver();
                }
                ImGui::SameLine(0, Dp(10));
                if (SecondaryButton("choice_keep", texts::T("match_setup.profile_page.choice.no"), MinSize{Dp(150, 42)})
                    || CancelPressed())
                {
                    ImGui::CloseCurrentPopup();
                    competitive_->DropDiscordChoice();
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // Import: the Miis that have been online in another save (Dolphin's, or
    // an old Recharged folder's) come into this computer's with their friend
    // codes (ImportProfiles).
    void DrawProfileImport()
    {
        constexpr const char* kTitle = "Import profiles";
        if (profile_import_prompt_)
        {
            ImGui::OpenPopup(kTitle);
            profile_import_prompt_ = false;
        }
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSizeConstraints({Dp(480), 0}, {Dp(600), FLT_MAX});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog(kTitle))
        {
            SectionTitle(texts::T("match_setup.profile_page.import.title"));
            ImGui::Dummy({0, Dp(2)});
            TextWrappedColored(fonts.body, color::muted, texts::T("match_setup.profile_page.import.about"));
            ImGui::Dummy({0, Dp(10)});
            // Dolphin's user folder, when one has such Miis.
            fs::path dolphin;
            for (const auto& database : platform::FindDolphinMiiDatabases())
            {
                const auto user = database.parent_path().parent_path().parent_path().parent_path().parent_path();
                if (!platform::ResolveOnlineImport(user, Release().title_id).online.empty())
                {
                    dolphin = user;
                    break;
                }
            }
            bool browsing;
            {
                std::lock_guard<std::mutex> lock(folder_dialog_->mutex);
                browsing = folder_dialog_->active;
            }
            if (!dolphin.empty())
            {
                TextWrappedColored(fonts.caption, color::dim,
                                   texts::T("match_setup.wizard.found_in", {{"path", PathUtf8(dolphin)}}).c_str());
                ImGui::Dummy({0, Dp(4)});
                if (PrimaryButton("import_dolphin_profiles", texts::T("match_setup.profile_page.import.dolphin"),
                                  MinSize{Dp(230, 42)}, config_ok_, Icon::Copy))
                {
                    ImGui::CloseCurrentPopup();
                    ImportProfiles(dolphin);
                }
                ImGui::SameLine(0, Dp(10));
            }
            if (SecondaryButton("import_choose_folder", texts::T("match_setup.wizard.choose_folder"),
                                MinSize{Dp(190, 42)},
                                config_ok_ && !browsing, Icon::Folder))
            {
                ImGui::CloseCurrentPopup();
                BrowseFolder(FolderPurpose::ProfileImport);
            }
            ImGui::SameLine(0, Dp(10));
            if (GhostButton("import_profiles_cancel", texts::T("match_setup.buttons.cancel"), MinSize{Dp(100, 42)})
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // The Miis of `folder` that have been online, into this computer's save
    // with their slots. Signed out, the page then offers their profiles
    // (Welcome back); signed in, the player may take one of them
    // (DrawImportedProfiles).
    void ImportProfiles(const fs::path& folder)
    {
        const auto source = platform::ResolveOnlineImport(folder, Release().title_id);
        if (source.miis.empty())
        {
            Notice(texts::T("match_setup.profile_page.import.none", {{"folder", PathUtf8(folder)}}),
                   NoticeKind::Warning);
            return;
        }
        try
        {
            const auto save = SaveFolder();
            auto imported = platform::ImportOnlineMiis(source, save, SaveTitleOf(Release()), save / "backups");
            ForgetInstalledMiis();
            std::string names;
            for (const auto& mii : imported) names += (names.empty() ? "" : ", ") + mii.name;
            platform::NoteNameGlyphs(names);
            Notice(texts::T("match_setup.profile_page.import.done", {{"names", names}}), NoticeKind::Success);
            const auto& status = competitive_status_;
            if (status.state == CompetitiveService::State::SignedIn && status.info.Profiles())
            {
                imported_miis_ = std::move(imported);
                imported_prompt_ = true;
            }
        }
        catch (const std::exception& e)
        {
            Notice(texts::T("match_setup.import.failed", {{"error", e.what()}}), NoticeKind::Error);
        }
    }

    // Signed in, after an import: which imported Mii's profile goes into this
    // one (its name, face and friend code win, the sets of both stay), or none.
    void DrawImportedProfiles()
    {
        constexpr const char* kTitle = "Use an imported profile?";
        if (imported_prompt_)
        {
            ImGui::OpenPopup(kTitle);
            imported_prompt_ = false;
        }
        const auto& status = competitive_status_;
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSizeConstraints({Dp(500), 0}, {Dp(620), FLT_MAX});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog(kTitle))
        {
            SectionTitle(texts::T("match_setup.profile_page.imported.title"));
            ImGui::Dummy({0, Dp(2)});
            TextWrappedColored(fonts.body, color::muted,
                               texts::T("match_setup.profile_page.imported.text", {{"name", status.player.name}})
                                   .c_str());
            ImGui::Dummy({0, Dp(10)});
            auto* draw = ImGui::GetWindowDrawList();
            const float width = Dp(440), height = Dp(54), figure = Dp(38), button = Dp(120);
            for (std::size_t n = 0; n < imported_miis_.size(); ++n)
            {
                const auto& mii = imported_miis_[n];
                const auto slot = platform::ReadOnlineSlot(mii.slot);
                if (!slot) continue;
                ImGui::PushID(int(n));
                const ImVec2 at = ImGui::GetCursorScreenPos();
                DrawMii(draw, {at.x + figure * 0.5f, at.y + height * 0.5f}, figure, mii.favorite_color, mii.record);
                const float left = at.x + figure + Dp(12);
                DrawClipped(draw, fonts.label, {left, at.y + Dp(8)}, width - button - figure - Dp(24), color::text,
                            mii.name);
                DrawClipped(draw, fonts.caption, {left, at.y + Dp(8) + FontSize(fonts.label) + Dp(2)},
                            width - button - figure - Dp(24), color::muted,
                            texts::T("match_setup.mii.friend_code", {{"code", platform::FriendCodeText(mii.friend_code)}}));
                ImGui::SetCursorScreenPos({at.x + width - button, at.y + (height - Dp(36)) * 0.5f});
                if (SecondaryButton("use_imported", texts::T("match_setup.profile_page.imported.use"), {button, Dp(36)},
                                    !status.busy, Icon::Check))
                {
                    taking_over_ = mii.create_id;
                    take_over_serial_ = status.profile_serial;
                    competitive_->TakeOverSave(slot->user_id, slot->gsbrcd);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SetCursorScreenPos(at);
                ImGui::Dummy({width, height});
                ImGui::PopID();
            }
            ImGui::Dummy({0, Dp(8)});
            if (GhostButton("imported_keep", texts::T("match_setup.profile_page.imported.keep"), MinSize{Dp(160, 42)})
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // Disconnect Discord, asked first: on other computers only Discord brings
    // a profile back.
    void DrawDisconnectPrompt()
    {
        constexpr const char* kTitle = "Disconnect Discord?";
        if (disconnect_prompt_)
        {
            ImGui::OpenPopup(kTitle);
            disconnect_prompt_ = false;
        }
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSizeConstraints({Dp(460), 0}, {Dp(560), FLT_MAX});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog(kTitle))
        {
            SectionTitle(texts::T("match_setup.profile_page.disconnect.title"));
            ImGui::Dummy({0, Dp(2)});
            TextWrappedColored(fonts.body, color::muted, texts::T("match_setup.profile_page.disconnect.text"));
            ImGui::Dummy({0, Dp(12)});
            if (PrimaryButton("disconnect_confirm", texts::T("match_setup.profile_page.rows.disconnect"),
                              MinSize{Dp(160, 42)},
                              true, Icon::Close))
            {
                ImGui::CloseCurrentPopup();
                competitive_->DisconnectDiscord();
                if (discord_friends_) discord_friends_->Disconnect();
            }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("disconnect_cancel", texts::T("match_setup.buttons.cancel"), MinSize{Dp(100, 42)})
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // Signing out here: the session, the Discord friends' link, and the Mii
    // chosen for it.
    void SignOutPlayer()
    {
        // Until the service is signed out, the player is not asked which Mii
        // plays for them (their chosen Mii goes now).
        signing_out_ = true;
        competitive_->SignOut();
        if (discord_friends_) discord_friends_->Disconnect();
        if (!draft_.online_mii.empty()) ChooseOnlineMii("");
    }

    // A Mii player's Sign out, asked first: no password brings them back,
    // their Mii logging in in the game does.
    void DrawSignOutPrompt()
    {
        if (sign_out_prompt_)
        {
            ImGui::OpenPopup("Sign out?");
            sign_out_prompt_ = false;
        }
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSizeConstraints({Dp(460), 0}, {Dp(560), FLT_MAX});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Sign out?"))
        {
            const auto own = PlayerOwnMii();
            SectionTitle(texts::T("match_setup.sign_out.title"));
            ImGui::Dummy({0, Dp(2)});
            // The game brings a Mii player back by the friend code of the Mii
            // that logged in; before its first online game there is none.
            if (competitive_status_.player.friend_code.empty())
                Callout(texts::T("match_setup.sign_out.no_friend_code"), color::warning, Icon::Warning);
            else
            {
                const std::string text = own && own->here
                    ? texts::T("match_setup.sign_out.come_back", {{"mii", own->name}})
                    : std::string(texts::T("match_setup.sign_out.come_back_your_mii"));
                TextWrappedColored(fonts.body, color::muted, text.c_str());
            }
            ImGui::Dummy({0, Dp(10)});
            if (PrimaryButton("sign_out_confirm", texts::T("match_setup.profile.sign_out"), MinSize{Dp(140, 42)}, true,
                              Icon::Close))
            {
                ImGui::CloseCurrentPopup();
                SignOutPlayer();
            }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("sign_out_cancel", texts::T("match_setup.buttons.cancel"), MinSize{Dp(100, 42)})
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // A country's flag, `height` tall, its left edge at `at.x` and its middle
    // at `at.y`: how wide it is, 0 without one.
    float DrawFlag(ImDrawList* draw, ImVec2 at, float height, std::string_view country) const
    {
        const int cell = overlay::FlagCell(country);
        if (cell < 0 || !flags_) return 0.0f;
        const auto uv = overlay::FlagCellUv(cell);
        const float width = height * float(overlay::kFlagWidth) / float(overlay::kFlagHeight);
        const ImVec2 min{at.x, at.y - height * 0.5f}, max{at.x + width, at.y + height * 0.5f};
        draw->AddImageRounded(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(flags_)), min, max,
                              {uv.u0, uv.v0}, {uv.u1, uv.v1}, IM_COL32_WHITE, Dp(2));
        draw->AddRect(min, max, Col(color::text, 0.14f), Dp(2), 0, Dp(1));
        return width;
    }

    // A rank's icon (overlay::RankCell) in a `size` square about `center`,
    // its glow past it: whether there was one to draw.
    bool DrawRankIcon(ImDrawList* draw, ImVec2 center, float size, int cell) const
    {
        if (cell < 0 || !ranks_) return false;
        const auto uv = overlay::RankCellUv(cell);
        size *= overlay::kRankCellSide;
        draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(ranks_)),
                       {center.x - size * 0.5f, center.y - size * 0.5f}, {center.x + size * 0.5f, center.y + size * 0.5f},
                       {uv.u0, uv.v0}, {uv.u1, uv.v1});
        return true;
    }

    // A mariostrikers.gg title in its look on the site, at `at`.
    static void DrawTitle(ImDrawList* draw, ImFont* font, ImVec2 at, const std::string& title,
                          const std::string& style)
    {
        const auto look = platform::TitleLookOf(style);
        const auto rgb = [](std::uint32_t c, float alpha) {
            return IM_COL32(c >> 16 & 0xFF, c >> 8 & 0xFF, c & 0xFF, int(alpha * 255.0f));
        };
        // As the site: one Gaussian blur under the letters.
        if (look.glow) DrawLabelGlowing(draw, font, at, rgb(look.colour, 1.0f), rgb(*look.glow, 1.0f), title.c_str());
        else DrawLabel(draw, font, at, rgb(look.colour, 1.0f), title.c_str());
    }

    // The title on mariostrikers.gg as a dropdown of those the player can
    // pick (servers from 1.3.28), each in its look, with No title first.
    void TitleCombo(const CompetitiveService::Status& status)
    {
        const auto& fonts = CurrentFonts();
        const auto& standing = status.player.mariostrikers;
        const auto& titles = status.titles;
        // Discord's link is traded for the pick's token: not while the
        // Discord friends trade it themselves.
        const bool trading = discord_status_.state == DiscordFriends::State::Connecting
            || discord_status_.state == DiscordFriends::State::Linking;
        const bool locked = titles && !titles->locked_until.empty();
        const float row = Dp(34), width = std::min(ImGui::GetContentRegionAvail().x, Dp(360));
        const auto line = [&](ImDrawList* draw, ImVec2 min, ImVec2 max, const std::string& title,
                              const std::string& style) {
            const float top = (min.y + max.y) * 0.5f - FontSize(fonts.label) * 0.5f;
            draw->PushClipRect({min.x - TextGlowRoom(fonts.label), min.y}, max, true);
            if (title.empty())
                DrawLabel(draw, fonts.label, {min.x, top}, Col(color::muted), texts::T("menus.titles.none"));
            else DrawTitle(draw, fonts.label, {min.x, top}, title, style);
            draw->PopClipRect();
        };
        ImGui::SetNextItemWidth(width);
        ImGui::BeginDisabled(status.busy || status.title_picking || trading || locked || !titles);
        const ImGuiComboFlags flags = ImGuiComboFlags(ImGuiComboFlags_CustomPreview) | ImGuiComboFlags_HeightLarge;
        if (BeginCombo("##title", nullptr, flags))
        {
            std::optional<std::string> picked;
            const auto option = [&](const char* id, const std::string& code, const std::string& title,
                                    const std::string& style) {
                const bool selected = titles->selected == code;
                if (ImGui::Selectable(id, selected, 0, {0, row})) picked = code;
                if (selected) ImGui::SetItemDefaultFocus();
                line(ImGui::GetWindowDrawList(), {ImGui::GetItemRectMin().x + Dp(6), ImGui::GetItemRectMin().y},
                     {ImGui::GetItemRectMax().x - Dp(6), ImGui::GetItemRectMax().y}, title, style);
            };
            option("##none", {}, {}, {});
            ImGui::Separator();
            for (std::size_t n = 0; n < titles->titles.size(); ++n)
            {
                const auto& title = titles->titles[n];
                ImGui::PushID(int(n));
                option("##title", title.code, title.title, title.title_style);
                ImGui::PopID();
            }
            ImGui::EndCombo();
            if (picked && *picked != titles->selected) competitive_->PickTitle(*picked);
        }
        if (ImGui::BeginComboPreview())
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float top = at.y - (ImGui::GetFrameHeight() - ImGui::GetFontSize()) * 0.5f;
            const ImVec2 min{at.x, top}, max{at.x + width - ImGui::GetFrameHeight() - Dp(16), top + ImGui::GetFrameHeight()};
            if ((!titles && status.titles_loading) || status.title_picking)
                DrawLabel(ImGui::GetWindowDrawList(), fonts.label,
                          {min.x, (min.y + max.y) * 0.5f - FontSize(fonts.label) * 0.5f}, Col(color::muted),
                          texts::T(status.title_picking ? "menus.titles.picking" : "menus.common.loading"));
            else line(ImGui::GetWindowDrawList(), min, max, standing.title, standing.title_style);
            ImGui::EndComboPreview();
        }
        ImGui::EndDisabled();
        if (locked)
            TextWrappedColored(fonts.caption, color::muted,
                               texts::T("menus.titles.locked_until",
                                        {{"date", titles->locked_until.substr(0, 10)}})
                                   .c_str());
        if (!status.title_error.empty()) TextWrappedColored(fonts.caption, color::warning, status.title_error.c_str());
    }

    // The flag beside the player's name as a dropdown: Automatic (the
    // country found from where they connect), No flag, or a country; typing
    // a country's first letters goes to it.
    void FlagCombo(const platform::ProfilePlayer& player, bool busy)
    {
        const auto& fonts = CurrentFonts();
        const auto& countries = overlay::FlagCountries();
        const std::string detected(overlay::FlagName(player.country_detected));
        const std::string automatic = detected.empty()
            ? std::string(texts::T("match_setup.flag.automatic_none"))
            : texts::T("match_setup.flag.automatic", {{"country", detected}});
        const std::string& choice = player.country_choice;
        const std::string preview = choice == "auto" ? automatic
            : choice == "none"                      ? std::string(texts::T("match_setup.flag.none"))
                                                    : std::string(overlay::FlagName(choice));
        // A line: the flag (or the room for one), then the words.
        const float flag_h = Dp(16), flag_w = flag_h * float(overlay::kFlagWidth) / float(overlay::kFlagHeight);
        const auto line = [&](ImDrawList* draw, ImVec2 min, ImVec2 max, std::string_view country,
                              const std::string& text, bool muted) {
            const float middle = (min.y + max.y) * 0.5f;
            DrawFlag(draw, {min.x, middle}, flag_h, country);
            draw->PushClipRect(min, max, true);
            DrawLabel(draw, fonts.body, {min.x + flag_w + Dp(10), middle - FontSize(fonts.body) * 0.5f},
                      Col(muted ? color::muted : color::text), text.c_str());
            draw->PopClipRect();
        };
        const float row = Dp(34), width = std::min(ImGui::GetContentRegionAvail().x, Dp(360));
        ImGui::SetNextItemWidth(width);
        ImGui::BeginDisabled(busy);
        const ImGuiComboFlags flags = ImGuiComboFlags(ImGuiComboFlags_CustomPreview) | ImGuiComboFlags_HeightLarge;
        if (BeginCombo("##flag", nullptr, flags))
        {
            std::optional<std::string> picked;
            const auto option = [&](const char* id, std::string_view key, std::string_view country,
                                    const std::string& text, bool muted, bool focus) {
                const bool selected = choice == key;
                if (focus) ImGui::SetKeyboardFocusHere();
                if (ImGui::Selectable(id, selected, 0, {0, row})) picked = std::string(key);
                if (selected && !focus) ImGui::SetItemDefaultFocus();
                line(ImGui::GetWindowDrawList(), {ImGui::GetItemRectMin().x + Dp(6), ImGui::GetItemRectMin().y},
                     {ImGui::GetItemRectMax().x - Dp(6), ImGui::GetItemRectMax().y}, country, text, muted);
            };
            // Typing goes to the first country whose name starts so.
            int typed = -1;
            if (ImGuiTypingSelectRequest* request = ImGui::GetTypingSelectRequest())
                typed = ImGui::TypingSelectFindMatch(
                    request, int(countries.size()),
                    [](void* list, int n) {
                        return (*static_cast<const std::vector<overlay::FlagCountry>*>(list))[std::size_t(n)].name;
                    },
                    const_cast<std::vector<overlay::FlagCountry>*>(&countries), -1);
            option("##auto", "auto", player.country_detected, automatic, false, false);
            option("##none", "none", {}, texts::T("match_setup.flag.none"), true, false);
            ImGui::Separator();
            for (std::size_t n = 0; n < countries.size(); ++n)
            {
                ImGui::PushID(int(n));
                option("##country", countries[n].code, countries[n].code, countries[n].name, false, int(n) == typed);
                ImGui::PopID();
            }
            ImGui::EndCombo();
            if (picked && *picked != choice) competitive_->ChooseCountry(*picked);
        }
        if (ImGui::BeginComboPreview())
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float top = at.y - (ImGui::GetFrameHeight() - ImGui::GetFontSize()) * 0.5f;
            line(ImGui::GetWindowDrawList(), {at.x, top}, {at.x + width - ImGui::GetFrameHeight() - Dp(16), top + ImGui::GetFrameHeight()},
                 choice == "auto" ? std::string_view(player.country_detected) : std::string_view(choice), preview,
                 choice == "none");
            ImGui::EndComboPreview();
        }
        ImGui::EndDisabled();
    }

    // A set's go, one value each time it goes: when it went (servers with
    // sets), else the set.
    static std::int64_t GoKey(const platform::ProfileMatch& match) { return match.go_at ? match.go_at : match.id; }

    // What the tag by the signed-in player's name says: the set's stage.
    static std::pair<const char*, ImVec4> PlayerActivity(const std::optional<platform::ProfileMatch>& match)
    {
        if (!match || !match->Open()) return {texts::T("match_setup.activity.online"), color::success};
        if (match->state == "challenged")
            return match->side == "challenger" ? std::pair{texts::T("match_setup.activity.challenge_sent"), color::info}
                                               : std::pair{texts::T("match_setup.activity.challenged"), color::warning};
        if (match->stage == "go") return {texts::T("match_setup.activity.connecting"), color::accent};
        if (match->stage == "playing") return {texts::T("match_setup.activity.playing"), color::accent};
        if (match->stage == "open" && match->you_ready) return {texts::T("match_setup.activity.ready"), color::success};
        return {texts::T("match_setup.activity.getting_ready"), color::info};
    }

    // A test server's sign-in by name, for a second game on this computer
    // with its own settings file.
    void CompetitiveTestSignIn()
    {
        BeginCard("##competitive_test", texts::T("match_setup.test_player.title"),
                  texts::T("match_setup.test_player.about"), Icon::Person);
        const float button = Dp(120);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - button - Dp(10));
        const bool entered = ImGui::InputTextWithHint("##test_player", texts::T("match_setup.test_player.name_hint"),
                                                      &test_player_name_, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine(0, Dp(10));
        const bool usable = !competitive_status_.busy && !test_player_name_.empty();
        if (PrimaryButton("sign_in_test", texts::T("match_setup.test_player.sign_in"),
                          {button, ImGui::GetFrameHeight()}, usable, Icon::Person)
            || (entered && usable))
            competitive_->TestSignIn(test_player_name_);
        EndCard();
    }

    // The Miis of the save folder in use, read again when a file they come
    // from changes (an import, a new Mii, or the game writing its storage: a
    // Mii's first login puts its profile in the online save).
    // The game save's Miis. Asked several times a frame: the files' times are
    // looked at twice a second at most; the launcher's own writes read them
    // again at once (ForgetInstalledMiis).
    const mscharged::platform::MiiDatabaseStatus& InstalledMiis()
    {
        const auto folder = SaveFolder();
        const Uint64 now = SDL_GetTicks();
        if (folder == miis_folder_ && miis_checked_ && now - miis_checked_ < 500) return miis_;
        miis_checked_ = now;
        std::vector<fs::file_time_type> times;
        for (const auto& file : mscharged::platform::InstalledMiiFiles(folder, SaveTitleOf(Release())))
        {
            std::error_code error;
            const auto changed = fs::last_write_time(file, error);
            times.push_back(error ? fs::file_time_type{} : changed);
        }
        if (folder != miis_folder_ || times != miis_times_)
        {
            miis_folder_ = folder;
            miis_times_ = std::move(times);
            miis_ = mscharged::platform::InstalledMiis(folder, SaveTitleOf(Release()));
            for (const auto& mii : miis_.miis) platform::NoteNameGlyphs(mii.name);
        }
        return miis_;
    }

    // After the launcher changed the Mii database (its write may not move the
    // file's time on a coarse file system): read it again at the next ask.
    void ForgetInstalledMiis()
    {
        miis_checked_ = 0;
        miis_times_.clear();
    }

    // The sidekicks each captain starts with, in the game save of the save
    // folder in use: the game's sidekick screen shows them, and what is
    // chosen there comes back here.
    void SidekicksPage()
    {
        PageHeader(texts::T("match_setup.sidekicks.title"), texts::T("match_setup.sidekicks.about"));
        using mscharged::platform::GameSaveState;
        const auto& save = InstalledLineups();
        GameSaveCallout(save.state, save.error, texts::T("match_setup.sidekicks.save_missing"),
                        texts::T("match_setup.sidekicks.save_damaged"));
        const bool ready = save.state == GameSaveState::Ready;
        const auto lineups = ready ? save.lineups : mscharged::platform::DefaultSidekickLineups();

        ImGui::BeginDisabled(!ready);
        BeginCard("##captains", texts::T("match_setup.sidekicks.captains"),
                  texts::T("match_setup.sidekicks.captains_about"), Icon::Person);
        CaptainGrid(lineups);
        EndCard();

        const auto& lineup = lineups[std::size_t(lineup_captain_)];
        const auto standard = mscharged::platform::DefaultSidekickLineups()[std::size_t(lineup_captain_)];
        BeginCard("##lineup", kCaptainNames[lineup_captain_], texts::T("match_setup.sidekicks.lineup_about"),
                  Icon::Pitch);
        Pitch(lineups);
        if (BeginRows("##lineup_rows"))
        {
            const std::string description = texts::T(
                "match_setup.sidekicks.standard_about",
                {{"sidekicks", SidekickList(standard)}, {"captain", kCaptainNames[lineup_captain_]}});
            Row(texts::T("match_setup.sidekicks.standard"), description.c_str());
            if (SecondaryButton("restore_lineup", texts::T("match_setup.sidekicks.restore"),
                                {ImGui::GetContentRegionAvail().x, Dp(40)}, ready && lineup != standard, Icon::Refresh))
            {
                auto changed = lineups;
                changed[std::size_t(lineup_captain_)] = standard;
                SaveLineups(changed);
            }
            EndRows();
        }
        EndCard();
        ImGui::EndDisabled();
    }

    // The twelve captains, each with the sidekicks that start with them: the
    // game's icons from the game image (the captain's head when the card has
    // room for it), initials without one. A mark tells a lineup that is not
    // the game's own.
    void CaptainGrid(const mscharged::platform::SidekickLineups& lineups)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const auto standard = mscharged::platform::DefaultSidekickLineups();
        constexpr int columns = 4;
        const float gap = Dp(10), width = (ImGui::GetContentRegionAvail().x - gap * (columns - 1)) / columns,
                    height = Dp(68), head_size = Dp(48), icon = Dp(28);
        for (int captain = 0; captain < int(lineups.size()); ++captain)
        {
            if (captain % columns) ImGui::SameLine(0, gap);
            ImGui::PushID(captain);
            const ImVec2 min = ImGui::GetCursorScreenPos(), max{min.x + width, min.y + height};
            if (ClickArea("##captain", {width, height})) lineup_captain_ = captain;
            const bool selected = captain == lineup_captain_;
            const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 14.0f);
            const float active = Animate(ImGui::GetID("##selected"), selected, 12.0f);
            draw->AddRectFilled(min, max, Col(Mix(Mix(color::field, color::card_hover, hover), color::accent_dark,
                                                  active)));
            draw->AddRect(min, max, Col(Mix(color::border, color::accent, active), 0.6f + 0.4f * active), 0.0f, 0,
                          Dp(1.0f + 0.5f * active));
            float text_x = min.x + Dp(12);
            SDL_Texture* head = width >= Dp(180) ? CaptainHead(captain, head_size) : nullptr;
            if (head)
            {
                const ImVec2 at{min.x + Dp(10), min.y + (height - head_size) * 0.5f};
                draw->AddImage(PictureId(head), at, {at.x + head_size, at.y + head_size}, {0, 0}, {1, 1}, Col(kOpaque));
                text_x = at.x + head_size + Dp(8);
            }
            draw->PushClipRect({text_x, min.y}, {max.x - Dp(16), max.y}, true);
            // (A long name in a small window: in smaller letters.)
            const bool fits = TextSize(fonts.label, kCaptainNames[captain]).x <= max.x - Dp(16) - text_x;
            DrawLabel(draw, fits ? fonts.label : fonts.caption, {text_x, min.y + Dp(fits ? 10.0f : 12.0f)},
                      Col(Mix(color::text, color::accent_hi, active)), kCaptainNames[captain]);
            const auto& lineup = lineups[std::size_t(captain)];
            std::array<SDL_Texture*, mscharged::platform::kSidekickSlots> icons{};
            for (std::size_t slot = 0; slot < lineup.size(); ++slot)
                icons[slot] = SidekickIcon(lineup[slot], captain, icon);
            if (std::all_of(icons.begin(), icons.end(), [](SDL_Texture* t) { return t != nullptr; }))
                for (std::size_t slot = 0; slot < icons.size(); ++slot)
                {
                    const ImVec2 at{text_x - Dp(3) + float(slot) * (icon + Dp(2)), min.y + Dp(34)};
                    draw->AddImage(PictureId(icons[slot]), at, {at.x + icon, at.y + icon}, kMirrorUv0, kMirrorUv1,
                                   Col(kOpaque));
                }
            else
            {
                std::string sidekicks;
                for (const int sidekick : lineup) sidekicks += (sidekicks.empty() ? "" : " - ") + Initials(sidekick);
                DrawLabel(draw, fonts.caption, {text_x, min.y + Dp(38)}, Col(color::muted), sidekicks.c_str());
            }
            draw->PopClipRect();
            if (lineup != standard[std::size_t(captain)])
                DrawStatus(draw, {max.x - Dp(13), min.y + Dp(13)}, color::accent);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", SidekickList(lineup).c_str());
            ImGui::PopID();
        }
    }

    // The chosen captain's team on a pitch, attacking to the right; each
    // sidekick opens a menu of the eight.
    void Pitch(const mscharged::platform::SidekickLineups& lineups)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x, height = std::round(width * 0.5f);
        const ImVec2 min = ImGui::GetCursorScreenPos(), max{min.x + width, min.y + height};
        ImGui::Dummy({width, height});
        const ImVec2 after = ImGui::GetCursorScreenPos();

        // The grass, mown in stripes, and its markings.
        draw->AddRectFilled(min, max, Col(ImVec4{0.071f, 0.204f, 0.137f, 1.0f})); // #123423
        const ImU32 line = Col(color::text, 0.24f);
        const float thick = Dp(1.5f), inset = Dp(16);
        const ImVec2 field_min{min.x + inset, min.y + inset}, field_max{max.x - inset, max.y - inset};
        const float field_w = field_max.x - field_min.x, field_h = field_max.y - field_min.y;
        for (int stripe = 1; stripe < 12; stripe += 2)
            draw->AddRectFilled({field_min.x + field_w * float(stripe) / 12, field_min.y},
                                {field_min.x + field_w * float(stripe + 1) / 12, field_max.y}, Col(color::text, 0.025f));
        draw->AddRect(field_min, field_max, line, 0.0f, 0, thick);
        const float middle = (field_min.x + field_max.x) * 0.5f, centre = (field_min.y + field_max.y) * 0.5f;
        draw->AddLine({middle, field_min.y}, {middle, field_max.y}, line, thick);
        // AddLine and AddRect draw half a pixel right and down (pixel centres); the circles follow them.
        draw->AddCircle({middle + 0.5f, centre + 0.5f}, field_h * 0.17f, line, 0, thick);
        draw->AddCircleFilled({middle + 0.5f, centre + 0.5f}, Dp(3), line);
        const float box_w = field_w * 0.09f, box_h = field_h * 0.46f, goal_h = field_h * 0.2f, goal_d = Dp(6);
        draw->AddRect({field_min.x, centre - box_h * 0.5f}, {field_min.x + box_w, centre + box_h * 0.5f}, line, 0, 0, thick);
        draw->AddRect({field_max.x - box_w, centre - box_h * 0.5f}, {field_max.x, centre + box_h * 0.5f}, line, 0, 0, thick);
        draw->AddRectFilled({field_min.x - goal_d, centre - goal_h * 0.5f}, {field_min.x, centre + goal_h * 0.5f}, line);
        draw->AddRectFilled({field_max.x, centre - goal_h * 0.5f}, {field_max.x + goal_d, centre + goal_h * 0.5f}, line);
        const char* attack = texts::T("match_setup.sidekicks.attack");
        const float attack_w = TrackedWidth(fonts.caption, attack, Dp(1.6f));
        const ImVec2 attack_at{field_max.x - box_w - Dp(34) - attack_w, field_min.y + Dp(10)};
        DrawTracked(draw, fonts.caption, attack_at, Col(color::text, 0.4f), attack, Dp(1.6f));
        DrawChevron(draw, {attack_at.x + attack_w + Dp(12), attack_at.y + FontSize(fonts.caption) * 0.5f}, Dp(11),
                    Col(color::text, 0.4f));

        // The players the lineup changes (not the goalie, always Kritter): the
        // game's icon of each from the game image, or without one a disc with
        // the name's initials; the role above and the name below.
        const float radius = std::clamp(field_h * 0.09f, Dp(18), Dp(30));
        const float icon_size = (radius * 1.3f + Dp(3)) * 2.0f; // the largest an icon is drawn
        auto spot = [&](const PitchSpot& at) {
            return ImVec2{field_min.x + field_w * at.x, field_min.y + field_h * at.y};
        };
        auto player = [&](const PitchSpot& at, const char* name, const std::string& initials, SDL_Texture* icon,
                          bool mirror, const ImVec4& tint, float hover) {
            const ImVec2 c = spot(at);
            float half = radius; // half the player's height
            if (icon)
            {
                // The icon is outlined already: a shadow on the grass under it, and a glow while pointed at.
                half = radius * 1.3f;
                draw->AddEllipseFilled({c.x, c.y + half * 0.82f}, {half * 0.62f, half * 0.16f},
                                       Col(color::window, 0.45f));
                if (hover > 0.0f)
                {
                    draw->AddCircleFilled(c, half * 0.92f, Col(tint, 0.16f * hover), 48);
                    draw->AddCircle(c, half * 0.92f, Col(tint, 0.7f * hover), 48, Dp(2.0f));
                }
                const float size = half + Dp(3) * hover;
                draw->AddImage(PictureId(icon), {c.x - size, c.y - size}, {c.x + size, c.y + size},
                               mirror ? kMirrorUv0 : ImVec2{0, 0}, mirror ? kMirrorUv1 : ImVec2{1, 1}, Col(kOpaque));
            }
            else
            {
                draw->AddCircleFilled(c, radius + Dp(4) * hover, Col(color::window, 0.85f));
                draw->AddCircleFilled(c, radius, Col(Mix(color::card, tint, 0.18f + 0.14f * hover)));
                draw->AddCircle(c, radius, Col(tint, 0.75f + 0.25f * hover), 0, Dp(2.0f + hover));
                // Centred on the capitals' middle: the line's height also holds the room below the baseline.
                const ImVec2 letters = TextSize(fonts.heading, initials.c_str());
                const ImFontGlyph* capital = fonts.heading->FindGlyph('H');
                const float middle = capital ? (capital->Y0 + capital->Y1) * 0.5f * ImGui::GetIO().FontGlobalScale
                                             : letters.y * 0.5f;
                DrawLabel(draw, fonts.heading, {c.x - letters.x * 0.5f, c.y - middle}, Col(color::text),
                          initials.c_str());
            }
            // The role on a dark tag, readable over the pitch's markings.
            const float role_w = TrackedWidth(fonts.caption, at.role, Dp(1.4f)), role_h = FontSize(fonts.caption);
            const ImVec2 role{c.x - role_w * 0.5f, c.y - half - Dp(8) - role_h};
            draw->AddRectFilled({role.x - Dp(6), role.y - Dp(2)}, {role.x + role_w + Dp(5), role.y + role_h + Dp(2)},
                                Col(color::window, 0.6f));
            DrawTracked(draw, fonts.caption, role, Col(tint, 0.9f), at.role, Dp(1.4f));
            const ImVec2 label = TextSize(fonts.label, name);
            DrawLabelShadowed(draw, fonts.label, {c.x - label.x * 0.5f, c.y + half + Dp(5)}, Col(color::text), name,
                              Dp(1.5f));
        };
        const std::string captain = kCaptainNames[lineup_captain_];
        player(kCaptainSpot, captain.c_str(), NameInitials(captain), CaptainHead(lineup_captain_, icon_size), false,
               color::accent_hi, 0.0f);
        const auto& lineup = lineups[std::size_t(lineup_captain_)];
        for (std::size_t slot = 0; slot < lineup.size(); ++slot)
        {
            const ImVec2 c = spot(kSidekickSpots[slot]);
            SDL_Texture* icon = SidekickIcon(lineup[slot], lineup_captain_, icon_size);
            const float reach = icon ? radius * 1.2f : radius;
            ImGui::PushID(int(slot));
            ImGui::SetCursorScreenPos({c.x - reach, c.y - reach});
            if (ClickArea("##sidekick", {reach * 2, reach * 2}))
            {
                lineup_slot_ = int(slot);
                ImGui::OpenPopup("##sidekick_menu");
            }
            const bool hovered = ImGui::IsItemHovered();
            const float hover = Animate(ImGui::GetItemID(), hovered || (lineup_slot_ == int(slot)
                                        && ImGui::IsPopupOpen("##sidekick_menu")), 14.0f);
            player(kSidekickSpots[slot], kSidekickNames[lineup[slot]], Initials(lineup[slot]), icon, true, color::info,
                   hover);
            if (hovered)
                ImGui::SetTooltip("%s", texts::T("match_setup.sidekicks.choose_another",
                                                 {{"role", Lowercase(kSidekickSpots[slot].role)}})
                                            .c_str());
            SidekickMenu(lineups, slot);
            ImGui::PopID();
        }
        ImGui::SetCursorScreenPos(after);
        ImGui::Dummy({0, Dp(6)});
    }

    // The eight sidekicks for one slot of the chosen captain, the one there ticked.
    void SidekickMenu(const mscharged::platform::SidekickLineups& lineups, std::size_t slot)
    {
        const auto& fonts = CurrentFonts();
        const float width = Dp(220);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(6, 6));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, Dp(2)});
        if (ImGui::BeginPopup("##sidekick_menu"))
        {
            const int current = lineups[std::size_t(lineup_captain_)][slot];
            auto* draw = ImGui::GetWindowDrawList();
            for (int sidekick = 0; sidekick < int(std::size(kSidekickNames)); ++sidekick)
            {
                ImGui::PushID(sidekick);
                const ImVec2 pos = ImGui::GetCursorScreenPos(), size{width, Dp(36)};
                const bool pressed = ClickArea("##row", size);
                const float hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 14.0f);
                if (hover > 0.0f)
                    draw->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, Col(color::text, 0.06f * hover));
                const bool chosen = sidekick == current;
                const ImU32 ink = Col(chosen ? color::accent : Mix(Mix(color::muted, color::text, 0.7f), color::text, hover));
                float text_x = pos.x + Dp(12);
                if (SDL_Texture* icon = SidekickIcon(sidekick, lineup_captain_, Dp(28)))
                {
                    const float side = Dp(28);
                    const ImVec2 at{pos.x + Dp(6), pos.y + (size.y - side) * 0.5f};
                    draw->AddImage(PictureId(icon), at, {at.x + side, at.y + side}, kMirrorUv0, kMirrorUv1,
                                   Col(kOpaque));
                    text_x = at.x + side + Dp(8);
                }
                DrawLabel(draw, fonts.label, {text_x, pos.y + (size.y - FontSize(fonts.label)) * 0.5f}, ink,
                          kSidekickNames[sidekick]);
                if (chosen) DrawIcon(draw, Icon::Check, {pos.x + width - Dp(18), pos.y + size.y * 0.5f}, Dp(14), ink);
                if (pressed)
                {
                    if (!chosen)
                    {
                        auto changed = lineups;
                        changed[std::size_t(lineup_captain_)][slot] = sidekick;
                        SaveLineups(changed);
                    }
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopID();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
    }

    // Write the lineups into the game save.
    void SaveLineups(const mscharged::platform::SidekickLineups& lineups)
    {
        const auto& lineup = lineups[std::size_t(lineup_captain_)];
        fs::path copy;
        try
        {
            copy = mscharged::platform::WriteSidekicks(SaveFolder(), SaveTitleOf(Release()), lineups, SaveBackupParent());
            Notice(texts::T("match_setup.sidekicks.saved",
                            {{"captain", kCaptainNames[lineup_captain_]}, {"sidekicks", SidekickList(lineup)}}),
                   NoticeKind::Success);
        }
        catch (const std::exception& e)
        {
            Notice(texts::T("match_setup.sidekicks.save_failed", {{"error", e.what()}}), NoticeKind::Error);
        }
        GameSaveWritten(copy);
    }

    // What the Teams and Matches pages say when the game save cannot be changed:
    // `missing` for a save that is not there yet, `damaged` for one the game
    // cannot read (each saying what they would change).
    static void GameSaveCallout(mscharged::platform::GameSaveState state, const std::string& error, const char* missing,
                                const char* damaged)
    {
        using mscharged::platform::GameSaveState;
        if (state == GameSaveState::Missing) Callout(missing, color::info, Icon::Info);
        else if (state == GameSaveState::Damaged) Callout(damaged, color::warning, Icon::Warning);
        else if (state == GameSaveState::Unusable)
            Callout(error, color::danger, Icon::Error);
    }

    // Where the Teams and Matches pages back the game save up before they
    // change it: the first change of a session in a save folder copies the
    // save to its backups/, the next ones follow it (none: empty).
    fs::path SaveBackupParent() const
    {
        const auto folder = SaveFolder();
        return save_backed_up_ == folder ? fs::path() : folder / "backups";
    }

    // After a change to the game save: `copy` is its backup, if one was made.
    // Both pages read the save again.
    void GameSaveWritten(const fs::path& copy)
    {
        if (!copy.empty()) save_backed_up_ = SaveFolder();
        lineups_folder_.clear();
    }

    // The lineups of the save folder in use, read again when it or its
    // catalog changes (an import), or after the launcher writes them. The
    // game changes them only while the launcher is closed.
    const mscharged::platform::SidekickSaveStatus& InstalledLineups()
    {
        const auto folder = SaveFolder();
        std::error_code error;
        const auto changed = fs::last_write_time(folder / "metadata.txt", error);
        const auto time = error ? fs::file_time_type{} : changed;
        if (folder != lineups_folder_ || time != lineups_time_)
        {
            lineups_folder_ = folder;
            lineups_time_ = time;
            lineups_ = mscharged::platform::InstalledSidekicks(folder, SaveTitleOf(Release()));
        }
        return lineups_;
    }

    static std::string SidekickList(const mscharged::platform::SidekickLineup& lineup)
    {
        return texts::T("match_setup.sidekicks.list", {{"first", kSidekickNames[lineup[0]]},
                                                        {"second", kSidekickNames[lineup[1]]},
                                                        {"third", kSidekickNames[lineup[2]]}});
    }

    // "Shy Guy" SG, "Toad" To.
    static std::string NameInitials(const std::string& name)
    {
        std::string initials;
        for (std::size_t n = 0; n < name.size(); ++n)
            if (std::isupper(static_cast<unsigned char>(name[n])) && (n == 0 || name[n - 1] == ' ')) initials += name[n];
        if (initials.size() == 1 && name.size() > 1) initials += name[1];
        return initials;
    }

    static std::string Initials(int sidekick) { return NameInitials(kSidekickNames[sidekick]); }

    // A sidekick's icon in a captain's kit, as the game's Choose Sidekicks
    // field shows it, to draw `size` across: a texture pack's HD picture or
    // the game's; null without the game's pictures.
    SDL_Texture* SidekickIcon(int sidekick, int captain, float size)
    {
        if (sidekick >= 0 && sidekick < int(mscharged::platform::kSidekickCount) && captain >= 0
            && captain < int(mscharged::platform::kCaptainCount) && renderer_ && GamePictureBundles())
            if (const HdPictures* hd = HdGamePictures())
                if (SDL_Texture* texture =
                        HdTexture("icon:" + std::to_string(captain) + ':' + std::to_string(sidekick),
                                  hd->icons[std::size_t(captain)][std::size_t(sidekick)], size))
                    return texture;
        return GamePicture(SidekickIconPath(sidekick, captain), true);
    }

    static std::string Lowercase(std::string text)
    {
        for (auto& c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    // Match rules: presets of a battle's rules, which a challenge or a search
    // for an opponent starts from (the game's online panel, F1). Retail ranked
    // is built in, the server offers rule sets of its own (Competitive among
    // them), and the player's are files in match-presets beside the settings
    // file.
    void MatchRulesPage()
    {
        const auto& fonts = CurrentFonts();
        {
            // The title, and New preset at its right.
            const char* label = texts::T("match_setup.rules.new_preset");
            const float button_w = ButtonWidth(label, Icon::Copy, Dp(40)), button_h = Dp(40);
            const ImVec2 top = ImGui::GetCursorScreenPos();
            const float right = ImGui::GetContentRegionAvail().x;
            PageHeader(texts::T("match_setup.rules.title"),
                       texts::T("match_setup.rules.about", {{"key", "F1"}}).c_str(), button_w + Dp(24));
            const ImVec2 after = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({top.x + right - button_w, top.y + Dp(2)});
            if (PrimaryButton("new_match_preset", label, {button_w, button_h}, true, Icon::Copy))
            {
                launcher::MatchPreset fresh = launcher::BuiltInMatchPresets()[0];
                fresh.name.clear();
                fresh.built_in = false;
                EditPreset(fresh);
            }
            ImGui::SetCursorScreenPos(after);
        }
        const auto& list = MatchPresets();
        BeginCard("##match_presets", nullptr);

        PresetGroupTitle(texts::T("match_setup.rules.groups.built_in"));
        int row = 0;
        // The server's official rules for RANKED, ticked: theirs, or a
        // built-in preset of the same name and rules (whose row stands for it).
        const bool signed_in = competitive_status_.state == CompetitiveService::State::SignedIn;
        const auto is_official = [&](const std::string& name, const platform::MatchRules& rules) {
            return signed_in
                && std::any_of(competitive_status_.rule_sets.begin(), competitive_status_.rule_sets.end(),
                               [&](const platform::RuleSet& set) {
                                   return set.official && set.name == name && set.rules == rules;
                               });
        };
        for (const auto& preset : list.presets)
            if (preset.built_in)
            {
                const auto rules = launcher::ChallengeRules(preset);
                if (PresetListRow(row++, preset.name, rules, PresetKind::BuiltIn, -1, is_official(preset.name, rules)))
                    CopyPreset(preset.name, rules);
            }

        // The server's own rule sets, besides those named as the built-in ones.
        std::vector<const platform::RuleSet*> from_server;
        if (signed_in)
            for (const auto& set : competitive_status_.rule_sets)
                if (std::none_of(list.presets.begin(), list.presets.end(), [&](const launcher::MatchPreset& preset) {
                        return preset.built_in && preset.name == set.name;
                    }))
                    from_server.push_back(&set);
        if (!from_server.empty())
        {
            PresetGroupTitle(texts::T("match_setup.rules.groups.server"));
            for (const auto* set : from_server)
                if (PresetListRow(row++, set->name, set->rules, PresetKind::Server, -1, set->official))
                    CopyPreset(set->name, set->rules);
        }

        PresetGroupTitle(texts::T("match_setup.rules.groups.yours"));
        bool own = false;
        for (std::size_t n = 0; n < list.presets.size(); ++n)
        {
            const auto& preset = list.presets[n];
            if (preset.built_in) continue;
            own = true;
            const int id = row++;
            switch (PresetListRow(id, preset.name, launcher::ChallengeRules(preset), PresetKind::Own, int(n)))
            {
            case 1: CopyPreset(preset.name, launcher::ChallengeRules(preset)); break;
            case 2: EditPreset(preset); break;
            case 3:
                try
                {
                    launcher::DeleteMatchPreset(preset);
                    Notice(texts::T("match_setup.rules.deleted", {{"name", preset.name}}), NoticeKind::Success);
                }
                catch (const std::exception& e) { Notice(e.what(), NoticeKind::Error); }
                preset_delete_ = -1;
                presets_loaded_ = false;
                break;
            default: break;
            }
        }
        if (!own)
            TextWrappedColored(fonts.caption, color::muted, texts::T("match_setup.rules.none_yet"));
        const std::string folder = texts::T("match_setup.rules.folder", {{"path", PathUtf8(MatchPresetsFolder())}});
        ImGui::Dummy({0, Dp(4)});
        TextWrappedColored(fonts.caption, color::dim, folder.c_str());
        for (const auto& skipped : list.skipped)
            TextWrappedColored(fonts.caption, color::warning,
                               texts::T("match_setup.rules.skipped", {{"file", skipped}}).c_str());
        EndCard();
    }

    enum class PresetKind
    {
        BuiltIn,
        Server,
        Own,
    };

    // A group's name in the presets list, in small tracked capitals.
    void PresetGroupTitle(const char* title)
    {
        const auto& fonts = CurrentFonts();
        ImGui::Dummy({0, Dp(4)});
        DrawTracked(ImGui::GetWindowDrawList(), fonts.caption, ImGui::GetCursorScreenPos(), Col(color::dim), title,
                    Dp(1.4f));
        ImGui::Dummy({0, FontSize(fonts.caption) + Dp(6)});
    }

    // The rules as short chips: the series, how a game ends, the stadium, the
    // gameplay tweaks and the cheats.
    struct RuleChip
    {
        std::string text;
        ImVec4 tint;
        bool plain = true; // white text; else in its tint
    };
    static std::vector<RuleChip> RuleChips(const platform::MatchRules& rules)
    {
        std::vector<RuleChip> chips;
        chips.push_back({rules.games == 1
                             ? std::string(texts::T("match_setup.rules.one_game"))
                             : texts::T("match_setup.rules.best_of", {{"games", std::to_string(rules.games)}}),
                         color::muted});
        if (rules.limit == "goals")
            chips.push_back({texts::Count("match_setup.rules.first_to_goals", rules.goals), color::muted});
        else
            chips.push_back({rules.time % 60 == 0 ? texts::Count("match_setup.rules.minutes", rules.time / 60)
                                                  : texts::Count("match_setup.rules.seconds", rules.time),
                             color::muted});
        std::string stadium = texts::T("match_setup.rules.random_stadium");
        for (const auto& choice : platform::StadiumChoices())
            if (rules.stadium != "random" && rules.stadium == choice.key) stadium = choice.label;
        chips.push_back({stadium, color::muted});
        for (const auto& choice : platform::RuleTweakChoices())
            if (std::find(rules.tweaks.begin(), rules.tweaks.end(), choice.key) != rules.tweaks.end())
                chips.push_back({choice.label, color::accent, false});
        for (const auto& [choices, key] : {std::pair{&platform::StadiumCheatChoices(), &rules.stadium_cheat},
                                           std::pair{&platform::PlayerCheatChoices(), &rules.player_cheat},
                                           std::pair{&platform::PowerupCheatChoices(), &rules.powerup_cheat}})
            for (const auto& choice : *choices)
                if (*key != "none" && *key == choice.key) chips.push_back({choice.label, color::warning, false});
        return chips;
    }

    // One preset of the list: its name (and where it comes from), its rules
    // as chips, wrapping, and its buttons at the right: Copy, and for the
    // player's own Edit and Delete (pressed twice). Returns the button pressed:
    // 1 Copy, 2 Edit, 3 Delete (confirmed), 0 none.
    // `official`: the server's official rules for RANKED (ticked).
    // The official rules' badge, as a social network's "verified" one: an
    // eight-pointed seal in the game's orange with a dark tick in it.
    static void DrawVerifiedBadge(ImDrawList* draw, ImVec2 centre, float radius)
    {
        // Eight rounded points: the radius swells eight times around.
        constexpr int kSteps = 64;
        constexpr float kPi = 3.14159265f;
        ImVec2 seal[kSteps];
        for (int i = 0; i < kSteps; ++i)
        {
            const float angle = 2.0f * kPi * float(i) / kSteps;
            const float r = radius * (0.88f + 0.12f * std::cos(8.0f * angle));
            seal[i] = {centre.x + std::cos(angle) * r, centre.y + std::sin(angle) * r};
        }
        draw->AddConcavePolyFilled(seal, kSteps, IM_COL32(255, 186, 24, 255));
        const ImVec2 tick[] = {{centre.x - 0.42f * radius, centre.y + 0.02f * radius},
                               {centre.x - 0.12f * radius, centre.y + 0.32f * radius},
                               {centre.x + 0.44f * radius, centre.y - 0.3f * radius}};
        draw->AddPolyline(tick, 3, IM_COL32(4, 12, 16, 255), 0, 0.24f * radius);
    }

    int PresetListRow(int id, const std::string& name, const platform::MatchRules& rules, PresetKind kind,
                      int index = -1, bool official = false)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        ImGui::PushID(id);
        const float width = ImGui::GetContentRegionAvail().x, pad = Dp(10), gap = Dp(6), height = Dp(30);
        const bool own = kind == PresetKind::Own;
        const auto button_width = [&](const char* text, Icon icon, float least) {
            return std::max(Dp(least), ButtonWidth(texts::T(text), icon, height));
        };
        const float copy_w = button_width("match_setup.buttons.copy", Icon::Copy, 86);
        const float edit_w = button_width("match_setup.buttons.edit", Icon::Paint, 80);
        const float delete_w = std::max(button_width("match_setup.buttons.delete", Icon::Close, 96),
                                        button_width("match_setup.buttons.confirm", Icon::Warning, 96));
        const float buttons = copy_w + (own ? gap + edit_w + gap + delete_w : 0.0f);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        draw->ChannelsSplit(2);
        draw->ChannelsSetCurrent(1);
        // The name, and for rules that stay as they are a padlock: they come
        // with Recharged or from the server, and a copy is the player's.
        // (The buttons go under the rules when they leave these too little room.)
        const bool below = width - 2.0f * pad - buttons - Dp(16) < Dp(220);
        const float text_right = start.x + width - pad - (below ? 0.0f : buttons + Dp(16));
        ImGui::SetCursorScreenPos({start.x + pad + Dp(4), start.y + pad});
        TextColored(fonts.label, color::text, name.c_str());
        // After the name the official rules' badge, as a social network's
        // "verified" one, then the padlock's tag.
        float tag_x = start.x + pad + Dp(4) + TextSize(fonts.label, name.c_str()).x + Dp(10);
        if (official)
        {
            const float radius = FontSize(fonts.label) * 0.42f;
            const ImVec2 centre{tag_x + radius - Dp(4), start.y + pad + FontSize(fonts.label) * 0.5f};
            DrawVerifiedBadge(draw, centre, radius);
            if (ImGui::IsMouseHoveringRect({centre.x - radius, centre.y - radius}, {centre.x + radius, centre.y + radius}))
                ImGui::SetTooltip("%s", texts::T("match_setup.rules.official_tooltip"));
            tag_x = centre.x + radius + Dp(10);
        }
        if (!own)
        {
            const char* tag = kind == PresetKind::BuiltIn ? texts::T("match_setup.rules.fixed")
                                                          : texts::T("match_setup.rules.from_server");
            const ImVec2 size = TextSize(fonts.caption, tag);
            const float tag_h = FontSize(fonts.caption) + Dp(6);
            const ImVec2 tag_at{tag_x, start.y + pad + (FontSize(fonts.label) - tag_h) * 0.5f};
            const ImVec2 tag_end{tag_at.x + Dp(22) + size.x + Dp(8), tag_at.y + tag_h};
            tag_x = tag_end.x + Dp(6);
            FillLeaning(draw, tag_at, tag_end, Col(color::text, 0.08f));
            DrawIcon(draw, Icon::Lock, {tag_at.x + Dp(12), tag_at.y + tag_h * 0.5f}, Dp(11), Col(color::muted));
            DrawLabel(draw, fonts.caption, {tag_at.x + Dp(22), tag_at.y + (tag_h - size.y) * 0.5f}, Col(color::muted),
                      tag);
            if (ImGui::IsMouseHoveringRect(tag_at, tag_end))
                ImGui::SetTooltip("%s", kind == PresetKind::BuiltIn ? texts::T("match_setup.rules.fixed_tooltip")
                                                                    : texts::T("match_setup.rules.server_tooltip"));
        }
        // The rules, as chips that wrap.
        const auto chips = RuleChips(rules);
        float x = start.x + pad + Dp(4), y = start.y + pad + FontSize(fonts.label) + Dp(6);
        const float chip_h = FontSize(fonts.caption) + Dp(8);
        for (const auto& [text, tint, plain] : chips)
        {
            const float w = TextSize(fonts.caption, text.c_str()).x + Dp(16);
            if (x + w > text_right && x > start.x + pad + Dp(4))
            {
                x = start.x + pad + Dp(4);
                y += chip_h + Dp(4);
            }
            FillLeaning(draw, {x, y}, {x + w, y + chip_h}, Col(tint, 0.16f));
            DrawLabel(draw, fonts.caption, {x + Dp(8), y + Dp(4)}, Col(plain ? color::text : tint), text.c_str());
            x += w + Dp(6);
        }
        const float chips_end = std::max(y + chip_h, start.y + pad + height);
        const float bottom = chips_end + (below ? Dp(10) + height : 0.0f) + pad;
        // The buttons, in the middle at the right.
        int pressed = 0;
        float bx = start.x + width - pad - buttons;
        const float by = below ? chips_end + Dp(10) : start.y + (bottom - start.y - height) * 0.5f;
        ImGui::SetCursorScreenPos({bx, by});
        if (SecondaryButton("copy", texts::T("match_setup.buttons.copy"), {copy_w, height}, !preset_edit_, Icon::Copy))
            pressed = 1;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", texts::T("match_setup.rules.copy_tooltip", {{"name", name}}).c_str());
        if (own)
        {
            bx += copy_w + gap;
            ImGui::SetCursorScreenPos({bx, by});
            if (SecondaryButton("edit", texts::T("match_setup.buttons.edit"), {edit_w, height}, !preset_edit_,
                                Icon::Paint))
                pressed = 2;
            bx += edit_w + gap;
            ImGui::SetCursorScreenPos({bx, by});
            const bool armed = preset_delete_ == index;
            const char* delete_label = armed ? texts::T("match_setup.buttons.confirm")
                                             : texts::T("match_setup.buttons.delete");
            if (SecondaryButton("delete", delete_label, {delete_w, height}, !preset_edit_,
                                armed ? Icon::Warning : Icon::Close))
            {
                if (armed) pressed = 3;
                else preset_delete_ = index;
            }
            if (armed && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("match_setup.rules.delete_tooltip"));
        }
        // The row's card, under it all.
        draw->ChannelsSetCurrent(0);
        draw->AddRectFilled(start, {start.x + width, bottom}, Col(color::field, 0.55f));
        draw->AddRect(start, {start.x + width, bottom}, Col(color::border, 0.9f), 0.0f, 0, Dp(1));
        draw->ChannelsMerge();
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy({width, bottom - start.y});
        ImGui::PopID();
        return pressed;
    }

    // A preset of the player's own from `name`'s rules, in the editor.
    void CopyPreset(const std::string& name, const platform::MatchRules& rules)
    {
        EditPreset(launcher::PresetFromRules(texts::T("match_setup.rules.copy_name", {{"name", name}}), rules));
    }

    // The editor opens at its top, wherever the list was scrolled to.
    void EditPreset(const launcher::MatchPreset& preset)
    {
        preset_edit_ = preset;
        preset_delete_ = -1;
        page_scroll_top_ = true;
    }

    // The preset being made or changed, on a page of its own (as the Mii
    // editor): its name, the settings of the game's settings screen and the
    // cheats, all offered whether unlocked or not; back or Cancel leave it,
    // Save keeps it.
    void PresetEditorPage()
    {
        auto& preset = *preset_edit_;
        auto& s = preset.settings;
        const auto& fonts = CurrentFonts();
        const bool fresh = preset.file.empty();
        if (EditorHeader("##preset_editor_back",
                         fresh ? texts::T("match_setup.rules.new_preset") : texts::T("match_setup.preset_editor.title"),
                         texts::T("match_setup.preset_editor.about", {{"folder", "match-presets"}}).c_str()))
        {
            preset_edit_.reset();
            page_scroll_top_ = true;
            return;
        }
        BeginCard("##preset_editor", nullptr);
        // Why the preset cannot be saved, if it cannot.
        std::string blocked;
        if (!launcher::ValidMatchPresetName(preset.name))
            blocked = texts::T("match_setup.preset_editor.name_rule",
                               {{"retail", launcher::BuiltInMatchPresets()[0].name}});
        for (const auto& other : MatchPresets().presets)
            if (!other.built_in && other.file != preset.file && launcher::SameMatchPresetName(other.name, preset.name))
                blocked = texts::T("match_setup.presets.name_taken", {{"name", other.name}});
        // Nor one of the server's rule sets' names, which challenges list beside it.
        for (const auto& set : competitive_status_.rule_sets)
            if (launcher::SameMatchPresetName(set.name, preset.name))
                blocked = texts::T("match_setup.presets.name_taken", {{"name", set.name}});
        if (BeginRows("##preset_rows"))
        {
            Row(texts::T("match_setup.preset_editor.name"));
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::InputTextWithHint("##preset_name", texts::T("match_setup.preset_editor.name_hint"), &preset.name);
            if (!blocked.empty() && !preset.name.empty())
                TextWrappedColored(fonts.caption, color::warning, blocked.c_str());

            Row(texts::T("match_setup.preset_editor.series"), texts::T("match_setup.preset_editor.series_about"));
            int series = std::min((s.best_of - 1) / 2, 3);
            if (Segmented("##preset_series", &series, {"1", "3", "5", "7"}, ImGui::GetContentRegionAvail().x))
                s.best_of = series * 2 + 1;

            Row(texts::T("match_setup.preset_editor.win_by"), s.goal_limit
                                                                ? texts::T("match_setup.preset_editor.win_by_goals")
                                                                : texts::T("match_setup.preset_editor.win_by_time"));
            int limit = s.goal_limit ? 1 : 0;
            if (Segmented("##preset_limit", &limit,
                          {texts::T("match_setup.preset_editor.time"), texts::T("match_setup.preset_editor.goals")},
                          ImGui::GetContentRegionAvail().x))
                s.goal_limit = limit == 1;
            if (s.goal_limit)
            {
                Row(texts::T("match_setup.preset_editor.goals"));
                int goals = s.goals - 3;
                if (Segmented("##preset_goals", &goals, {"3", "4", "5", "6", "7", "8", "9", "10"},
                              ImGui::GetContentRegionAvail().x))
                    s.goals = goals + 3;
            }
            else
            {
                Row(texts::T("match_setup.preset_editor.time"));
                int time = s.time / 60 - 2;
                std::vector<std::string> minutes;
                for (int n = 2; n <= 5; ++n)
                    minutes.push_back(
                        texts::T("match_setup.preset_editor.minutes_short", {{"minutes", std::to_string(n)}}));
                if (Segmented("##preset_time", &time,
                              {minutes[0].c_str(), minutes[1].c_str(), minutes[2].c_str(), minutes[3].c_str()},
                              ImGui::GetContentRegionAvail().x))
                    s.time = (time + 2) * 60;
            }

            Row(texts::T("match_setup.preset_editor.stadium_cheat"));
            CheatCombo("##preset_stadium", s.stadium_cheat, launcher::StadiumCheatNames());
            Row(texts::T("match_setup.preset_editor.player_cheat"));
            CheatCombo("##preset_player", s.player_cheat, launcher::PlayerCheatNames());
            Row(texts::T("match_setup.preset_editor.powerup_cheat"));
            CheatCombo("##preset_powerup", s.powerup_cheat, launcher::PowerupCheatNames());

            // For challenges: the stadium and the gameplay tweaks both teams play with.
            Row(texts::T("match_setup.preset_editor.stadium"), texts::T("match_setup.preset_editor.stadium_about"));
            {
                const auto& stadiums = platform::StadiumChoices();
                std::vector<const char*> names;
                int chosen = 0;
                for (std::size_t n = 0; n < stadiums.size(); ++n)
                {
                    names.push_back(stadiums[n].label);
                    if (preset.stadium == stadiums[n].key) chosen = int(n);
                }
                CheatCombo("##preset_stadium_pick", chosen, names);
                preset.stadium = stadiums[std::size_t(chosen)].key;
            }
            Row(texts::T("match_setup.preset_editor.gameplay"), texts::T("match_setup.preset_editor.gameplay_about"));
            for (const auto& choice : platform::RuleTweakChoices())
            {
                const auto found = std::find(preset.tweaks.begin(), preset.tweaks.end(), choice.key);
                bool on = found != preset.tweaks.end();
                ImGui::PushID(choice.key);
                if (Checkbox("##preset_tweak", &on, choice.label))
                {
                    if (on) preset.tweaks.push_back(choice.key);
                    else preset.tweaks.erase(found);
                }
                ImGui::PopID();
            }
            EndRows();
        }
        // Cancel and Save at the right, as in the Mii editor; why it can't be
        // saved before them.
        ImGui::Dummy({0, Dp(14)});
        const float button = Dp(36), end_button = Dp(124);
        const ImVec2 bar = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float right_start = bar.x + width - end_button * 2 - Dp(8);
        if (!blocked.empty() && preset.name.empty())
        {
            const char* hint = texts::T("match_setup.preset_editor.name_needed");
            const ImVec2 size = TextSize(fonts.caption, hint);
            DrawLabel(ImGui::GetWindowDrawList(), fonts.caption,
                      {right_start - Dp(14) - size.x, bar.y + (button - size.y) * 0.5f}, Col(color::warning), hint);
        }
        ImGui::SetCursorScreenPos({right_start, bar.y});
        bool leave = false;
        if (SecondaryButton("cancel_preset", texts::T("match_setup.buttons.cancel"), {end_button, button}, true,
                            Icon::Close))
            leave = true;
        ImGui::SameLine(0, Dp(8));
        if (PrimaryButton("save_preset", texts::T("match_setup.buttons.save"), {end_button, button}, blocked.empty(),
                          Icon::Check))
        {
            try
            {
                launcher::SaveMatchPreset(MatchPresetsFolder(), preset, MatchPresets().presets);
                Notice(texts::T("match_setup.rules.saved", {{"name", preset.name}}), NoticeKind::Success);
                leave = true;
            }
            catch (const std::exception& e) { Notice(e.what(), NoticeKind::Error); }
            presets_loaded_ = false;
        }
        EndCard();
        if (leave)
        {
            preset_edit_.reset();
            page_scroll_top_ = true;
        }
    }

    // A choice among names (a cheat, the skill) as a dropdown.
    static void CheatCombo(const char* id, int& cheat, const std::vector<const char*>& names)
    {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        const char* shown = cheat >= 0 && std::size_t(cheat) < names.size() ? names[std::size_t(cheat)] : "?";
        if (BeginCombo(id, shown))
        {
            for (std::size_t n = 0; n < names.size(); ++n)
            {
                // Its ID by its place: the names are in the player's language.
                const std::string label = std::string(names[n]) + "###" + std::to_string(n);
                if (ImGui::Selectable(label.c_str(), int(n) == cheat)) cheat = int(n);
            }
            ImGui::EndCombo();
        }
    }

    // The presets folder: match-presets beside the settings file.
    fs::path MatchPresetsFolder() const { return file_.path.parent_path() / "match-presets"; }

    // The presets, read again when the folder changes (a file added, removed
    // or replaced) or after the page changes one.
    const launcher::MatchPresetList& MatchPresets()
    {
        const auto folder = MatchPresetsFolder();
        std::error_code error;
        const auto changed = fs::last_write_time(folder, error);
        const auto time = error ? fs::file_time_type{} : changed;
        if (!presets_loaded_ || folder != presets_folder_ || time != presets_time_)
        {
            presets_folder_ = folder;
            presets_time_ = time;
            presets_ = launcher::LoadMatchPresets(folder);
            presets_loaded_ = true;
            preset_delete_ = -1;
        }
        return presets_;
    }

    // The checked disc's release, or the USA one before a disc is known.
    const GameRelease& Release() const
    {
        const auto info = PinnedInfo();
        const auto* release = info ? FindRelease(*info) : nullptr;
        return release ? *release : DefaultRelease();
    }

    // What the pinned image is: its check, or what it was when it was last
    // seen (an image that has gone missing).
    std::optional<DiscInfo> PinnedInfo() const
    {
        const auto selection = DiscSelection();
        if (selection.empty()) return std::nullopt;
        if (check_.selection == selection && check_.info) return check_.info;
        const auto* entry = image_cache_.Last(PathFromUtf8(selection));
        if (entry && entry->probe.kind == DiscProbe::Kind::Charged) return entry->probe.info;
        return std::nullopt;
    }

    // The pinned image cannot be found (empty while it exists or is unchecked).
    std::string PinnedMissing() const
    {
        return check_.selection == DiscSelection() && !DiscSelection().empty() ? check_.missing : std::string();
    }

    // The Wii storage of the release's title in the save folder (the USA
    // title uses the folder itself, others a subfolder such as R4QP).
    fs::path SaveFolder() const
    {
        return TitleSaveFolder(ResolveSaveFolder(draft_, file_.path, base_), Release().title_id);
    }

    // `start`: the folder the dialog opens in (or the nearest one above it
    // that exists); the system's choice when empty.
    void BrowseFolder(FolderPurpose purpose, const fs::path& start = {})
    {
        {
            std::lock_guard<std::mutex> lock(folder_dialog_->mutex);
            folder_dialog_->active = true;
        }
        folder_purpose_ = purpose;
        const std::string location = PathUtf8(ExistingFolder(start));
        SDL_ShowOpenFolderDialog(DiscChosen, new std::shared_ptr<DialogResult>(folder_dialog_), window_,
                                 location.empty() ? nullptr : location.c_str(), false);
    }

    // The folder itself, or the nearest folder above it that exists; empty
    // when none does.
    static fs::path ExistingFolder(fs::path folder)
    {
        std::error_code error;
        while (!folder.empty() && !fs::is_directory(folder, error))
        {
            if (folder == folder.parent_path()) return {};
            folder = folder.parent_path();
        }
        return folder;
    }

    void FolderChosen(const std::string& chosen)
    {
        const fs::path folder = PathFromUtf8(chosen);
        switch (folder_purpose_)
        {
        case FolderPurpose::SaveFolder:
            // Relative to the settings file when inside its folder, as the
            // game and texture folders: the install can move with its saves.
            draft_.save_folder = SettingsPath(folder);
            dirty_ = true;
            return;
        case FolderPurpose::GameFolder: SelectGameFolder(folder); return;
        case FolderPurpose::TextureFolder:
            draft_.texture_folder = SettingsPath(folder);
            dirty_ = true;
            return;
        case FolderPurpose::PackDownload: pack_save_folder_ = folder; return;
        case FolderPurpose::DolphinMiis:
            if (const auto database = mscharged::platform::ResolveDolphinMiiDatabase(folder); !database.empty())
                AskImport(database, ImportKind::Miis);
            else
                Notice(texts::T("match_setup.import.no_mii_database", {{"file", "RFL_DB.dat"}, {"folder", chosen}}),
                       NoticeKind::Warning);
            return;
        case FolderPurpose::ProfileImport: ImportProfiles(folder); return;
        case FolderPurpose::DolphinSave:
            if (const auto save = mscharged::platform::ResolveDolphinSave(folder, Release().title_id, kSaveFile);
                !save.empty())
                AskImport(save, ImportKind::Save);
            else Notice(texts::T("match_setup.import.no_save", {{"folder", chosen}}), NoticeKind::Warning);
            return;
        }
    }

    void AskImport(const fs::path& source, ImportKind kind)
    {
        import_source_ = source;
        import_kind_ = kind;
        import_prompt_ = true;
    }

    void ImportDolphinSave()
    {
        try
        {
            const auto folder = SaveFolder();
            const auto result = mscharged::platform::ImportDolphinSave(import_source_, folder, SaveTitleOf(Release()),
                                                                       kSaveFile, folder / "backups");
            ForgetInstalledMiis();
            std::string files;
            for (const auto& name : result.files) files += (files.empty() ? "" : ", ") + name;
            Notice(result.backup.empty()
                       ? texts::T("match_setup.import.save_imported", {{"files", files}})
                       : texts::T("match_setup.import.save_imported_backup",
                                  {{"files", files}, {"path", PathUtf8(result.backup)}}),
                   NoticeKind::Success);
        }
        catch (const std::exception& e)
        {
            Notice(texts::T("match_setup.import.failed", {{"error", e.what()}}), NoticeKind::Error);
        }
    }

    void ImportDolphinMiis()
    {
        try
        {
            const auto folder = SaveFolder();
            const auto result = mscharged::platform::ImportDolphinMiis(import_source_, folder, SaveTitleOf(Release()),
                                                                       folder / "backups");
            ForgetInstalledMiis();
            std::string names;
            for (const auto& name : result.names) names += (names.empty() ? "" : ", ") + name;
            Notice(result.backup.empty()
                       ? texts::T("match_setup.import.miis_imported", {{"names", names}})
                       : texts::T("match_setup.import.miis_imported_backup",
                                  {{"names", names}, {"path", PathUtf8(result.backup)}}),
                   NoticeKind::Success);
        }
        catch (const std::exception& e)
        {
            Notice(texts::T("match_setup.import.failed", {{"error", e.what()}}), NoticeKind::Error);
        }
    }

    void DrawImportPrompt()
    {
        if (import_prompt_)
        {
            ImGui::OpenPopup("Import from Dolphin?");
            import_prompt_ = false;
        }
        const bool miis = import_kind_ == ImportKind::Miis;
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSizeConstraints({Dp(460), 0}, {Dp(640), FLT_MAX});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Import from Dolphin?"))
        {
            SectionTitle(miis ? texts::T("match_setup.import.title_miis") : texts::T("match_setup.import.title_save"));
            TextWrappedColored(fonts.body, color::muted,
                               texts::T("match_setup.import.from", {{"path", PathUtf8(import_source_)}}).c_str());
            TextWrappedColored(fonts.body, color::muted,
                               texts::T("match_setup.import.into", {{"path", PathUtf8(SaveFolder())}}).c_str());
            TextWrappedColored(fonts.body, color::muted,
                               miis ? texts::T("match_setup.import.replace_miis")
                                    : texts::T("match_setup.import.replace_save"));
            ImGui::Dummy({0, Dp(8)});
            if (PrimaryButton("import_confirm", texts::T("match_setup.import.button"), MinSize{Dp(140, 42)}, true,
                              Icon::Copy))
            {
                ImGui::CloseCurrentPopup();
                if (miis) ImportDolphinMiis();
                else ImportDolphinSave();
            }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("import_cancel", texts::T("match_setup.buttons.cancel"), MinSize{Dp(100, 42)})
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // A path on one line: when too long, its start gives way ("...lib/Wii").
    static void DrawPath(ImDrawList* draw, ImFont* font, ImVec2 pos, float width, const ImVec4& tint,
                         const std::string& text)
    {
        const float size = FontSize(font);
        if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x <= width)
        {
            draw->AddText(font, size, pos, Col(tint), text.c_str());
            return;
        }
        const float dots = font->CalcTextSizeA(size, FLT_MAX, 0.0f, "...").x;
        std::size_t start = 0;
        while (start < text.size()
               && font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str() + start).x + dots > width)
        {
            ++start;
            while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) ++start;
        }
        draw->AddText(font, size, pos, Col(tint), ("..." + text.substr(start)).c_str());
    }

    // One line of text, cut with an ellipsis to `width`.
    static void DrawClipped(ImDrawList* draw, ImFont* font, ImVec2 pos, float width, const ImVec4& tint,
                            const std::string& text)
    {
        ImGui::PushFont(font);
        ImGui::PushStyleColor(ImGuiCol_Text, tint);
        const ImVec2 max{pos.x + width, pos.y + FontSize(font)};
        ImGui::RenderTextEllipsis(draw, pos, max, max.x, max.x, text.c_str(), nullptr, nullptr);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    bool InLibrary(const fs::path& path) const
    {
        const auto key = ImageCache::Key(path);
        return std::any_of(library_.begin(), library_.end(),
                           [&](const LibraryImage& image) { return ImageCache::Key(image.path) == key; });
    }

    // One row of the images table: an image of the game folder, or the chosen
    // image when the folder's scan does not list it: a file added with Choose
    // file (outside the folder), or one that has gone.
    struct ImageRow
    {
        LibraryImage image;
        bool chosen = false;
        bool missing = false;
        bool outside = false;
        bool checking = false;
    };

    // The list belongs to a finished scan of exactly the current folder setting.
    bool FolderScanned() const
    {
        return !library_scan_.Busy() && scanned_folder_ == draft_.folder && scanned_subfolders_ == draft_.folder_subfolders;
    }

    std::vector<ImageRow> ImageRows() const
    {
        std::vector<ImageRow> rows;
        const std::string selection = DiscSelection();
        const std::string chosen = selection.empty() ? std::string() : ImageCache::Key(PathFromUtf8(selection));
        const bool inside = !selection.empty() && InFolder(PathFromUtf8(selection), GameFolder());
        if (!selection.empty() && (!inside || (FolderScanned() && !InLibrary(PathFromUtf8(selection)))))
        {
            ImageRow row;
            row.chosen = true;
            row.outside = !inside;
            row.missing = !PinnedMissing().empty();
            row.checking = disc_check_.Busy();
            row.image.path = PathFromUtf8(selection);
            const bool current = check_.selection == selection;
            if (const auto info = PinnedInfo())
            {
                row.image.probe.kind = DiscProbe::Kind::Charged;
                row.image.probe.info = *info;
            }
            else if (current && !row.missing) row.image.probe.error = check_.error;
            if (current) row.image.size = check_.size;
            // A missing image keeps the size it had when it was last seen.
            if (const auto* entry = image_cache_.Last(row.image.path); !row.image.size && entry)
                row.image.size = entry->size;
            rows.push_back(std::move(row));
        }
        for (const auto* image : ArrangeImages(library_, library_sort_, library_descending_))
        {
            ImageRow row;
            row.image = *image;
            row.chosen = !chosen.empty() && ImageCache::Key(image->path) == chosen;
            row.checking = row.chosen && disc_check_.Busy();
            rows.push_back(std::move(row));
        }
        return rows;
    }

    // The game images: the game folder and one table of the images in it
    // (and the chosen one); clicking an image makes it the one Play starts.
    void GameImagesCard()
    {
        const auto& fonts = CurrentFonts();
        BeginCard("##images", texts::T("match_setup.images.title"), texts::T("match_setup.images.about"), Icon::Disc);
        GameFolderPicker();
        ImGui::Dummy({0, Dp(6)});

        // The folder's images come from a fresh scan; until it is done the
        // table shows only a file added with Choose file.
        const bool scanned = FolderScanned();
        const bool missing_folder = scanned && !library_available_.empty() && !library_available_[0];
        if (!ImageRows().empty()) ImageTable();
        if (!scanned)
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float line = Dp(44);
            Spinner({at.x + Dp(22), at.y + line * 0.5f}, Dp(7), Col(color::info));
            const auto* progress = library_progress_.get();
            const std::string text = !progress || progress->listing
                ? std::string(texts::T("match_setup.images.reading_folder"))
                : texts::T("match_setup.images.checking", {{"checked", std::to_string(progress->checked.load())},
                                                          {"found", std::to_string(progress->found.load())}});
            DrawLabel(ImGui::GetWindowDrawList(), fonts.body,
                      {at.x + Dp(44), at.y + (line - FontSize(fonts.body)) * 0.5f}, Col(color::muted), text.c_str());
            ImGui::Dummy({ImGui::GetContentRegionAvail().x, line});
        }
        else if (library_.empty())
            Callout(missing_folder ? texts::T("match_setup.images.folder_missing")
                                   : texts::T("match_setup.images.folder_empty"),
                    color::info, Icon::Info);

        // Footer: what the table leaves out, and a file from anywhere else.
        ImGui::Dummy({0, Dp(4)});
        std::string footer;
        if (library_other_games_ > 0) footer = texts::Count("match_setup.images.other_games", library_other_games_);
        if (library_limited_)
            footer += std::string(footer.empty() ? "" : " ") + texts::T("match_setup.images.limited");
        const char* choose = candidate_.Busy() ? texts::T("match_setup.images.checking_file")
                                                : texts::T("match_setup.images.choose_file");
        const ImVec2 button{ButtonWidth(choose, Icon::Disc, Dp(34)), Dp(34)};
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        if (!footer.empty())
        {
            const float wrap = width - button.x - Dp(16);
            const float text = fonts.caption->CalcTextSizeA(FontSize(fonts.caption), FLT_MAX, wrap, footer.c_str()).y;
            ImGui::GetWindowDrawList()->AddText(fonts.caption, FontSize(fonts.caption),
                                                {at.x + Dp(2), at.y + std::max(0.0f, (button.y - text) * 0.5f)},
                                                Col(color::dim), footer.c_str(), nullptr, wrap);
        }
        ImGui::SetCursorScreenPos({at.x + width - button.x, at.y});
        if (GhostButton("choose_file", choose, button,
                        config_ok_ && !options_.launch.disc && !DialogActive() && !candidate_.Busy(), Icon::Disc))
            Browse(ExistingFolder(GameFolder().path));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", texts::T("match_setup.images.choose_file_tooltip"));
        EndCard();
    }

    // The game folder as one picker: click it (or Change...) to select another
    // folder; it shows what the folder holds, its Subfolders checkbox and refresh.
    void GameFolderPicker()
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, height = Dp(60);
        const ImVec2 max{pos.x + width, pos.y + height};
        const float center = pos.y + height * 0.5f;
        bool browsing;
        { std::lock_guard<std::mutex> lock(folder_dialog_->mutex); browsing = folder_dialog_->active; }
        const bool can_select = !browsing && config_ok_;

        // Controls on the right, from the edge inwards.
        const char* change = texts::T("match_setup.images.change_folder");
        const char* subfolders = texts::T("match_setup.images.subfolders");
        const float change_w = ButtonWidth(change, Icon::None, Dp(34));
        const float change_x = max.x - Dp(12) - change_w;
        const float refresh_x = change_x - Dp(8) - Dp(34);
        const float divider_x = refresh_x - Dp(12);
        const float subfolders_x = divider_x - Dp(14) - CheckboxWidth(subfolders, fonts.caption);

        // The folder itself is a button too: it opens the folder dialog.
        ImGui::SetCursorScreenPos(pos);
        ImGui::BeginDisabled(!can_select);
        const bool picked = ClickArea("##game_folder", {subfolders_x - Dp(14) - pos.x, height});
        ImGui::EndDisabled();
        const float hover = Animate(ImGui::GetID("##folder_hover"), ImGui::IsItemHovered() && can_select, 12.0f);
        draw->AddRectFilled(pos, max, Col(Mix(Mix(color::field, color::card, 0.45f), color::field, hover)));
        draw->AddRect(pos, max, Col(Mix(color::border, color::accent, 0.45f * hover)), 0.0f, 0, Dp(1));
        const ImVec2 box{pos.x + Dp(12), center - Dp(18)};
        DrawIconTile(draw, {box.x + Dp(18), center}, Dp(38, 36), Icon::Folder, Dp(16),
                     Mix(color::accent, color::accent_hi, hover));

        const fs::path path = GameFolder().path;
        const bool scanned = FolderScanned();
        const bool unavailable = scanned && !library_available_.empty() && !library_available_[0];
        std::string status;
        ImVec4 tint = color::muted;
        if (!scanned)
        {
            status = texts::T("match_setup.images.reading");
            tint = color::info;
        }
        else if (unavailable)
        {
            status = texts::T("match_setup.images.not_found");
            tint = color::warning;
        }
        else
        {
            const auto count = std::count_if(library_.begin(), library_.end(), [](const LibraryImage& image) {
                return image.probe.kind == DiscProbe::Kind::Charged;
            });
            status = count == 0 ? std::string(texts::T("match_setup.images.no_images"))
                                : texts::Count("match_setup.images.count", count);
        }
        const float text_x = box.x + Dp(36 + 14), text_w = std::max(Dp(80), subfolders_x - Dp(18) - text_x);
        const float lines = FontSize(fonts.label) + Dp(3) + FontSize(fonts.caption);
        const float top = center - lines * 0.5f;
        DrawPath(draw, fonts.label, {text_x, top}, text_w, color::text, PathUtf8(path));
        DrawClipped(draw, fonts.caption, {text_x, top + FontSize(fonts.label) + Dp(3)}, text_w, tint, status);
        if (picked) BrowseFolder(FolderPurpose::GameFolder, path);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", texts::T("match_setup.images.folder_tooltip", {{"path", PathUtf8(path)}}).c_str());

        ImGui::SetCursorScreenPos({subfolders_x, center - Dp(kCheckbox * 0.5f)});
        const auto before = GameFolder();
        if (Checkbox("subfolders", &draft_.folder_subfolders, subfolders, fonts.caption)) GameFolderChanged(before);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", texts::Count("match_setup.images.subfolders_tooltip", kLibraryDepth).c_str());
        draw->AddRectFilled({divider_x, center - Dp(14)}, {divider_x + Dp(1), center + Dp(14)}, Col(color::border));
        ImGui::SetCursorScreenPos({refresh_x, center - Dp(17)});
        if (GhostButton("refresh_library", "", Dp(34, 34), config_ok_ && !library_scan_.Busy(), Icon::Refresh))
        {
            StartLibraryScan();
            if (!DiscSelection().empty() && !disc_check_.Busy()) CheckDisc();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("match_setup.images.refresh_tooltip"));
        ImGui::SetCursorScreenPos({change_x, center - Dp(17)});
        if (SecondaryButton("change_folder", change, {change_w, Dp(34)}, can_select))
            BrowseFolder(FolderPurpose::GameFolder, path);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("match_setup.images.change_tooltip"));
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy({width, height});
    }

    enum ImageColumn { ColumnChosen, ColumnGame, ColumnVersion, ColumnFile, ColumnOpen };

    void ImageTable()
    {
        const auto& fonts = CurrentFonts();
        // Narrow windows give the banner less room and move the file's size
        // and format under its name.
        const bool narrow = ImGui::GetContentRegionAvail().x < Dp(660);
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, Dp(7, 0));
        ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImVec4{0, 0, 0, 0});
        // Rows draw their own highlight.
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4{0, 0, 0, 0});
        if (ImGui::BeginTable("##images_table", narrow ? 4 : 5,
                              ImGuiTableFlags_Sortable | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_PadOuterX
                                  | ImGuiTableFlags_NoClip))
        {
            const auto fixed = ImGuiTableColumnFlags_WidthFixed;
            ImGui::TableSetupColumn("##chosen", fixed | ImGuiTableColumnFlags_NoSort, Dp(30), ColumnChosen);
            // The headers in the player's language, their IDs (after ###) the same in all.
            const auto header = [](const char* text, const char* id) { return std::string(text) + "###" + id; };
            ImGui::TableSetupColumn(header(texts::T("match_setup.images.columns.game"), "game").c_str(),
                                    ImGuiTableColumnFlags_WidthStretch, 0.0f, ColumnGame);
            ImGui::TableSetupColumn(header(texts::T("match_setup.images.columns.version"), "version").c_str(),
                                    fixed | ImGuiTableColumnFlags_DefaultSort, Dp(narrow ? 100 : 112), ColumnVersion);
            if (!narrow)
                ImGui::TableSetupColumn(header(texts::T("match_setup.images.columns.file"), "file").c_str(),
                                        fixed | ImGuiTableColumnFlags_PreferSortDescending, Dp(66), ColumnFile);
            ImGui::TableSetupColumn("##open", fixed | ImGuiTableColumnFlags_NoSort, Dp(32), ColumnOpen);
            if (auto* specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsCount > 0)
            {
                const auto& spec = specs->Specs[0];
                library_sort_ = spec.ColumnUserID == ColumnGame   ? LibrarySort::Name
                              : spec.ColumnUserID == ColumnFile ? LibrarySort::Size
                                                                : LibrarySort::Release;
                library_descending_ = spec.SortDirection == ImGuiSortDirection_Descending;
                specs->SpecsDirty = false;
            }
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers, Dp(24));
            ImGui::PushFont(fonts.caption);
            ImGui::PushStyleColor(ImGuiCol_Text, color::dim);
            for (int column = 0; column < ImGui::TableGetColumnCount(); ++column)
            {
                ImGui::TableSetColumnIndex(column);
                ImGui::TableHeader(ImGui::TableGetColumnName(column));
            }
            ImGui::PopStyleColor();
            ImGui::PopFont();
            if (const ImGuiTable* table = ImGui::GetCurrentTable())
            {
                const float y = ImGui::GetItemRectMax().y + Dp(3);
                ImGui::GetWindowDrawList()->AddRectFilled({table->WorkRect.Min.x, y}, {table->WorkRect.Max.x, y + Dp(1)},
                                                          Col(color::border));
            }
            for (const auto& row : ImageRows()) ImageTableRow(row, narrow);
            ImGui::EndTable();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
    }

    void ImageTableRow(const ImageRow& row, bool narrow)
    {
        const auto& fonts = CurrentFonts();
        const auto& image = row.image;
        const auto& info = image.probe.info;
        const bool charged = image.probe.kind == DiscProbe::Kind::Charged;
        const ImageState state = StateOf(image);
        const bool playable = charged && !row.missing && state == ImageState::Playable;
        const bool can_choose = playable && !row.chosen && config_ok_ && !options_.launch.disc;
        const std::string path = PathUtf8(image.path), name = PathUtf8(image.path.filename());

        // What the row says beyond its details: why it cannot be played (in
        // short; the tooltip has the full reason), or a remark.
        std::string note, reason;
        ImVec4 note_tint = color::dim;
        if (row.chosen && options_.launch.disc)
        {
            note = texts::T("match_setup.images.note.command_line");
            note_tint = color::info;
        }
        else if (row.checking)
        {
            note = texts::T("match_setup.images.note.checking");
            note_tint = color::info;
        }
        else if (row.missing)
        {
            note = check_.folder_missing ? texts::T("match_setup.images.note.folder_gone")
                                         : texts::T("match_setup.images.note.file_gone");
            note_tint = color::warning;
        }
        else if (state == ImageState::Unsupported)
        {
            const auto* release = FindRelease(info);
            bool known_id = false;
            for (std::size_t n = 0; n < ReleaseCount(); ++n) known_id = known_id || info.game_id == ReleaseAt(n).game_id;
            note = release    ? texts::T("match_setup.images.note.build_unsupported")
                 : known_id ? texts::T("match_setup.images.note.revision_unsupported")
                            : texts::T("match_setup.images.note.unsupported");
            reason = UnplayableReason(info, release) + "\n"
                + texts::T("match_setup.images.build_runs", {{"releases", PlayableReleasesText()}});
            note_tint = color::warning;
        }
        else if (state == ImageState::Unreadable && !image.probe.error.empty())
        {
            note = texts::T("match_setup.images.note.unreadable");
            reason = image.probe.error;
            note_tint = color::danger;
        }
        else if (const auto* release = charged ? FindRelease(info) : nullptr; release && !ReleaseNote(*release).empty())
            note = ReleaseNote(*release);
        if (row.outside && note.empty()) note = texts::T("match_setup.images.note.outside");

        const float label = FontSize(fonts.label), caption = FontSize(fonts.caption);
        const ImVec2 banner = narrow ? Dp(78, 26) : Dp(128, 43);
        const float text_block = label + Dp(4) + caption + (note.empty() ? 0.0f : Dp(4) + caption);
        const float height = std::max(banner.y, text_block) + Dp(18);
        // Rows that cannot be played step back a little.
        const float fade = playable || row.chosen ? 1.0f : 0.6f;
        ImGui::PushID(path.c_str());
        ImGui::TableNextRow(ImGuiTableRowFlags_None, height);

        // The whole row is one button: it chooses the image (or locates a missing one).
        ImGui::TableSetColumnIndex(ColumnChosen);
        const ImVec2 cell = ImGui::GetCursorScreenPos();
        const bool clicked = ImGui::Selectable("##row", false,
                                               ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                                               {0, height});
        const bool hovered = ImGui::IsItemHovered();
        const float hover = Animate(ImGui::GetID("##hover"), hovered && (can_choose || row.missing), 14.0f);
        if (clicked)
        {
            if (row.missing && !options_.launch.disc) Locate();
            else if (can_choose) UseImage(image.path, info, image.size);
        }
        if (hovered)
        {
            std::string tip = path;
            if (row.chosen && !row.missing) tip += std::string("\n") + texts::T("match_setup.images.tip.chosen");
            else if (can_choose) tip += std::string("\n") + texts::T("match_setup.images.tip.choose");
            else if (!reason.empty()) tip += "\n" + reason;
            else if (!note.empty() && row.missing) tip += "\n" + note;
            ImGui::SetTooltip("%s", tip.c_str());
        }
        auto* draw = ImGui::GetWindowDrawList();
        const ImGuiTable* table = ImGui::GetCurrentTable();
        const float left = table ? table->WorkRect.Min.x : cell.x;
        const float right = table ? table->WorkRect.Max.x : cell.x + ImGui::GetContentRegionAvail().x;
        // A frame for the chosen row and the one under the mouse,
        // thin separators elsewhere.
        const ImVec2 box_min{left, cell.y + Dp(3)}, box_max{right, cell.y + height - Dp(3)};
        if (row.chosen)
        {
            const ImVec4 tint = row.missing ? color::warning : color::accent;
            draw->AddRectFilled(box_min, box_max, Col(tint, 0.08f + 0.04f * hover));
            draw->AddRect(box_min, box_max, Col(tint, 0.45f), 0.0f, 0, Dp(1.2f));
        }
        else
        {
            if (hover > 0.0f) draw->AddRectFilled(box_min, box_max, Col(color::text, 0.05f * hover));
            draw->AddRectFilled({left + Dp(12), cell.y + height - Dp(1)}, {right - Dp(12), cell.y + height},
                                Col(color::border, 0.6f));
        }
        const float middle = cell.y + height * 0.5f;
        // Filled for the chosen image, empty for others it could be.
        ImVec4 mark = row.missing ? color::warning : color::accent;
        if (!row.chosen) mark = playable ? Mix(color::muted, color::text, hover) : color::dim;
        if (!row.chosen && !playable) mark.w = 0.35f;
        DrawStatus(draw, {cell.x + Dp(15), middle}, mark, row.chosen);

        // Game: banner, title, file name and the note.
        ImGui::TableSetColumnIndex(ColumnGame);
        const float game_x = ImGui::GetCursorScreenPos().x;
        const float game_w = ImGui::GetContentRegionAvail().x;
        const ImVec2 banner_min{game_x, middle - banner.y * 0.5f};
        DrawBanner(draw, banner_min, {banner_min.x + banner.x, banner_min.y + banner.y}, charged ? info.game_id : "",
                   row.missing ? 0.35f : fade);
        const float text_x = game_x + banner.x + Dp(14), text_w = std::max(Dp(60), game_x + game_w - text_x);
        float y = middle - text_block * 0.5f;
        DrawClipped(draw, fonts.label, {text_x, y}, text_w, Mix(color::muted, color::text, row.missing ? 0.0f : fade),
                    charged ? ImageTitle(image) : name);
        y += label + Dp(4);
        std::string file = charged ? name : PathUtf8(image.path.parent_path());
        if (narrow && charged && image.size)
            file = FileSizeText(image.size) + "  \xC2\xB7  " + info.format + "  \xC2\xB7  " + file;
        if (charged) DrawClipped(draw, fonts.caption, {text_x, y}, text_w, color::dim, file);
        else DrawPath(draw, fonts.caption, {text_x, y}, text_w, color::dim, file);
        y += caption + Dp(4);
        if (!note.empty()) DrawClipped(draw, fonts.caption, {text_x, y}, text_w, note_tint, note);

        // Version: region, then revision and game ID. File: size, then format.
        const float detail_top = middle - (caption + Dp(4) + caption) * 0.5f;
        const ImVec4 strong = Mix(color::muted, color::text, row.missing ? 0.0f : fade);
        if (charged)
        {
            ImGui::TableSetColumnIndex(ColumnVersion);
            const float x = ImGui::GetCursorScreenPos().x, w = ImGui::GetContentRegionAvail().x;
            DrawRegionFlag(draw, {x, detail_top + Dp(1.5f)}, Dp(11), RegionLetter(info.game_id));
            DrawClipped(draw, fonts.caption, {x + Dp(22), detail_top}, w - Dp(22), strong, DiscRegionName(info.game_id));
            DrawClipped(draw, fonts.caption, {x, detail_top + caption + Dp(4)}, w, color::dim,
                        texts::T("match_setup.images.revision", {{"revision", std::to_string(unsigned(info.revision))}})
                            + "  \xC2\xB7  " + info.game_id);
        }
        if (!narrow)
        {
            ImGui::TableSetColumnIndex(ColumnFile);
            const float x = ImGui::GetCursorScreenPos().x, w = ImGui::GetContentRegionAvail().x;
            if (image.size) DrawClipped(draw, fonts.caption, {x, detail_top}, w, strong, FileSizeText(image.size));
            if (charged) DrawClipped(draw, fonts.caption, {x, detail_top + caption + Dp(4)}, w, color::dim, info.format);
        }
        // Open the image's folder.
        if (!row.missing)
        {
            ImGui::TableSetColumnIndex(narrow ? 3 : ColumnOpen);
            ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, middle - Dp(16)});
            if (GhostButton("open", "", Dp(32, 32), true, Icon::Folder)) OpenPath(image.path.parent_path());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("match_setup.images.open_folder_tooltip"));
        }
        ImGui::PopID();
    }

    // Makes this image the one Play starts and says so.
    void UseImage(const fs::path& path, const DiscInfo& info, std::uintmax_t size)
    {
        // An image dropped or picked earlier and still being checked doesn't replace this choice.
        candidate_.Drop();
        Pin(path, info, size);
        Notice(texts::T("match_setup.images.play_now",
                        {{"file", PathUtf8(path.filename())}, {"version", RegionRevision(info)}}),
               NoticeKind::Success);
    }

    void LanguageControl()
    {
        const auto& release = Release();
        std::vector<const char*> values{"auto"}, labels{texts::T("match_setup.language.auto")};
        for (std::size_t i = 0; i < release.language_count; ++i)
        {
            values.push_back(release.languages[i].value);
            labels.push_back(release.languages[i].label);
        }
        int selected = -1;
        for (std::size_t i = 0; i < values.size(); ++i) if (draft_.language == values[i]) selected = int(i);
        if (Segmented("##language_choice", &selected, labels, ImGui::GetContentRegionAvail().x))
        { draft_.language = values[selected]; dirty_ = true; }
        const auto choice = ChooseLanguage(release, draft_.language, pc_languages_);
        if (selected < 0)
            TextWrappedColored(
                CurrentFonts().caption, color::warning,
                texts::T("match_setup.language.unavailable", {{"language", choice.language->label}}).c_str());
        else if (choice.automatic)
            TextWrappedColored(
                CurrentFonts().caption, color::muted,
                texts::T("match_setup.language.automatic", {{"language", choice.language->label}}).c_str());
    }

    // Whether the game's picture fills its window or display: stretched, or
    // with the wider view.
    bool PictureFills() const
    {
        return draft_.aspect == "stretch" || (draft_.aspect == "16:9" && draft_.wider_view);
    }

    void AntialiasingKindChoice()
    {
        const mscharged::AntialiasingChoice* selected = nullptr;
        for (const auto& choice : kAntialiasingChoices)
            if (draft_.antialiasing == choice.value) selected = &choice;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (BeginCombo("##antialiasing", selected ? AntialiasingName(*selected) : draft_.antialiasing.c_str()))
        {
            for (const auto& choice : kAntialiasingChoices)
                if (ImGui::Selectable(StableLabel(AntialiasingName(choice), choice.value).c_str(), selected == &choice))
                { draft_.antialiasing = choice.value; dirty_ = true; }
            ImGui::EndCombo();
        }
        // The chosen kind's note; the launcher reads only known values.
        for (const auto& choice : kAntialiasingChoices)
            if (draft_.antialiasing == choice.value)
                TextWrappedColored(CurrentFonts().caption, color::muted, AntialiasingAbout(choice));
    }

    // An antialiasing kind's name and note (kAntialiasingChoices) in the
    // player's language.
    static const char* AntialiasingName(const mscharged::AntialiasingChoice& choice)
    {
        const std::string_view value = choice.value;
        if (value == "off") return texts::T("settings.display.antialiasing.off.name");
        if (value == "fxaa") return texts::T("settings.display.antialiasing.fxaa.name");
        if (value == "4x") return texts::T("settings.display.antialiasing.msaa.name");
        if (value == "4x_fxaa") return texts::T("settings.display.antialiasing.msaa_fxaa.name");
        if (value == "4x_ssaa") return texts::T("settings.display.antialiasing.ssaa.name");
        return choice.label;
    }
    static const char* AntialiasingAbout(const mscharged::AntialiasingChoice& choice)
    {
        const std::string_view value = choice.value;
        if (value == "off") return texts::T("settings.display.antialiasing.off.about");
        if (value == "fxaa") return texts::T("settings.display.antialiasing.fxaa.about");
        if (value == "4x") return texts::T("settings.display.antialiasing.msaa.about");
        if (value == "4x_fxaa") return texts::T("settings.display.antialiasing.msaa_fxaa.about");
        if (value == "4x_ssaa") return texts::T("settings.display.antialiasing.ssaa.about");
        return choice.description;
    }

    // A label in the player's language for a widget that takes its ImGui ID
    // from its label (Selectable, table header): the ID stays `id` in every
    // language.
    static std::string StableLabel(const char* text, std::string_view id)
    {
        return std::string(text).append("###").append(id);
    }


    void WindowSizeControl()
    {
        // The sizes the graphics card offers for the chosen display (its
        // display modes, as games list them), up to its largest: while the
        // window keeps the picture's shape, those of that shape (a picture
        // filling the window, stretched or the wider view, fits any). A size
        // larger than the display's usable area opens as the largest window
        // that fits. Sizes are logical units like the game window's (points
        // on a Retina Mac). A size the game kept from a resized window stays
        // listed as the current one.
        const bool any_shape = PictureFills();
        const bool four_three = draft_.aspect == "4:3";
        const int shape_w = four_three ? 4 : 16, shape_h = four_three ? 3 : 9;
        SDL_DisplayID display = SDL_GetPrimaryDisplay();
        if (draft_.monitor > 0 && draft_.monitor <= int(display_ids_.size())) display = display_ids_[size_t(draft_.monitor - 1)];
        SDL_Rect usable{};
        const bool known = display && SDL_GetDisplayUsableBounds(display, &usable);
        auto fits = [&](int w, int h) {
            if (!known) return true;
            const auto fit = platform::FitWindowSize(w, h, usable.w, usable.h);
            return fit.width == w && fit.height == h;
        };
        auto offered = [&](int w, int h) {
            return w > 0 && h > 0 && (any_shape || std::abs(double(w) * shape_h / (double(h) * shape_w) - 1.0) < 0.01);
        };
        std::vector<std::array<int, 2>> sizes;
        auto offer = [&](int w, int h) {
            const std::array<int, 2> size{w, h};
            if (offered(w, h) && std::find(sizes.begin(), sizes.end(), size) == sizes.end()) sizes.push_back(size);
        };
        int count = 0;
        if (SDL_DisplayMode** modes = display ? SDL_GetFullscreenDisplayModes(display, &count) : nullptr)
        {
            for (int i = 0; i < count; ++i) offer(modes[i]->w, modes[i]->h);
            SDL_free(modes);
        }
        // A display that reports no mode of the shape (a Wayland compositor
        // without scaling): the common sizes up to the display's own.
        if (sizes.empty())
        {
            static const std::array<int, 2> common[] = {{3840, 2160}, {2560, 1600}, {2560, 1440}, {1920, 1440},
                {1920, 1200}, {1920, 1080}, {1680, 1050}, {1600, 1200}, {1600, 900}, {1440, 1080}, {1440, 900},
                {1280, 800}, {1280, 720}, {1024, 768}, {800, 600}};
            SDL_Rect bounds{};
            const bool bounded = display && SDL_GetDisplayBounds(display, &bounds);
            for (const auto& size : common)
                if (!bounded || (size[0] <= bounds.w && size[1] <= bounds.h)) offer(size[0], size[1]);
        }
        std::sort(sizes.begin(), sizes.end(), [](const auto& a, const auto& b) {
            return a[0] != b[0] ? a[0] > b[0] : a[1] > b[1];
        });
        auto label = [&](int w, int h) { return SizeLabel(w, h, any_shape); };
        const std::array<int, 2> current{draft_.width, draft_.height};
        const bool listed = std::find(sizes.begin(), sizes.end(), current) != sizes.end();
        const std::string preview = listed ? label(draft_.width, draft_.height)
            : texts::T("settings.display.window_size.current", {{"size", label(draft_.width, draft_.height)}});
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (BeginCombo("##size", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (!listed) ImGui::Selectable(StableLabel(preview.c_str(), "current").c_str(), true);
            for (const auto& size : sizes)
                if (ImGui::Selectable(label(size[0], size[1]).c_str(), size == current))
                { draft_.width = size[0]; draft_.height = size[1]; dirty_ = true; }
            ImGui::EndCombo();
        }
        if (!fits(draft_.width, draft_.height))
        {
            const auto shrunk = platform::FitWindowSize(draft_.width, draft_.height, usable.w, usable.h);
            const std::string note = texts::T("settings.display.window_size.too_large",
                                              {{"width", std::to_string(shrunk.width)},
                                               {"height", std::to_string(shrunk.height)}});
            TextWrappedColored(CurrentFonts().caption, color::muted, note.c_str());
        }
        else if (!any_shape)
        {
            // The game gives the window the picture's shape: the same width.
            const auto shaped = SnapToShape(draft_.width, draft_.height, shape_w, shape_h);
            if (shaped.height != draft_.height)
            {
                const std::string note = texts::T("settings.display.window_size.not_shape",
                                                  {{"shape", four_three ? "4:3" : "16:9"},
                                                   {"width", std::to_string(shaped.width)},
                                                   {"height", std::to_string(shaped.height)}});
                TextWrappedColored(CurrentFonts().caption, color::muted, note.c_str());
            }
        }
    }

    // "1280 x 720", with its shape ("   (16:9)") when `with_shape`.
    static std::string SizeLabel(int w, int h, bool with_shape)
    {
        std::string text = std::to_string(w) + " x " + std::to_string(h);
        if (!with_shape || w <= 0 || h <= 0) return text;
        static const struct { double ratio; const char* name; } shapes[] = {{16.0 / 9, "16:9"},
            {16.0 / 10, "16:10"}, {4.0 / 3, "4:3"}, {5.0 / 4, "5:4"}, {3.0 / 2, "3:2"}, {32.0 / 9, "32:9"}};
        const double ratio = double(w) / h;
        for (const auto& shape : shapes)
            if (std::abs(ratio / shape.ratio - 1.0) < 0.01) return text + "   (" + shape.name + ")";
        // Ultrawide displays (2560 x 1080, 3440 x 1440, 3840 x 1600) are all sold as 21:9.
        return ratio > 2.3 && ratio < 2.42 ? text + "   (21:9)" : text;
    }

    // display.fullscreen_resolution: Desktop (the display's own resolution, no
    // mode change), or one of the display's other modes, largest first; the
    // picture keeps or fills it as the aspect ratio says.
    void FullscreenResolutionControl()
    {
        SDL_DisplayID display = SDL_GetPrimaryDisplay();
        if (draft_.monitor > 0 && draft_.monitor <= int(display_ids_.size())) display = display_ids_[size_t(draft_.monitor - 1)];
        const SDL_DisplayMode* desktop = display ? SDL_GetDesktopDisplayMode(display) : nullptr;
        std::vector<std::array<int, 2>> sizes;
        int count = 0;
        if (SDL_DisplayMode** modes = display ? SDL_GetFullscreenDisplayModes(display, &count) : nullptr)
        {
            for (int i = 0; i < count; ++i)
            {
                const std::array<int, 2> size{modes[i]->w, modes[i]->h};
                if (size[0] > 0 && size[1] > 0 && !(desktop && size[0] == desktop->w && size[1] == desktop->h)
                    && std::find(sizes.begin(), sizes.end(), size) == sizes.end())
                    sizes.push_back(size);
            }
            SDL_free(modes);
        }
        std::sort(sizes.begin(), sizes.end(), [](const auto& a, const auto& b) {
            return a[0] != b[0] ? a[0] > b[0] : a[1] > b[1];
        });
        const std::string desktop_label = desktop
            ? texts::T("settings.display.fullscreen_resolution.desktop_size",
                       {{"size", SizeLabel(desktop->w, desktop->h, false)}})
            : std::string(texts::T("settings.display.fullscreen_resolution.desktop"));
        const auto chosen = ParseResolution(draft_.fullscreen_resolution);
        const std::array<int, 2> current{chosen.width, chosen.height};
        const bool listed = chosen.width == 0 || std::find(sizes.begin(), sizes.end(), current) != sizes.end();
        const std::string preview = chosen.width == 0 ? desktop_label
            : listed ? SizeLabel(chosen.width, chosen.height, true)
                     : texts::T("settings.display.fullscreen_resolution.not_on_display",
                                {{"size", SizeLabel(chosen.width, chosen.height, true)}});
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (BeginCombo("##fullscreen_resolution", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (ImGui::Selectable(StableLabel(desktop_label.c_str(), "desktop").c_str(), chosen.width == 0))
            { draft_.fullscreen_resolution = std::string(kDesktopResolution); dirty_ = true; }
            if (!listed) ImGui::Selectable(StableLabel(preview.c_str(), "current").c_str(), true);
            for (const auto& size : sizes)
                if (ImGui::Selectable(SizeLabel(size[0], size[1], true).c_str(), size == current))
                { draft_.fullscreen_resolution = FormatResolution(size[0], size[1]); dirty_ = true; }
            ImGui::EndCombo();
        }
        if (!listed)
            TextWrappedColored(CurrentFonts().caption, color::warning,
                               texts::T("settings.display.fullscreen_resolution.no_such_mode"));
        else if (chosen.width && desktop && desktop->w > 0 && desktop->h > 0
                 && std::abs(double(chosen.width) * desktop->h / (double(chosen.height) * desktop->w) - 1.0) > 0.01)
        {
            const std::string note = texts::T("settings.display.fullscreen_resolution.other_shape",
                                              {{"size", SizeLabel(desktop->w, desktop->h, false)}});
            TextWrappedColored(CurrentFonts().caption, color::muted, note.c_str());
        }
    }

    void DisplayChoice()
    {
        const float width = ImGui::GetContentRegionAvail().x;
        const char* default_display = texts::T("settings.display.screen.display.default");
        std::string preview = default_display;
        if (draft_.monitor > 0)
            preview = draft_.monitor <= int(displays_.size())
                ? displays_[size_t(draft_.monitor - 1)]
                : texts::T("settings.display.screen.display.not_connected",
                           {{"number", std::to_string(draft_.monitor)}});
        ImGui::SetNextItemWidth(width);
        ImGui::BeginDisabled(displays_.size() <= 1 && draft_.monitor == 0);
        if (BeginCombo("##monitor", preview.c_str()))
        {
            if (ImGui::Selectable(StableLabel(default_display, "default").c_str(), draft_.monitor == 0))
            { draft_.monitor = 0; dirty_ = true; }
            for (size_t i = 0; i < displays_.size(); ++i)
                if (ImGui::Selectable(displays_[i].c_str(), draft_.monitor == int(i) + 1))
                { draft_.monitor = int(i) + 1; dirty_ = true; }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
    }

    // The probes run on their own thread: on this one each stopped the window
    // for a quarter second with a Bluetooth remote (#273).
    void PollWiimotes()
    {
        const Uint64 now = SDL_GetTicksNS();
        if (!wii_probes_) wii_probes_ = std::make_unique<platform::WiimoteHidProbeThread>();
        if (auto status = wii_probes_->Take())
        {
            AcceptWiimoteProbe(std::move(*status));
            wii_known_ = true;
            wii_next_probe_ns_ = now + 2000000000ull;
        }
        else if (!wii_probes_->Active() && now >= wii_next_probe_ns_)
        {
            wii_next_probe_ns_ = now + 2000000000ull;
            // HID unavailable (no probe starts): no remotes, and the Play page
            // stops looking instead of trying every frame.
            if (!wii_probes_->Start(250))
            {
                AcceptWiimoteProbe({});
                wii_known_ = true;
            }
        }
    }

    // A remote that is still listed but missed one status answer keeps its
    // last state, so a flaky Bluetooth link does not flip the Play page.
    // It is gone once its device disappears or it misses twice in a row.
    void AcceptWiimoteProbe(platform::WiimoteHidStatus status)
    {
        for (const auto& previous : wii_status_.remotes)
        {
            const bool answered = std::any_of(status.remotes.begin(), status.remotes.end(),
                                              [&](const auto& remote) { return remote.id == previous.id; });
            const bool silent = std::find(status.silent.begin(), status.silent.end(), previous.id) != status.silent.end();
            if (!answered && silent && wii_held_.insert(previous.id).second) status.remotes.push_back(previous);
            else wii_held_.erase(previous.id);
        }
        platform::SortWiimoteRemotes(status.remotes);
        wii_status_ = std::move(status);
        UpdateRemoteLights();
    }

    // Each connected Wii Remote shows on its lights which player it is if the
    // game starts now, lights off when it is not in the lineup (in the game it
    // then takes the next free player); it rumbles briefly when it becomes a
    // player (with rumble on).
    void UpdateRemoteLights()
    {
        const auto lineup = StartLineup();
        std::map<std::string, int> shown;
        for (const auto& remote : wii_status_.remotes)
        {
            const auto it = std::find(draft_.players.begin(), draft_.players.end(), remote.id);
            const int player = it == draft_.players.end() ? -1 : lineup.player[std::size_t(it - draft_.players.begin())];
            const auto before = remote_players_.find(remote.id);
            if (before == remote_players_.end() || before->second != player)
            {
                if (!remote_lights_) remote_lights_ = std::make_unique<platform::WiimotePlayerLights>();
                remote_lights_->Show(remote.path, player, player >= 0 && draft_.rumble);
            }
            shown[remote.id] = player;
        }
        remote_players_ = std::move(shown);
    }

    bool RemotePlayer() const
    {
        return std::any_of(draft_.players.begin(), draft_.players.end(),
                           [](const std::string& device) { return platform::IsWiimoteId(device); });
    }

    // Who plays if the game starts now (player_lineup.h). Wii Remotes count as
    // connected until a check says otherwise.
    PlayerLineup StartLineup() const
    {
        return PredictLineup(
            draft_.players,
            [this](const std::string& id) {
                const int slot = GamepadSlotOf(id);
                if (slot >= 0 && IsGameCubeSlot(std::size_t(slot)))
                    return gamecube_ports_[std::size_t(slot) - kNumberedGamepads] != 0;
                return !wii_known_ || ConnectedRemote(id) != nullptr;
            },
            numbered_gamepads_);
    }

    // The connected remote with this id, or null.
    const platform::WiimoteHidRemote* ConnectedRemote(const std::string& id) const
    {
        for (const auto& remote : wii_status_.remotes)
            if (remote.id == id) return &remote;
        return nullptr;
    }

    // The Super Team ([gameplay] super_team, only in the settings file) needs a
    // Super Mario Strikers (GameCube) image ([game] gamecube_disc): one of the
    // game folder is taken when none is set.
    void PrefillGameCubeDisc()
    {
        if (!draft_.gamecube_disc.empty() || library_strikers_.empty()) return;
        const bool clean = !dirty_;
        draft_.gamecube_disc = SettingsPath(library_strikers_.front());
        dirty_ = true;
        if (clean) Save();
        if (draft_.tweaks[GameTweakIndex(GameTweak::SuperTeam)])
            Notice(texts::T("settings.gameplay.super_team.uses_found",
                            {{"file", PathUtf8(library_strikers_.front().filename())}}),
                   NoticeKind::Success);
    }

    // What needs files, folders or the launcher: texture packs and the
    // replays. The other gameplay options are the game's OPTIONS > GAMEPLAY,
    // Training's are its pause menu's TRAINING OPTIONS (Strikers 101's FREE
    // PLAY starts it); the Super Team and the development switch for the
    // menus are only in the settings file.
    void ExtrasPage()
    {
        PageHeader(texts::T("settings.extras.title"), texts::T("settings.extras.about"));

        ModsCard();
    }

    // Replays: whether matches are kept ([replays] record, the header's
    // switch), the newest ones to watch again and their folder; a replay's
    // match stats in place of the list.
    void ReplaysPage()
    {
        if (replay_stats_open_)
        {
            ReplayStatsView();
            return;
        }
        if (PageHeader(texts::T("settings.replays.title"), texts::T("settings.replays.about"),
                       texts::T("settings.replays.record.name"), texts::T("settings.replays.record.about"),
                       "##replays_record", &draft_.replays_record))
            dirty_ = true;
        ReplaysCard();
    }
    static constexpr std::size_t kReplaysListed = 1000;
    // The replays folder, read in the background every two seconds while the
    // card shows (each replay's header is read: not on the window's thread).
    struct ReplayFolderList
    {
        std::vector<replay::Listing> listings;
        std::size_t total = 0;
        bool folder_exists = false;
    };
    BackgroundJob<ReplayFolderList> replay_listing_;
    ReplayFolderList replays_;
    bool replays_listed_ = false;
    bool replay_prompt_captured_ = false;
    std::uint64_t replay_listed_at_ = 0; // SDL ticks of the last reading's start

    // What tells a replay from the others: its captains and score (or its
    // file's name), who played, and when and how long.
    struct ReplayLine
    {
        std::string title, names, detail;
    };
    static ReplayLine ReplayTexts(const replay::Listing& listing)
    {
        const auto& info = listing.info;
        if (!listing.error.empty() || info.home_team < 0)
            return {PathUtf8(listing.path.filename()), {},
                    listing.error.empty() ? LocalTime(info.created) : texts::T("settings.replays.unreadable")};
        const auto captain = [](int team) {
            return team >= 0 && team < int(std::size(kCaptainNames)) && kCaptainNames[team] ? kCaptainNames[team] : "?";
        };
        ReplayLine line;
        line.title = texts::T("settings.replays.score",
                              {{"home", captain(info.home_team)}, {"away", captain(info.away_team)},
                               {"home_score", std::to_string(info.score[0])},
                               {"away_score", std::to_string(info.score[1])}});
        line.detail = LocalTime(info.created) + "  \xC2\xB7  " + replay::MatchLength(info.steps);
        if (info.training) line.detail += std::string("  \xC2\xB7  ") + texts::T("settings.replays.training");
        if (!info.names[0].empty() || !info.names[1].empty())
            line.names = ReplaySideNames(info, 0) + "  vs  " + ReplaySideNames(info, 1);
        return line;
    }

    void ReplaysCard()
    {
        const auto& fonts = CurrentFonts();
        const fs::path folder = replay::ReplayFolder(base_);
        if (auto listed = replay_listing_.Take())
        {
            replays_ = std::move(*listed);
            replays_listed_ = true;
            // Development captures: RECHARGED_CAPTURE_REPLAY_PROMPT=1 asks for the newest.
            const char* prompt = capture_ ? std::getenv("RECHARGED_CAPTURE_REPLAY_PROMPT") : nullptr;
            if (prompt && *prompt && !replays_.listings.empty() && !std::exchange(replay_prompt_captured_, true))
                PromptReplay(replays_.listings.front());
        }
        if (const auto now = SDL_GetTicks();
            !replay_listing_.Busy() && (!replay_listed_at_ || now - replay_listed_at_ >= 2000))
        {
            replay_listed_at_ = now;
            replay_listing_.Start([folder] {
                ReplayFolderList list;
                list.listings = replay::ListReplays(folder, kReplaysListed, &list.total);
                std::error_code error;
                list.folder_exists = fs::is_directory(folder, error);
                return list;
            });
        }
        const auto& listings = replays_.listings;
        BeginCard("##replays", nullptr);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        // Every replay on one line, newest first, the line a button that starts
        // it; the list scrolls past six lines.
        if (!listings.empty())
        {
            const float line = Dp(46);
            const float height = line * float(std::min<std::size_t>(listings.size(), 6));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
            ImGui::BeginChild("##replay_list", {width, height}, ImGuiChildFlags_NavFlattened);
            auto* list = ImGui::GetWindowDrawList();
            const float row = ImGui::GetContentRegionAvail().x - (ImGui::GetScrollMaxY() > 0 ? Dp(8) : 0.0f);
            // Only the lines in view are laid out (all of them are listed).
            ImGuiListClipper clipper;
            clipper.Begin(int(listings.size()), line);
            while (clipper.Step())
            for (int visible = clipper.DisplayStart; visible < clipper.DisplayEnd; ++visible)
            {
                const std::size_t n = std::size_t(visible);
                const auto& listing = listings[n];
                const auto& info = listing.info;
                const bool readable = listing.error.empty() && info.home_team >= 0;
                const bool can = listing.error.empty() && config_ok_ && !pending_replay_;
                const auto [title, names, detail] = ReplayTexts(listing);
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                ImGui::PushID(int(n));
                // The line watches the replay, its stats button (at its right
                // end) shows the match's stats.
                const float stats_size = Dp(34), stats_room = stats_size + Dp(10);
                const float watch_width = row - stats_room;
                ImGui::BeginDisabled(!can);
                const bool pressed = ClickArea("##replay", {watch_width, line});
                ImGui::EndDisabled();
                const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
                const float hover = Animate(ImGui::GetItemID(), hovered && can, 14.0f);
                const float middle = pos.y + line * 0.5f;
                if (n > 0)
                    // (A filled hairline: SDL's software renderer breaks up long thin lines.)
                    list->AddRectFilled({pos.x + Dp(10), pos.y}, {pos.x + row - Dp(10), pos.y + 1.0f},
                                        Col(color::border, 0.7f));
                if (hover > 0.0f)
                    list->AddRectFilled({pos.x, pos.y + Dp(2)}, {pos.x + row, pos.y + line - Dp(2)},
                                        Col(color::card_hover, hover));
                // A play sign that lights up as the line is pointed at.
                const ImVec2 badge{std::floor(pos.x + Dp(22)), std::floor(middle)};
                DrawPlaySign(list, badge, hover, can);
                // The captains' faces, from the game image, overlapping.
                float text_x = pos.x + Dp(48);
                if (readable)
                {
                    const float face = Dp(28);
                    const bool home = DrawCaptainFace(list, {text_x + face * 0.5f, middle}, face, info.home_team);
                    const bool away = DrawCaptainFace(list, {text_x + face * 1.25f, middle}, face, info.away_team, true);
                    if (home || away) text_x += face * 1.75f + Dp(10);
                }
                const ImVec2 detail_size = TextSize(fonts.caption, detail.c_str());
                const float detail_x = pos.x + row - stats_room - Dp(8) - detail_size.x;
                const std::string shown = Elide(fonts.label, title, std::max(Dp(40), detail_x - Dp(16) - text_x));
                const ImVec2 title_size = TextSize(fonts.label, shown.c_str());
                if (names.empty())
                    DrawLabel(list, fonts.label, {text_x, middle - title_size.y * 0.5f},
                              Col(readable ? color::text : color::muted), shown.c_str());
                else
                {
                    const std::string names_shown
                        = Elide(fonts.caption, names, std::max(Dp(40), detail_x - Dp(16) - text_x));
                    const float names_height = TextSize(fonts.caption, names_shown.c_str()).y;
                    const float top = middle - (title_size.y + names_height + Dp(1)) * 0.5f;
                    DrawLabel(list, fonts.label, {text_x, top}, Col(color::text), shown.c_str());
                    DrawLabel(list, fonts.caption, {text_x, top + title_size.y + Dp(1)}, Col(color::muted),
                              names_shown.c_str());
                }
                DrawLabel(list, fonts.caption, {detail_x, middle - detail_size.y * 0.5f},
                          Col(listing.error.empty() ? color::muted : color::warning), detail.c_str());
                // The stats button: only for replays with the match's stats.
                ImGui::SetCursorScreenPos({pos.x + row - stats_size - Dp(4), middle - stats_size * 0.5f});
                const bool has_stats = readable && info.stats;
                ImGui::BeginDisabled(!has_stats);
                const bool stats_pressed = ClickArea("##stats", {stats_size, stats_size});
                ImGui::EndDisabled();
                const bool stats_hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
                const float stats_hover = Animate(ImGui::GetItemID(), stats_hovered && has_stats, 14.0f);
                const ImVec2 stats_center{std::floor(pos.x + row - stats_size * 0.5f - Dp(4)), std::floor(middle)};
                if (stats_hover > 0.0f)
                    FillLeaning(list, {stats_center.x - stats_size * 0.5f, stats_center.y - Dp(13)},
                                {stats_center.x + stats_size * 0.5f, stats_center.y + Dp(13)},
                                Col(color::accent, 0.16f * stats_hover));
                DrawIcon(list, Icon::Stats, stats_center, Dp(16),
                         Col(has_stats ? Mix(color::muted, color::accent, stats_hover) : color::dim, has_stats ? 1.0f : 0.5f));
                if (stats_hovered)
                    ImGui::SetTooltip("%s", has_stats ? texts::T("settings.replays.stats.open")
                                                      : texts::T("settings.replays.stats.unavailable"));
                if (stats_pressed && has_stats) OpenReplayStats(listing.path);
                ImGui::SetCursorScreenPos({pos.x, pos.y + line});
                if (hovered && !stats_hovered)
                    ImGui::SetTooltip("%s", listing.error.empty()
                                                ? (texts::T("settings.replays.watch") + std::string("\n")
                                                   + PathUtf8(listing.path)).c_str()
                                                : (listing.error + "\n" + PathUtf8(listing.path)).c_str());
                if (pressed && can) PromptReplay(listing);
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
        // Under it: how many there are and where, and the folder's button.
        ImGui::Dummy({0, Dp(6)});
        const char* open = texts::T("settings.replays.open_folder");
        const float open_width = ButtonWidth(open, Icon::Folder, Dp(34));
        const ImVec2 footer = ImGui::GetCursorScreenPos();
        const float button = Dp(34);
        const std::string about = !replays_listed_ ? PathUtf8(folder) : listings.empty()
            ? std::string(texts::T("settings.replays.none"))
            : texts::Count("settings.replays.count", int(replays_.total)) + "  \xC2\xB7  " + PathUtf8(folder);
        const std::string about_shown = Elide(fonts.caption, about, width - open_width - Dp(16));
        const ImVec2 about_size = TextSize(fonts.caption, about_shown.c_str());
        DrawLabel(draw, fonts.caption, {footer.x, footer.y + (button - about_size.y) * 0.5f}, Col(color::muted),
                  about_shown.c_str());
        ImGui::SetCursorScreenPos({footer.x + width - open_width, footer.y});
        std::error_code error;
        if (GhostButton("open_replays", open, {open_width, button}, replays_.folder_exists, Icon::Folder))
            OpenPath(folder);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", PathUtf8(folder).c_str());
        EndCard();
    }

    // The play sign before a replay's or a live game's line, a leaning box
    // like a button's that fills as the line is pointed at.
    static void DrawPlaySign(ImDrawList* draw, ImVec2 center, float hover, bool can)
    {
        FillLeaning(draw, {center.x - Dp(17), center.y - Dp(13)}, {center.x + Dp(17), center.y + Dp(13)},
                    Col(Mix(color::raised, color::accent, hover)));
        DrawIcon(draw, Icon::Play, {center.x + Dp(1), center.y}, Dp(11),
                 Col(can ? Mix(color::accent, color::text, hover) : color::dim));
    }

    // ---------------------------------------------------------- live games
    // The RANKED matches and tournament sets anyone may watch now, from the
    // WFC server (launcher/live_games.h), asked often while the page shows and
    // once a minute on the others: its icon in the sidebar pulses while there
    // are any. A line asks "Tune in?", then plays the game's Watch link like
    // the WFC dashboard's Watch: the game opens as a spectator. Development
    // captures stay offline: RECHARGED_CAPTURE_LIVE=<file> shows the list in
    // the file (an answer of the server), RECHARGED_CAPTURE_LIVE_PROMPT=1 with
    // the prompt about its first game.
    void UpdateLiveGames()
    {
        const bool shown = page_ == PageLive;
        if (capture_)
        {
            const char* file = std::getenv("RECHARGED_CAPTURE_LIVE");
            if (!live_captured_ && file && *file)
            {
                live_captured_ = true;
                std::ifstream in(PathFromUtf8(file), std::ios::binary);
                const std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                live_state_.asked = true;
                live_state_.list = ParseLiveList(body);
                const char* prompt = std::getenv("RECHARGED_CAPTURE_LIVE_PROMPT");
                if (shown && prompt && *prompt && live_state_.list && !live_state_.list->games.empty())
                {
                    watch_prompt_ = WatchPrompt{live_state_.list->games.front(), {}};
                    open_watch_prompt_ = true;
                }
            }
            return;
        }
        const std::string server = config_ok_ ? file_.settings.online_server : std::string();
        if (live_games_ && live_server_ != server)
        {
            live_games_.reset();
            live_state_ = {};
        }
        if (!live_games_ && !server.empty())
        {
            live_server_ = server;
            live_games_ = std::make_unique<LiveGames>(server, [](const std::string& line) {
                platform::SessionLogLine(line);
            });
        }
        if (!live_games_) return;
        using Pace = LiveGames::Pace;
        live_games_->SetPace(SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED ? Pace::Paused
                             : shown                                          ? Pace::Fast
                                                                              : Pace::Slow);
        live_state_ = live_games_->Snapshot();
    }

    void LivePage()
    {
        PageHeader(texts::T("settings.live.title"), texts::T("settings.live.about"));
        LiveCard();
    }

    // A side's captain and sidekicks, the captain nearest the score: from
    // `edge` leftwards for the home side, rightwards for the away side.
    // Without the game image's pictures, the captain's name.
    void DrawLiveTeam(ImDrawList* draw, float edge, float middle, const LiveSide& side, bool home)
    {
        const int team = platform::CaptainIndex(side.captain);
        if (team < 0) return;
        const float captain = Dp(26), sidekick = Dp(20), gap = Dp(3);
        const float step = home ? -1.0f : 1.0f;
        float x = edge + step * captain * 0.5f;
        if (!DrawCaptainFace(draw, {x, middle}, captain, team))
        {
            const char* name = team < int(std::size(kCaptainNames)) && kCaptainNames[team] ? kCaptainNames[team] : "";
            const ImVec2 size = TextSize(CurrentFonts().caption, name);
            DrawLabel(draw, CurrentFonts().caption, {home ? edge - size.x : edge, middle - size.y * 0.5f},
                      Col(color::muted), name);
            return;
        }
        x += step * (captain * 0.5f + gap + sidekick * 0.5f);
        for (const auto& key : side.sidekicks)
        {
            const int index = platform::SidekickIndex(key);
            if (index < 0) continue;
            if (SDL_Texture* texture = GamePicture(SidekickPicturePath(index, team), true))
            {
                // The head: the upper middle of the 1:2 picture.
                const float r = sidekick * 0.5f;
                draw->AddCircleFilled({x, middle}, r + Dp(1), Col(color::field), 24);
                draw->AddImageRounded(PictureId(texture), {x - r, middle - r}, {x + r, middle + r}, {0.0f, 0.10f},
                                      {1.0f, 0.60f}, IM_COL32_WHITE, r);
            }
            x += step * (sidekick + gap);
        }
    }

    // A side's name and flag, the flag nearest the score.
    void DrawLiveName(ImDrawList* draw, float edge, float middle, float room, const LiveSide& side, bool home)
    {
        const auto& fonts = CurrentFonts();
        const float flag_h = Dp(13);
        const float flag_w = side.country.empty() ? 0.0f
                                                  : flag_h * float(overlay::kFlagWidth) / float(overlay::kFlagHeight);
        const float flag_gap = flag_w > 0.0f ? Dp(8) : 0.0f;
        const std::string name = Elide(fonts.label, side.name.empty() ? std::string("?") : side.name,
                                       std::max(Dp(30), room - flag_w - flag_gap));
        const ImVec2 size = TextSize(fonts.label, name.c_str());
        if (home)
        {
            if (flag_w > 0.0f) DrawFlag(draw, {edge - flag_w, middle}, flag_h, side.country);
            DrawLabel(draw, fonts.label, {edge - flag_w - flag_gap - size.x, middle - size.y * 0.5f}, Col(color::text),
                      name.c_str());
        }
        else
        {
            if (flag_w > 0.0f) DrawFlag(draw, {edge, middle}, flag_h, side.country);
            DrawLabel(draw, fonts.label, {edge + flag_w + flag_gap, middle - size.y * 0.5f}, Col(color::text),
                      name.c_str());
        }
    }

    void LiveCard()
    {
        const auto& fonts = CurrentFonts();
        const auto& state = live_state_;
        const LiveList* games = state.list ? &*state.list : nullptr;
        BeginCard("##live", nullptr);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        // Where the list stands, while it shows no game.
        std::string say;
        ImVec4 tone = color::muted;
        if (!capture_ && file_.settings.online_server.empty()) say = texts::T("settings.live.no_server");
        else if (state.unsupported) say = texts::T("settings.live.unsupported");
        else if (!games && state.failing)
        {
            say = texts::T("settings.live.failed");
            tone = color::warning;
        }
        else if (!games) say = texts::T("settings.live.loading");
        else if (games->games.empty()) say = texts::T("settings.live.none");
        if (!say.empty())
        {
            ImGui::Dummy({0, Dp(8)});
            TextWrappedColored(fonts.body, tone, say.c_str());
            ImGui::Dummy({0, Dp(8)});
        }
        else
        {
            // Each game on a line that asks "Tune in?": what it is and how
            // many watch above, the sides around the score below. The list
            // scrolls past six lines.
            const auto& list = games->games;
            const float line = Dp(88);
            const float height = line * float(std::min<std::size_t>(list.size(), 6));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
            ImGui::BeginChild("##live_list", {width, height}, ImGuiChildFlags_NavFlattened);
            auto* rows = ImGui::GetWindowDrawList();
            const float row = ImGui::GetContentRegionAvail().x - (ImGui::GetScrollMaxY() > 0 ? Dp(8) : 0.0f);
            ImGuiListClipper clipper;
            clipper.Begin(int(list.size()), line);
            while (clipper.Step())
            for (int visible = clipper.DisplayStart; visible < clipper.DisplayEnd; ++visible)
            {
                const std::size_t n = std::size_t(visible);
                const LiveGame& game = list[n];
                const bool can = config_ok_ && !pending_replay_ && !game.full;
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                ImGui::PushID(int(n));
                ImGui::BeginDisabled(!can);
                const bool pressed = ClickArea("##live_game", {row, line});
                ImGui::EndDisabled();
                const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
                const float hover = Animate(ImGui::GetItemID(), hovered && can, 14.0f);
                if (n > 0)
                    // (A filled hairline: SDL's software renderer breaks up long thin lines.)
                    rows->AddRectFilled({pos.x + Dp(10), pos.y}, {pos.x + row - Dp(10), pos.y + 1.0f},
                                        Col(color::border, 0.7f));
                if (hover > 0.0f)
                    rows->AddRectFilled({pos.x, pos.y + Dp(2)}, {pos.x + row, pos.y + line - Dp(2)},
                                        Col(color::card_hover, hover));
                // A play sign with the red mark of a game on air.
                const float middle = pos.y + line * 0.5f;
                const ImVec2 badge{std::floor(pos.x + Dp(22)), std::floor(middle)};
                DrawPlaySign(rows, badge, hover, can);
                DrawStatus(rows, {badge.x + Dp(13), badge.y - Dp(12)}, game.full ? color::dim : color::danger);
                const float left = pos.x + Dp(48), right = pos.x + row - Dp(14);
                // Above: what it is, and how many watch.
                const float top = pos.y + Dp(17);
                const std::string watching = LiveWatching(game);
                const ImVec2 watching_size = TextSize(fonts.caption, watching.c_str());
                const float eye = Dp(15);
                DrawLabel(rows, fonts.caption, {right - watching_size.x, top - watching_size.y * 0.5f},
                          Col(game.full ? color::warning : color::muted), watching.c_str());
                DrawIcon(rows, Icon::Eye, {right - watching_size.x - Dp(6) - eye * 0.5f, top}, eye,
                         Col(game.full ? color::warning : color::muted));
                const std::string kind = Elide(fonts.caption, LiveKind(game),
                                               std::max(Dp(40), right - watching_size.x - eye - Dp(28) - left));
                DrawLabel(rows, fonts.caption, {left, top - TextSize(fonts.caption, kind.c_str()).y * 0.5f},
                          Col(game.tournament ? color::logo : color::accent), kind.c_str());
                // Below: home, the score, away.
                const float score_width = Dp(132);
                const float side_width = std::max(Dp(60), (right - left - score_width) * 0.5f);
                const float home_edge = left + side_width - Dp(6), away_edge = left + side_width + score_width + Dp(6);
                const float names = pos.y + Dp(45), faces = pos.y + Dp(70);
                DrawLiveName(rows, home_edge, names, side_width - Dp(6), game.home, true);
                DrawLiveName(rows, away_edge, names, side_width - Dp(6), game.away, false);
                DrawLiveTeam(rows, home_edge, faces, game.home, true);
                DrawLiveTeam(rows, away_edge, faces, game.away, false);
                // The score: the game being played and the series, or the
                // series between two games.
                const float center = left + side_width + score_width * 0.5f;
                const std::string score = LiveScore(game);
                const ImVec2 score_size = TextSize(fonts.heading, score.c_str());
                DrawLabel(rows, fonts.heading, {center - score_size.x * 0.5f, names - score_size.y * 0.5f},
                          Col(color::text), score.c_str());
                const std::string under = LiveSeries(game);
                const ImVec2 under_size = TextSize(fonts.caption, under.c_str());
                DrawLabel(rows, fonts.caption, {center - under_size.x * 0.5f, faces - under_size.y * 0.5f},
                          Col(color::muted), under.c_str());
                ImGui::SetCursorScreenPos({pos.x, pos.y + line});
                if (hovered)
                    ImGui::SetTooltip("%s", game.full ? texts::T("settings.live.full_tooltip")
                                                      : texts::T("settings.live.tune_in"));
                if (pressed && can)
                {
                    watch_prompt_ = WatchPrompt{game, {}};
                    open_watch_prompt_ = true;
                }
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
        // Under it: everyone watching and the server's seats, and Refresh.
        ImGui::Dummy({0, Dp(6)});
        const char* refresh = texts::T("settings.live.refresh");
        const float refresh_width = ButtonWidth(refresh, Icon::Refresh, Dp(34));
        const ImVec2 footer = ImGui::GetCursorScreenPos();
        const float button = Dp(34);
        std::string about;
        ImVec4 about_tone = color::muted;
        if (games)
        {
            about = texts::Count("settings.live.watching_all", int(games->taken));
            if (games->total)
            {
                about += "  \xC2\xB7  " + texts::Count("settings.live.seats_all", int(*games->total));
                if (games->taken >= *games->total)
                {
                    about = texts::T("settings.live.server_full");
                    about_tone = color::warning;
                }
            }
            if (state.failing)
            {
                about = std::string(texts::T("settings.live.stale")) + "  \xC2\xB7  " + about;
                about_tone = color::warning;
            }
        }
        const std::string about_shown = Elide(fonts.caption, about, width - refresh_width - Dp(16));
        const ImVec2 about_size = TextSize(fonts.caption, about_shown.c_str());
        DrawLabel(draw, fonts.caption, {footer.x, footer.y + (button - about_size.y) * 0.5f}, Col(about_tone),
                  about_shown.c_str());
        ImGui::SetCursorScreenPos({footer.x + width - refresh_width, footer.y});
        if (GhostButton("live_refresh", refresh, {refresh_width, button}, live_games_ && !state.unsupported,
                        Icon::Refresh))
            live_games_->Refresh();
        EndCard();
    }

    // Before a match is watched: which one, and whether it opens in a new
    // window. A line of the Live page ("Tune in?", the game opens as its
    // spectator), or a replay.
    struct WatchPrompt
    {
        std::optional<LiveGame> live;
        replay::Listing replay; // else
    };
    std::optional<WatchPrompt> watch_prompt_;
    bool open_watch_prompt_ = false;

    void PromptReplay(const replay::Listing& listing)
    {
        if (pending_replay_) return;
        watch_prompt_ = WatchPrompt{{}, listing};
        open_watch_prompt_ = true;
    }

    void DrawWatchPrompt()
    {
        if (std::exchange(open_watch_prompt_, false)) ImGui::OpenPopup("Watch?");
        const auto& fonts = CurrentFonts();
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSizeConstraints({Dp(460), 0}, {Dp(560), FLT_MAX});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(28, 24));
        if (BeginDialog("Watch?"))
        {
            if (!watch_prompt_)
            {
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                ImGui::PopStyleVar();
                return;
            }
            const WatchPrompt& prompt = *watch_prompt_;
            const bool window = WatchesInNewWindow();
            SectionTitle(texts::T(prompt.live ? "settings.live.prompt.title" : "settings.replays.prompt.title"));
            ImGui::Dummy({0, Dp(2)});
            if (prompt.live)
            {
                const LiveGame& game = *prompt.live;
                const std::string matchup = texts::T("settings.live.prompt.matchup",
                                                     {{"home", game.home.name}, {"away", game.away.name}});
                TextWrappedColored(fonts.label, color::text, matchup.c_str());
                TextWrappedColored(fonts.caption, game.tournament ? color::logo : color::accent, LiveKind(game).c_str());
            }
            else
            {
                const auto [title, names, detail] = ReplayTexts(prompt.replay);
                TextWrappedColored(fonts.label, color::text, title.c_str());
                if (!names.empty()) TextWrappedColored(fonts.caption, color::accent, names.c_str());
                TextWrappedColored(fonts.caption, color::muted, detail.c_str());
            }
            ImGui::Dummy({0, Dp(6)});
            TextWrappedColored(fonts.body, color::muted, texts::T(prompt.live
                ? window ? "settings.live.prompt.about_window" : "settings.live.prompt.about"
                : window ? "settings.replays.prompt.about_window" : "settings.replays.prompt.about"));
            ImGui::Dummy({0, Dp(6)});
            NewWindowBox();
            ImGui::Dummy({0, Dp(8)});
            const bool can = config_ok_ && !pending_replay_;
            if (PrimaryButton("watch_prompt_watch",
                              texts::T(prompt.live ? "settings.live.prompt.watch" : "settings.replays.stats.watch"),
                              MinSize{Dp(140, 42)}, can, Icon::Play))
            {
                ImGui::CloseCurrentPopup();
                if (prompt.live) TuneIn(*prompt.live);
                else AskReplay(prompt.replay.path);
            }
            ImGui::SameLine(0, Dp(10));
            if (SecondaryButton("watch_prompt_cancel", texts::T("match_setup.buttons.cancel"), MinSize{Dp(100, 42)})
                || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
    }

    // Watches `game`: its link's ticket plays like the dashboard's Watch.
    void TuneIn(const LiveGame& game)
    {
        platform::SessionLogLine(std::string("Live: tune in to ") + (game.tournament ? "tournament set " : "match ")
                                 + std::to_string(game.id));
        std::string error;
        const auto ticket = WriteWatchLinkTicket(game.watch, fs::temp_directory_path(), error);
        if (ticket.empty())
            Notice(texts::T("launcher.replay.unreadable", {{"error", error}}), NoticeKind::Error);
        else
            AskReplay(ticket);
    }

    // ------------------------------------------------- the game's pictures
    // The captains' HUD icons and heads and the sidekicks' pictures and icons
    // in their teams' kits (launcher/game_pictures.h), from the game image in
    // use: its bundles read once on a worker (of the big main bundle only the
    // heads kept), each picture made into a texture the first time it is
    // drawn. Recharged ships none of them; the heads and the sidekicks' icons
    // come in HD from the texture packs the game uses, where those have them
    // (HdPictures).
    struct PackTexture // a texture of the game a texture pack may replace
    {
        PackKey key;
        bool mirrored = false; // a copy of the picture facing the other way
    };
    struct PictureBundles
    {
        fs::path disc;
        std::string game_id; // R4QE01, ...: which release's folders of a pack count
        std::vector<std::uint8_t> icons, sidekicks;
        std::array<std::vector<std::uint8_t>, mscharged::platform::kCaptainCount> heads; // the textures
        // The textures of each head (its own first, then the game's other
        // copies) and of each sidekick's icon in each captain's kit.
        std::array<std::vector<PackTexture>, mscharged::platform::kCaptainCount> head_textures;
        std::array<std::array<std::optional<PackKey>, mscharged::platform::kSidekickCount>,
                   mscharged::platform::kCaptainCount>
            icon_textures;
        std::string error;
    };
    BackgroundJob<std::shared_ptr<const PictureBundles>> picture_job_;
    std::shared_ptr<const PictureBundles> pictures_;
    fs::path pictures_disc_; // the image the bundles are (being) read from
    std::map<std::string, SDL_Texture*> picture_textures_; // by name; null: none
    static constexpr std::size_t kMostPictureBundle = 32u << 20;

    void ClearPictureTextures()
    {
        for (auto& [name, texture] : picture_textures_)
            if (texture) SDL_DestroyTexture(texture);
        picture_textures_.clear();
    }

    const PictureBundles* GamePictureBundles()
    {
        if (auto taken = picture_job_.Take())
        {
            pictures_ = std::move(*taken);
            if (pictures_ && !pictures_->error.empty())
                platform::SessionLogLine("Game pictures: the game image's pictures can't be read: " + pictures_->error);
        }
        const fs::path disc = config_ok_ ? EffectiveLaunch().disc_path : fs::path();
        if (disc.empty()) return nullptr;
        if (disc != pictures_disc_)
        {
            pictures_disc_ = disc;
            pictures_.reset();
            ClearPictureTextures();
            picture_job_.Start([disc] {
                auto bundles = std::make_shared<PictureBundles>();
                bundles->disc = disc;
                try
                {
                    bundles->game_id = InspectDisc(disc).game_id;
                    bundles->icons = ReadDiscFile(disc, kCaptainIconBundle, kMostPictureBundle);
                    bundles->sidekicks = ReadDiscFile(disc, kSidekickPictureBundle, kMostPictureBundle);
                    const auto main = ReadDiscFile(disc, kMainPictureBundle, kMostPictureBundle);
                    // The HUD's copies of the heads: a pack may name those instead.
                    std::vector<std::uint8_t> hud;
                    try
                    {
                        hud = ReadDiscFile(disc, kInGamePictureBundle, kMostPictureBundle);
                    }
                    catch (const std::exception&)
                    {
                    }
                    for (std::size_t team = 0; team < bundles->heads.size(); ++team)
                    {
                        const ByteView head = BundleEntry({main.data(), main.size()}, CaptainHeadHash(int(team)));
                        bundles->heads[team].assign(head.data, head.data + head.size);
                        Picture own;
                        PackKey key;
                        if (!DecodePicture(head, own) || !TexturePackKey(head, key)) continue;
                        auto& textures = bundles->head_textures[team];
                        textures.push_back({key, false});
                        const ByteView copies[] = {
                            BundleEntry({main.data(), main.size()}, CaptainRightHeadHash(int(team))),
                            BundleEntry({hud.data(), hud.size()}, CaptainHudHeadHash(int(team)))};
                        for (const ByteView copy : copies)
                        {
                            Picture picture;
                            if (TexturePackKey(copy, key) && DecodePicture(copy, picture))
                                textures.push_back({key, MirrorsPicture(own, picture)});
                        }
                    }
                    const ByteView sidekicks{bundles->sidekicks.data(), bundles->sidekicks.size()};
                    for (std::size_t team = 0; team < bundles->icon_textures.size(); ++team)
                        for (std::size_t sidekick = 0; sidekick < bundles->icon_textures[team].size(); ++sidekick)
                        {
                            PackKey key;
                            if (TexturePackKey(BundleEntry(sidekicks, SidekickIconPath(int(sidekick), int(team))), key))
                                bundles->icon_textures[team][sidekick] = key;
                        }
                }
                catch (const std::exception& error)
                {
                    bundles->error = error.what();
                }
                return std::shared_ptr<const PictureBundles>(std::move(bundles));
            });
        }
        return pictures_ && pictures_->disc == disc ? pictures_.get() : nullptr;
    }

    // A picture of the game image by its name (`sidekick`: of the sidekicks'
    // bundle); null while the bundles are read or when it has none.
    SDL_Texture* GamePicture(const std::string& name, bool sidekick)
    {
        if (name.empty() || !renderer_) return nullptr;
        const PictureBundles* bundles = GamePictureBundles();
        if (!bundles) return nullptr;
        const auto& bytes = sidekick ? bundles->sidekicks : bundles->icons;
        return PictureTexture(name, [&] { return BundleEntry({bytes.data(), bytes.size()}, name); });
    }

    // A captain's head of the game's Choose Sidekicks field (facing right) to
    // draw `size` across: a texture pack's HD picture, or the game's.
    SDL_Texture* CaptainHead(int team, float size)
    {
        if (team < 0 || team >= int(mscharged::platform::kCaptainCount) || !renderer_) return nullptr;
        const PictureBundles* bundles = GamePictureBundles();
        if (!bundles) return nullptr;
        if (const HdPictures* hd = HdGamePictures())
            if (SDL_Texture* texture = HdTexture("head:" + std::to_string(team), hd->heads[std::size_t(team)], size))
                return texture;
        const auto& head = bundles->heads[std::size_t(team)];
        return PictureTexture("head:" + std::to_string(team), [&] { return ByteView{head.data(), head.size()}; });
    }

    // The texture of a picture by its key, made from `file` (a texture's
    // bytes) the first time; null for none.
    template <typename File>
    SDL_Texture* PictureTexture(const std::string& key, File file)
    {
        if (const auto it = picture_textures_.find(key); it != picture_textures_.end()) return it->second;
        SDL_Texture* texture = nullptr;
        Picture picture;
        if (DecodePicture(file(), picture))
        {
            texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, picture.width,
                                        picture.height);
            if (texture && !SDL_UpdateTexture(texture, nullptr, picture.rgba.data(), picture.width * 4))
            {
                SDL_DestroyTexture(texture);
                texture = nullptr;
            }
            if (texture)
            {
                SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            }
        }
        picture_textures_[key] = texture;
        return texture;
    }

    // HD pictures of the heads and the sidekicks' icons from the texture
    // packs the game uses with the settings shown (mods.*: the packs folder's
    // packs in the player's order, without those switched off), picked as the
    // game picks its images: the first pack's, in a pack the first image of a
    // name; of a head, any of the game's copies. PNG images only (where a DDS
    // one would be used, the game's picture stays). Read on a worker again
    // when the image, the packs or their settings change; kept at most
    // kMostHdPicture across and made into textures at the size drawn.
    struct HdPicture
    {
        int size = 0; // square; 0: none
        std::vector<std::uint8_t> rgba;
    };
    struct HdPictures
    {
        std::array<HdPicture, mscharged::platform::kCaptainCount> heads;
        std::array<std::array<HdPicture, mscharged::platform::kSidekickCount>, mscharged::platform::kCaptainCount>
            icons;
        int found = 0;
    };
    BackgroundJob<std::shared_ptr<const HdPictures>> hd_job_;
    std::shared_ptr<const HdPictures> hd_pictures_;
    std::string hd_settings_; // what hd_pictures_ are (being) read for; empty: nothing
    int hd_frame_ = -1;       // the frame the settings were last compared in
    std::map<std::string, SDL_Texture*> hd_textures_; // by picture and size; null: none
    static constexpr int kMostHdPicture = 256;
    static constexpr std::size_t kMostHdImage = 16u << 20; // an image file's bytes

    void ClearHdTextures()
    {
        for (auto& [name, texture] : hd_textures_)
            if (texture) SDL_DestroyTexture(texture);
        hd_textures_.clear();
    }

    // The HD pictures of the game image's bundles (pictures_), once read;
    // null without texture packs or while they are read.
    const HdPictures* HdGamePictures()
    {
        if (hd_frame_ == ImGui::GetFrameCount() || !pictures_) return hd_pictures_.get();
        hd_frame_ = ImGui::GetFrameCount();
        if (auto taken = hd_job_.Take())
        {
            hd_pictures_ = std::move(*taken);
            ClearHdTextures();
            if (hd_pictures_ && hd_pictures_->found)
                platform::SessionLogLine("Game pictures: " + std::to_string(hd_pictures_->found)
                                         + " in HD from the texture packs");
        }
        std::string settings;
        if (draft_.texture_packs && pictures_->error.empty())
        {
            settings = PathUtf8(pictures_->disc) + '\n' + PathUtf8(TextureFolder()) + '\n'
                + draft_.texture_pack_order + '\n' + draft_.texture_packs_off;
            // The Extras page's latest look at the folder: packs added or taken away.
            for (const auto& pack : pack_library_.Packs())
                settings += '\n' + pack.name + '|' + std::to_string(pack.textures);
        }
        if (settings != hd_settings_)
        {
            hd_settings_ = settings;
            hd_pictures_.reset();
            ClearHdTextures();
            if (settings.empty()) hd_job_.Drop();
            else
                hd_job_.Start([bundles = pictures_, folder = TextureFolder(), order = draft_.texture_pack_order,
                               off = draft_.texture_packs_off] {
                    return ReadHdPictures(*bundles, folder, order, off);
                });
        }
        return hd_pictures_.get();
    }

    static std::shared_ptr<const HdPictures> ReadHdPictures(const PictureBundles& bundles, const fs::path& folder,
                                                            const std::string& order, const std::string& off_list)
    {
        constexpr std::size_t captains = mscharged::platform::kCaptainCount,
                              sidekicks = mscharged::platform::kSidekickCount;
        auto pictures = std::make_shared<HdPictures>();
        // The pictures each texture of the game is: a head's slot is its team, an icon's
        // captains + team * sidekicks + sidekick; `copy` orders a head's copies.
        using Key = std::tuple<std::uint64_t, std::uint32_t, std::uint32_t, std::uint32_t>;
        struct Wanted
        {
            std::size_t slot;
            std::size_t copy;
            bool mirrored;
        };
        std::map<Key, std::vector<Wanted>> wanted;
        const auto key_of = [](const PackKey& key) { return Key{key.hash, key.width, key.height, key.format}; };
        for (std::size_t team = 0; team < captains; ++team)
        {
            const auto& textures = bundles.head_textures[team];
            for (std::size_t copy = 0; copy < textures.size(); ++copy)
                wanted[key_of(textures[copy].key)].push_back({team, copy, textures[copy].mirrored});
            for (std::size_t sidekick = 0; sidekick < sidekicks; ++sidekick)
                if (const auto& key = bundles.icon_textures[team][sidekick])
                    wanted[key_of(*key)].push_back({captains + team * sidekicks + sidekick, 0, false});
        }
        if (wanted.empty()) return pictures;

        struct Candidate
        {
            std::size_t pack, copy, image;
            bool mirrored;
        };
        std::vector<std::vector<Candidate>> candidates(captains + captains * sidekicks);
        std::vector<std::unique_ptr<platform::TexturePackFiles>> packs;
        const auto off = platform::SplitPackNames(off_list);
        for (const auto& pack :
             platform::OrderTexturePacks(platform::FindTexturePacks(folder), platform::SplitPackNames(order)))
        {
            if (!pack.error.empty() || std::find(off.begin(), off.end(), pack.name) != off.end()) continue;
            try
            {
                packs.push_back(std::make_unique<platform::TexturePackFiles>(pack, bundles.game_id));
            }
            catch (const std::exception&)
            {
                continue;
            }
            const auto& images = packs.back()->Images();
            std::set<Key> seen;
            for (std::size_t image = 0; image < images.size(); ++image)
            {
                const auto slash = images[image].rfind('/');
                const auto name = platform::ParseReplacementName(
                    slash == std::string::npos ? std::string_view(images[image])
                                               : std::string_view(images[image]).substr(slash + 1));
                if (!name || name->palette) continue;
                const Key key{name->hash, name->width, name->height, name->format};
                if (!seen.insert(key).second) continue;
                if (const auto it = wanted.find(key); it != wanted.end())
                    for (const auto& want : it->second)
                        candidates[want.slot].push_back({packs.size() - 1, want.copy, image, want.mirrored});
            }
        }
        for (std::size_t slot = 0; slot < candidates.size(); ++slot)
        {
            auto& list = candidates[slot];
            std::sort(list.begin(), list.end(), [](const Candidate& a, const Candidate& b) {
                return std::tie(a.pack, a.copy, a.image) < std::tie(b.pack, b.copy, b.image);
            });
            HdPicture& picture = slot < captains
                ? pictures->heads[slot]
                : pictures->icons[(slot - captains) / sidekicks][(slot - captains) % sidekicks];
            for (const auto& candidate : list)
            {
                const auto& files = *packs[candidate.pack];
                if (!ReadHdPicture(files, files.Images()[candidate.image], candidate.mirrored, picture)) continue;
                ++pictures->found;
                break;
            }
        }
        return pictures;
    }

    // A pack's PNG image as a square picture at most kMostHdPicture across
    // (`mirrored`: turned left to right); false for another or a damaged image.
    static bool ReadHdPicture(const platform::TexturePackFiles& files, const std::string& path, bool mirrored,
                              HdPicture& out)
    {
        static constexpr std::uint8_t kPngSignature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
        constexpr std::uint32_t kMostSide = 4096;
        std::vector<std::uint8_t> bytes;
        if (path.size() < 4 || Lowercase(path.substr(path.size() - 4)) != ".png" || !files.Read(path, bytes)
            || bytes.size() < 24 || bytes.size() > kMostHdImage
            || std::memcmp(bytes.data(), kPngSignature, sizeof kPngSignature) != 0)
            return false;
        // The size in the header (IHDR), before a huge image is decoded.
        const auto be32 = [&](std::size_t at) {
            return std::uint32_t(bytes[at]) << 24 | std::uint32_t(bytes[at + 1]) << 16
                | std::uint32_t(bytes[at + 2]) << 8 | bytes[at + 3];
        };
        const std::uint32_t width = be32(16), height = be32(20);
        if (width == 0 || width != height || width > kMostSide) return false;
        SurfacePtr loaded(SDL_LoadPNG_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true), SDL_DestroySurface);
        if (!loaded) return false;
        SurfacePtr image(SDL_ConvertSurface(loaded.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
        if (!image || image->w != image->h || image->w <= 0) return false;
        while (image->w > kMostHdPicture)
            if (!(image = HalfSize(image.get()))) return false;
        out.size = image->w;
        out.rgba.resize(std::size_t(out.size) * std::size_t(out.size) * 4);
        for (int y = 0; y < out.size; ++y)
        {
            const auto* from =
                static_cast<const std::uint8_t*>(image->pixels) + std::size_t(y) * std::size_t(image->pitch);
            auto* to = out.rgba.data() + std::size_t(y) * std::size_t(out.size) * 4;
            if (!mirrored) std::memcpy(to, from, std::size_t(out.size) * 4);
            else
                for (int x = 0; x < out.size; ++x) std::memcpy(to + x * 4, from + (out.size - 1 - x) * 4, 4);
        }
        return true;
    }

    // The texture of an HD picture to draw `size` across (UI units): the
    // smallest of its halvings with at least that many pixels.
    SDL_Texture* HdTexture(const std::string& name, const HdPicture& picture, float size)
    {
        if (picture.size <= 0) return nullptr;
        const float pixels = size * metrics_.density;
        int level = picture.size;
        while (level / 2 >= 16 && float(level / 2) >= pixels) level /= 2;
        const std::string key = name + '@' + std::to_string(level);
        if (const auto it = hd_textures_.find(key); it != hd_textures_.end()) return it->second;
        SurfacePtr image(SDL_CreateSurfaceFrom(picture.size, picture.size, SDL_PIXELFORMAT_RGBA32,
                                               const_cast<std::uint8_t*>(picture.rgba.data()), picture.size * 4),
                         SDL_DestroySurface);
        while (image && image->w > level) image = HalfSize(image.get());
        SDL_Texture* texture = image ? SDL_CreateTextureFromSurface(renderer_, image.get()) : nullptr;
        if (texture)
        {
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
        }
        hd_textures_[key] = texture;
        return texture;
    }

    // The stadiums' pictures of StadiumsCard, from the game image in use:
    // read on a worker the first time, made into textures as they are drawn.
    void ClearStadiumTextures()
    {
        for (auto& [stadium, texture] : stadium_textures_)
            if (texture) SDL_DestroyTexture(texture);
        stadium_textures_.clear();
    }

    // Null while they are read, and for one the image has no picture of.
    SDL_Texture* StadiumTexture([[maybe_unused]] const std::string& stadium)
    {
#ifdef MSCHARGED_HAS_STADIUM_PICTURES
        const fs::path disc = config_ok_ ? EffectiveLaunch().disc_path : fs::path();
        if (disc.empty() || !renderer_) return nullptr;
        if (disc != stadium_disc_)
        {
            stadium_disc_ = disc;
            ClearStadiumTextures();
            stadium_job_.Start([this, disc] {
                std::vector<resources::StadiumPicture> pictures;
                resources::ReadStadiumPictures(
                    disc, [&](resources::StadiumPicture picture) { pictures.push_back(std::move(picture)); },
                    [](const std::string& line) { platform::SessionLogLine(line); }, stadium_stop_);
                return pictures;
            });
        }
        if (const auto pictures = stadium_job_.Take())
            for (const auto& picture : *pictures)
            {
                SDL_Texture* texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                                                         SDL_TEXTUREACCESS_STATIC, picture.width, picture.height);
                if (!texture) continue;
                SDL_UpdateTexture(texture, nullptr, picture.rgba.data(), picture.width * 4);
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
                SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
                stadium_textures_[picture.stadium] = texture;
            }
#endif
        const auto it = stadium_textures_.find(stadium);
        return it == stadium_textures_.end() ? nullptr : it->second;
    }
    bool StadiumPicturesBusy() const
    {
#ifdef MSCHARGED_HAS_STADIUM_PICTURES
        return stadium_job_.Busy();
#else
        return false;
#endif
    }
    std::map<std::string, SDL_Texture*> stadium_textures_;
    std::atomic<bool> stadium_stop_{false};
#ifdef MSCHARGED_HAS_STADIUM_PICTURES
    fs::path stadium_disc_; // the image they are (being) read from
    BackgroundJob<std::vector<resources::StadiumPicture>> stadium_job_; // after the flag that stops it
#endif

    static ImTextureID PictureId(SDL_Texture* texture)
    {
        return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture));
    }

    // A captain's face in a disc `size` across (`ring`: a ring in the card's
    // colour, for faces drawn over each other); false without the picture.
    bool DrawCaptainFace(ImDrawList* draw, ImVec2 center, float size, int team, bool ring = false)
    {
        SDL_Texture* texture = GamePicture(CaptainIconPath(team), false);
        if (!texture) return false;
        const float r = size * 0.5f;
        if (ring) draw->AddCircleFilled(center, r + Dp(2), Col(color::card), 32);
        draw->AddImageRounded(PictureId(texture), {center.x - r, center.y - r}, {center.x + r, center.y + r}, {0, 0},
                              {1, 1}, IM_COL32_WHITE, r);
        return true;
    }

    // A player of a side as a face: the captain's icon, a sidekick's picture
    // (its head, in the team's kit) or, for the goalie or without pictures,
    // initials on the side's colour.
    void DrawPlayerFace(ImDrawList* draw, ImVec2 center, float size, const SideReport& side, int player,
                        const ImVec4& tint)
    {
        const float r = size * 0.5f;
        if (player == 0 && DrawCaptainFace(draw, center, size, side.captain)) return;
        if (player >= 1 && player <= 3)
            if (SDL_Texture* texture
                = GamePicture(SidekickPicturePath(side.sidekicks[std::size_t(player - 1)], side.captain), true))
            {
                // The head: the upper middle of the 1:2 picture.
                draw->AddImageRounded(PictureId(texture), {center.x - r, center.y - r}, {center.x + r, center.y + r},
                                      {0.0f, 0.10f}, {1.0f, 0.60f}, IM_COL32_WHITE, r);
                return;
            }
        draw->AddCircleFilled(center, r, Col(Mix(color::field, tint, 0.35f)), 32);
        const std::string initials = NameInitials(PlayerName(side, player));
        const ImVec2 text = TextSize(CurrentFonts().caption, initials.c_str());
        DrawLabel(draw, CurrentFonts().caption, {center.x - text.x * 0.5f, center.y - text.y * 0.5f}, Col(color::text),
                  initials.c_str());
    }

    // ------------------------------------------------- a replay's match stats
    // A replay's match stats (#177), shown on the Replays page in place of
    // the list (its line's stats button; Back, Escape or B return): read and
    // worked out on a worker.
    struct ReplayStats : ReplayMatch
    {
        fs::path path;
    };
    BackgroundJob<std::shared_ptr<const ReplayStats>> replay_stats_job_;
    std::shared_ptr<const ReplayStats> replay_stats_;
    bool replay_stats_open_ = false;
    int shot_filter_ = 0; // the shot map: 0 both sides, 1 home, 2 away

    void OpenReplayStats(const fs::path& path)
    {
        replay_stats_open_ = true;
        replay_stats_.reset();
        shot_filter_ = 0;
        replay_stats_job_.Start([path] {
            return std::shared_ptr<const ReplayStats>(
                std::make_shared<ReplayStats>(ReplayStats{ReadReplayMatch(path), path}));
        });
    }

    void CloseReplayStats()
    {
        replay_stats_job_.Drop();
        replay_stats_.reset();
        replay_stats_open_ = false;
    }

    static ImVec4 SideTint(int side) { return side == 0 ? color::accent : color::info; }

    void ReplayStatsView()
    {
        const auto& fonts = CurrentFonts();
        if (auto taken = replay_stats_job_.Take()) replay_stats_ = std::move(*taken);
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 top = ImGui::GetCursorScreenPos();
        if (SecondaryButton("##stats_back", texts::T("settings.replays.stats.back"), MinSize{Dp(124, 36)}, true,
                            Icon::Back)
            || (CancelPressed() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)))
        {
            CloseReplayStats();
            nav_cancel_taken_ = true;
            return;
        }
        if (!replay_stats_)
        {
            ImGui::Dummy(Dp(0, 18));
            const ImVec2 at = ImGui::GetCursorScreenPos();
            Spinner({at.x + Dp(12), at.y + Dp(12)}, Dp(9), Col(color::accent));
            DrawLabel(ImGui::GetWindowDrawList(), fonts.body, {at.x + Dp(32), at.y + Dp(3)}, Col(color::muted),
                      texts::T("settings.replays.stats.loading"));
            ImGui::Dummy(Dp(0, 24));
            return;
        }
        const ReplayStats& stats = *replay_stats_;
        if (!stats.error.empty())
        {
            ImGui::Dummy(Dp(0, 12));
            Callout(texts::T("settings.replays.stats.unreadable", {{"error", stats.error}}), color::danger, Icon::Error);
            return;
        }
        // Watch, at the right of Back.
        const char* watch = texts::T("settings.replays.stats.watch");
        const float watch_width = ButtonWidth(watch, Icon::Play, Dp(36));
        const ImVec2 after = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos({top.x + width - watch_width, top.y});
        if (PrimaryButton("##stats_watch", watch, {watch_width, Dp(36)}, config_ok_ && !pending_replay_, Icon::Play))
            PromptReplay({stats.path, stats.info, {}});
        ImGui::SetCursorScreenPos(after);
        ImGui::Dummy(Dp(0, 8));
        ReplayStatsHeader(stats);
        const MatchReport& report = stats.report;
        if (!report.has_stats)
        {
            Callout(texts::T("settings.replays.stats.older"), color::info, Icon::Info);
            return;
        }
        ReplayStatsSummary(stats);
        ReplayStatsGoals(stats);
        ReplayStatsTimeline(stats);
        ReplayStatsShots(stats);
        ReplayStatsItems(stats);
        ReplayStatsPlayers(stats);
    }

    // The match: both sides (who played, their captain's face and sidekicks),
    // the score, and when, where and by which rules it was played.
    void ReplayStatsHeader(const ReplayStats& stats)
    {
        const auto& fonts = CurrentFonts();
        const MatchReport& report = stats.report;
        BeginCard("##stats_header", nullptr);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float face = Dp(64), portrait_w = Dp(30), portrait_h = Dp(60), gap = Dp(6);
        const float height = face + Dp(12) + portrait_h + Dp(10);
        const int winner = report.score[0] == report.score[1] ? -1 : report.score[0] > report.score[1] ? 0 : 1;
        for (int side = 0; side < 2; ++side)
        {
            const SideReport& team = report.sides[std::size_t(side)];
            const bool right = side == 1;
            const float x = right ? at.x + width - face : at.x;
            const ImVec2 center{x + face * 0.5f, at.y + face * 0.5f};
            draw->AddCircleFilled(center, face * 0.5f + Dp(3), Col(SideTint(side), 0.85f), 48);
            if (!DrawCaptainFace(draw, center, face, team.captain))
                DrawPlayerFace(draw, center, face, team, 0, SideTint(side));
            // Who played, then the captain (once when they are the same).
            const std::string label = Elide(fonts.heading, SideLabel(stats, side), width * 0.5f - face - Dp(70));
            const std::string captain = SideLabel(stats, side) == CaptainText(team.captain) ? "" : CaptainText(team.captain);
            const ImVec2 label_size = TextSize(fonts.heading, label.c_str());
            const ImVec2 captain_size = TextSize(fonts.body, captain.c_str());
            const float text_x = right ? x - Dp(14) - label_size.x : x + face + Dp(14);
            const float captain_x = right ? x - Dp(14) - captain_size.x : x + face + Dp(14);
            DrawLabel(draw, fonts.heading, {text_x, at.y + Dp(10)},
                      Col(winner == -1 || winner == side ? color::text : color::muted), label.c_str());
            DrawLabel(draw, fonts.body, {captain_x, at.y + Dp(14) + label_size.y}, Col(color::muted), captain.c_str());
            // The sidekicks in the team's kit.
            for (int slot = 0; slot < 3; ++slot)
            {
                const float px = right ? at.x + width - (3 - slot) * (portrait_w + gap) + gap
                                       : at.x + slot * (portrait_w + gap);
                const ImVec2 min{px, at.y + face + Dp(12)}, max{px + portrait_w, at.y + face + Dp(12) + portrait_h};
                const int sidekick = team.sidekicks[std::size_t(slot)];
                if (SDL_Texture* texture = GamePicture(SidekickPicturePath(sidekick, team.captain), true))
                    draw->AddImage(PictureId(texture), min, max);
                else
                {
                    draw->AddRectFilled(min, max, Col(Mix(color::field, SideTint(side), 0.2f)));
                    const std::string initials = NameInitials(PlayerName(team, slot + 1));
                    const ImVec2 size = TextSize(fonts.caption, initials.c_str());
                    DrawLabel(draw, fonts.caption, {(min.x + max.x - size.x) * 0.5f, (min.y + max.y - size.y) * 0.5f},
                              Col(color::muted), initials.c_str());
                }
                if (ImGui::IsMouseHoveringRect(min, max)) ImGui::SetTooltip("%s", PlayerName(team, slot + 1).c_str());
            }
        }
        // The score in the middle, the winner's number lit.
        const std::string home = std::to_string(report.score[0]), away = std::to_string(report.score[1]);
        const std::string dash = "\xE2\x80\x93";
        const float home_w = TextSize(fonts.title, home.c_str()).x, away_w = TextSize(fonts.title, away.c_str()).x;
        const float dash_w = TextSize(fonts.title, dash.c_str()).x, space = Dp(14);
        float sx = at.x + (width - home_w - dash_w - away_w - 2 * space) * 0.5f;
        const float sy = at.y + Dp(8);
        DrawLabel(draw, fonts.title, {sx, sy}, Col(winner == 0 ? color::text : color::muted), home.c_str());
        sx += home_w + space;
        DrawLabel(draw, fonts.title, {sx, sy}, Col(color::dim), dash.c_str());
        sx += dash_w + space;
        DrawLabel(draw, fonts.title, {sx, sy}, Col(winner == 1 ? color::text : color::muted), away.c_str());
        // When, where, how long and by which rules.
        std::vector<std::string> facts{LocalTime(stats.info.created)};
        for (std::string& fact : MatchFacts(stats)) facts.push_back(std::move(fact));
        const float facts_room = width - 2 * (3 * (portrait_w + gap)) - Dp(24);
        float fy = sy + TextSize(fonts.title, home.c_str()).y + Dp(8);
        std::string line;
        const auto flush = [&] {
            const ImVec2 size = TextSize(fonts.caption, line.c_str());
            DrawLabel(draw, fonts.caption, {at.x + (width - size.x) * 0.5f, fy}, Col(color::muted), line.c_str());
            fy += size.y + Dp(3);
            line.clear();
        };
        for (const std::string& fact : facts)
        {
            const std::string longer = line.empty() ? fact : line + "  \xC2\xB7  " + fact;
            if (!line.empty() && TextSize(fonts.caption, longer.c_str()).x > facts_room) flush();
            line = line.empty() ? fact : line + "  \xC2\xB7  " + fact;
        }
        if (!line.empty()) flush();
        ImGui::Dummy({width, std::max(height, fy - at.y)});
        EndCard();
    }

    // The totals side by side: each row's numbers, the leader's lit, and a
    // bar from the middle for each side.
    void ReplayStatsSummary(const ReplayStats& stats)
    {
        const auto& fonts = CurrentFonts();
        const MatchReport& report = stats.report;
        BeginCard("##stats_summary", texts::T("settings.replays.stats.summary"), nullptr, Icon::Stats);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        // The sides' names over their columns.
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            for (int side = 0; side < 2; ++side)
            {
                const std::string label = Elide(fonts.caption, SideLabel(stats, side), width * 0.3f);
                const ImVec2 size = TextSize(fonts.caption, label.c_str());
                DrawLabel(draw, fonts.caption, {side == 0 ? at.x : at.x + width - size.x, at.y},
                          Col(SideTint(side)), label.c_str());
            }
            ImGui::Dummy({width, Dp(20)});
        }
        const float row_height = Dp(38), bar = Dp(4), half = width * 0.5f;
        for (const auto& [label, values, percent] : StatLines(report))
        {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const int most = std::max(values[0], values[1]);
            const ImVec2 label_size = TextSize(fonts.body, label);
            DrawLabel(draw, fonts.body, {at.x + half - label_size.x * 0.5f, at.y + Dp(4)}, Col(color::muted), label);
            const float y = at.y + row_height - bar - Dp(6);
            draw->AddRectFilled({at.x, y}, {at.x + width, y + bar}, Col(color::field));
            for (int side = 0; side < 2; ++side)
            {
                const int value = values[std::size_t(side)];
                const std::string number = std::to_string(value) + (percent ? "%" : "");
                const bool leads = value > 0 && value == most && values[0] != values[1];
                const ImVec2 size = TextSize(fonts.label, number.c_str());
                DrawLabel(draw, fonts.label, {side == 0 ? at.x : at.x + width - size.x, at.y + Dp(3)},
                          Col(leads ? SideTint(side) : color::text), number.c_str());
                // The bar from the middle out, as long as its share of the larger.
                const float share = most > 0 ? float(value) / float(most) : 0.0f;
                const float length = (half - Dp(6)) * share;
                if (length > 0.0f)
                {
                    const ImVec2 min = side == 0 ? ImVec2{at.x + half - Dp(2) - length, y} : ImVec2{at.x + half + Dp(2), y};
                    draw->AddRectFilled(min, {min.x + length, y + bar}, Col(SideTint(side), leads ? 1.0f : 0.45f));
                }
            }
            ImGui::Dummy({width, row_height});
        }
        EndCard();
    }

    // The goals in order: when, who scored (and assisted), how, and the score
    // after it.
    void ReplayStatsGoals(const ReplayStats& stats)
    {
        const auto& fonts = CurrentFonts();
        const MatchReport& report = stats.report;
        BeginCard("##stats_goals", texts::T("settings.replays.stats.goals.title"), nullptr, Icon::Target);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        if (report.goals.empty())
            TextColored(fonts.body, color::muted, texts::T("settings.replays.stats.goals.none"));
        const float line = Dp(40), face = Dp(28);
        for (std::size_t n = 0; n < report.goals.size(); ++n)
        {
            const GoalLine& goal = report.goals[n];
            const SideReport& team = report.sides[std::size_t(goal.side)];
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float middle = at.y + line * 0.5f;
            if (n > 0) draw->AddRectFilled({at.x, at.y}, {at.x + width, at.y + 1.0f}, Col(color::border, 0.6f));
            const std::string time = ClockText(goal.seconds);
            const ImVec2 time_size = TextSize(fonts.label, time.c_str());
            DrawLabel(draw, fonts.label, {at.x, middle - time_size.y * 0.5f}, Col(color::muted), time.c_str());
            float x = at.x + Dp(56);
            draw->AddRectFilled({x - Dp(10), middle - Dp(12)}, {x - Dp(7), middle + Dp(12)}, Col(SideTint(goal.side)));
            const std::string who = GoalScorer(report, goal), note = GoalNote(report, goal);
            if (!goal.own_goal)
            {
                DrawPlayerFace(draw, {x + face * 0.5f, middle}, face, team, goal.player, SideTint(goal.side));
                x += face + Dp(10);
            }
            const ImVec2 who_size = TextSize(fonts.label, who.c_str());
            DrawLabel(draw, fonts.label, {x, middle - who_size.y * 0.5f}, Col(color::text), who.c_str());
            if (!note.empty())
            {
                const ImVec2 note_size = TextSize(fonts.caption, note.c_str());
                DrawLabel(draw, fonts.caption, {x + who_size.x + Dp(10), middle - note_size.y * 0.5f},
                          Col(color::muted), note.c_str());
            }
            // The score after it, the scoring side's number lit.
            const std::string home = std::to_string(goal.score[0]), away = std::to_string(goal.score[1]);
            const std::string dash = "  \xE2\x80\x93  ";
            const float away_w = TextSize(fonts.label, away.c_str()).x, dash_w = TextSize(fonts.label, dash.c_str()).x;
            const float home_w = TextSize(fonts.label, home.c_str()).x;
            float sx = at.x + width - away_w - dash_w - home_w;
            const float sy = middle - TextSize(fonts.label, home.c_str()).y * 0.5f;
            DrawLabel(draw, fonts.label, {sx, sy}, Col(goal.side == 0 ? SideTint(0) : color::muted), home.c_str());
            sx += home_w;
            DrawLabel(draw, fonts.label, {sx, sy}, Col(color::dim), dash.c_str());
            sx += dash_w;
            DrawLabel(draw, fonts.label, {sx, sy}, Col(goal.side == 1 ? SideTint(1) : color::muted), away.c_str());
            ImGui::Dummy({width, line});
        }
        EndCard();
    }

    // The match from kickoff to its end: home's moments above the line,
    // away's below; a goal a ball, an item a diamond, a hit, a steal or a
    // foul a mark. Pointing at one tells what it was.
    void ReplayStatsTimeline(const ReplayStats& stats)
    {
        const auto& fonts = CurrentFonts();
        const MatchReport& report = stats.report;
        BeginCard("##stats_timeline", texts::T("settings.replays.stats.timeline.title"), nullptr, Icon::Clipboard);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float height = Dp(118), axis = at.y + height * 0.5f - Dp(6), pad = Dp(10);
        const float length = std::max(report.length, 1.0f);
        const auto x_of = [&](float seconds) {
            return at.x + pad + (width - 2 * pad) * std::clamp(seconds / length, 0.0f, 1.0f);
        };
        draw->AddRectFilled({at.x + pad, axis - 1.0f}, {at.x + width - pad, axis + 1.0f}, Col(color::border));
        // A tick each minute (each five past ten minutes), with its time.
        const int step = length > 600.0f ? 300 : 60;
        for (int second = 0; second <= int(length); second += step)
        {
            const float x = x_of(float(second));
            draw->AddRectFilled({x - 0.5f, axis - Dp(4)}, {x + 0.5f, axis + Dp(4)}, Col(color::dim));
            const std::string label = ClockText(float(second));
            const ImVec2 size = TextSize(fonts.caption, label.c_str());
            DrawLabel(draw, fonts.caption, {std::clamp(x - size.x * 0.5f, at.x, at.x + width - size.x), at.y + height - size.y},
                      Col(color::dim), label.c_str());
        }
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        std::string tip;
        float tip_distance = Dp(9);
        const auto consider = [&](ImVec2 point, const std::string& text) {
            const float d = std::hypot(mouse.x - point.x, mouse.y - point.y);
            if (d < tip_distance && ImGui::IsWindowHovered())
            {
                tip_distance = d;
                tip = text;
            }
        };
        const auto lane = [&](int side, float level) { return axis + (side == 0 ? -1.0f : 1.0f) * level; };
        for (const Moment& moment : report.moments)
        {
            if (moment.kind == Moment::Goal || moment.kind == Moment::Item) continue;
            const ImVec2 point{x_of(moment.seconds), lane(moment.side, Dp(10))};
            const ImU32 tint = Col(SideTint(moment.side), 0.55f);
            const char* what = moment.kind == Moment::Hit ? "settings.replays.stats.timeline.hit"
                : moment.kind == Moment::Steal            ? "settings.replays.stats.timeline.steal"
                                                          : "settings.replays.stats.timeline.foul";
            if (moment.kind == Moment::Foul)
                draw->AddRectFilled({point.x - Dp(2.5f), point.y - Dp(2.5f)}, {point.x + Dp(2.5f), point.y + Dp(2.5f)},
                                    Col(color::warning, 0.8f));
            else draw->AddRectFilled({point.x - 1.0f, point.y - Dp(4)}, {point.x + 1.0f, point.y + Dp(4)}, tint);
            consider(point, ClockText(moment.seconds) + "  " + texts::T(what) + "  \xC2\xB7  " + SideLabel(stats, moment.side));
        }
        for (const ItemUse& item : report.items)
        {
            const ImVec2 point{x_of(item.seconds), lane(item.side, Dp(24))};
            const float r = Dp(4.5f);
            const ImVec2 diamond[] = {{point.x, point.y - r}, {point.x + r, point.y}, {point.x, point.y + r}, {point.x - r, point.y}};
            draw->AddConvexPolyFilled(diamond, 4, Col(SideTint(item.side), 0.8f));
            consider(point, ClockText(item.seconds) + "  " + ItemName(item.type, item.count) + "  \xC2\xB7  "
                                 + PlayerName(report.sides[std::size_t(item.side)], item.player));
        }
        for (const GoalLine& goal : report.goals)
        {
            const ImVec2 point{x_of(goal.seconds), lane(goal.side, Dp(40))};
            draw->AddLine({point.x, axis}, point, Col(SideTint(goal.side), 0.5f), Dp(1.5f));
            draw->AddCircleFilled(point, Dp(8), Col(color::text), 24);
            draw->AddCircleFilled(point, Dp(6), Col(SideTint(goal.side)), 24);
            const SideReport& team = report.sides[std::size_t(goal.side)];
            const std::string who = goal.own_goal ? texts::T("settings.replays.stats.goals.own_goal")
                                                  : goal.player >= 0 ? PlayerName(team, goal.player) : "";
            consider(point, ClockText(goal.seconds) + "  " + texts::T("settings.replays.stats.timeline.goal") + "  "
                                + std::to_string(goal.score[0]) + "\xE2\x80\x93" + std::to_string(goal.score[1])
                                + (who.empty() ? std::string() : "  \xC2\xB7  " + who));
        }
        ImGui::Dummy({width, height});
        if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
        EndCard();
    }

    // Where each shot was taken, on the field to scale: home's in the
    // accent, away's in blue, a filled dot for a shot that scored.
    void ReplayStatsShots(const ReplayStats& stats)
    {
        const auto& fonts = CurrentFonts();
        const MatchReport& report = stats.report;
        BeginCard("##stats_shots", texts::T("settings.replays.stats.shots.title"),
                  texts::T("settings.replays.stats.shots.about"), Icon::Pitch);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        const std::string home = SideLabel(stats, 0), away = SideLabel(stats, 1);
        Segmented("##shot_side", &shot_filter_, {texts::T("settings.replays.stats.shots.both"), home.c_str(), away.c_str()},
                  std::min(width, Dp(420)));
        ImGui::Dummy(Dp(0, 8));
        if (report.shots.empty() || report.field_x <= 0.0f || report.field_y <= 0.0f)
        {
            TextColored(fonts.body, color::muted, texts::T("settings.replays.stats.shots.none"));
            EndCard();
            return;
        }
        const float map_w = std::min(width, Dp(640));
        const float map_h = map_w * report.field_y / report.field_x;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 min{at.x + (width - map_w) * 0.5f, at.y}, max{min.x + map_w, min.y + map_h};
        const ImVec2 center{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
        const float sx = map_w * 0.5f / report.field_x, sy = map_h * 0.5f / report.field_y;
        const auto point = [&](float x, float y) { return ImVec2{center.x + x * sx, center.y - y * sy}; };
        const ImU32 lines = Col(color::text, 0.35f);
        const float corner = std::clamp(report.corner * sx, 0.0f, map_h * 0.5f);
        draw->AddRectFilled(min, max, Col(Mix(color::field, color::accent, 0.07f)), corner);
        draw->AddRect(min, max, lines, corner, 0, Dp(1.5f));
        draw->AddLine({center.x, min.y}, {center.x, max.y}, lines, Dp(1.2f));
        draw->AddCircle(center, map_h * 0.17f, lines, 48, Dp(1.2f));
        if (report.box_x > 0.0f && report.box_x < report.field_x && report.box_y > 0.0f && report.box_y < report.field_y)
            for (const float end : {-1.0f, 1.0f})
            {
                const ImVec2 a = point(end * report.field_x, report.box_y), b = point(end * report.box_x, -report.box_y);
                draw->AddRect({std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)}, lines,
                              0.0f, 0, Dp(1.2f));
            }
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        std::string tip;
        float tip_distance = Dp(8);
        // The missed ones first, the goals over them.
        for (const bool scored : {false, true})
            for (const ShotSpot& shot : report.shots)
            {
                if (shot.scored != scored || (shot_filter_ == 1 && shot.side != 0) || (shot_filter_ == 2 && shot.side != 1))
                    continue;
                const ImVec2 p = point(std::clamp(shot.x, -report.field_x, report.field_x),
                                       std::clamp(shot.y, -report.field_y, report.field_y));
                const ImU32 tint = Col(SideTint(shot.side));
                const float r = shot.kind == ShotKind::MegaStrike ? Dp(8) : Dp(5.5f);
                if (scored)
                {
                    draw->AddCircleFilled(p, r + Dp(2), Col(color::text), 24);
                    draw->AddCircleFilled(p, r, tint, 24);
                }
                else draw->AddCircle(p, r - Dp(1), Col(SideTint(shot.side), 0.85f), 24, Dp(2));
                const float d = std::hypot(mouse.x - p.x, mouse.y - p.y);
                if (d < tip_distance && ImGui::IsWindowHovered())
                {
                    static constexpr const char* kKinds[] = {
                        "settings.replays.stats.shots.low", "settings.replays.stats.shots.medium",
                        "settings.replays.stats.shots.high", "settings.replays.stats.shots.skillshot",
                        "settings.replays.stats.shots.mega_strike"};
                    tip_distance = d;
                    tip = ClockText(shot.seconds) + "  " + texts::T(kKinds[int(shot.kind)]) + "  \xC2\xB7  "
                        + PlayerName(report.sides[std::size_t(shot.side)], shot.player)
                        + (shot.scored ? "  \xC2\xB7  " + std::string(texts::T("settings.replays.stats.shots.scored")) : "");
                }
            }
        ImGui::Dummy({width, map_h + Dp(4)});
        if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
        EndCard();
    }

    // Each side's items: the most used, then every kind with how often.
    void ReplayStatsItems(const ReplayStats& stats)
    {
        const auto& fonts = CurrentFonts();
        const MatchReport& report = stats.report;
        if (report.item_counts[0].empty() && report.item_counts[1].empty()) return;
        BeginCard("##stats_items", texts::T("settings.replays.stats.items.title"), nullptr, Icon::Layers);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x, column = (width - Dp(24)) * 0.5f;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        float bottom = at.y;
        for (int side = 0; side < 2; ++side)
        {
            const float x = at.x + side * (column + Dp(24));
            float y = at.y;
            const std::string label = Elide(fonts.label, SideLabel(stats, side), column);
            DrawLabel(draw, fonts.label, {x, y}, Col(SideTint(side)), label.c_str());
            y += TextSize(fonts.label, label.c_str()).y + Dp(8);
            const auto& counts = report.item_counts[std::size_t(side)];
            if (counts.empty())
            {
                DrawLabel(draw, fonts.body, {x, y}, Col(color::muted), texts::T("settings.replays.stats.items.none"));
                y += TextSize(fonts.body, "A").y + Dp(6);
            }
            for (std::size_t n = 0; n < counts.size(); ++n)
            {
                const ItemCount& count = counts[n];
                const std::string name = Elide(fonts.body, ItemName(count.type, count.count), column - Dp(90));
                const std::string uses = texts::Count("settings.replays.stats.items.uses", count.uses);
                const ImVec2 uses_size = TextSize(fonts.body, uses.c_str());
                if (n == 0)
                {
                    // The most used, on a tinted band.
                    draw->AddRectFilled({x - Dp(6), y - Dp(4)}, {x + column, y + uses_size.y + Dp(4)},
                                        Col(SideTint(side), 0.12f));
                }
                DrawLabel(draw, fonts.body, {x, y}, Col(n == 0 ? color::text : color::muted), name.c_str());
                DrawLabel(draw, fonts.body, {x + column - uses_size.x - Dp(6), y}, Col(color::muted), uses.c_str());
                y += uses_size.y + Dp(10);
            }
            bottom = std::max(bottom, y);
        }
        ImGui::Dummy({width, bottom - at.y});
        EndCard();
    }

    // Each player's line: goals, assists, shots, passes, hits, steals, items.
    void ReplayStatsPlayers(const ReplayStats& stats)
    {
        const auto columns = PlayerColumnNames();
        const auto& fonts = CurrentFonts();
        const MatchReport& report = stats.report;
        BeginCard("##stats_players", texts::T("settings.replays.stats.players.title"), nullptr, Icon::Person);
        auto* draw = ImGui::GetWindowDrawList();
        const float width = ImGui::GetContentRegionAvail().x;
        const float name_w = std::max(Dp(150), width - Dp(70) * float(columns.size()));
        const float column_w = (width - name_w) / float(columns.size());
        const float line = Dp(36), face = Dp(26);
        for (int side = 0; side < 2; ++side)
        {
            const SideReport& team = report.sides[std::size_t(side)];
            if (side == 1) ImGui::Dummy(Dp(0, 10));
            ImVec2 at = ImGui::GetCursorScreenPos();
            const std::string label = Elide(fonts.label, SideLabel(stats, side), name_w - Dp(8));
            DrawLabel(draw, fonts.label, at, Col(SideTint(side)), label.c_str());
            for (std::size_t c = 0; c < columns.size(); ++c)
            {
                const std::string head = Elide(fonts.caption, columns[c], column_w - Dp(4));
                const ImVec2 size = TextSize(fonts.caption, head.c_str());
                DrawLabel(draw, fonts.caption, {at.x + name_w + column_w * (float(c) + 1.0f) - size.x - Dp(4), at.y + Dp(3)},
                          Col(color::dim), head.c_str());
            }
            ImGui::Dummy({width, Dp(24)});
            for (int player = 0; player < 5; ++player)
            {
                at = ImGui::GetCursorScreenPos();
                const float middle = at.y + line * 0.5f;
                if (player % 2 == 0) draw->AddRectFilled(at, {at.x + width, at.y + line}, Col(color::field, 0.5f));
                DrawPlayerFace(draw, {at.x + Dp(6) + face * 0.5f, middle}, face, team, player, SideTint(side));
                const std::string name = Elide(fonts.body, PlayerName(team, player), name_w - face - Dp(24));
                const ImVec2 name_size = TextSize(fonts.body, name.c_str());
                DrawLabel(draw, fonts.body, {at.x + face + Dp(16), middle - name_size.y * 0.5f}, Col(color::text),
                          name.c_str());
                const auto& values = report.players[std::size_t(side)][std::size_t(player)];
                for (std::size_t c = 0; c < columns.size(); ++c)
                {
                    const int value = values[c];
                    const std::string number = std::to_string(value);
                    const ImVec2 size = TextSize(fonts.label, number.c_str());
                    DrawLabel(draw, fonts.label,
                              {at.x + name_w + column_w * (float(c) + 1.0f) - size.x - Dp(4), middle - size.y * 0.5f},
                              Col(value ? color::text : color::dim), number.c_str());
                }
                ImGui::Dummy({width, line});
            }
        }
        EndCard();
    }

    // ------------------------------------------------------- texture packs
    fs::path TextureFolder() const { return ResolveTextureFolder(draft_, file_.path).lexically_normal(); }

    // The packs in the player's order (mods.texture_pack_order).
    std::vector<platform::TexturePack> OrderedTexturePacks() const
    {
        return platform::OrderTexturePacks(pack_library_.Packs(), platform::SplitPackNames(draft_.texture_pack_order));
    }

    void MoveTexturePack(std::vector<platform::TexturePack> packs, std::size_t from, std::size_t to)
    {
        if (const auto order = PackOrderAfterMove(std::move(packs), from, to))
        {
            draft_.texture_pack_order = *order;
            dirty_ = true;
        }
    }

    void SetTexturePackOn(const std::string& name, bool on)
    {
        draft_.texture_packs_off = PacksOffWith(draft_.texture_packs_off, name, on);
        dirty_ = true;
    }

    // What became of a pack dropped onto the Extras page (TexturePackLibrary);
    // something that is no pack is a game image or folder, as on other pages.
    void TexturePackEvent(const TexturePackLibrary::Event& event)
    {
        using Kind = TexturePackLibrary::Event::Kind;
        switch (event.kind)
        {
        case Kind::Added:
            Notice(texts::T("settings.gameplay.mods.pack_added", {{"pack", event.pack}}), NoticeKind::Success);
            break;
        case Kind::AddFailed: Notice(event.error, NoticeKind::Error); break;
        case Kind::AlreadyInFolder:
            Notice(texts::T("settings.gameplay.mods.already_in_folder", {{"pack", event.pack}}), NoticeKind::Info);
            break;
        case Kind::FolderHasPack:
            Notice(texts::T("settings.gameplay.mods.folder_has_pack", {{"pack", event.pack}}), NoticeKind::Warning);
            break;
        case Kind::CopyBusy:
            Notice(texts::T("settings.gameplay.mods.wait_for_copy", {{"pack", event.pack}}), NoticeKind::Warning);
            break;
        case Kind::NotAPack: SelectDisc(PathUtf8(event.source)); break;
        }
    }

    void ModsCard()
    {
        const auto& fonts = CurrentFonts();
        BeginCard("##mods", texts::T("settings.gameplay.mods.title"), texts::T("settings.gameplay.mods.about"),
                  Icon::Sliders);
        if (BeginRows("##mods_rows"))
        {
            Row(texts::T("settings.gameplay.mods.texture_packs.name"),
                texts::T("settings.gameplay.mods.texture_packs.about"));
            if (Checkbox("##texture_packs", &draft_.texture_packs)) dirty_ = true;
            EndRows();
        }
        PackDownloadRow();
        ImGui::BeginDisabled(!draft_.texture_packs);
        TextureFolderPicker();
        ImGui::Dummy({0, Dp(4)});
        const bool adding = pack_library_.Checking() || pack_library_.Copying();
        if (adding) PackCopyLine();
        const auto packs = OrderedTexturePacks();
        if (!packs.empty())
        {
            TexturePackTable(packs);
            if (packs.size() > 1)
                TextWrappedColored(fonts.caption, color::dim, texts::T("settings.gameplay.mods.order_note"));
        }
        else if (!adding)
            PackDropZone();
        ImGui::EndDisabled();

        ImGui::Dummy({0, Dp(2)});
        TextWrappedColored(fonts.caption, color::muted, texts::T("settings.gameplay.mods.bug_report_note"));
        EndCard();
    }

    // ------------------------------------------- the texture pack to download
    // The WFC server's texture pack (TexturePackDownload), asked for when the
    // page opens. Development captures show a made-up one with
    // RECHARGED_CAPTURE_TEXTURE_PACK=<state>[-dialog|-play] (the states of
    // TexturePackDownload::Preview, or "save").
    void PollPackDownload()
    {
        if (!kTexturePackDownload) return;
        const bool open = page_ == PageExtras && config_ok_;
        if (open && !pack_page_open_) AskForTexturePack();
        pack_page_open_ = open;
        const auto status = pack_download_.Snapshot();
        if (status.state != TexturePackDownload::State::Done || status.goal != TexturePackDownload::Goal::Install
            || (capture_ && std::getenv("RECHARGED_CAPTURE_TEXTURE_PACK")))
            return;
        const bool in_folder = status.file.parent_path().lexically_normal() == TextureFolder();
        if (!std::exchange(pack_installed_, true))
        {
            // In use from now on, in the folder the page shows.
            const std::string name = PathUtf8(status.file.filename());
            const std::string folder = draft_.texture_folder;
            const auto use = [&](Settings& settings) {
                if (in_folder) settings.texture_folder = folder;
                settings.texture_packs = true;
                settings.texture_packs_off = PacksOffWith(settings.texture_packs_off, name, true);
            };
            Settings wanted = file_.settings;
            use(wanted);
            if (wanted.texture_folder != file_.settings.texture_folder || !file_.settings.texture_packs || !draft_.texture_packs
                || wanted.texture_packs_off != file_.settings.texture_packs_off
                || PacksOffWith(draft_.texture_packs_off, name, true) != draft_.texture_packs_off)
                SaveNow(use);
            pack_library_.Rescan();
            close_pack_dialog_ = true;
            Notice(texts::T("settings.gameplay.mods.download.installed", {{"pack", name}}), NoticeKind::Success);
        }
        // The list shows it now, in place of the offer.
        else if (!in_folder || OfferedPackThere(status.file.filename()))
        {
            pack_installed_ = false;
            pack_download_.Forget();
        }
    }

    void AskForTexturePack()
    {
        const char* preview = capture_ ? std::getenv("RECHARGED_CAPTURE_TEXTURE_PACK") : nullptr;
        if (capture_ && (!preview || std::string_view(preview) != "server"))
        {
            if (!preview || !*preview) return;
            const std::string_view state = preview;
            pack_download_.Preview(state.substr(0, state.find('-')));
            pack_goal_ = state.rfind("save", 0) == 0 ? 1 : 0;
            open_pack_dialog_ = state.find("-dialog") != std::string_view::npos;
            download_prompt_ = state.find("-play") != std::string_view::npos;
            return;
        }
        if (!platform::HttpUnavailable().empty()) return;
        if (const auto server = platform::ProfileServerAddress(file_.settings.profile_server)) pack_download_.Ask(*server);
    }

    // Whether the texture packs folder has the pack `file`, as that file or
    // as the folder it unpacks to; an unreadable one counts.
    bool OfferedPackThere(const fs::path& file) const
    {
        const auto lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        };
        const auto name = lower(PathUtf8(file.filename())), folder = lower(PathUtf8(file.stem()));
        const auto& packs = pack_library_.Packs();
        return std::any_of(packs.begin(), packs.end(), [&](const platform::TexturePack& pack) {
            const auto there = lower(pack.name);
            return there == name || there == folder;
        });
    }

    static float PackFraction(const TexturePackDownload::Status& status)
    {
        return status.total ? std::min(1.0f, float(double(status.received) / double(status.total))) : 0.0f;
    }

    // "231.7 of 549.4 MB, about 2 min left", or that the file is checked.
    static std::string PackProgress(const TexturePackDownload::Status& status)
    {
        if (status.state == TexturePackDownload::State::Checking)
            return texts::T("settings.gameplay.mods.download.checking");
        const std::string text = texts::T("settings.gameplay.mods.download.progress",
                                          {{"received", Megabytes(status.received)}, {"total", Megabytes(status.total)}});
        if (status.speed < 1000.0 || status.received >= status.total) return text;
        const double minutes = double(status.total - status.received) / status.speed / 60.0;
        return text + ", " + texts::Count("settings.gameplay.mods.download.left", std::size_t(std::max(1.0, std::ceil(minutes))));
    }

    // Its size: "549 MB".
    static std::string PackSize(const TexturePackOffer& offer)
    {
        return std::to_string(std::max<std::uint64_t>(1, (offer.bytes + (1u << 19)) >> 20)) + " MB";
    }

    // The pack as a row above the folder: what it is and a button that opens
    // its dialog, then how far the download is. No row once the pack is
    // there, or where a pack in this folder would not be found.
    void PackDownloadRow()
    {
        using State = TexturePackDownload::State;
        if (!kTexturePackDownload || !config_ok_) return;
        const auto offer = pack_download_.Offer();
        if (!offer) return;
        const auto status = pack_download_.Snapshot();
        const bool busy = status.state == State::Downloading || status.state == State::Checking;
        const bool saved = status.state == State::Done && status.goal == TexturePackDownload::Goal::Save;
        const bool installed = status.state == State::Done && !saved;
        if (installed || (!busy && !saved && (OfferedPackThere(PathFromUtf8(offer->file_name)) || !pack_library_.FolderListsPacks())))
            return;

        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, height = Dp(60);
        const ImVec2 max{pos.x + width, pos.y + height};
        const float center = pos.y + height * 0.5f;
        const bool show = saved && !UnderGamescope();
        const bool part = !busy && !saved && pack_download_.Partial(TexturePackDownload::Goal::Install, TextureFolder());
        const char* label = busy ? texts::T("settings.gameplay.mods.download.cancel")
            : show               ? texts::T("settings.gameplay.mods.table.show_in_folder")
            : part               ? texts::T("settings.gameplay.mods.download.continue")
                                 : texts::T("settings.gameplay.mods.download.download");
        const Icon icon = busy ? Icon::Close : show ? Icon::Folder : Icon::Download;
        const float button_w = ButtonWidth(label, icon, Dp(34)), button_x = max.x - Dp(12) - button_w;

        ImGui::SetCursorScreenPos(pos);
        if (ClickArea("##pack_download", {button_x - Dp(10) - pos.x, height})) open_pack_dialog_ = true;
        const float hover = Animate(ImGui::GetID("##pack_download_hover"), ImGui::IsItemHovered(), 12.0f);
        draw->AddRectFilled(pos, max, Col(Mix(Mix(color::field, color::card, 0.45f), color::field, hover)));
        draw->AddRect(pos, max, Col(Mix(color::border, color::accent, 0.45f * hover)), 0.0f, 0, Dp(1));
        if (busy)
            draw->AddRectFilled({pos.x, max.y - Dp(4)}, {pos.x + width * PackFraction(status), max.y}, Col(color::accent));
        const ImVec2 tile{pos.x + Dp(30), center};
        if (busy) Spinner(tile, Dp(9), Col(color::accent));
        else
            DrawIconTile(draw, tile, Dp(38, 36), saved ? Icon::Check : Icon::Layers, Dp(16),
                         Mix(color::accent, color::accent_hi, hover));

        std::string detail;
        ImVec4 tint = color::muted;
        if (busy) detail = PackProgress(status);
        else if (saved)
        {
            detail = texts::T("settings.gameplay.mods.download.complete") + std::string(": ") + PathUtf8(status.file);
            tint = color::success;
        }
        else if (status.state == State::Failed)
        {
            detail = status.error;
            tint = color::warning;
        }
        else
            detail = texts::T("settings.gameplay.mods.download.row", {{"author", offer->author}, {"size", PackSize(*offer)}});
        const float text_x = pos.x + Dp(62), text_w = std::max(Dp(80), button_x - Dp(14) - text_x);
        const float top = center - (FontSize(fonts.label) + Dp(3) + FontSize(fonts.caption)) * 0.5f;
        DrawClipped(draw, fonts.label, {text_x, top}, text_w, color::text, offer->name);
        DrawClipped(draw, fonts.caption, {text_x, top + FontSize(fonts.label) + Dp(3)}, text_w, tint, detail);

        ImGui::SetCursorScreenPos({button_x, center - Dp(17)});
        if (busy || show)
        {
            if (SecondaryButton("pack_download_action", label, {button_w, Dp(34)}, !status.stopping, icon))
            {
                if (busy) pack_download_.Cancel();
                else OpenPath(status.file.parent_path());
            }
        }
        else if (PrimaryButton("pack_download_action", label, {button_w, Dp(34)}, true, icon))
            open_pack_dialog_ = true;
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy({width, height});
        ImGui::Dummy({0, Dp(2)});
    }

    // Where the file alone goes: the system's Downloads folder, unless the
    // player chose another.
    fs::path PackSaveFolder()
    {
        if (pack_save_folder_.empty())
            for (const auto which : {SDL_FOLDER_DOWNLOADS, SDL_FOLDER_HOME})
                if (const char* path = SDL_GetUserFolder(which); path && pack_save_folder_.empty())
                    pack_save_folder_ = PathFromUtf8(path);
        return pack_save_folder_.empty() ? PlayerFolder(base_) : pack_save_folder_;
    }

    void DrawPackDownloadDialog()
    {
        if (std::exchange(open_pack_dialog_, false)) ImGui::OpenPopup("Texture pack");
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({std::min(Dp(620), ImGui::GetMainViewport()->Size.x - Dp(48)), 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(30, 26));
        if (BeginDialog("Texture pack"))
        {
            const auto offer = pack_download_.Offer();
            if (!offer || std::exchange(close_pack_dialog_, false)) ImGui::CloseCurrentPopup();
            else PackDownloadDialogContents(*offer, pack_download_.Snapshot());
            ImGui::EndPopup();
        }
        close_pack_dialog_ = false;
        ImGui::PopStyleVar();
    }

    void PackDownloadDialogContents(const TexturePackOffer& offer, const TexturePackDownload::Status& status)
    {
        using State = TexturePackDownload::State;
        using Goal = TexturePackDownload::Goal;
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const bool busy = status.state == State::Downloading || status.state == State::Checking;
        const bool saved = status.state == State::Done && status.goal == Goal::Save;
        // Steam's Game Mode has no folders to show and no browser.
        const bool folders = !UnderGamescope();
        SectionTitle(offer.name.c_str());
        const std::string by = texts::T("settings.gameplay.mods.download.by", {{"author", offer.author}});
        if (offer.author_page.empty() || !folders) TextWrappedColored(fonts.label, color::accent, by.c_str());
        else
        {
            if (ValueButton("pack_author", texts::T("settings.gameplay.mods.download.author_page"),
                            ImGui::GetContentRegionAvail().x, true, [&](ImDrawList* list, ImVec2 min, ImVec2 max) {
                                DrawClipped(list, fonts.label, {min.x, (min.y + max.y - FontSize(fonts.label)) * 0.5f},
                                            max.x - min.x, color::accent, by);
                            }))
                SDL_OpenURL(offer.author_page.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", offer.author_page.c_str());
        }
        ImGui::Dummy({0, Dp(2)});

        const auto path_box = [&](const char* name, const fs::path& path, float reserve) {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x, height = Dp(54);
            draw->AddRectFilled(pos, {pos.x + width, pos.y + height}, Col(color::field));
            draw->AddRect(pos, {pos.x + width, pos.y + height}, Col(color::border), 0.0f, 0, Dp(1));
            const float text_w = width - Dp(28) - reserve;
            const float top = pos.y + (height - FontSize(fonts.caption) - Dp(3) - FontSize(fonts.label)) * 0.5f;
            DrawLabel(draw, fonts.caption, {pos.x + Dp(14), top}, Col(color::muted), name);
            DrawPath(draw, fonts.label, {pos.x + Dp(14), top + FontSize(fonts.caption) + Dp(3)}, text_w, color::text,
                     PathUtf8(path));
            ImGui::Dummy({width, height});
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", PathUtf8(path).c_str());
            return pos;
        };

        if (busy)
        {
            ImGui::Dummy({0, Dp(6)});
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x, thickness = Dp(10), fraction = PackFraction(status);
            FillLeaning(draw, pos, {pos.x + width, pos.y + thickness}, Col(color::raised));
            if (fraction > 0.0f)
                FillLeaning(draw, pos, {pos.x + std::max(thickness, width * fraction), pos.y + thickness}, Col(color::accent));
            ImGui::Dummy({width, thickness + Dp(4)});
            const float line = ImGui::GetCursorScreenPos().y;
            TextColored(fonts.caption, color::muted, PackProgress(status).c_str());
            const std::string percent = texts::T("launcher.update.dialog.percent",
                                                 {{"percent", std::to_string(int(fraction * 100.0f))}});
            DrawLabel(draw, fonts.caption, {pos.x + width - TextSize(fonts.caption, percent.c_str()).x, line},
                      Col(color::text), percent.c_str());
            ImGui::Dummy({0, Dp(4)});
            TextWrappedColored(fonts.body, color::muted, texts::T("settings.gameplay.mods.download.in_background"));
        }
        else if (saved)
        {
            Callout(texts::T("settings.gameplay.mods.download.complete"), color::success, Icon::Check);
            path_box(texts::T("settings.gameplay.mods.download.file"), status.file, 0.0f);
            TextWrappedColored(fonts.body, color::muted, texts::T("settings.gameplay.mods.download.add_later"));
        }
        else
        {
            TextWrappedColored(fonts.body, color::muted,
                               texts::T("settings.gameplay.mods.download.about", {{"size", PackSize(offer)}}).c_str());
            ImGui::Dummy({0, Dp(4)});
            if (!folders) pack_goal_ = 0;
            else
                Segmented("##pack_goal", &pack_goal_,
                          {texts::T("settings.gameplay.mods.download.install"), texts::T("settings.gameplay.mods.download.save")},
                          ImGui::GetContentRegionAvail().x);
            const bool save = pack_goal_ == 1;
            const char* change = texts::T("settings.gameplay.mods.folder.change");
            const float change_w = save ? ButtonWidth(change, Icon::None, Dp(34)) : 0.0f;
            const fs::path folder = save ? PackSaveFolder() : TextureFolder();
            const ImVec2 box = path_box(texts::T("settings.gameplay.mods.download.into"), folder / PathFromUtf8(offer.file_name),
                                        save ? change_w + Dp(8) : 0.0f);
            if (save)
            {
                const ImVec2 after = ImGui::GetCursorScreenPos();
                bool browsing;
                { std::lock_guard<std::mutex> lock(folder_dialog_->mutex); browsing = folder_dialog_->active; }
                ImGui::SetCursorScreenPos({box.x + ImGui::GetContentRegionAvail().x - Dp(10) - change_w, box.y + Dp(10)});
                if (SecondaryButton("pack_save_change", change, {change_w, Dp(34)}, !browsing))
                    BrowseFolder(FolderPurpose::PackDownload, folder);
                ImGui::SetCursorScreenPos(after);
            }
            TextWrappedColored(fonts.caption, color::muted,
                               texts::T(save ? "settings.gameplay.mods.download.save_about"
                                             : "settings.gameplay.mods.download.install_about"));
            if (status.state == State::Failed)
            {
                ImGui::Dummy({0, Dp(4)});
                Callout(status.error, color::warning, Icon::Warning);
            }
        }

        ImGui::Dummy({0, Dp(8)});
        DialogDivider();
        ImGui::Dummy({0, Dp(8)});
        const float row = ImGui::GetCursorScreenPos().y, height = Dp(40);
        const float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
        // The browser on the left when the site refused the launcher, the actions on the right.
        const auto actions = [&](const char* quiet, const char* action, Icon icon) {
            const float quiet_w = ButtonWidth(quiet, Icon::None, height), action_w = ButtonWidth(action, icon, height);
            ImGui::SetCursorScreenPos({right - quiet_w - Dp(10) - action_w, row});
        };
        if (busy)
        {
            const char *cancel = texts::T("settings.gameplay.mods.download.cancel"),
                       *hide = texts::T("settings.gameplay.mods.download.hide");
            actions(cancel, hide, Icon::None);
            if (GhostButton("pack_cancel", cancel, MinSize{{0.0f, height}}, !status.stopping)) pack_download_.Cancel();
            ImGui::SameLine(0, Dp(10));
            if (PrimaryButton("pack_hide", hide, MinSize{{0.0f, height}}, true) || CancelPressed())
                ImGui::CloseCurrentPopup();
            ImGui::SetItemDefaultFocus();
        }
        else if (saved)
        {
            const char *close = texts::T("settings.gameplay.mods.download.close"),
                       *show = texts::T("settings.gameplay.mods.table.show_in_folder");
            actions(close, show, Icon::Folder);
            if (GhostButton("pack_close", close, MinSize{{0.0f, height}}) || CancelPressed())
            {
                pack_download_.Forget();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, Dp(10));
            if (PrimaryButton("pack_show", show, MinSize{{0.0f, height}}, folders, Icon::Folder))
                OpenPath(status.file.parent_path());
            ImGui::SetItemDefaultFocus();
        }
        else
        {
            if (status.state == State::Failed && status.browser_may_help && folders)
            {
                if (GhostButton("pack_browser", texts::T("settings.gameplay.mods.download.browser"), MinSize{{0.0f, height}},
                                true, Icon::Globe))
                    SDL_OpenURL(offer.page.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", offer.page.c_str());
            }
            const Goal goal = pack_goal_ == 1 ? Goal::Save : Goal::Install;
            const fs::path folder = goal == Goal::Save ? PackSaveFolder() : TextureFolder();
            const char *close = texts::T("settings.gameplay.mods.download.cancel"),
                       *start = pack_download_.Partial(goal, folder) ? texts::T("settings.gameplay.mods.download.continue")
                                                                    : texts::T("settings.gameplay.mods.download.download");
            actions(close, start, Icon::Download);
            if (GhostButton("pack_close", close, MinSize{{0.0f, height}}) || CancelPressed())
            {
                pack_download_.Forget();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, Dp(10));
            if (PrimaryButton("pack_start", start, MinSize{{0.0f, height}}, true, Icon::Download))
                pack_download_.Start(goal, folder);
            ImGui::SetItemDefaultFocus();
        }
    }

    // The texture packs folder as one picker, like the game folder's: click it
    // (or Change...) to select another; Open shows it (and makes it).
    void TextureFolderPicker()
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, height = Dp(60);
        const ImVec2 max{pos.x + width, pos.y + height};
        const float center = pos.y + height * 0.5f;
        bool browsing;
        { std::lock_guard<std::mutex> lock(folder_dialog_->mutex); browsing = folder_dialog_->active; }
        const bool can_select = !browsing && config_ok_ && draft_.texture_packs;

        const char* change = texts::T("settings.gameplay.mods.folder.change");
        const char* open = texts::T("settings.gameplay.mods.folder.open");
        const float change_w = ButtonWidth(change, Icon::None, Dp(34));
        const float open_w = ButtonWidth(open, Icon::Folder, Dp(34));
        const float change_x = max.x - Dp(12) - change_w;
        const float open_x = change_x - Dp(8) - open_w;
        const float refresh_x = open_x - Dp(4) - Dp(34);

        ImGui::SetCursorScreenPos(pos);
        ImGui::BeginDisabled(!can_select);
        const bool picked = ClickArea("##texture_folder", {refresh_x - Dp(10) - pos.x, height});
        ImGui::EndDisabled();
        const float hover = Animate(ImGui::GetID("##texture_folder_hover"), ImGui::IsItemHovered() && can_select, 12.0f);
        draw->AddRectFilled(pos, max, Col(Mix(Mix(color::field, color::card, 0.45f), color::field, hover)));
        draw->AddRect(pos, max, Col(Mix(color::border, color::accent, 0.45f * hover)), 0.0f, 0, Dp(1));
        const ImVec2 box{pos.x + Dp(12), center - Dp(18)};
        DrawIconTile(draw, {box.x + Dp(18), center}, Dp(38, 36), Icon::Folder, Dp(16),
                     Mix(color::accent, color::accent_hi, hover));

        const fs::path path = TextureFolder();
        std::error_code error;
        std::string status;
        ImVec4 tint = color::muted;
        if (pack_library_.Scanning() && pack_library_.Packs().empty())
        {
            status = texts::T("settings.gameplay.mods.folder.looking");
            tint = color::info;
        }
        else if (!pack_library_.FolderExists())
            status = texts::T("settings.gameplay.mods.folder.missing");
        else
        {
            const auto off = platform::SplitPackNames(draft_.texture_packs_off);
            std::size_t used = 0, textures = 0;
            for (const auto& pack : pack_library_.Packs())
                if (pack.error.empty() && std::find(off.begin(), off.end(), pack.name) == off.end())
                {
                    ++used;
                    textures += pack.textures;
                }
            const auto count = pack_library_.Packs().size();
            status = count == 0 ? std::string(texts::T("settings.gameplay.mods.folder.no_packs"))
                : texts::Count("settings.gameplay.mods.folder.packs", count,
                               {{"used", std::to_string(used)},
                                {"textures", texts::Count("settings.gameplay.mods.textures", textures)}});
        }
        const float text_x = box.x + Dp(36 + 14), text_w = std::max(Dp(80), refresh_x - Dp(14) - text_x);
        const float lines = FontSize(fonts.label) + Dp(3) + FontSize(fonts.caption);
        const float top = center - lines * 0.5f;
        DrawPath(draw, fonts.label, {text_x, top}, text_w, color::text, PathUtf8(path));
        DrawClipped(draw, fonts.caption, {text_x, top + FontSize(fonts.label) + Dp(3)}, text_w, tint, status);
        if (picked) BrowseFolder(FolderPurpose::TextureFolder, path);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s\n%s", PathUtf8(path).c_str(),
                              texts::T("settings.gameplay.mods.folder.click_tooltip"));

        ImGui::SetCursorScreenPos({refresh_x, center - Dp(17)});
        if (GhostButton("refresh_texture_packs", "", Dp(34, 34), config_ok_ && !pack_library_.Scanning(), Icon::Refresh))
            pack_library_.Rescan();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("settings.gameplay.mods.folder.refresh_tooltip"));
        ImGui::SetCursorScreenPos({open_x, center - Dp(17)});
        if (GhostButton("open_texture_folder", open, {open_w, Dp(34)}, config_ok_, Icon::Folder))
        {
            fs::create_directories(path, error);
            if (error)
                Notice(texts::T("settings.gameplay.mods.cannot_create",
                                {{"path", PathUtf8(path)}, {"error", error.message()}}),
                       NoticeKind::Error);
            else
            {
                OpenPath(path);
                pack_library_.Rescan();
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("settings.gameplay.mods.folder.open_tooltip"));
        ImGui::SetCursorScreenPos({change_x, center - Dp(17)});
        if (SecondaryButton("change_texture_folder", change, {change_w, Dp(34)}, can_select))
            BrowseFolder(FolderPurpose::TextureFolder, path);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("settings.gameplay.mods.folder.change_tooltip"));
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy({width, height});
    }

    // A pack being copied in (dropped onto the page).
    void PackCopyLine()
    {
        const auto& fonts = CurrentFonts();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float line = Dp(44);
        Spinner({at.x + Dp(22), at.y + line * 0.5f}, Dp(7), Col(color::info));
        // Checked first (a large folder takes a while), then copied in.
        const std::string text = pack_library_.Checking()
            ? texts::T("settings.gameplay.mods.checking", {{"name", pack_library_.AddingName()}})
            : texts::T("settings.gameplay.mods.adding",
                       {{"pack", pack_library_.AddingName()},
                        {"textures", texts::Count("settings.gameplay.mods.textures", pack_library_.AddingTextures())}});
        DrawLabel(ImGui::GetWindowDrawList(), fonts.body, {at.x + Dp(44), at.y + (line - FontSize(fonts.body)) * 0.5f},
                  Col(color::muted), text.c_str());
        ImGui::Dummy({ImGui::GetContentRegionAvail().x, line});
    }

    // No packs yet: a dashed area that says where they come from.
    void PackDropZone()
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, height = Dp(104);
        const ImVec2 max{pos.x + width, pos.y + height};
        draw->AddRectFilled(pos, max, Col(color::field, 0.35f));
        // Dashes along the edges, drawn as small rectangles (the software
        // renderer garbles long thin lines).
        const float thick = Dp(2);
        const ImU32 ink = Col(color::border, 1.0f);
        // As many as fit, each side beginning and ending with one.
        const auto spread = [](float length, float& dash) {
            dash = Dp(10);
            const int gaps = std::max(1, int((length - dash) / Dp(17)));
            return (length - dash) / float(gaps);
        };
        float dash = 0.0f;
        const float across = spread(width, dash), down = spread(height, dash);
        for (float x = pos.x; x <= max.x - dash + 1.0f; x += across)
        {
            draw->AddRectFilled({x, pos.y}, {x + dash, pos.y + thick}, ink);
            draw->AddRectFilled({x, max.y - thick}, {x + dash, max.y}, ink);
        }
        for (float y = pos.y; y <= max.y - dash + 1.0f; y += down)
        {
            draw->AddRectFilled({pos.x, y}, {pos.x + thick, y + dash}, ink);
            draw->AddRectFilled({max.x - thick, y}, {max.x, y + dash}, ink);
        }
        const float cx = pos.x + width * 0.5f;
        DrawIconTile(draw, {cx, pos.y + Dp(31)}, Dp(38, 34), Icon::Download, Dp(16), color::accent);
        const char* title = texts::T("settings.gameplay.mods.drop.title");
        const char* detail = texts::T("settings.gameplay.mods.drop.about");
        DrawLabel(draw, fonts.label, {cx - TextSize(fonts.label, title).x * 0.5f, pos.y + Dp(54)}, Col(color::text), title);
        DrawLabel(draw, fonts.caption, {cx - TextSize(fonts.caption, detail).x * 0.5f, pos.y + Dp(54) + FontSize(fonts.label) + Dp(4)},
                  Col(color::muted), detail);
        ImGui::Dummy({width, height});
    }

    void TexturePackTable(const std::vector<platform::TexturePack>& packs)
    {
        const auto& fonts = CurrentFonts();
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, Dp(7, 0));
        ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4{0, 0, 0, 0});
        if (ImGui::BeginTable("##texture_packs_table", 5,
                              ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_PadOuterX | ImGuiTableFlags_NoClip))
        {
            const auto fixed = ImGuiTableColumnFlags_WidthFixed;
            const auto column = [](const char* name, const char* id, ImGuiTableColumnFlags flags, float width) {
                ImGui::TableSetupColumn(StableLabel(name, id).c_str(), flags, width);
            };
            column(texts::T("settings.gameplay.mods.table.order"), "order", fixed, Dp(58));
            column(texts::T("settings.gameplay.mods.table.pack"), "pack", ImGuiTableColumnFlags_WidthStretch, 0.0f);
            column(texts::T("settings.gameplay.mods.table.textures"), "textures", fixed, Dp(84));
            column(texts::T("settings.gameplay.mods.table.in_use"), "in_use", fixed, Dp(64));
            ImGui::TableSetupColumn("##menu", fixed, Dp(34));
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers, Dp(24));
            ImGui::PushFont(fonts.caption);
            ImGui::PushStyleColor(ImGuiCol_Text, color::dim);
            for (int column = 0; column < ImGui::TableGetColumnCount(); ++column)
            {
                ImGui::TableSetColumnIndex(column);
                ImGui::TableHeader(ImGui::TableGetColumnName(column));
            }
            ImGui::PopStyleColor();
            ImGui::PopFont();
            if (const ImGuiTable* table = ImGui::GetCurrentTable())
            {
                const float y = ImGui::GetItemRectMax().y + Dp(3);
                ImGui::GetWindowDrawList()->AddRectFilled({table->WorkRect.Min.x, y}, {table->WorkRect.Max.x, y + Dp(1)},
                                                          Col(color::border));
            }
            const auto off = platform::SplitPackNames(draft_.texture_packs_off);
            for (std::size_t n = 0; n < packs.size(); ++n) TexturePackRow(packs, n, off);
            ImGui::EndTable();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
    }

    void TexturePackRow(const std::vector<platform::TexturePack>& packs, std::size_t n,
                        const std::vector<std::string>& off)
    {
        const auto& fonts = CurrentFonts();
        const auto& pack = packs[n];
        const bool storable = platform::StorablePackName(pack.name);
        const bool readable = pack.error.empty();
        const bool reorder = storable && packs.size() > 1;
        bool on = readable && std::find(off.begin(), off.end(), pack.name) == off.end();
        const float height = Dp(58);
        ImGui::PushID(pack.name.c_str());
        ImGui::TableNextRow(ImGuiTableRowFlags_None, height);
        ImGui::TableSetColumnIndex(0);
        const ImVec2 cell = ImGui::GetCursorScreenPos();
        ImGui::Selectable("##row", false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                          {0, height});
        const bool hovered = ImGui::IsItemHovered();
        auto* draw = ImGui::GetWindowDrawList();
        const ImGuiTable* table = ImGui::GetCurrentTable();
        const float left = table ? table->WorkRect.Min.x : cell.x;
        const float right = table ? table->WorkRect.Max.x : cell.x + ImGui::GetContentRegionAvail().x;
        const ImVec2 box_min{left, cell.y + Dp(3)}, box_max{right, cell.y + height - Dp(3)};
        constexpr const char* kPayload = "RECHARGED_TEXTURE_PACK";
        const ImGuiPayload* dragging = ImGui::GetDragDropPayload();
        const bool moving = dragging && dragging->IsDataType(kPayload) && *static_cast<const int*>(dragging->Data) == int(n);
        if (reorder && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip))
        {
            const int index = int(n);
            ImGui::SetDragDropPayload(kPayload, &index, sizeof index);
            ImGui::EndDragDropSource();
        }
        if (reorder && ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(
                    kPayload, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
            {
                const std::size_t from = std::size_t(*static_cast<const int*>(payload->Data));
                if (from != n)
                {
                    // Where it lands: above this row moving up, below it moving down.
                    const float y = from > n ? box_min.y - Dp(2) : box_max.y + Dp(1);
                    draw->AddRectFilled({left + Dp(6), y}, {right - Dp(6), y + Dp(2)}, Col(color::accent));
                }
                if (payload->IsDelivery()) MoveTexturePack(packs, from, n);
            }
            ImGui::EndDragDropTarget();
        }
        const float hover = Animate(ImGui::GetID("##hover"), hovered || moving, 14.0f);
        if (moving)
            draw->AddRect(box_min, box_max, Col(color::accent, 0.6f), 0.0f, 0, Dp(1.2f));
        if (hover > 0.0f) draw->AddRectFilled(box_min, box_max, Col(color::text, 0.05f * hover));
        if (hovered && !dragging)
            ImGui::SetTooltip("%s%s%s", PathUtf8(pack.path).c_str(), reorder ? "\n" : "",
                              reorder ? texts::T("settings.gameplay.mods.table.drag_tooltip") : "");
        const float fade = on ? 1.0f : 0.55f;
        const float center = cell.y + height * 0.5f;

        // Order: a grip to drag it by, and its place.
        const ImU32 grip = Col(color::dim, hovered && reorder ? 1.0f : 0.6f);
        for (int row = -1; row <= 1; ++row)
            for (int column = 0; column < 2; ++column)
                draw->AddCircleFilled({cell.x + Dp(6 + 5.0f * float(column)), center + Dp(5.0f * float(row))}, Dp(1.5f),
                                      grip);
        const ImVec2 badge{cell.x + Dp(34), center};
        const bool first = n == 0 && on;
        FillLeaning(draw, {badge.x - Dp(13), badge.y - Dp(11)}, {badge.x + Dp(13), badge.y + Dp(11)},
                    Col(first ? color::accent : color::raised));
        const std::string place = std::to_string(n + 1);
        const ImVec2 place_size = TextSize(fonts.caption, place.c_str());
        DrawLabel(draw, fonts.caption, {badge.x - place_size.x * 0.5f, badge.y - place_size.y * 0.5f},
                  Col(first ? color::ink : color::text), place.c_str());

        // The pack: what it is, its name and its state.
        ImGui::TableSetColumnIndex(1);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float column = ImGui::GetContentRegionAvail().x;
        const ImVec4 tint = readable ? color::accent : color::danger;
        DrawIconTile(draw, {at.x + Dp(18), center}, Dp(36, 34), pack.archive ? Icon::Archive : Icon::Folder, Dp(15),
                     tint,
                     fade);
        const float text_x = at.x + Dp(46), text_w = column - Dp(48);
        const float lines = FontSize(fonts.label) + Dp(3) + FontSize(fonts.caption);
        const float top = center - lines * 0.5f;
        DrawClipped(draw, fonts.label, {text_x, top}, text_w, Mix(color::muted, color::text, fade), pack.name);
        std::string detail = pack.archive ? texts::T("settings.gameplay.mods.table.zip_file")
                                          : texts::T("settings.gameplay.mods.table.folder");
        ImVec4 detail_tint = color::muted;
        if (!readable)
        {
            detail = texts::T("settings.gameplay.mods.table.unreadable", {{"error", pack.error}});
            detail_tint = color::danger;
        }
        else if (!on)
            detail = pack.archive ? texts::T("settings.gameplay.mods.table.zip_file_off")
                                  : texts::T("settings.gameplay.mods.table.folder_off");
        DrawClipped(draw, fonts.caption, {text_x, top + FontSize(fonts.label) + Dp(3)}, text_w, detail_tint, detail);

        // Textures, and whether it is in use.
        ImGui::TableSetColumnIndex(2);
        const std::string textures = std::to_string(pack.textures);
        DrawLabel(draw, fonts.body, {ImGui::GetCursorScreenPos().x, center - FontSize(fonts.body) * 0.5f},
                  Col(Mix(color::dim, color::text, fade)), textures.c_str());
        ImGui::TableSetColumnIndex(3);
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, center - Dp(kCheckbox * 0.5f)});
        ImGui::BeginDisabled(!storable || !readable);
        if (Checkbox("##on", &on)) SetTexturePackOn(pack.name, on);
        ImGui::EndDisabled();

        // Its menu: the same moves without dragging (keyboard, gamepad), and its place on disk.
        ImGui::TableSetColumnIndex(4);
        ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, center - Dp(16)});
        if (GhostButton("menu", "", Dp(32, 32), true, Icon::More)) ImGui::OpenPopup("pack_menu");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", texts::T("settings.gameplay.mods.table.more_tooltip"));
        const float width = Dp(220);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Dp(6, 6));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, Dp(2)});
        if (ImGui::BeginPopup("pack_menu"))
        {
            ImGui::BeginDisabled(!reorder || n == 0);
            if (MenuAction("up", texts::T("settings.gameplay.mods.table.move_up"), width))
                MoveTexturePack(packs, n, n - 1);
            ImGui::EndDisabled();
            ImGui::BeginDisabled(!reorder || n + 1 >= packs.size());
            if (MenuAction("down", texts::T("settings.gameplay.mods.table.move_down"), width))
                MoveTexturePack(packs, n, n + 1);
            ImGui::EndDisabled();
            MenuSeparator(width);
            if (MenuAction("show", texts::T("settings.gameplay.mods.table.show_in_folder"), width))
                OpenPath(pack.path.parent_path());
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopID();
    }

    // The launcher itself, its updates and where Recharged keeps its files.
    // The options for testing and development are only in the settings file
    // (docs/SETTINGS.md); the game's diagnostics are its OPTIONS > SETTINGS >
    // ADVANCED.
    void AdvancedPage()
    {
        PageHeader(texts::T("settings.advanced.title"), texts::T("settings.advanced.about"));
        BeginCard("##interface", texts::T("settings.advanced.interface.title"), nullptr, Icon::Sliders);
        if (BeginRows("##interface_rows"))
        {
            Row(texts::T("settings.advanced.interface.menu_language.name"),
                texts::T("settings.advanced.interface.menu_language.about"));
            MenuLanguageControl();
            Row(texts::T("settings.advanced.interface.launcher_size.name"),
                texts::T("settings.advanced.interface.launcher_size.about"));
            const char* preview = draft_.ui_scale.c_str();
            for (const auto& size : kLauncherSizes)
                if (draft_.ui_scale == size.value) preview = texts::ChoiceLabel("launcher_sizes", size);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            if (BeginCombo("##ui_scale", preview))
            {
                for (const auto& size : kLauncherSizes)
                    if (ImGui::Selectable(StableLabel(texts::ChoiceLabel("launcher_sizes", size), size.value).c_str(),
                                          draft_.ui_scale == size.value))
                    { draft_.ui_scale = size.value; dirty_ = true; }
                ImGui::EndCombo();
            }
            EndRows();
        }
        EndCard();

        // Not when RecompLauncher installs the updates.
        if (!StartedByRecompLauncher())
        {
            BeginCard("##updates", texts::T("settings.advanced.updates.title"), texts::T("settings.advanced.updates.about"),
                      Icon::Download);
            if (BeginRows("##update_rows"))
            {
                Row(texts::T("settings.advanced.updates.status"), UpdateSummary().c_str());
                ImGui::BeginDisabled(!updates_ || !config_ok_ || UpdateBusy());
                if (SecondaryButton("##check_now", texts::T("settings.advanced.updates.check_now"), MinSize{Dp(150, 38)},
                                    true,
                                    Icon::Refresh))
                    CheckForUpdates(UpdatePrompt::Any, UpdateChannelSetting());
                ImGui::EndDisabled();
                EndRows();
            }
            EndCard();
        }

        BeginCard("##files", texts::T("settings.advanced.files.title"), nullptr, Icon::Folder);
        if (BeginRows("##files_rows"))
        {
            const std::string settings_path = PathUtf8(file_.path);
            Row(texts::T("settings.advanced.files.settings_file"), settings_path.c_str());
            if (SecondaryButton("open_settings", texts::T("settings.advanced.files.open_folder"),
                                {ImGui::GetContentRegionAvail().x, Dp(40)}, fs::exists(file_.path.parent_path()),
                                Icon::Folder))
                OpenPath(file_.path.parent_path());

            const auto logs = PlayerFolder(base_) / "logs";
            const auto logs_folder = PathUtf8(logs);
            Row(texts::T("settings.advanced.files.logs"), logs_folder.c_str());
            if (SecondaryButton("open_logs", texts::T("settings.advanced.files.open_folder"),
                                {ImGui::GetContentRegionAvail().x, Dp(40)}, true, Icon::Folder))
            {
                std::error_code error;
                fs::create_directories(logs, error);
                OpenPath(logs);
            }
            EndRows();
        }
        EndCard();

        BeginCard("##reset", texts::T("settings.advanced.reset.title"), nullptr, Icon::Refresh);
        if (BeginRows("##reset_rows"))
        {
            Row(texts::T("settings.advanced.reset.defaults.name"), texts::T("settings.advanced.reset.defaults.about"));
            if (SecondaryButton("defaults", texts::T("settings.advanced.reset.defaults.button"),
                                {ImGui::GetContentRegionAvail().x, Dp(40)}, config_ok_, Icon::Refresh))
            {
                const auto disc = draft_.disc;
                const auto folder = draft_.folder;
                const bool subfolders = draft_.folder_subfolders;
                draft_ = {};
                draft_.disc = disc;
                draft_.folder = folder;
                draft_.folder_subfolders = subfolders;
                dirty_ = true;
                Notice(texts::T("settings.advanced.reset.defaults.restored"), NoticeKind::Info);
            }
            EndRows();
        }
        EndCard();
    }

    void AboutPage()
    {
        AboutBanner();
        AboutDevelopers();
        AboutThanks();
        AboutCommunity();
        AboutFoundations();
        AboutBuild();
    }

    // The page's title and what Recharged is, the logo at their right.
    void AboutBanner()
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, logo = Dp(72), logo_width = logo * logo_aspect_;
        const std::string about = std::string("Mario Strikers Charged") + texts::T("settings.about.natively");
        PageHeader(texts::T("settings.about.overline"), about.c_str(), logo_width + Dp(16));
        DrawLogo(ImGui::GetWindowDrawList(), {pos.x + width - logo_width, pos.y}, logo);
    }

    // A small tracked heading inside a card.
    void AboutOverline(const char* text)
    {
        DrawTracked(ImGui::GetWindowDrawList(), CurrentFonts().caption, ImGui::GetCursorScreenPos(),
                    Col(color::accent, 0.95f), text, Dp(1.8f));
        ImGui::Dummy({0, FontSize(CurrentFonts().caption) + Dp(4)});
    }

    void AboutDivider()
    {
        ImGui::Dummy({0, Dp(10)});
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        // A filled rectangle: thin lines break up in the software renderer.
        ImGui::GetWindowDrawList()->AddRectFilled(pos, {pos.x + ImGui::GetContentRegionAvail().x, pos.y + Dp(1)},
                                                  Col(color::border, 0.8f));
        ImGui::Dummy({0, Dp(14)});
    }

    // Lays out buttons left to right, moving to the next line when one does not fit.
    void FlowNext(bool first, float width)
    {
        const float gap = Dp(10);
        if (!first && ImGui::GetItemRectMax().x + gap + width <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
            ImGui::SameLine(0, gap);
    }

    struct Person
    {
        const char* name;
        const char* line; // under the name: what they do
        ImVec4 tint;
    };

    // A person: the name's first letter where others have their picture, the name and a line under it.
    void PersonTile(const Person& person, float width)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImVec4& tint = person.tint;
        const char letter[] = {char(std::toupper(static_cast<unsigned char>(person.name[0]))), '\0'};
        const float badge = Dp(46);
        const float text_x = Dp(18) + badge + Dp(14);
        const float wrap = width - text_x - Dp(16);
        const float line_height = fonts.caption->CalcTextSizeA(FontSize(fonts.caption), FLT_MAX, wrap, person.line).y;
        const float height = std::max(badge + Dp(28), FontSize(fonts.label) + Dp(2) + line_height + Dp(28));
        const ImVec2 max{pos.x + width, pos.y + height};
        draw->AddRectFilled(pos, max, Col(color::field));
        draw->AddRect(pos, max, Col(tint, 0.28f), 0.0f, 0, Dp(1));
        const ImVec2 center{pos.x + Dp(18) + badge * 0.5f, pos.y + height * 0.5f};
        draw->AddCircleFilled(center, badge * 0.5f + Dp(3), Col(color::ink), 40);
        draw->AddCircleFilled(center, badge * 0.5f, Col(tint), 40);
        const ImVec2 size = TextSize(fonts.title, letter);
        DrawLabel(draw, fonts.title, {center.x - size.x * 0.5f, center.y - size.y * 0.5f},
                  Col(Mix(tint, color::window, 0.85f)), letter);
        const float text_y = pos.y + (height - (FontSize(fonts.label) + Dp(2) + line_height)) * 0.5f;
        DrawLabel(draw, fonts.label, {pos.x + text_x, text_y}, Col(color::text), person.name);
        // Drawn here, wrapped in the tile (TextWrappedColored wraps at the window's edge).
        draw->AddText(fonts.caption, FontSize(fonts.caption), {pos.x + text_x, text_y + FontSize(fonts.label) + Dp(2)},
                      Col(color::muted), person.line, nullptr, wrap);
        ImGui::Dummy({width, height});
    }

    // Two people side by side when they fit, else one under the other.
    void PeopleTiles(const Person& first, const Person& second)
    {
        const float gap = Dp(12);
        const float available = ImGui::GetContentRegionAvail().x;
        const bool side_by_side = available >= Dp(460);
        const float width = side_by_side ? (available - gap) * 0.5f : available;
        PersonTile(first, width);
        if (side_by_side) ImGui::SameLine(0, gap);
        else ImGui::Dummy({0, gap - ImGui::GetStyle().ItemSpacing.y});
        PersonTile(second, width);
    }

    // Names on small leaning boxes, flowing over as many lines as they need. With
    // `links` each opens the person's GitHub page.
    void NamePills(const char* id, const char* const* names, std::size_t count, bool links)
    {
        const auto& fonts = CurrentFonts();
        auto* draw = ImGui::GetWindowDrawList();
        ImGui::PushID(id);
        const float left = ImGui::GetCursorScreenPos().x;
        const float right = left + ImGui::GetContentRegionAvail().x;
        const float gap = Dp(6);
        const float height = Dp(26);
        const float pad = Dp(12);
        const float link = Dp(10);
        ImVec2 at = ImGui::GetCursorScreenPos();
        for (std::size_t i = 0; i < count; ++i)
        {
            const ImVec2 label = TextSize(fonts.caption, names[i]);
            const float icon = links ? link + Dp(6) : 0.0f;
            const ImVec2 size{pad + label.x + icon + pad, height};
            if (i && at.x + size.x > right)
                at = {left, at.y + height + gap};
            ImGui::SetCursorScreenPos(at);
            ImGui::PushID(int(i));
            float hover = 0.0f;
            if (links)
            {
                const bool pressed = ClickArea("##pill", size);
                hover = Animate(ImGui::GetItemID(), ImGui::IsItemHovered(), 12.0f);
                const std::string url = std::string("https://github.com/") + names[i];
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", url.c_str());
                if (pressed) SDL_OpenURL(url.c_str());
            }
            else ImGui::Dummy(size);
            ImGui::PopID();
            const ImVec2 max{at.x + size.x, at.y + size.y};
            FillLeaning(draw, at, max, Col(Mix(color::raised, color::accent_dark, hover)));
            const ImU32 ink = Col(Mix(color::text, color::accent_hi, 0.4f * hover));
            DrawLabel(draw, fonts.caption, {at.x + pad, at.y + (height - label.y) * 0.5f}, ink, names[i]);
            if (links)
                DrawIcon(draw, Icon::Link, {max.x - pad - link * 0.5f, at.y + height * 0.5f}, link,
                         Col(Mix(color::muted, color::accent_hi, hover)));
            at.x += size.x + gap;
        }
        ImGui::SetCursorScreenPos({left, at.y + height});
        ImGui::Dummy({0, 0});
        ImGui::PopID();
    }

    // Who writes Recharged: the developers, then everyone else whose pull request
    // was merged (kContributors). tools/update_issue_reporters.py lists those and
    // knows the developers and the special thanks named here.
    void AboutDevelopers()
    {
        BeginCard("##developers", texts::T("settings.about.developers.title"),
                  texts::T("settings.about.developers.about"), Icon::Code);
        PeopleTiles({"Yannick Suter", texts::T("settings.about.developers.yannick"), color::accent_hi},
                    {"GoldenPalazzo", texts::T("settings.about.developers.goldenpalazzo"), color::info});

        AboutDivider();
        AboutOverline(texts::T("settings.about.developers.contributors.overline"));
        TextWrappedColored(CurrentFonts().body, color::text, texts::T("settings.about.developers.contributors.about"));
        ImGui::Dummy({0, Dp(4)});
        NamePills("##contributors", kContributors, std::size(kContributors), true);
        EndCard();
    }

    void AboutThanks()
    {
        const auto& fonts = CurrentFonts();
        BeginCard("##thanks", texts::T("settings.about.thanks.title"), texts::T("settings.about.thanks.about"),
                  Icon::Heart);

        AboutOverline(texts::T("settings.about.thanks.special.overline"));
        TextWrappedColored(fonts.body, color::text, texts::T("settings.about.thanks.special.about"));
        ImGui::Dummy({0, Dp(4)});
        static constexpr const char* testers[] = {"einBirnenbaum", "GoldCobra"};
        NamePills("##testers", testers, std::size(testers), true);

        AboutDivider();
        AboutOverline(texts::T("settings.about.thanks.reporters.overline"));
        TextWrappedColored(fonts.body, color::text, texts::T("settings.about.thanks.reporters.about"));
        ImGui::Dummy({0, Dp(4)});
        NamePills("##reporters", kIssueReporters, std::size(kIssueReporters), false);
        ImGui::Dummy({0, Dp(6)});
        const BuildIdentity identity = updates_ ? updates_->Build() : CurrentBuild();
        const std::string issues = "https://github.com/" + identity.repository + "/issues/new";
        const ImVec2 button{std::max({Dp(200),
                                      ButtonWidth(texts::T("settings.about.thanks.reporters.report"), Icon::Bug,
                                                  Dp(40)),
                                      ButtonWidth(texts::T("settings.about.thanks.reporters.suggest"), Icon::Bulb,
                                                  Dp(40))}),
                            Dp(40)};
        FlowNext(true, button.x);
        if (SecondaryButton("report_problem", texts::T("settings.about.thanks.reporters.report"), button, true,
                            Icon::Bug))
            SDL_OpenURL((issues + "/choose").c_str());
        FlowNext(false, button.x);
        if (SecondaryButton("suggest_feature", texts::T("settings.about.thanks.reporters.suggest"), button, true,
                            Icon::Bulb))
            SDL_OpenURL((issues + "?template=feature_request.yml").c_str());

        AboutDivider();
        AboutOverline(texts::T("settings.about.thanks.decompilation.overline"));
        TextWrappedColored(fonts.body, color::text, texts::T("settings.about.thanks.decompilation.about"));
        ImGui::Dummy({0, Dp(4)});
        static constexpr const char* decompilers[] = {"Jasu14", "vZylev", "GoldenPalazzo"};
        NamePills("##decompilers", decompilers, std::size(decompilers), true);
        EndCard();
    }

    // The Mario Strikers community's Discord server: what it is, a thank you
    // and the way in.
    void AboutCommunity()
    {
        const auto& fonts = CurrentFonts();
        BeginCard("##community", texts::T("settings.about.community.title"), nullptr, Icon::Discord, 0.0f,
                  color::discord);
        TextWrappedColored(fonts.body, color::soft, texts::T("settings.about.community.about"));
        TextWrappedColored(fonts.body, color::text, texts::T("settings.about.community.thanks"));
        ImGui::Dummy({0, Dp(4)});
        if (DiscordButton("join_discord", texts::T("settings.about.community.join"), Dp(220, 40)))
            SDL_OpenURL(platform::kCommunityInvite);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", platform::kCommunityInvite);
        EndCard();
    }

    // What Recharged is built on: the decompilation and Aurora, side by side when they fit.
    void AboutFoundations()
    {
        const auto& fonts = CurrentFonts();
        BeginCard("##foundations", texts::T("settings.about.foundations.title"), nullptr, Icon::Layers);
        const float title = Dp(32);
        auto decomp_heading = [&] {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            auto* draw = ImGui::GetWindowDrawList();
            DrawIconTile(draw, {pos.x + title * 0.5f, pos.y + title * 0.5f}, {title, Dp(30)}, Icon::Disc, Dp(14),
                         color::accent);
            DrawLabel(draw, fonts.label, {pos.x + title + Dp(12), pos.y + (title - FontSize(fonts.label)) * 0.5f},
                      Col(color::text), texts::T("settings.about.foundations.decompilation"));
            ImGui::Dummy({title, title + Dp(4)});
        };
        auto aurora_heading = [&] {
            if (!aurora_logo_)
            {
                TextColored(fonts.label, color::text, "Aurora");
                return;
            }
            const float height = Dp(22);
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({pos.x, pos.y + (title - height) * 0.5f});
            ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(aurora_logo_)),
                         {height * aurora_logo_width_ / aurora_logo_height_, height});
            ImGui::SetCursorScreenPos(pos);
            ImGui::Dummy({0, title + Dp(4)});
        };
        const char* decomp_text = texts::T("settings.about.foundations.decompilation_about");
        const char* aurora_text = texts::T("settings.about.foundations.aurora_about");
        auto text = [&](const char* body) {
            TextWrappedColored(fonts.body, color::muted, body);
            ImGui::Dummy({0, Dp(6)});
        };
        auto link = [&](const char* id, const char* label, const char* url) {
            if (SecondaryButton(id, label, {ImGui::GetContentRegionAvail().x, Dp(40)}, true, Icon::GitHub))
                SDL_OpenURL(url);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", url);
        };
        const char* decomp_url = "https://github.com/yannicksuter/mscharged-decomp";
        const char* aurora_url = "https://github.com/encounter/aurora";
        if (ImGui::GetContentRegionAvail().x < Dp(600))
        {
            decomp_heading();
            text(decomp_text);
            link("decomp_link", texts::T("settings.about.foundations.decompilation_link"), decomp_url);
            ImGui::Dummy({0, Dp(14)});
            aurora_heading();
            text(aurora_text);
            link("aurora_link", texts::T("settings.about.foundations.aurora_link"), aurora_url);
        }
        else
        {
            // Side by side, one table row per part, so the texts and the buttons line up.
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, Dp(0, 0));
            if (ImGui::BeginTable("##foundation_table", 3, ImGuiTableFlags_None))
            {
                ImGui::TableSetupColumn("decomp", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("gap", ImGuiTableColumnFlags_WidthFixed, Dp(28));
                ImGui::TableSetupColumn("aurora", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                decomp_heading();
                ImGui::TableSetColumnIndex(2);
                aurora_heading();
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                text(decomp_text);
                ImGui::TableSetColumnIndex(2);
                text(aurora_text);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                link("decomp_link", texts::T("settings.about.foundations.decompilation_link"), decomp_url);
                ImGui::TableSetColumnIndex(2);
                link("aurora_link", texts::T("settings.about.foundations.aurora_link"), aurora_url);
                ImGui::EndTable();
            }
            ImGui::PopStyleVar();
        }
        AboutDivider();
        TextWrappedColored(fonts.caption, color::muted, texts::T("settings.about.foundations.unofficial"));
        ImGui::Dummy({0, Dp(2)});
        TextWrappedColored(fonts.caption, color::dim,
            "Recharged's original code, tools and documentation: CC0 1.0. Header artwork: the game's key art "
            "(Nintendo). Fonts: Liberation Sans (SIL OFL), Roboto (Apache 2.0). Built with SDL3 (zlib), Dear ImGui (MIT), "
            "Aurora (MIT), Dawn "
            "(BSD), nod and its Rust dependencies, and other libraries listed in LICENSES. Each keeps its own "
            "license.");
        EndCard();
    }

    // Facts about this build in a grid, and what a bug report needs: a copy of
    // them and the log.
    void AboutBuild()
    {
        const auto& fonts = CurrentFonts();
        const BuildIdentity identity = updates_ ? updates_->Build() : CurrentBuild();
        // Each fact on screen in the player's language, and in English in the
        // copy for a bug report, as the log is.
        struct Fact
        {
            const char* label;
            const char* english;
            std::string value;
            std::string english_value;
        };
        std::vector<Fact> facts;
        const auto add = [&](const char* label, const char* english, const std::string& value) {
            facts.push_back({label, english, value, value});
        };
        add(texts::T("settings.about.build.version"), "Version", build::version);
        add(texts::T("settings.about.build.origin"), "Origin", DescribeOrigin(identity));
        if (identity.built) add(texts::T("settings.about.build.built"), "Built", LocalTime(identity.built));
        else if (identity.commit_time)
            add(texts::T("settings.about.build.commit_time"), "Commit time", LocalTime(identity.commit_time));
        add(texts::T("settings.about.build.commit"), "Commit", identity.commit.substr(0, 12));
        const int sdl = SDL_GetVersion();
        add(texts::T("settings.about.build.platform"), "Platform",
            std::string(SDL_GetPlatform()) + ", SDL " + std::to_string(SDL_VERSIONNUM_MAJOR(sdl)) + "."
                + std::to_string(SDL_VERSIONNUM_MINOR(sdl)) + "." + std::to_string(SDL_VERSIONNUM_MICRO(sdl)));
        const char* renderer = SDL_GetRendererName(renderer_);
        char display[96];
        std::snprintf(display, sizeof display, "%s, interface x%.2f, pixel density x%.2f",
                      renderer ? renderer : "unknown renderer", metrics_.ui, metrics_.density);
        add(texts::T("settings.about.build.launcher_display"), "Launcher display", display);
#ifdef MSCHARGED_HAS_ORIGINAL_FRONTEND
        facts.push_back({texts::T("settings.about.build.game_runtime"), "Game runtime",
                         texts::T("settings.about.build.included"), "Included"});
#else
        facts.push_back({texts::T("settings.about.build.game_runtime"), "Game runtime",
                         texts::T("settings.about.build.not_included"), "Not included (launcher-only build)"});
#endif
        add(texts::T("settings.about.build.configuration"), "Configuration", MSCHARGED_BUILD_CONFIG);

        BeginCard("##build", texts::T("settings.about.build.title"), texts::T("settings.about.build.about"),
                  Icon::Info);
        const int columns = ImGui::GetContentRegionAvail().x >= Dp(600) ? 3 : 2;
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, Dp(0, 7));
        if (ImGui::BeginTable("##build_facts", columns, ImGuiTableFlags_SizingStretchSame))
        {
            for (const auto& fact : facts)
            {
                ImGui::TableNextColumn();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - Dp(16));
                TextColored(fonts.caption, color::dim, fact.label);
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Dp(4));
                TextWrappedColored(fonts.body, color::text, fact.value.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
        ImGui::Dummy({0, Dp(4)});

        const ImVec2 button{std::max({Dp(200), ButtonWidth(texts::T("settings.about.build.copy"), Icon::Copy, Dp(40)),
                                      ButtonWidth(texts::T("settings.about.build.open_logs"), Icon::Folder, Dp(40))}),
                            Dp(40)};
        FlowNext(true, button.x);
        if (SecondaryButton("copy_build", texts::T("settings.about.build.copy"), button, true, Icon::Copy))
        {
            std::string text = "Recharged\n";
            for (const auto& fact : facts) text += std::string(fact.english) + ": " + fact.english_value + "\n";
            if (SDL_SetClipboardText(text.c_str()))
                Notice(texts::T("settings.about.build.copied"), NoticeKind::Success);
        }
        FlowNext(false, button.x);
        if (SecondaryButton("open_logs", texts::T("settings.about.build.open_logs"), button, true, Icon::Folder))
        {
            const fs::path log = platform::SessionLogPath();
            const fs::path folder = log.empty() ? PlayerFolder(base_) / "logs" : log.parent_path();
            std::error_code error;
            fs::create_directories(folder, error);
            OpenPath(folder);
        }
        FlowNext(false, button.x);
        const char* notes = identity.origin == BuildOrigin::Test      ? texts::T("settings.about.build.pull_request")
                          : identity.origin == BuildOrigin::Release ? texts::T("settings.about.build.release_notes")
                                                                    : texts::T("settings.about.build.all_releases");
        if (SecondaryButton("build_notes", notes, button, true, Icon::GitHub)) SDL_OpenURL(BuildNotesUrl(identity).c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", BuildNotesUrl(identity).c_str());
        EndCard();
    }

    Options options_;
    fs::path base_;
    std::string font_path_;
    bool capture_ = false;
    UiMetrics metrics_{};
    std::optional<ResolvedLaunch> frontend_launch_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* header_back_ = nullptr;
    SDL_Texture* header_front_ = nullptr;
    SDL_Texture* header_strokes_ = nullptr;
    // The Recharged logo, largest copy first, each half the one before.
    struct LogoLevel
    {
        SDL_Texture* texture;
        float width, height;
    };
    std::vector<LogoLevel> logo_;
    std::vector<LogoLevel> logo_sizzle_; // the logo with sparks, the same sizes
    float logo_aspect_ = 1.0f;
    struct SizzleState
    {
        std::mt19937 rng{std::random_device{}()};
        double start = 0, length = 0, next = 1.0, flicker_until = 0;
        float flicker = 0;
    } sizzle_;
    SDL_Texture* aurora_logo_ = nullptr;
    float aurora_logo_width_ = 1, aurora_logo_height_ = 1;
    SDL_Texture* flags_ = nullptr; // assets/flags/flags.png
    SDL_Texture* ranks_ = nullptr; // assets/ranks/ranks.png
    int stadiums_frame_ = -2;        // the last frame StadiumsCard was drawn in
    std::uint64_t titles_asked_ = 0; // the sign-in (Status::sign_ins) whose titles were asked, plus one
    // The titles' glows (DrawLabelGlowing) and their textures.
    std::unique_ptr<ui::TextGlows> title_glows_;
    std::vector<SDL_Texture*> glow_textures_;
    // The open gamepads, and how many of them the game numbers and where the
    // GameCube adapter ones are (RefreshGamepad).
    std::vector<SDL_Gamepad*> pads_;
    int numbered_gamepads_ = 0;
    platform::GameCubePorts gamecube_ports_{};
    // Keyboard and gamepad focus (#147, KeepNavFocus): the D-pad direction
    // the left stick presses (left, right, up, down; -1 none), the Play
    // button and each page's sidebar row as drawn this frame (no ID: not
    // drawn), the page whose contents were drawn (this frame, the last), the
    // ##page child, whether Right from a sidebar row may enter the page, the
    // row LB/RB moved the focus to (until when it follows the group's
    // unfolding), the item active last frame, and whether the start is over.
    int stick_direction_ = -1;
    NavTarget nav_play_;
    NavTarget nav_rows_[PageCount];
    int nav_drawn_page_ = -1;
    int nav_page_ = -1;
    ImGuiWindow* nav_page_window_ = nullptr;
    ImGuiWindow* nav_scrolled_ = nullptr;
    ImGuiWindow* nav_window_ = nullptr;
    bool nav_enter_ = false;
    ImGuiID nav_follow_ = 0;
    double nav_follow_until_ = 0.0;
    ImGuiID nav_last_active_ = 0;
    bool nav_cancel_taken_ = false;
    bool nav_dialog_ = false;
    ImGuiID nav_home_ = 0;
    bool nav_started_ = false;
    // Wii Remote / DolphinBar detection for the Play page (its own thread).
    std::unique_ptr<platform::WiimoteHidProbeThread> wii_probes_;
    platform::WiimoteHidStatus wii_status_{};
    // The player each connected remote shows on its lights (-1: none).
    std::map<std::string, int> remote_players_;
    std::unique_ptr<platform::WiimotePlayerLights> remote_lights_;
    std::set<std::string> wii_held_; // remotes kept through one missed status answer
    bool wii_known_ = false;
    Uint64 wii_next_probe_ns_ = 0;
    float header_width_ = 1920;
    float header_height_ = 620;
    SDL_FRect hero_{};
    bool hero_visible_ = false;
    float hero_time_ = 0; // seconds into the header's entrance
    bool hero_shown_ = false; // drawn in the frame before
    bool window_ui_ready_ = false;
    bool renderer_ui_ready_ = false;
    ConfigFile file_;
    Settings draft_;
    bool config_ok_ = false;
    bool dirty_ = false;
    bool play_prompt_ = false;
    // Play pressed while the online sign-in was still on its way (StartWaitsForSignIn).
    std::optional<std::chrono::steady_clock::time_point> start_after_sign_in_;
    static constexpr std::chrono::seconds kSignInWait{6};
    bool competitive_go_ = false;
    std::int64_t competitive_started_go_ = 0; // GoKey of the set's go this launcher started the game for
    NoticeKind notice_kind_ = NoticeKind::Info;
    std::string notice_;
    // Why the game could not show what it was started for (DrawNotShown).
    std::string not_shown_;
    int page_ = PagePlay;
    int group_page_[std::size(kNavGroups)] = {PageOnlineSettings, PageGraphics}; // the page each group's row opens
    bool close_requested_ = false;
    bool region_prompt_ = false;
    DiscCheck check_;
    // The PC's languages, for Automatic (read once).
    std::vector<std::string> pc_languages_ = mscharged::platform::PcLanguages();
    // Recharged's own texts: the menu language they are in (LoadTexts), and
    // the languages assets/lang has.
    std::optional<std::string> texts_language_;
    std::vector<texts::LanguageChoice> menu_languages_;
    BackgroundJob<DiscCheck> disc_check_; // the chosen image's check
    // An image chosen with Browse, a drop or Locate, checked before it is pinned.
    BackgroundJob<DiscCheck> candidate_;
    DiscInfo region_prompt_info_{};
    Uint64 missing_probe_ = 0, folders_probe_ = 0;
    // The image library (#65): the last finished scan and the running one.
    fs::path library_data_;
    ImageCache image_cache_;
    std::vector<LibraryImage> library_;
    std::vector<LibraryFolder> library_folders_, library_scan_folders_;
    std::vector<bool> library_available_;
    std::size_t library_other_games_ = 0;
    std::vector<fs::path> library_strikers_; // Super Mario Strikers images of the game folder
    bool library_limited_ = false;
    std::string scanned_folder_; // the game folder setting of the last scan
    bool scanned_subfolders_ = true;
    BackgroundJob<LibraryScan> library_scan_;
    std::shared_ptr<ScanProgress> library_progress_;
    bool library_rescan_ = false;
    // Who chooses an image when the next scan is done, if nothing is chosen then.
    enum class AutoChoice { None, FirstStart, NewFolder };
    AutoChoice autochoose_ = AutoChoice::None;
    LibrarySort library_sort_ = LibrarySort::Release;
    bool library_descending_ = false;
    std::map<std::string, SDL_Texture*> banners_; // by disc ID
    std::set<std::string> banner_failures_, banner_missing_;
    // The background search for a disc image when none is chosen.
    BackgroundJob<launcher::DiscSearchResult> search_;
    // The PC's graphics cards (Advanced -> Graphics card), listed once at start.
    BackgroundJob<std::vector<platform::GraphicsCard>> graphics_cards_scan_;
    std::vector<platform::GraphicsCard> graphics_cards_;
    std::string search_from_, search_folder_from_; // the disc and game folder settings when the search began
    std::vector<std::string> displays_;
    std::vector<SDL_DisplayID> display_ids_;
    std::shared_ptr<DialogResult> dialog_ = std::make_shared<DialogResult>();
    std::shared_ptr<DialogResult> folder_dialog_ = std::make_shared<DialogResult>();
    FolderPurpose folder_purpose_ = FolderPurpose::SaveFolder;
    // The texture packs folder's packs (Gameplay -> Mods), read in the background.
    TexturePackLibrary pack_library_; // the Extras page's texture packs
    // The pack the WFC server offers there, and its dialog.
    TexturePackDownload pack_download_{[](const std::string& line) { platform::SessionLogLine(line); }};
    fs::path pack_save_folder_; // for the file alone; empty: Downloads
    int pack_goal_ = 0;         // the dialog's choice: 0 installs, 1 only downloads
    bool pack_page_open_ = false, pack_installed_ = false;
    bool open_pack_dialog_ = false, close_pack_dialog_ = false;
    bool download_prompt_ = false, play_over_download_ = false; // Play during the download
    fs::path import_source_;
    ImportKind import_kind_ = ImportKind::Save;
    bool import_prompt_ = false;
    // The Miis' heads (MiiFaces), and whether the game image's parts failed
    // when last seen (logged once).
    std::unique_ptr<MiiFaces> mii_faces_;
    bool mii_faces_failed_ = false;
    // The Miis of the save folder in use and the times of their files when read.
    fs::path miis_folder_;
    std::vector<fs::file_time_type> miis_times_;
    Uint64 miis_checked_ = 0; // SDL ticks of the last look at the Mii files' times
    mscharged::platform::MiiDatabaseStatus miis_;
    // The Online player profile page's Create (signed out) or Finish (a
    // profile a Discord sign-in made): the name, the new Mii's colour and face
    // (rolled from `seed`, or edited; its create ID counts from `created`
    // until it is made), the Mii of this computer taken instead (the new one
    // once made), and the Create or Save on its way (`serial`: the profile's
    // changes counted before Save). `typed_at`: when the name was last typed
    // (SDL ticks), `asked_name` the name last asked about.
    struct ProfileMaker
    {
        bool open = false;
        bool finish = false;
        std::string name;
        int color = 0;
        std::uint32_t seed = 0;
        platform::mii::MiiFace face;
        std::int64_t created = 0;
        std::optional<std::array<unsigned char, 8>> chosen;
        bool creating = false, saving = false, tried = false;
        std::uint64_t serial = 0;
        Uint64 typed_at = 0;
        std::string asked_name;
    };
    ProfileMaker maker_;
    // The Mii editor (MiiEditorPage): whether it is open and on which page,
    // what it edits (Play with a Mii's new Mii, or one of this computer's:
    // `add` for the player's own Mii not made here yet, `name_locked` for a
    // Discord player's, named after their Discord name), the Mii as opened,
    // the face and name being edited, the steps Undo takes back (a step per
    // value changed, a slider's drag one step), the section and expression
    // shown, and the head shown until the edited one is drawn.
    struct MiiEditor
    {
        enum class Target { Maker, Database };
        struct Step
        {
            platform::mii::MiiFace face;
            std::string name;
        };
        bool open = false;
        int page = 0;
        Target target = Target::Maker;
        // The Mii database the edited Mii came from (Target::Database): Save
        // writes it there, also when another image or save folder was chosen
        // meanwhile.
        fs::path folder;
        std::optional<mscharged::platform::SaveTitle> title;
        std::string record;
        bool add = false, name_locked = false;
        platform::mii::MiiFace face, original_face;
        std::string name, original_name;
        std::vector<Step> undo;
        std::string gesture;
        bool released = true;
        int section = 0, section_shown = -1;
        int expression = 0;
        platform::mii::MiiFace shown;
        int shown_expression = 0;
        bool has_shown = false;
    };
    MiiEditor mii_editor_;
    unsigned mii_editor_frames_ = 0; // frames the editor was drawn in (the smoke test tells)
    bool page_scroll_top_ = false; // the page shown from its top next frame
    bool sign_out_prompt_ = false;
    // The sign-ins and restore answers already acted on (UpdateSignIns,
    // UpdateRestore), and the Mii whose Continue signs in.
    std::uint64_t seen_sign_ins_ = 0, seen_restore_ = 0;
    std::optional<std::array<unsigned char, 8>> continuing_;
    // Renaming the profile: the row's edit (open, its text), and the name
    // asked for while it is on its way (`rename_serial_`: the profile's
    // changes counted before).
    bool profile_renaming_ = false;
    std::string rename_text_, renaming_to_;
    std::uint64_t rename_serial_ = 0;
    // Import (DrawProfileImport, then for a signed-in player
    // DrawImportedProfiles: the imported Miis to take a profile from, and the
    // Mii whose profile goes into this one).
    bool profile_import_prompt_ = false, imported_prompt_ = false, disconnect_prompt_ = false;
    std::vector<platform::InstalledMii> imported_miis_;
    std::optional<std::array<unsigned char, 8>> taking_over_;
    std::uint64_t take_over_serial_ = 0;
    std::string discord_choice_seen_; // the Discord choice (its takeover) asked already
    bool show_all_back_ = false;      // Welcome back lists all its profiles
    bool signing_out_ = false; // Sign out pressed, the service not signed out yet
    // The profiles that signed in here (platform::KnownProfile), read once;
    // the status serial they were last brought up to date at.
    std::vector<platform::KnownProfile> known_profiles_;
    bool known_profiles_read_ = false;
    std::uint64_t known_profiles_serial_ = 0;
    bool preview_applied_ = false; // a development capture's made-up Mii state, set once
    // The Mii made from a Discord account (PlayerOwnMii), for its key and name.
    std::string keyed_mii_for_, keyed_mii_record_;
    // The Teams page: the captain shown, the slot whose menu is open, and the
    // lineups read from the save folder.
    int lineup_captain_ = 0;
    int lineup_slot_ = -1;
    fs::path lineups_folder_;
    fs::file_time_type lineups_time_;
    mscharged::platform::SidekickSaveStatus lineups_;
    // The save folder whose game save the Teams or Matches page backed up this session.
    fs::path save_backed_up_;
    // The Matches page: the presets and their folder, the match settings read
    // from the save folder, the preset being edited and the one whose Delete
    // asks for a second click.
    fs::path presets_folder_;
    fs::file_time_type presets_time_;
    launcher::MatchPresetList presets_;
    bool presets_loaded_ = false;
    std::optional<launcher::MatchPreset> preset_edit_;
    int preset_delete_ = -1;
    // The WFC server's count of players online (top bar of the Play page).
    std::unique_ptr<PlayersOnline> players_online_;
    std::optional<PlayersOnline::Count> online_count_;
    // The games anyone may watch live (the Live page and its icon).
    std::unique_ptr<LiveGames> live_games_;
    std::string live_server_; // the server live_games_ asks
    LiveGames::State live_state_;
    bool live_captured_ = false;     // a development capture's list was read
    // The server's message for the Play page, and its Markdown's blocks.
    std::unique_ptr<ServerMessageFetch> server_message_fetch_;
    std::optional<ServerMessage> server_message_;
    std::vector<NoteBlock> server_message_blocks_;
    float message_height_ = 0.0f; // the message's height last frame, for the Play page's layout
    // Update check and installation (#50).
    std::unique_ptr<UpdateService> updates_;
    // With RecompLauncher: the check for online play (CheckOnlineGate), when
    // it began, and whether the player was told what it found.
    std::unique_ptr<OnlineGate> online_gate_;
    std::int64_t online_gate_at_ = 0;
    bool online_gate_told_ = false;
    // Competitive play: the service, what it showed last, the sign-in page
    // opened last and the last failure told.
    std::unique_ptr<CompetitiveService> competitive_;
    CompetitiveService::Status competitive_status_;
    std::uint64_t competitive_opened_ = 0, competitive_errors_ = 0;
    // The Discord friends (after the service: it goes first), what they
    // showed last, the friends whose players were asked for and the last
    // failure told.
    std::unique_ptr<DiscordFriends> discord_friends_;
    std::int64_t watched_match_ = 0;    // the open set, told when it ends without a result
    bool watched_invite_ = false;       // it was still a challenge when last seen
    std::int64_t alerted_ = 0;          // the last chime: a challenge's id * 2, or a go's GoKey * 2 + 1
    // The RANKED queue here: the longest waiter whose flyout was hidden and
    // the one last chimed for (their since, by the server's clock), the news
    // told, the offer chimed for, and a game start asked (ACCEPT, PLAY WHILE
    // YOU WAIT) that waits for the service's answer.
    std::int64_t queue_hidden_ = 0, queue_chimed_ = 0;
    std::uint64_t queue_ends_ = 0, queue_errors_ = 0;
    bool queue_offer_chimed_ = false;
    int queue_start_ = 0; // 1: PLAY WHILE YOU WAIT, 2: TAKE IT or ACCEPT
    // The same for someone in the game's own RANKED search (their since):
    // hidden, chimed for; its TAKE IT, the game to start once out of the
    // queue, and that start, which goes to RANKED (Start).
    std::int64_t searcher_hidden_ = 0, searcher_chimed_ = 0;
    bool searcher_start_ = false, start_ranked_ = false;
    // The player took the queue's match with TAKE IT (the game asks them on
    // the connection's screen only on a poor connection); else the offer was
    // accepted for them.
    bool queue_took_ = false;
    // This frame the Play page shows the player's search over its Play button
    // (DrawRankedSlot), so the flyout leaves it out; a development capture's
    // made-up queue ("preview-queue...") shows although captures stay offline.
    bool queue_in_place_ = false, queue_preview_ = false;
    float bottom_bar_ = 0.0f; // the bottom bar's height this frame
    std::int64_t countdown_go_ = 0;     // the go counting down (GoKey), and when the game starts (SDL ticks)
    std::uint64_t countdown_end_ = 0;
    std::string set_blocker_;           // why this computer can't play a set now (SetBlocker), or empty
    // The challenge dialog: the challenge declined (it does not come back),
    // the one accepted here and the last failure before its Accept, and why
    // the set's game could not start.
    std::int64_t challenge_declined_ = 0, challenge_accepted_ = 0;
    // The stadium the player picks for a rematch that is their turn, and its set.
    std::int64_t challenge_stadium_for_ = 0;
    std::string challenge_stadium_;
    std::uint64_t challenge_errors_ = 0;
    std::string set_start_error_;
    std::optional<platform::AlertSound> alert_sound_;
    std::optional<platform::DiscordPresence> set_presence_; // the Discord status of a waiting set
    DiscordFriends::Status discord_status_;
    // The Discord friends' ids the service looks up (the game's online panel
    // gets them too).
    std::vector<std::string> discord_asked_;
    std::uint64_t discord_errors_ = 0;
    std::string test_player_name_;
    UpdateService::Status update_;
    bool update_dialog_ = false, update_capture_dialog_ = false, update_capture_install_ = false, restart_ = false;
    bool update_preview_ = false;
    // Enforced updates (launcher/online_gate.h): the installation the launcher
    // started by itself, and the box that says when one did not work out.
    bool enforced_install_ = false, update_problem_open_ = false, update_problem_online_ = false;
    UpdateProblem update_problem_ = UpdateProblem::None;
    std::string update_problem_reason_;
    UpdatePrompt update_prompt_ = UpdatePrompt::None;
    // The Test menu: open it next frame; whether it was open, closed with a
    // choice, and when it closed.
    bool test_menu_ = false, test_menu_open_ = false, test_menu_chose_ = false;
    bool show_hidden_tests_ = false; // Ctrl+click on Test: also hidden test builds, this run only
    double test_menu_closed_ = -1.0;
    // The update choice before a switch that is not settled yet (BeginSwitch).
    struct UpdateChoice
    {
        std::string channel;
        int test_build = 0;
    };
    std::optional<UpdateChoice> switch_from_;
    std::string notes_source_;
    std::vector<NoteBlock> notes_;
    // The welcome guide (assets/launcher/welcome.md), and whether it is to open.
    std::string welcome_title_;
    std::vector<NoteBlock> welcome_;
    bool welcome_pending_ = false;
};
}

int main(int argc, char** argv)
{
    // The log window's own process (Advanced > Log window).
    if (mscharged::platform::IsLogWindowProcess(argc, argv)) return mscharged::platform::RunLogWindow(argc, argv);
#ifdef MSCHARGED_WINDOWS_GAME_MODULE_BASE
    // The game module's place below 2 GB, before the launcher's and the game's
    // graphics allocate into the low addresses (#98). 32 MiB is several times
    // the modules' image size.
    mscharged::platform::HoldNativeModuleBase(MSCHARGED_WINDOWS_GAME_MODULE_BASE, 32u << 20);
#endif
    mscharged::platform::ConnectStandardStreams();
    Options options;
    SetAppName();
#ifdef __APPLE__
    if (int code = 0; mscharged::platform::LeaveAppTranslocation(code)) return code;
#endif
    try
    {
    for (int i = 1; i < argc; ++i)
    {
        if (ParseLaunchOption(argc, argv, i, options.launch)) continue;
        const std::string arg = argv[i];
        if (arg == "--version")
        {
            std::cout << "Recharged " << mscharged::build::version << " (" << MSCHARGED_BUILD_CONFIG;
#ifdef MSCHARGED_HAS_ORIGINAL_FRONTEND
            std::cout << "; original frontend runtime)\n";
#else
            std::cout << "; launcher)\n";
#endif
            std::cout << DescribeBuild(CurrentBuild()) << '\n';
            return 0;
        }
        if (arg == "--help")
        {
            std::cout << "Usage: recharged [launch settings] [--play] [--launcher] [--version]\n"
                      << LaunchOptionsHelp <<
                         "Supplying --disc/--disk starts the original game runtime directly when included in this build.\n"
                         "--play starts it with the image chosen in the launcher (the launcher opens without one).\n"
                         "--non-interactive makes that run a startup diagnostic: it ends once its first frame is captured,\n"
                         "or fails after 90 s.\n"
                         "Use --launcher to open settings; launcher checks and explicit runtime modes keep their selected mode.\n"
                         "Development checks: --smoke-test | --screenshot FILE [--page play|online-settings|rules|sidekicks|game|"
                         "graphics|controls|extras|advanced|live|replays|about]\n";
#ifdef MSCHARGED_HAS_GAME_STARTUP
            std::cout << "Original startup prototype: --experimental-startup [--config FILE] (not playable)\n";
#endif
#ifdef MSCHARGED_HAS_ORIGINAL_FRONTEND
            std::cout << "Original Boot/Intro test: --experimental-frontend [--disk FILE] [--window] (startup and game sound incomplete)\n";
#endif
#ifdef MSCHARGED_HAS_ORIGINAL_SH_MENUS
            std::cout << "Original Options test: --experimental-options [--disk FILE] [--window] (source task diagnostic)\n";
#endif
#ifdef MSCHARGED_HAS_SCENE_PREVIEW
            std::cout << "Static Wii asset preview: --experimental-scene [--config FILE] [--frames N [--frame-timeout SECONDS]]\n"
                         "                        [--model /DISC/PATH.rlg] [--textures /DISC/PATH.rlt] [--model-id HEX]\n"
                         "                        [--world /DISC/gameworld.tmp.zlib --model-id HEX]\n"
                         "                        [--world /DISC/gameworld.tmp.zlib --world-res /DISC/gameworld.res.zlib\n"
                         "                         --object-id HEX ...] [--no-world-culling] (selected static objects)\n"
                         "                        [--frontend-world] (available static frontend objects; no menu)\n"
                         "                        [--frontend-layout /Art/fe/SCENE.fen] (stored text inspection)\n"
                         "                        [--frontend-frame /Art/fe/SCENE.fen [--frontend-slide NAME]] (static image/text layout)\n"
                         "                        [--frontend-images main|ingame|boot] (image bundle context; default main)\n"
                         "                        [--frontend-animate] (authored timeline; pause/reset in preview)\n"
                         "                        [--frontend-pointer Layer/Item] (rendered bounds/input inspection; no menu action)\n"
                         "                        [--frontend-boot] (retail boot screen; stops at unavailable services)\n"
                         "                        [--frontend-title] (original Title to Main; Intro/full startup pending)\n"
                         "                        [--frontend-main] (Main/Options/Audio/Visual/Credits; full startup pending)\n"
                         "                        [--frontend-options] (open Options directly)\n"
                         "                        [--character-shock] (original Bowser skin and FE animation)\n"
                         "                        [--particles] (authored emitter groups; pause/reset in preview)\n"
                         "                        [--camera /DISC/camera.cam | --debug-camera]\n"
                         "                        [--nis-primary /DISC/primary.nis --nis-secondary /DISC/secondary.nis]\n"
                         "                        [--pip-expand SECONDS] (camera-only PIP; no NIS actors)\n"
                         "                        [--unlit] [--shadow-textures /DISC/PATH.rlt --shadow-id HEX]\n";
#endif
            return 0;
        }
        if (arg == "--smoke-test") options.smoke_test = true;
        else if (arg == "--launcher") options.launcher = true;
        else if (arg == "--play") options.play = true;
        else if (arg == "--experimental-startup") options.experimental_startup = true;
        else if (arg == "--experimental-scene") options.experimental_scene = true;
        else if (arg == "--experimental-frontend") options.experimental_frontend = true;
        else if (arg == "--experimental-options") options.experimental_options = true;
        else if (arg == "--native-send" || arg == "--diagnostic-frame" || arg == "--resize-check"
                 || arg == "--non-interactive") options.frame_arguments = true;
        else if (arg == "--frontend-world") { options.scene_arguments = true; options.scene.frontend_world = true; }
        else if (arg == "--frontend-animate") { options.scene_arguments = true; options.scene.frontend_animate = true; }
        else if (arg == "--frontend-boot") { options.scene_arguments = true; options.scene.frontend_boot = true; }
        else if (arg == "--frontend-title") { options.scene_arguments = true; options.scene.frontend_title = true; }
        else if (arg == "--frontend-main") { options.scene_arguments = true; options.scene.frontend_main = true; }
        else if (arg == "--frontend-options") { options.scene_arguments = true; options.scene.frontend_options = true; }
        else if (arg == "--character-shock") { options.scene_arguments = true; options.scene.character_shock = true; }
        else if (arg == "--particles") { options.scene_arguments = true; options.scene.particles = true; }
        else if (arg == "--no-world-culling") { options.scene_arguments = true; options.scene.no_world_culling = true; }
        else if (arg == "--debug-camera") { options.scene_arguments = true; options.scene.debug_camera = true; }
        else if (arg == "--unlit") { options.scene_arguments = true; options.scene.unlit = true; }
        else if ((arg == "--frames" || arg == "--frame-timeout" || arg == "--model" || arg == "--textures" || arg == "--model-id"
                  || arg == "--world" || arg == "--world-res" || arg == "--object-id"
                  || arg == "--nis-primary" || arg == "--nis-secondary" || arg == "--pip-expand"
                  || arg == "--frontend-frame" || arg == "--frontend-slide" || arg == "--frontend-images"
                  || arg == "--frontend-pointer"
                  || arg == "--camera" || arg == "--frontend-layout" || arg == "--shadow-textures" || arg == "--shadow-id") && i + 1 < argc)
        {
            options.scene_arguments = true;
            const std::string value = argv[++i];
            if (arg == "--model" || arg == "--textures") options.standalone_assets = true;
            if (arg == "--world") options.scene.world = value;
            else if (arg == "--world-res") options.scene.world_res = value;
            else if (arg == "--camera") options.scene.camera = value;
            else if (arg == "--nis-primary") options.scene.nis_primary = value;
            else if (arg == "--nis-secondary") options.scene.nis_secondary = value;
            else if (arg == "--pip-expand")
            {
                float seconds = 0;
                const auto parsed = FromCharsFloat(value.data(), value.data() + value.size(), seconds);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()
                    || !std::isfinite(seconds) || seconds <= 0 || seconds > 60)
                { std::cerr << "PIP expansion must be between 0 and 60 seconds (exclusive of zero).\n"; return 2; }
                options.scene.pip_expand = seconds;
            }
            else if (arg == "--frontend-layout") options.scene.frontend_layout = value;
            else if (arg == "--frontend-frame") options.scene.frontend_frame = value;
            else if (arg == "--frontend-slide") options.scene.frontend_slide = value;
            else if (arg == "--frontend-images") options.scene.frontend_images = value;
            else if (arg == "--frontend-pointer") options.scene.frontend_pointer = value;
            else if (arg == "--model") options.scene.model = value;
            else if (arg == "--textures") options.scene.textures = value;
            else if (arg == "--shadow-textures") options.scene.shadow_textures = value;
            else
            {
                std::uint32_t number = 0;
                std::string_view digits = value;
                const bool hex = arg == "--model-id" || arg == "--shadow-id" || arg == "--object-id";
                if (hex && (digits.size() >= 2 && digits.substr(0, 2) == "0x")) digits.remove_prefix(2);
                const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number, hex ? 16 : 10);
                if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size()
                    || (arg == "--frames" && (!number || number > 10000))
                    || (arg == "--frame-timeout" && (!number || number > 600)))
                { std::cerr << "Invalid " << arg << " value: " << value << '\n'; return 2; }
                if (arg == "--frames") options.scene.frames = number;
                else if (arg == "--frame-timeout") options.scene.frame_timeout = number;
                else if (arg == "--object-id")
                {
                    if (options.scene.object_ids.size() == 256)
                    { std::cerr << "World preview accepts at most 256 object IDs.\n"; return 2; }
                    options.scene.object_ids.push_back(number);
                }
                else if (arg == "--shadow-id") options.scene.shadow_id = number;
                else options.scene.model_id = number;
            }
        }
        else if ((arg == "--screenshot" || arg == "--page") && i + 1 < argc)
        {
            const std::string value = argv[++i];
            if (arg == "--screenshot") options.screenshot = PathFromUtf8(value);
            else
            {
                const auto it = std::find(std::begin(page_ids), std::end(page_ids), value);
                const auto old = std::find_if(std::begin(kOldPageIds), std::end(kOldPageIds),
                                              [&](const auto& page) { return value == page.first; });
                if (it == std::end(page_ids) && old == std::end(kOldPageIds))
                { std::cerr << "Unknown launcher page: " << value << '\n'; return 2; }
                options.page = it != std::end(page_ids) ? int(it - std::begin(page_ids)) : old->second;
                options.page_selected = true;
            }
        }
        else { std::cerr << "Unknown or incomplete argument: " << arg << ". Use --help.\n"; return 2; }
    }
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 2; }
    // A Watch link or a replay opened while Recharged is open plays there
    // ([replays] new_window); this program has nothing more to do then.
    if (HandedOver(options)) return 0;
    // logs/recharged.log for player runs (not the development smoke/screenshot checks).
    if (!options.smoke_test && options.screenshot.empty())
    {
        mscharged::platform::StartSessionLog(mscharged::build::version, argc, argv);
        mscharged::platform::SessionLogLine("Build: " + DescribeBuild(CurrentBuild()));
    }
    options.config = options.launch.config;
    unsigned runtime_modes = unsigned(options.experimental_startup)
        + unsigned(options.experimental_scene) + unsigned(options.experimental_frontend)
        + unsigned(options.experimental_options);
    const bool launcher_requested = options.launcher || options.smoke_test
        || !options.screenshot.empty() || options.page_selected;
    // --disc starts the game without the launcher. A replay without --disc
    // opens the launcher, which finds the image it was recorded with and
    // starts it.
    // --play (#147) starts the game with the settings' disc the same way; with
    // no usable disc set there it opens the launcher, which shows why. (A
    // replay still goes through the launcher: it finds the image it needs.)
    const bool play_argument = options.play && !launcher_requested;
    if (options.launch.replay) options.play = false;
    if (!runtime_modes && options.play && !options.launch.disc && !launcher_requested)
    {
        try
        {
            const char* base = SDL_GetBasePath();
            const auto launch = LoadLaunch(options.launch, base ? PathFromUtf8(base) : fs::path());
            std::error_code error;
            options.play = !launch.disc_path.empty() && fs::is_regular_file(launch.disc_path, error);
        }
        catch (const std::exception&)
        {
            options.play = false;
        }
    }
    if (!runtime_modes && (options.launch.disc || options.play) && !launcher_requested)
    {
        options.experimental_frontend = true;
        options.direct_game = true;
        runtime_modes = 1;
    }
    if (runtime_modes && (runtime_modes > 1 || launcher_requested))
    { std::cerr << "Select one runtime mode; --launcher and capture/smoke/page options select the launcher.\n"; return 2; }
    if (options.frame_arguments && !options.experimental_frontend && !options.experimental_options)
    { std::cerr << "Frame/resize options require --experimental-frontend or --experimental-options.\n"; return 2; }
    if (options.scene_arguments && !options.experimental_scene)
    { std::cerr << "Asset/frame options require --experimental-scene.\n"; return 2; }
    if (options.scene.frame_timeout && !options.scene.frames)
    { std::cerr << "--frame-timeout requires --frames.\n"; return 2; }
    if (options.scene.frontend_pointer && (!options.scene.frontend_frame || options.scene.frontend_pointer->empty()))
    { std::cerr << "--frontend-pointer requires --frontend-frame and a nonempty instance path.\n"; return 2; }
    if ((options.scene.frontend_title || options.scene.frontend_main || options.scene.frontend_options) && (options.standalone_assets || options.scene.model_id || options.scene.world
        || options.scene.world_res || !options.scene.object_ids.empty() || options.scene.frontend_world
        || options.scene.frontend_layout || options.scene.frontend_frame || options.scene.frontend_slide
        || options.scene.frontend_images || options.scene.frontend_pointer || options.scene.frontend_animate || options.scene.nis_primary
        || options.scene.nis_secondary || options.scene.pip_expand || options.scene.camera || options.scene.debug_camera
        || options.scene.shadow_id || options.scene.shadow_textures || options.scene.particles || options.scene.unlit
        || options.scene.no_world_culling || options.scene.character_shock || options.scene.frontend_boot
        || (unsigned(options.scene.frontend_title)+unsigned(options.scene.frontend_main)+unsigned(options.scene.frontend_options)>1)))
    { std::cerr << "Select one of --frontend-title, --frontend-main or --frontend-options with its own resources; use --frames, --frame-timeout or --config.\n"; return 2; }
    if (options.scene.frontend_boot && (options.standalone_assets || options.scene.model_id || options.scene.world
        || options.scene.world_res || !options.scene.object_ids.empty() || options.scene.frontend_world
        || options.scene.frontend_layout || options.scene.frontend_frame || options.scene.frontend_slide
        || options.scene.frontend_images || options.scene.frontend_pointer || options.scene.frontend_animate || options.scene.nis_primary
        || options.scene.nis_secondary || options.scene.pip_expand || options.scene.camera || options.scene.debug_camera
        || options.scene.shadow_id || options.scene.shadow_textures || options.scene.particles || options.scene.unlit
        || options.scene.no_world_culling || options.scene.character_shock))
    { std::cerr << "--frontend-boot selects its own retail scene and resources; use --frames, --frame-timeout or --config.\n"; return 2; }
    if (options.scene.character_shock && (options.standalone_assets || options.scene.model_id || options.scene.world
        || options.scene.world_res || !options.scene.object_ids.empty() || options.scene.frontend_world
        || options.scene.frontend_layout || options.scene.frontend_frame || options.scene.frontend_slide
        || options.scene.frontend_images || options.scene.frontend_pointer || options.scene.frontend_animate || options.scene.nis_primary
        || options.scene.nis_secondary || options.scene.pip_expand || options.scene.camera || options.scene.debug_camera
        || options.scene.shadow_id || options.scene.shadow_textures || options.scene.particles || options.scene.no_world_culling))
    { std::cerr << "--character-shock selects its own model, animation and camera; use --frames, --frame-timeout, --config or --unlit.\n"; return 2; }
    if (options.scene.nis_primary.has_value() != options.scene.nis_secondary.has_value()
        || (options.scene.pip_expand && !options.scene.nis_primary))
    { std::cerr << "PIP requires both --nis-primary and --nis-secondary.\n"; return 2; }
    if (options.scene.nis_primary && (options.scene.camera || options.scene.debug_camera || options.scene.shadow_id || options.scene.frontend_layout || options.scene.frontend_frame))
    { std::cerr << "PIP cannot be combined with other cameras, shadows or text inspection.\n"; return 2; }
    if (options.scene.frontend_layout && options.scene.debug_camera)
    { std::cerr << "--frontend-layout cannot be combined with --debug-camera; they use separate controls.\n"; return 2; }
    if ((options.scene.frontend_frame && options.scene.frontend_layout) || (options.scene.frontend_slide && !options.scene.frontend_frame))
    { std::cerr << "Select --frontend-frame or --frontend-layout; --frontend-slide requires --frontend-frame.\n"; return 2; }
    if (options.scene.frontend_images && (!options.scene.frontend_frame
        || (*options.scene.frontend_images != "main" && *options.scene.frontend_images != "ingame" && *options.scene.frontend_images != "boot")))
    { std::cerr << "--frontend-images requires --frontend-frame and main, ingame or boot.\n"; return 2; }
    if (options.scene.frontend_animate && !options.scene.frontend_frame)
    { std::cerr << "--frontend-animate requires --frontend-frame.\n"; return 2; }
    if (options.scene.particles && (options.scene.nis_primary || options.scene.shadow_id || options.scene.shadow_textures))
    { std::cerr << "--particles cannot be combined with PIP or shadow options.\n"; return 2; }
    if (options.scene.debug_camera && (options.scene.camera || options.scene.shadow_id || options.scene.shadow_textures))
    { std::cerr << "--debug-camera cannot be combined with --camera or shadow options.\n"; return 2; }
    if (options.scene.shadow_id.has_value() != options.scene.shadow_textures.has_value())
    { std::cerr << "--shadow-textures and --shadow-id must be supplied together.\n"; return 2; }
    if (options.scene.frontend_world && (options.scene.world || options.scene.world_res || !options.scene.object_ids.empty()
        || options.scene.model_id || options.scene.shadow_id || options.standalone_assets))
    { std::cerr << "--frontend-world cannot be combined with explicit model, world or shadow selections.\n"; return 2; }
    if (options.scene.world_res || !options.scene.object_ids.empty())
    {
        if (!options.scene.world || !options.scene.world_res || options.scene.object_ids.empty())
        { std::cerr << "World objects require --world, --world-res and at least one --object-id.\n"; return 2; }
        if (options.scene.model_id || options.scene.shadow_id || options.standalone_assets)
        { std::cerr << "World object selection cannot be combined with model or shadow lookup options.\n"; return 2; }
    }
    if (options.scene.no_world_culling && !options.scene.world_res && !options.scene.frontend_world)
    { std::cerr << "--no-world-culling requires a world object selection.\n"; return 2; }
    if (options.scene.world && !options.scene.model_id && !options.scene.world_res)
    { std::cerr << "--world requires an explicit --model-id.\n"; return 2; }
    if (options.scene.world && options.standalone_assets)
    { std::cerr << "Select --world or separate --model/--textures assets.\n"; return 2; }
    try
    {
        if (options.experimental_frontend || options.experimental_options)
        {
#ifdef MSCHARGED_HAS_ORIGINAL_FRONTEND
#ifndef MSCHARGED_HAS_ORIGINAL_SH_MENUS
            if(options.experimental_options) {
                std::cerr << "Original Options requires MSCHARGED_DIAGNOSTIC_FRONTEND_SH_MENUS=ON.\n";
                return 2;
            }
#endif
            std::vector<char*> arguments;
            for (int i = 0; i < argc; ++i)
                if (std::string_view(argv[i]) != "--experimental-frontend" &&
                    std::string_view(argv[i]) != "--experimental-options" && std::string_view(argv[i]) != "--play")
                    arguments.push_back(argv[i]);
            arguments.push_back(nullptr);
            return RunOriginalGame(static_cast<int>(arguments.size()) - 1, arguments.data(),
                nullptr, options.direct_game, options.experimental_options ?
                    OriginalMainScene::FrontendOptions : OriginalMainScene::FrontendSequence, GameTitle().c_str());
#else
            std::cerr << "Original game runtime is not included in this build. "
                         "A game-enabled build is required for direct disc startup; --launcher opens settings.\n";
            return 2;
#endif
        }
        if (options.experimental_scene)
        {
#ifdef MSCHARGED_HAS_SCENE_PREVIEW
            if (options.config.empty())
            {
                const char* base = SDL_GetBasePath();
                Require(base != nullptr, "Cannot locate the executable");
                options.config = DefaultConfig(PathFromUtf8(base));
            }
            options.launch.config = options.config;
            const auto launch = LoadLaunch(options.launch, options.config.parent_path());
            return RunScenePreview(argc, argv, options.config, options.scene, nullptr, &launch);
#else
            std::cerr << "Static asset preview is not in this build. Use cmake --workflow --preset scene.\n";
            return 2;
#endif
        }
        if (options.experimental_startup)
        {
#ifdef MSCHARGED_HAS_GAME_STARTUP
            if (options.config.empty())
            {
                const char* base = SDL_GetBasePath();
                Require(base != nullptr, "Cannot locate the executable");
                options.config = DefaultConfig(PathFromUtf8(base));
            }
            options.launch.config = options.config;
            return RunGameStartup(argc, argv, LoadLaunch(options.launch, options.config.parent_path()));
#else
            std::cerr << "Experimental startup is not in this build. Use cmake --workflow --preset startup.\n";
            return 2;
#endif
        }
        std::optional<ResolvedLaunch> frontend_launch;
        int result;
        fs::path restart, reopen;
        bool reopen_on = false;
        std::optional<int> done;
        // A replay on the command line (opening a .msc file): the launcher is
        // not opened again after it, as it would get that replay once more.
        const bool replay_argument = options.launch.replay.has_value();
        {
            Launcher launcher;
            result = launcher.Run(std::move(options));
            frontend_launch = launcher.FrontendLaunch();
            done = launcher.Done();
            if (launcher.RestartRequested()) restart = launcher.RestartExecutable();
            // A set's game always opens the launcher again, into its lobby;
            // otherwise as [launcher] reopen_after_game says (the game's
            // Settings can switch it while it runs). Not after --play, which
            // opened the launcher only to choose an image: opened again with
            // it, the launcher would start the game once more.
            else if (frontend_launch)
            {
                reopen = launcher.RestartExecutable();
                reopen_on = ((frontend_launch->settings.reopen_after_game && !play_argument)
                             || frontend_launch->start_competitive)
                    && !replay_argument;
            }
        } // Destroy the launcher/ImGui/SDL session before Aurora initializes.
        if (!restart.empty())
        {
            // An update replaced the program files: start the new launcher.
            mscharged::platform::EndSessionLog("restarting after an update");
            const std::string error = RestartLauncher(restart, argc, argv);
            if (error.empty()) return 0;
            mscharged::platform::ReportFatalError("The update is installed, but the launcher could not start again ("
                + error + "). Please start it again yourself.");
            return 1;
        }
        if (done)
        {
            mscharged::platform::ReopenLauncher("nothing to show, back to the game");
            return *done;
        }
        SetAppName();
#ifdef MSCHARGED_HAS_ORIGINAL_FRONTEND
        // [launcher] reopen_after_game: closing the game starts this launcher again.
        if (!reopen.empty()) mscharged::platform::ArmLauncherReopen(reopen, argc, argv, reopen_on);
        if (frontend_launch) return RunOriginalGame(argc, argv, &*frontend_launch, true,
            OriginalMainScene::FrontendSequence, GameTitle().c_str());
#endif
        return result;
    }
    catch (const std::exception& e)
    {
        mscharged::platform::ReportFatalError(std::string("Launcher failed: ") + e.what());
        return 1;
    }
}
