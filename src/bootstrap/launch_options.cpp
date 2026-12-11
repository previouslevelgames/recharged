#include "bootstrap/launch_options.h"
#include "bootstrap/watch_link.h"
#include "platform/path.h"
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <stdexcept>

namespace mscharged
{
namespace
{
int Dimension(std::string_view value)
{
    int result = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()
        || result < 1 || result > 16384)
        throw std::invalid_argument("Window size requires WIDTHxHEIGHT with dimensions between 1 and 16384");
    return result;
}

SettingSource Source(const ConfigFile& config, const char* key)
{
    return config.configured_keys.count(key) ? SettingSource::Config : SettingSource::Defaults;
}

void ValidateAspect(std::string_view value)
{
    if (value != "auto" && value != "4:3" && value != "16:9" && value != "stretch")
        throw std::invalid_argument("Aspect requires auto, 4:3, 16:9 or stretch");
}

void ValidateFrameRate(std::string_view value)
{
    if (!ParseFrameRate(value))
        throw std::invalid_argument("Frame rate requires original, display, unlimited or "
            + std::to_string(kMinFrameRate) + " to " + std::to_string(kMaxFrameRate) + " frames per second");
}
}

bool ParseLaunchOption(int argc, const char* const* argv, int& index, LaunchOptions& options)
{
    const std::string_view token = argv[index];
    if (token == "--window") { options.fullscreen = false; return true; }
    if (token == "--fullscreen") { options.fullscreen = true; return true; }
    if (token == "--no-tweaks") { options.no_tweaks = true; return true; }
    // A watch link (the WFC server's Watch button): its ticket, as a file in
    // the temporary folder, plays like a replay file.
    if (IsWatchLink(token))
    {
        std::string error;
        const auto ticket = WriteWatchLinkTicket(token, std::filesystem::temp_directory_path(), error);
        if (ticket.empty()) throw std::invalid_argument(error);
        options.replay = ticket;
        return true;
    }
    // A replay file alone, as opening it with Recharged passes it.
    if (token.size() > 4 && token.substr(0, 1) != "-")
    {
        auto extension = std::string(token.substr(token.size() - 4));
        for (auto& c : extension) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (extension == ".msc") { options.replay = PathFromUtf8(token); return true; }
    }
    const auto equals = token.find('=');
    const auto argument = token.substr(0, equals);
    if (argument != "--config" && argument != "--disc" && argument != "--disk"
        && argument != "--size" && argument != "--aspect" && argument != "--frame-rate" && argument != "--replay")
        return false;
    std::string_view value;
    if (equals != std::string_view::npos)
        value = token.substr(equals + 1);
    else
    {
        if (index + 1 >= argc || std::string_view(argv[index + 1]).substr(0, 2) == "--")
            throw std::invalid_argument(std::string(argument) + " requires a value");
        value = argv[++index];
    }
    if (value.empty())
        throw std::invalid_argument(std::string(argument) + " requires a value");
    if (argument == "--config") { options.config = PathFromUtf8(value); options.explicit_config = true; }
    else if (argument == "--disc" || argument == "--disk") options.disc = PathFromUtf8(value);
    else if (argument == "--replay") options.replay = PathFromUtf8(value);
    else if (argument == "--aspect") { ValidateAspect(value); options.aspect = value; }
    else if (argument == "--frame-rate") { ValidateFrameRate(value); options.frame_rate = value; }
    else
    {
        const auto separator = value.find('x');
        if (separator == std::string_view::npos)
            throw std::invalid_argument("Window size requires WIDTHxHEIGHT");
        options.size = WindowSize{Dimension(value.substr(0, separator)), Dimension(value.substr(separator + 1))};
    }
    return true;
}

std::filesystem::path DefaultConfigPath(const std::filesystem::path& executable_directory)
{
    namespace fs = std::filesystem;
    // A folder from before the rename (#64) has mscharged.ini: its settings are
    // copied, so that older builds started from the same folder keep theirs.
    const auto adopt = [](const fs::path& config) {
        std::error_code error;
        const fs::path old = config.parent_path() / "mscharged.ini";
        if (fs::exists(config, error) || !fs::exists(old, error)) return config;
        fs::copy_file(old, config, error);
        return error ? old : config;
    };
#if defined(MSCHARGED_PLATFORM_IOS)
    // Never inside the read-only app, which holds recharged.ini.example.
    return UserFolder(executable_directory) / "recharged.ini";
#endif
    if (fs::exists("recharged.ini") || fs::exists("mscharged.ini")) return adopt(fs::absolute("recharged.ini"));
    for (auto directory = executable_directory; !directory.empty(); directory = directory.parent_path())
    {
        if (fs::exists(directory / "recharged.ini.example") || fs::exists(directory / "mscharged.ini.example"))
            return adopt(directory / "recharged.ini");
        if (directory == directory.parent_path()) break;
    }
    return adopt(executable_directory / "recharged.ini");
}

