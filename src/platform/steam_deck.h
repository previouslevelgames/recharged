#pragma once

#include "platform/console_build.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace mscharged::platform {

// Whether this runs on a Steam Deck (LCD "Jupiter" or OLED "Galileo"; Steam
// also says so with SteamDeck=1). Steam takes the Deck's STEAM button, and the
// Guide button of every controller used there, so both sticks pressed in
// together (L3 + R3) stand for HOME there. RECHARGED_STEAM_DECK=1 or 0 decides
// instead (tests).
inline bool RunningOnSteamDeck()
{
    static const bool deck = [] {
        if (const char* forced = std::getenv("RECHARGED_STEAM_DECK"); forced && *forced)
            return std::string_view(forced) != "0";
#if defined(__linux__)
        const auto read = [](const char* path) {
            std::ifstream file(path);
            std::string line;
            std::getline(file, line);
            return line;
        };
        if (read("/sys/class/dmi/id/board_vendor") == "Valve") {
            const auto product = read("/sys/class/dmi/id/product_name");
            if (product == "Jupiter" || product == "Galileo") return true;
        }
        if (const char* steam = std::getenv("SteamDeck"); steam && std::string_view(steam) == "1") return true;
#endif
        return false;
    }();
    return deck;
}

// Whether both sticks pressed in together stand for HOME: where the system
// keeps the controllers' own button, a Steam Deck and a console.
inline bool SticksAreHome() { return kConsole || RunningOnSteamDeck(); }

// The keys that open the Recharged Game Menu, as glyphs of the corner hint:
// the keyboard's `key` (empty: none) and the Wii Remote's HOME; on a Steam
// Deck or a console its buttons alone, L3 and R3 with " + " between them (pressed
// together, HostOverlay's glyphs).
inline std::vector<std::string> GameMenuKeys(const std::string& key)
{
    if (SticksAreHome()) return {"L3", " + ", "R3"};
    if (key.empty()) return {"HOME"};
    return {key, "HOME"};
}

// The same in a line of text: "F1 / HOME", "HOME", or "L3 + R3".
inline std::string GameMenuKeysText(const std::string& key)
{
    if (SticksAreHome()) return "L3 + R3";
    return key.empty() ? std::string("HOME") : key + " / HOME";
}

} // namespace mscharged::platform
