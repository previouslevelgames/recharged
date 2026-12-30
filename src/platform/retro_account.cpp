#include "platform/retro_account.h"

#include "platform/disc.h"
#include "platform/json.h"
#include "platform/private_file.h"

#include "rc_api_runtime.h"
#include "rc_api_user.h"
#include "rc_client.h"
#include "rc_consoles.h"
#include "rc_hash.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>

namespace mscharged::platform
{
std::filesystem::path RetroAccountFile(const std::filesystem::path& data_folder, const std::filesystem::path& config)
{
    auto name = config.stem();
    if (name.empty()) name = "recharged";
    return data_folder / "online" / name.concat(".retroachievements");
}

std::optional<RetroAccount> LoadRetroAccount(const std::filesystem::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    if (!stream) return std::nullopt;
    const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    try {
        const auto document = ParseJson(text);
        RetroAccount account{document["user"].Text(), document["token"].Text()};
        if (account.user.empty() || account.token.empty()) return std::nullopt;
        return account;
    } catch (const std::exception&) {
        return std::nullopt; // damaged: signed out
    }
}

void SaveRetroAccount(const std::filesystem::path& file, const RetroAccount& account)
{
    std::string text = "{\"user\":";
    AppendJsonString(text, account.user);
    text += ",\"token\":";
    AppendJsonString(text, account.token);
    text += "}\n";
    WritePrivateFile(file, text);
}

void ForgetRetroAccount(const std::filesystem::path& file)
{
    std::error_code ignored;
    std::filesystem::remove(file, ignored);
}

std::string RetroHost()
{
    const char* host = std::getenv("RECHARGED_RETROACHIEVEMENTS_HOST");
    if (host && std::strncmp(host, "http://127.0.0.1:", 17) == 0) {
        const char* port = host + 17;
        if (*port && std::strspn(port, "0123456789") == std::strlen(port)) return host;
    }
    return "https://retroachievements.org";
}

std::string RetroUserAgent(const std::string& version)
{
    std::string text = "Recharged/";
    const auto numbers = version.find_first_not_of("0123456789.");
    text += numbers == 0 || version.empty() ? "0" : version.substr(0, numbers);
#if defined(_WIN32)
    text += " (Windows) ";
#elif defined(__APPLE__)
    text += " (macOS) ";
#else
    text += " (Linux) ";
#endif
    char library[64]{};
    rc_client_get_user_agent_clause(nullptr, library, sizeof library);
    return text + library;
}

HttpRequest RetroRequest(const rc_api_request_t& request, const std::string& user_agent)
{
    HttpRequest http;
    http.url = request.url;
    http.user_agent = user_agent;
    http.allow_http = http.url.rfind("http://127.0.0.1:", 0) == 0;
    if (request.post_data) {
        http.method = "POST";
        http.body = request.post_data;
        http.headers.push_back(std::string("Content-Type: ")
                               + (request.content_type ? request.content_type : "application/x-www-form-urlencoded"));
    }
    return http;
}

namespace
{
rc_api_host_t Host(const std::string& host)
{
    rc_api_host_t server{};
    server.host = host.c_str();
    return server;
}

// Sends `request` (made with `made`, the library's result) and frees it.
HttpResponse Ask(rc_api_request_t& request, int made, const std::string& user_agent, const RetroSend& send,
                 const std::shared_ptr<HttpCancel>& cancel)
{
    if (made != RC_OK) {
        rc_api_destroy_request(&request);
        throw RetroError(RetroError::Kind::Refused, rc_error_str(made));
    }
    HttpRequest http = RetroRequest(request, user_agent);
    http.cancel = cancel;
    rc_api_destroy_request(&request);
    try {
        return send ? send(http) : HttpGet(http);
    } catch (const HttpError& error) {
        throw RetroError(RetroError::Kind::Network, error.what());
    }
}

rc_api_server_response_t Answer(const HttpResponse& http)
{
    rc_api_server_response_t answer{};
    answer.body = http.body.data();
    answer.body_length = http.body.size();
    answer.http_status_code = int(http.status);
    return answer;
}

// The error an answer stands for; `result`: what the library made of it.
RetroError Failure(int result, const rc_api_response_t& response)
{
    const std::string message = response.error_message ? response.error_message : rc_error_str(result);
    switch (result) {
    case RC_INVALID_CREDENTIALS:
    case RC_EXPIRED_TOKEN:
    case RC_ACCESS_DENIED:
    case RC_LOGIN_REQUIRED: return RetroError(RetroError::Kind::SignIn, message);
    case RC_INVALID_JSON:
    case RC_NO_RESPONSE: return RetroError(RetroError::Kind::Network, message);
    default: return RetroError(RetroError::Kind::Refused, message);
    }
}

std::string Text(const char* text) { return text ? text : ""; }
}

RetroAccount SignInRetro(const std::string& user, const std::string& password, const std::string& user_agent,
                         const RetroSend& send, const std::shared_ptr<HttpCancel>& cancel)
{
    const std::string site = RetroHost();
    const auto host = Host(site);
    rc_api_login_request_t ask{};
    ask.username = user.c_str();
    ask.password = password.c_str();
    rc_api_request_t request{};
    const int made = rc_api_init_login_request_hosted(&request, &ask, &host);
    const HttpResponse http = Ask(request, made, user_agent, send, cancel);
    const auto answer = Answer(http);
    rc_api_login_response_t login{};
    const int result = rc_api_process_login_server_response(&login, &answer);
    if (result != RC_OK || !login.response.succeeded || !login.username || !login.api_token) {
        const RetroError error = Failure(result != RC_OK ? result : RC_API_FAILURE, login.response);
        rc_api_destroy_login_response(&login);
        throw error;
    }
    RetroAccount account{login.username, login.api_token};
    rc_api_destroy_login_response(&login);
    return account;
}

RetroGame FetchRetroGame(const RetroAccount& account, const std::string& hash, const std::string& user_agent,
                         const RetroSend& send, const std::shared_ptr<HttpCancel>& cancel)
{
    const std::string site = RetroHost();
    const auto host = Host(site);
    RetroGame game;
    {
        rc_api_fetch_game_sets_request_t ask{};
        ask.username = account.user.c_str();
        ask.api_token = account.token.c_str();
        ask.game_hash = hash.c_str();
        rc_api_request_t request{};
        const int made = rc_api_init_fetch_game_sets_request_hosted(&request, &ask, &host);
        const HttpResponse http = Ask(request, made, user_agent, send, cancel);
        const auto answer = Answer(http);
        rc_api_fetch_game_sets_response_t sets{};
        const int result = rc_api_process_fetch_game_sets_server_response(&sets, &answer);
        // A disc the site does not know is no failure: it has no set.
        if (result == RC_NOT_FOUND || (result == RC_OK && sets.response.succeeded && sets.id == 0)) {
            rc_api_destroy_fetch_game_sets_response(&sets);
            return game;
        }
        if (result != RC_OK || !sets.response.succeeded) {
            const RetroError error = Failure(result != RC_OK ? result : RC_API_FAILURE, sets.response);
            rc_api_destroy_fetch_game_sets_response(&sets);
            throw error;
        }
        game.id = sets.id;
        game.title = Text(sets.title);
        for (std::uint32_t set = 0; set < sets.num_sets; ++set)
            for (std::uint32_t n = 0; n < sets.sets[set].num_achievements; ++n) {
                const auto& from = sets.sets[set].achievements[n];
                if (from.id == kRetroWarningId || from.category != RC_ACHIEVEMENT_CATEGORY_CORE) continue;
                RetroAchievement achievement;
                achievement.id = from.id;
                achievement.title = Text(from.title);
                achievement.description = Text(from.description);
                achievement.points = from.points;
                achievement.badge = Text(from.badge_url);
                achievement.badge_locked = Text(from.badge_locked_url);
                game.achievements.push_back(std::move(achievement));
            }
        rc_api_destroy_fetch_game_sets_response(&sets);
    }
    rc_api_fetch_user_unlocks_request_t ask{};
    ask.username = account.user.c_str();
    ask.api_token = account.token.c_str();
    ask.game_id = game.id;
    rc_api_request_t request{};
    const int made = rc_api_init_fetch_user_unlocks_request_hosted(&request, &ask, &host);
    const HttpResponse http = Ask(request, made, user_agent, send, cancel);
    const auto answer = Answer(http);
    rc_api_fetch_user_unlocks_response_t unlocks{};
    const int result = rc_api_process_fetch_user_unlocks_server_response(&unlocks, &answer);
    if (result != RC_OK || !unlocks.response.succeeded) {
        const RetroError error = Failure(result != RC_OK ? result : RC_API_FAILURE, unlocks.response);
        rc_api_destroy_fetch_user_unlocks_response(&unlocks);
        throw error;
    }
    const std::set<std::uint32_t> has(unlocks.achievement_ids, unlocks.achievement_ids + unlocks.num_achievement_ids);
    rc_api_destroy_fetch_user_unlocks_response(&unlocks);
    for (auto& achievement : game.achievements) achievement.unlocked = has.count(achievement.id) != 0;
    return game;
}

std::string RetroDiscHash(const std::filesystem::path& disc)
{
    DiscImage image(disc);
    // The library names files; this reads the one open image whatever the name.
    static thread_local DiscImage* reading = nullptr;
    reading = &image;
    rc_hash_iterator_t iterator;
    rc_hash_initialize_iterator(&iterator, "disc.iso", nullptr, 0);
    auto& reader = iterator.callbacks.filereader;
    reader.open = [](const char*) -> void* { return reading; };
    reader.seek = [](void* file, std::int64_t offset, int origin) {
        static_cast<DiscImage*>(file)->Seek(offset, origin);
    };
    reader.tell = [](void* file) -> std::int64_t { return static_cast<DiscImage*>(file)->Tell(); };
    reader.read = [](void* file, void* data, std::size_t size) {
        return static_cast<DiscImage*>(file)->Read(data, size);
    };
    reader.close = [](void*) {};
    char hash[33]{};
    const int made = rc_hash_generate(hash, RC_CONSOLE_WII, &iterator);
    rc_hash_destroy_iterator(&iterator);
    reading = nullptr;
    if (!made) throw std::runtime_error("Cannot tell the disc image for RetroAchievements");
    return hash;
}
}
