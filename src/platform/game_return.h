#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// A match opened from the running game without a new window ([replays]
// new_window = false): the game closes, this program starts again with the
// match, and starts the game again once it was watched. One game program plays
// one match, so the two take turns in one window's place. What the game was
// started with goes along in the environment, to come back as it was.
namespace mscharged::platform
{
struct GameReturn
{
    std::vector<std::string> arguments; // the game's (without the program's name)
    // The launcher that opens again when the game closes: its arguments (the
    // program's name first; none: the game was started without it) and whether
    // it does now ([launcher] reopen_after_game, which the game can switch).
    std::vector<std::string> launcher;
    bool reopen = false;
    // What the launcher told the game (ResolvedLaunch).
    std::int64_t update_verified = 0;
    std::array<unsigned char, 8> competitive_mii{};
    std::vector<std::string> discord_friends;
    // Why the match could not be shown, for the game that comes back to say it.
    std::string notice;
};

// A game the WFC server kept, opened in a window of its own by the launcher,
// which fetched it: its match, game and ticket (for its players and the set
// over it) and the link of the match's next one (ResolvedLaunch::replay_*).
struct KeptGame
{
    std::int64_t match = 0;
    int game = 0;
    std::string ticket;
    std::string next_link;
};
inline constexpr const char* kKeptGameVariable = "RECHARGED_KEPT_GAME";
std::string WriteKeptGame(const KeptGame& kept);
std::optional<KeptGame> ReadKeptGame(const std::string& json);

std::string WriteGameReturn(const GameReturn& back);
std::optional<GameReturn> ReadGameReturn(const std::string& json);

// For the program that starts next; and what the one before left for this one,
// once.
void LeaveGameReturn(const GameReturn& back);
std::optional<GameReturn> TakeGameReturn();
} // namespace mscharged::platform
