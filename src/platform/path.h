#pragma once

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>

namespace mscharged
{
inline std::string PathUtf8(const std::filesystem::path& path)
{
    const auto value = path.u8string();
    return {value.begin(), value.end()}; // Handles char and C++20 char8_t.
}

inline std::filesystem::path PathFromUtf8(std::string_view value)
{
#ifdef __SWITCH__
    // libnx names paths on the SD card sdmc:/..., which std::filesystem takes for
    // relative paths: absolute() puts the working folder in front of them again.
    // The card is the default device, so the path without its name is the same file.
    if (value.substr(0, 6) == "sdmc:/") value.remove_prefix(5);
#endif
#ifdef __cpp_char8_t
    return std::filesystem::path(std::u8string(value.begin(), value.end()));
#else
    return std::filesystem::u8path(value.begin(), value.end());
#endif
}

// A file's or folder's address, for SDL_OpenURL.
inline std::string FileUrl(const std::filesystem::path& path)
{
    std::string generic = PathUtf8(std::filesystem::absolute(path));
#ifdef _WIN32
    std::replace(generic.begin(), generic.end(), '\\', '/');
    std::string url = "file:///";
#else
    std::string url = "file://";
#endif
    for (const unsigned char c : generic)
    {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':') url += char(c);
        else
        {
            char escaped[4];
            std::snprintf(escaped, sizeof escaped, "%%%02X", unsigned(c));
            url += escaped;
        }
    }
    return url;
}

// Where everything the player's games make goes (settings, data/, logs, replays,
// screenshots) and their own music: `program_folder`, or the folder RecompLauncher keeps for the game,
// which it names in RECOMPLAUNCHER_DATA.
inline std::filesystem::path PlayerFolder(const std::filesystem::path& program_folder)
{
#ifdef _WIN32
    const wchar_t* folder = _wgetenv(L"RECOMPLAUNCHER_DATA");
#else
    const char* folder = std::getenv("RECOMPLAUNCHER_DATA");
#endif
    return folder && *folder ? std::filesystem::path(folder) : program_folder;
}

// Whether RecompLauncher started this program. It installs the updates then, and
// nothing is written outside the game's own folder.
inline bool StartedByRecompLauncher()
{
    const char* started = std::getenv("RECOMPLAUNCHER");
    return started && std::string_view(started) == "1";
}
}