ResolvedLaunch ResolveLaunch(const ConfigFile& config, const LaunchOptions& options,
    const Settings* launcher_settings, const std::filesystem::path& working_directory)
{
    ResolvedLaunch result;
    result.config = config; // Keep original contents/settings for explicit SaveConfig callers.
    result.settings = launcher_settings ? *launcher_settings : config.settings;
    result.disc_source = Source(config, "game.disc");
    result.width_source = Source(config, "display.width");
    result.height_source = Source(config, "display.height");
    result.fullscreen_source = Source(config, "display.fullscreen");
    result.aspect_source = Source(config, "display.aspect");
    result.frame_rate_source = Source(config, "display.frame_rate");
    for (const auto& info : kGameTweaks)
        if (Source(config, ("gameplay." + std::string(info.key)).c_str()) == SettingSource::Config)
            result.tweaks_source = SettingSource::Config;
    if (launcher_settings)
    {
        if (launcher_settings->disc != config.settings.disc) result.disc_source = SettingSource::Launcher;
        if (launcher_settings->width != config.settings.width) result.width_source = SettingSource::Launcher;
        if (launcher_settings->height != config.settings.height) result.height_source = SettingSource::Launcher;
        if (launcher_settings->fullscreen != config.settings.fullscreen) result.fullscreen_source = SettingSource::Launcher;
        if (launcher_settings->aspect != config.settings.aspect) result.aspect_source = SettingSource::Launcher;
        if (launcher_settings->frame_rate != config.settings.frame_rate)
            result.frame_rate_source = SettingSource::Launcher;
        if (launcher_settings->tweaks != config.settings.tweaks) result.tweaks_source = SettingSource::Launcher;
    }
    if (options.disc)
    {
        if (options.disc->empty()) throw std::invalid_argument("Command-line disc path is empty");
        result.disc_path = options.disc->is_absolute() ? *options.disc : working_directory / *options.disc;
        result.disc_path = std::filesystem::absolute(result.disc_path).lexically_normal();
        result.settings.disc = PathUtf8(result.disc_path);
        result.disc_source = SettingSource::CommandLine;
    }
    else if (!result.settings.disc.empty())
        result.disc_path = ResolveDiscPath(result.settings, config.path).lexically_normal();
    if (options.size)
    {
        if (options.size->width < 1 || options.size->width > 16384
            || options.size->height < 1 || options.size->height > 16384)
            throw std::invalid_argument("Window dimensions must be between 1 and 16384");
        result.settings.width = options.size->width; result.settings.height = options.size->height;
        result.width_source = result.height_source = SettingSource::CommandLine;
    }
    if (options.fullscreen)
    {
        result.settings.fullscreen = *options.fullscreen;
        result.fullscreen_source = SettingSource::CommandLine;
    }
    if (options.aspect)
    {
        ValidateAspect(*options.aspect);
        result.settings.aspect = *options.aspect;
        result.aspect_source = SettingSource::CommandLine;
    }
    if (options.frame_rate)
    {
        ValidateFrameRate(*options.frame_rate);
        result.settings.frame_rate = *options.frame_rate;
        result.frame_rate_source = SettingSource::CommandLine;
    }
    if (options.no_tweaks)
    {
        result.settings.tweaks = {};
        result.tweaks_source = SettingSource::CommandLine;
    }
    if (options.replay)
    {
        if (options.replay->empty()) throw std::invalid_argument("Command-line replay path is empty");
        result.replay_path = options.replay->is_absolute() ? *options.replay : working_directory / *options.replay;
        result.replay_path = std::filesystem::absolute(result.replay_path).lexically_normal();
    }
    // Performance mode keeps the chosen 3D render size: 640x448 looks too coarse
    // on today's displays (issue #55 asks for lighter effects, not a lower size).
    if (result.settings.performance_mode) result.settings.antialiasing = "off";
    return result;
}

ResolvedLaunch LoadLaunch(const LaunchOptions& options, const std::filesystem::path& executable_directory)
{
    const auto path = options.config.empty() ? DefaultConfigPath(executable_directory) : options.config;
    return ResolveLaunch(LoadConfig(path, !options.explicit_config), options);
}

bool UnderGamescope()
{
    const char* display = std::getenv("GAMESCOPE_WAYLAND_DISPLAY");
    return display && *display;
}

void ApplyGameModeDisplay(ResolvedLaunch& launch, bool game_mode)
{
    if (!game_mode || launch.fullscreen_source == SettingSource::CommandLine) return;
    launch.settings.fullscreen = true;
    launch.fullscreen_source = SettingSource::GameMode;
}

const char* SettingSourceName(SettingSource source)
{
    switch (source)
    {
    case SettingSource::Defaults: return "defaults";
    case SettingSource::Config: return "INI";
    case SettingSource::Launcher: return "launcher";
    case SettingSource::CommandLine: return "command line";
    case SettingSource::GameMode: return "Steam Game Mode";
    }
    return "unknown";
}

std::string DescribeLaunch(const ResolvedLaunch& launch)
{
    return "Disc: " + PathUtf8(launch.disc_path) + " (" + SettingSourceName(launch.disc_source)
        + "); window: " + std::to_string(launch.settings.width) + "x" + std::to_string(launch.settings.height)
        + " (" + SettingSourceName(launch.width_source) + "/" + SettingSourceName(launch.height_source)
        + "), " + (launch.settings.fullscreen ? "fullscreen" : "windowed")
        + " (" + SettingSourceName(launch.fullscreen_source) + "); aspect: "
        + launch.settings.aspect + " (" + SettingSourceName(launch.aspect_source) + "); frame rate: "
        + launch.settings.frame_rate + " (" + SettingSourceName(launch.frame_rate_source) + "); tweaks: "
        + DescribeGameTweaks(launch.settings.GameTweakMask()) + " (" + SettingSourceName(launch.tweaks_source)
        + "); performance mode: " + (launch.settings.performance_mode ? "on" : "off")
        + "; sound levels: " + DescribeSoundVolumes(launch.settings.sound_volumes);
}
}
