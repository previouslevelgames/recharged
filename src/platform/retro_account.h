#pragma once

#include "platform/http_client.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct rc_api_request_t;

namespace mscharged::platform
{
// RetroAchievements (https://retroachievements.org): the player's account
// there and the list of the game's achievements. Its own library, rcheevos,
// makes the requests and reads the answers; what the game does with them
// while it runs is retro_client.h.

// The player's sign-in, kept between runs: the name and the token the site
// gave for it, never the password.
struct RetroAccount
{
    std::string user;
    std::string token;
};

// <data folder>/online/<settings file name>.retroachievements, beside the
// other sign-ins: two settings files sign in separately.
std::filesystem::path RetroAccountFile(const std::filesystem::path& data_folder, const std::filesystem::path& config);
std::optional<RetroAccount> LoadRetroAccount(const std::filesystem::path& file);
// Readable by this user only, where the system has such permissions.
void SaveRetroAccount(const std::filesystem::path& file, const RetroAccount& account);
void ForgetRetroAccount(const std::filesystem::path& file);

// Sends a request and returns the answer, whatever its status; throws
// HttpError when none came. HttpGet, or a test's own.
using RetroSend = std::function<HttpResponse(const HttpRequest&)>;

// Where the requests go: the site, or a stand-in on this computer for tests
// (RECHARGED_RETROACHIEVEMENTS_HOST=http://127.0.0.1:port; nothing else is
// taken, so that a sign-in never goes to another server).
std::string RetroHost();
// What every request says it comes from: the program and its version, the
// system and the library ("Recharged/1.2.12 (Linux) rcheevos/12.5.0").
// `version`: this build's, of which the numbers are kept.
std::string RetroUserAgent(const std::string& version);
// The library's request as one to send.
HttpRequest RetroRequest(const rc_api_request_t& request, const std::string& user_agent);

// A request the site refused or that did not reach it.
class RetroError : public std::runtime_error
{
public:
    enum class Kind
    {
        Network, // no answer, or none that can be read
        SignIn,  // the name, the password or the token is not taken
        Refused, // anything else the site says
    };
    RetroError(Kind kind, const std::string& message) : std::runtime_error(message), kind_(kind) {}
    Kind Which() const { return kind_; }

private:
    Kind kind_;
};

// Signs in; throws RetroError. The password goes to the site and is not kept.
RetroAccount SignInRetro(const std::string& user, const std::string& password, const std::string& user_agent,
                         const RetroSend& send = {}, const std::shared_ptr<HttpCancel>& cancel = {});

struct RetroAchievement
{
    std::uint32_t id = 0;
    std::string title;
    std::string description;
    unsigned points = 0;
    bool unlocked = false;
    std::string badge;        // its picture's address
    std::string badge_locked; // the grey one, before it is unlocked
};

// The game's achievements and which of them the player has, without starting
// to play there.
struct RetroGame
{
    std::uint32_t id = 0; // 0: the site has none for this disc
    std::string title;
    std::vector<RetroAchievement> achievements; // in the site's order
};
// `hash`: the disc's (RetroDiscHash). Throws RetroError.
RetroGame FetchRetroGame(const RetroAccount& account, const std::string& hash, const std::string& user_agent,
                         const RetroSend& send = {}, const std::shared_ptr<HttpCancel>& cancel = {});

// What the site knows a disc image by; throws std::runtime_error when the
// image cannot be read. Takes a moment: it reads a part of the disc.
std::string RetroDiscHash(const std::filesystem::path& disc);

// The site's own notice, in the list as an achievement, while it does not
// know the program: not one of the game's.
inline constexpr std::uint32_t kRetroWarningId = 101000001;
}
