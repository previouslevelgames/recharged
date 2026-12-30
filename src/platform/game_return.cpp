#include "platform/game_return.h"

#include "platform/json.h"
#include "platform/launcher_reopen.h"

#include <charconv>
#include <exception>
#include <string_view>

namespace mscharged::platform
{
namespace
{
constexpr const char* kVariable = "RECHARGED_GAME_RETURN";
// Windows takes at most 32767 characters for a variable: a long list of friends
// is left out (the game's panel then shows none as Discord friends).
constexpr std::size_t kMostText = 30000;

void AppendList(std::string& json, const char* name, const std::vector<std::string>& list)
{
    json += std::string(",\"") + name + "\":[";
    for (std::size_t n = 0; n < list.size(); ++n)
    {
        if (n) json += ',';
        AppendJsonString(json, list[n]);
    }
    json += ']';
}

std::vector<std::string> ReadList(const JsonValue& value)
{
    std::vector<std::string> list;
    for (const auto& item : value.Items())
        if (item.IsString()) list.push_back(item.Text());
    return list;
}
} // namespace

std::string WriteKeptGame(const KeptGame& kept)
{
    std::string json = "{\"match\":" + std::to_string(kept.match) + ",\"game\":" + std::to_string(kept.game)
        + ",\"ticket\":";
    AppendJsonString(json, kept.ticket);
    json += ",\"next\":";
    AppendJsonString(json, kept.next_link);
    return json + '}';
}

std::optional<KeptGame> ReadKeptGame(const std::string& json)
{
    if (json.empty()) return std::nullopt;
    try
    {
        const JsonValue value = ParseJson(json);
        KeptGame kept;
        kept.match = value["match"].Integer().value_or(0);
        kept.game = int(value["game"].Integer().value_or(0));
        kept.ticket = value["ticket"].Text();
        kept.next_link = value["next"].Text();
        if (kept.match <= 0 || kept.game <= 0 || kept.game > 99) return std::nullopt;
        return kept;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

std::string WriteGameReturn(const GameReturn& back)
{
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string mii;
    for (const unsigned char byte : back.competitive_mii) mii += {kDigits[byte >> 4], kDigits[byte & 15]};
    std::string json = "{\"reopen\":" + std::string(back.reopen ? "true" : "false")
        + ",\"verified\":" + std::to_string(back.update_verified) + ",\"mii\":\"" + mii + '"';
    AppendList(json, "arguments", back.arguments);
    AppendList(json, "launcher", back.launcher);
    AppendList(json, "friends", back.discord_friends);
    json += ",\"notice\":";
    AppendJsonString(json, back.notice);
    return json + '}';
}

std::optional<GameReturn> ReadGameReturn(const std::string& json)
{
    if (json.empty()) return std::nullopt;
    try
    {
        const JsonValue value = ParseJson(json);
        if (!value.IsObject() || !value["arguments"].IsArray()) return std::nullopt;
        GameReturn back;
        back.reopen = value["reopen"].Bool();
        back.update_verified = value["verified"].Integer().value_or(0);
        const std::string_view mii = value["mii"].Text();
        if (mii.size() == back.competitive_mii.size() * 2)
            for (std::size_t n = 0; n < back.competitive_mii.size(); ++n)
                std::from_chars(mii.data() + n * 2, mii.data() + n * 2 + 2, back.competitive_mii[n], 16);
        back.arguments = ReadList(value["arguments"]);
        back.launcher = ReadList(value["launcher"]);
        back.discord_friends = ReadList(value["friends"]);
        back.notice = value["notice"].Text();
        return back;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

void LeaveGameReturn(const GameReturn& back)
{
    std::string json = WriteGameReturn(back);
    if (json.size() > kMostText)
    {
        GameReturn less = back;
        less.discord_friends.clear();
        json = WriteGameReturn(less);
    }
    SetEnvironment(kVariable, json);
}

std::optional<GameReturn> TakeGameReturn() { return ReadGameReturn(TakeEnvironment(kVariable)); }
} // namespace mscharged::platform
