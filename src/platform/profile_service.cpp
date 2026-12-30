#include "platform/profile_service.h"

#include "bootstrap/texts.h"
#include "platform/country_code.h"
#include "platform/name_glyphs.h"

#include "platform/base64.h"
#include "platform/ranked_ticket.h"
#include "platform/http_client.h"
#include "platform/json.h"
#include "platform/path.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace mscharged::platform
{
namespace
{
std::string Lower(std::string_view text)
{
    std::string lower(text);
    for (auto& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
    return lower;
}

// Four decimal parts of 0-255, or nullopt.
std::optional<std::array<int, 4>> Ipv4(std::string_view host)
{
    std::array<int, 4> parts{};
    for (std::size_t n = 0; n < parts.size(); ++n)
    {
        const std::size_t dot = host.find('.');
        const std::string_view part = host.substr(0, dot);
        if (part.empty() || part.size() > 3 || (n < 3) != (dot != std::string_view::npos)) return std::nullopt;
        int value = 0;
        const auto [last, error] = std::from_chars(part.data(), part.data() + part.size(), value);
        if (error != std::errc() || last != part.data() + part.size() || value > 255) return std::nullopt;
        parts[n] = value;
        host = dot == std::string_view::npos ? std::string_view() : host.substr(dot + 1);
    }
    return parts;
}

// This computer or a private network, as the server's own check for its
// PUBLIC_URL: loopback, private and link-local IPv4, IPv6 loopback and
// unique local addresses, and localhost.
bool LocalHost(const std::string& host)
{
    if (host == "localhost") return true;
    if (const auto ip = Ipv4(host))
    {
        const auto& p = *ip;
        return p[0] == 127 || p[0] == 10 || (p[0] == 172 && p[1] >= 16 && p[1] <= 31) || (p[0] == 192 && p[1] == 168)
            || (p[0] == 169 && p[1] == 254);
    }
    if (host.size() > 2 && host.front() == '[' && host.back() == ']')
    {
        const std::string address = host.substr(1, host.size() - 2);
        if (address == "::1") return true;
        // fc00::/7: the first group is fc.. or fd..
        unsigned group = 0;
        const char* end = address.data() + address.size();
        const auto [last, error] = std::from_chars(address.data(), end, group, 16);
        return error == std::errc() && last != address.data() && last != end && *last == ':' && group <= 0xffff
            && (group & 0xfe00) == 0xfc00;
    }
    return false;
}

std::string Integer(std::int64_t value) { return std::to_string(value); }

// A team's stats in a game ({"shots_on_goal", ...}); none unless all are
// there.
std::optional<GameTeamStats> ParseTeamStats(const JsonValue& value)
{
    if (!value.IsObject()) return std::nullopt;
    GameTeamStats stats;
    for (auto [name, field] : {std::pair{"shots_on_goal", &stats.shots_on_goal},
                               std::pair{"skillshots", &stats.skillshots}, std::pair{"hits", &stats.hits},
                               std::pair{"steals", &stats.steals}, std::pair{"mega_strikes", &stats.mega_strikes},
                               std::pair{"mega_strike_goals", &stats.mega_strike_goals},
                               std::pair{"possession", &stats.possession}})
    {
        const auto number = value[name].Integer();
        if (!number || *number < 0 || *number > 1000000) return std::nullopt;
        *field = int(*number);
    }
    return stats;
}

// A team's stats as a report sends them.
void AppendTeamStats(std::string& out, const GameTeamStats& stats)
{
    out += "{\"shots_on_goal\":" + std::to_string(stats.shots_on_goal) + ",\"skillshots\":"
        + std::to_string(stats.skillshots) + ",\"hits\":" + std::to_string(stats.hits)
        + ",\"steals\":" + std::to_string(stats.steals) + ",\"mega_strikes\":"
        + std::to_string(stats.mega_strikes) + ",\"mega_strike_goals\":" + std::to_string(stats.mega_strike_goals)
        + ",\"possession\":" + std::to_string(stats.possession) + '}';
}

WfcProfile ParseWfc(const JsonValue& value)
{
    WfcProfile profile;
    profile.profile_id = value["profile_id"].Integer().value_or(0);
    profile.game = value["game"].Text();
    profile.friend_code = value["friend_code"].Text();
    profile.mii = value["mii"].Text();
    return profile;
}

MarioStrikersStanding ParseMarioStrikers(const JsonValue& value)
{
    MarioStrikersStanding standing;
    standing.rank = value["rank"].Text();
    standing.tier = value["tier"].Text();
    standing.elo = value["elo"].Integer();
    standing.placement_played = value["placement"]["played"].Integer().value_or(0);
    standing.placement_required = value["placement"]["required"].Integer().value_or(0);
    if (const JsonValue& reward = value["season_reward"]; reward.IsObject())
        standing.season_reward = MarioStrikersSeasonReward{reward["number"].Integer().value_or(0),
                                                           reward["name"].Text(),
                                                           reward["wins"].Integer().value_or(0),
                                                           reward["required"].Integer().value_or(0)};
    standing.title = value["title"].Text();
    standing.title_style = value["title_style"].Text();
    return standing;
}

ProfilePlayer ParsePlayer(const JsonValue& value)
{
    ProfilePlayer player;
    player.id = value["id"].Integer().value_or(0);
    player.name = value["name"].Text();
    player.discord = value["discord"].Text();
    player.avatar_url = value["avatar_url"].Text();
    player.mii_data = value["mii_data"].Text();
    player.test = value["test"].Bool();
    player.account = value["account"].Text();
    player.friend_code = value["friend_code"].Text();
    for (const auto& profile : value["wfc"].Items()) player.wfc.push_back(ParseWfc(profile));
    player.discord_id = value["discord_id"].Text();
    player.available = value["available"].Bool();
    player.online = value["online"].Bool();
    player.busy = value["busy"].Bool();
    player.activity = value["activity"].Text();
    player.match_kind = value["match"].Text();
    player.game = value["game"].Text();
    player.country = CountryCode(value["country"], value["region"]);
    player.country_detected = CountryCode(value["country_detected"], value["region_detected"]);
    player.country_choice = value["country_choice"].Text();
    player.screen = value["screen"].Text();
    player.searching = value["searching"].Bool();
    player.do_not_disturb = value["do_not_disturb"].Bool();
    player.party = value["party"].Bool();
    if (const auto& set = value["set"]; !set["stage"].Text().empty())
    {
        ListedSet listed;
        listed.stage = set["stage"].Text();
        listed.challenger = set["challenger"].Bool();
        listed.opponent = set["opponent"].Text();
        listed.games = int(set["games"].Integer().value_or(1));
        listed.game = int(set["game"].Integer().value_or(0));
        player.set = listed;
    }
    player.last_online = value["last_online"].Integer();
    player.is_friend = value["friend"].Bool();
    player.request = value["request"].Text();
    player.chat = value["chat"].Bool();
    player.unread = int(value["unread"].Integer().value_or(0));
    player.mariostrikers = ParseMarioStrikers(value["mariostrikers"]);
    return player;
}

ChatMessage ParseChatMessage(const JsonValue& value)
{
    ChatMessage message;
    message.id = value["id"].Integer().value_or(0);
    message.mine = value["mine"].Bool();
    message.body = value["body"].Text();
    message.sent_at = value["sent_at"].Integer().value_or(0);
    return message;
}

std::vector<MiiProfile> ParseMiis(const JsonValue& value)
{
    std::vector<MiiProfile> miis;
    for (const auto& item : value.Items())
    {
        MiiProfile mii;
        mii.profile_id = std::int32_t(item["profile_id"].Integer().value_or(0));
        mii.mii = item["mii"].Text();
        mii.game = item["game"].Text();
        mii.friend_code = item["friend_code"].Text();
        mii.online = item["online"].Bool();
        mii.status = item["status"].Text();
        mii.match_kind = item["match"].Text();
        mii.last_online = item["last_online"].Integer();
        mii.is_friend = item["friend"].Bool();
        mii.mii_data = item["mii_data"].Text();
        mii.player_id = item["player_id"].Integer().value_or(0);
        mii.player_activity = item["player_activity"].Text();
        if (mii.profile_id) miis.push_back(std::move(mii));
    }
    return miis;
}

std::vector<ProfilePlayer> ParsePlayers(const JsonValue& value)
{
    std::vector<ProfilePlayer> players;
    for (const auto& player : value.Items()) players.push_back(ParsePlayer(player));
    return players;
}

std::vector<PartyInvite> ParsePartyInvites(const JsonValue& value, const char* who)
{
    std::vector<PartyInvite> invites;
    for (const auto& item : value.Items())
    {
        PartyInvite invite;
        invite.player = ParsePlayer(item[who]);
        invite.expires_in = int(item["expires_in"].Integer().value_or(0));
        if (invite.player.id) invites.push_back(std::move(invite));
    }
    return invites;
}

ProfileParty ParseParty(const JsonValue& value)
{
    ProfileParty party;
    party.id = value["id"].Integer().value_or(0);
    party.leader = value["leader"].Integer().value_or(0);
    party.members = ParsePlayers(value["members"]);
    party.guest = value["guest"].Bool();
    party.invites = ParsePartyInvites(value["invites"], "from");
    party.invites_sent = ParsePartyInvites(value["invites_sent"], "to");
    if (const auto& ended = value["ended"]; !ended["why"].Text().empty())
    {
        ProfileParty::Ended end;
        end.by = ParsePlayer(ended["by"]);
        end.why = ended["why"].Text();
        end.at = ended["at"].Integer().value_or(0);
        party.ended = std::move(end);
    }
    return party;
}

// Defence priority: a rule until 1.2.8 that no match plays by any more (issue
// #256). Rule sets and matches that still name it are played without it.
constexpr std::string_view kRetiredRule = "fair_ball_contests";

MatchRules ParseRules(const JsonValue& value)
{
    MatchRules rules;
    for (const auto& tweak : value["tweaks"].Items())
        if (std::string name = tweak.Text(); name != kRetiredRule) rules.tweaks.push_back(std::move(name));
    rules.skill = value["skill"].Text();
    rules.limit = value["limit"].Text();
    rules.time = int(value["time"].Integer().value_or(0));
    rules.goals = int(value["goals"].Integer().value_or(0));
    rules.games = int(value["games"].Integer().value_or(0));
    rules.stadium = value["stadium"].Text();
    for (auto [field, cheat] : {std::pair{"stadium_cheat", &rules.stadium_cheat},
                                std::pair{"player_cheat", &rules.player_cheat},
                                std::pair{"powerup_cheat", &rules.powerup_cheat}})
        if (const std::string text = value[field].Text(); !text.empty()) *cheat = text;
    return rules;
}

MatchGame ParseGame(const JsonValue& value)
{
    MatchGame game;
    game.my_score = int(value["my_score"].Integer().value_or(0));
    game.opponent_score = int(value["opponent_score"].Integer().value_or(0));
    game.my_captain = value["my_captain"].Text();
    game.opponent_captain = value["opponent_captain"].Text();
    game.stadium = value["stadium"].Text();
    return game;
}

ProfileMatch ParseMatch(const JsonValue& value)
{
    ProfileMatch match;
    match.id = value["id"].Integer().value_or(0);
    match.state = value["state"].Text();
    match.side = value["side"].Text();
    match.opponent = ParsePlayer(value["opponent"]);
    match.you_mariostrikers = ParseMarioStrikers(value["you_mariostrikers"]);
    match.you_country = CountryCode(value["you_country"], value["you_region"]);
    match.rule_set = value["rule_set"].Text();
    match.rules = ParseRules(value["rules"]);
    match.rules_hash = value["rules_hash"].Text();
    match.paired = value["paired"].Bool();
    match.reported = value["reported"].Bool();
    match.winner = value["winner"].Text();
    for (const auto& game : value["games"].Items()) match.games.push_back(ParseGame(game));
    match.created_at = value["created_at"].Integer().value_or(0);
    match.stage = value["stage"].Text();
    match.reason = value["reason"].Text();
    match.you_ready = value["you_ready"].Bool();
    match.opponent_ready = value["opponent_ready"].Bool();
    match.opponent_online = value["opponent_online"].Bool();
    match.go_at = value["go_at"].Integer().value_or(0);
    match.playing_at = value["playing_at"].Integer().value_or(0);
    match.rematch_of = value["rematch_of"].Integer().value_or(0);
    match.first_pick = value["first_pick"].Text();
    match.random = value["random"].Bool();
    match.forfeited_by = value["forfeited_by"].Text();
    match.uneven = value["uneven"].Bool();
    match.viewable = value["viewable"].Bool();
    match.coop = value["coop"].Bool();
    match.coop_result = value["coop_result"].Text();
    if (const auto& team = value["team"]; team.IsObject())
    {
        match.team.you = team["you"].Text();
        if (team["partner"].IsObject()) match.team.partner = ParsePlayer(team["partner"]);
        if (team["opponent_partner"].IsObject()) match.team.opponent_partner = ParsePlayer(team["opponent_partner"]);
        match.team.games = int(team["games"].Integer().value_or(0));
    }
    if (const auto& check = value["ready_check"]; check.IsObject())
    {
        auto& ready = match.ready_check;
        ready.shown = true;
        ready.started_by = check["started_by"].Integer().value_or(0);
        ready.ended_by = check["ended_by"].Integer().value_or(0);
        ready.expires_at = check["expires_at"].Integer().value_or(0);
        ready.expires_in = int(std::max<std::int64_t>(0, check["expires_in"].Integer().value_or(0)));
        for (const auto& item : check["computers"].Items())
            ready.computers.push_back({item["player_id"].Integer().value_or(0), item["team"].Text(),
                                       item["answer"].Text(), int(item["players"].Integer().value_or(1))});
    }
    if (const auto& tournament = value["tournament"]; tournament.IsObject())
    {
        match.tournament.id = tournament["id"].Integer().value_or(0);
        match.tournament.set = tournament["set"].Integer().value_or(0);
        match.tournament.name = tournament["name"].Text();
        match.tournament.side = tournament["side"].Text();
        match.tournament.round = int(tournament["round"].Integer().value_or(0));
        match.tournament.games = int(tournament["games"].Integer().value_or(0));
        match.tournament.won = int(tournament["won"].Integer().value_or(0));
        match.tournament.lost = int(tournament["lost"].Integer().value_or(0));
        match.tournament.state = tournament["state"].Text();
        match.tournament.winner = tournament["winner"].Text();
        match.tournament.home = tournament["home"].Text();
        if (const auto& resume = tournament["resume"]; resume.IsObject())
        {
            TournamentResume made;
            made.stadium = resume["stadium"].Text();
            made.seconds = int(resume["seconds"].Integer().value_or(0));
            made.you_home = resume["home"].Text() == "you";
            for (auto [team, key] : {std::pair{&made.you, "you"}, std::pair{&made.opponent, "opponent"}})
            {
                const auto& value = resume[key];
                team->captain = value["captain"].Text();
                for (const auto& sidekick : value["sidekicks"].Items()) team->sidekicks.push_back(sidekick.Text());
                team->score = int(value["score"].Integer().value_or(0));
            }
            match.tournament.resume = std::move(made);
        }
    }
    return match;
}

ProfileTournament ParseTournament(const JsonValue& value)
{
    ProfileTournament tournament;
    tournament.id = value["id"].Integer().value_or(0);
    tournament.name = value["name"].Text();
    tournament.format = value["format"].Text();
    tournament.state = value["state"].Text();
    tournament.rule_set = value["rule_set"].Text();
    tournament.rules = ParseRules(value["rules"]);
    tournament.best_of = int(value["best_of"].Integer().value_or(0));
    tournament.semifinals_best_of = int(value["semifinals_best_of"].Integer().value_or(0));
    tournament.finals_best_of = int(value["finals_best_of"].Integer().value_or(0));
    tournament.max_entrants = int(value["max_entrants"].Integer().value_or(0));
    tournament.entrants = int(value["entrants"].Integer().value_or(0));
    tournament.joined = value["joined"].Bool();
    tournament.place = int(value["place"].Integer().value_or(0));
    tournament.registration_ends_at = value["registration_ends_at"].Integer().value_or(0);
    tournament.starts_at = value["starts_at"].Integer().value_or(0);
    tournament.started_at = value["started_at"].Integer().value_or(0);
    tournament.ended_at = value["ended_at"].Integer().value_or(0);
    return tournament;
}

TournamentPage ParseTournamentPage(const JsonValue& value)
{
    TournamentPage page;
    page.tournament = ParseTournament(value["tournament"]);
    for (const auto& item : value["entrants"].Items())
    {
        TournamentEntrant entrant;
        entrant.player = ParsePlayer(item["player"]);
        entrant.seed = int(item["seed"].Integer().value_or(-1));
        entrant.dropped = item["dropped"].Bool();
        entrant.place = int(item["place"].Integer().value_or(0));
        page.entrants.push_back(std::move(entrant));
    }
    for (const auto& item : value["sets"].Items())
    {
        TournamentSet set;
        set.id = item["id"].Integer().value_or(0);
        set.index = int(item["index"].Integer().value_or(0));
        set.side = item["side"].Text();
        set.round = int(item["round"].Integer().value_or(0));
        set.position = int(item["position"].Integer().value_or(0));
        set.games = int(item["games"].Integer().value_or(0));
        set.state = item["state"].Text();
        set.home = item["home"].Integer().value_or(0);
        set.away = item["away"].Integer().value_or(0);
        set.winner = item["winner"].Integer().value_or(0);
        set.decided_by = item["decided_by"].Text();
        set.home_wins = int(item["home_wins"].Integer().value_or(-1));
        set.away_wins = int(item["away_wins"].Integer().value_or(-1));
        set.match = item["match"].Integer().value_or(0);
        set.game_home = item["game_home"].Integer().value_or(0);
        const auto& from = item["from"].Items();
        for (std::size_t n = 0; n < 2 && n < from.size(); ++n)
        {
            using Kind = TournamentFrom::Kind;
            for (const auto& [name, kind] :
                 {std::pair{"seed", Kind::Seed}, std::pair{"winner", Kind::Winner}, std::pair{"loser", Kind::Loser}})
                if (const auto value = from[n][name].Integer())
                {
                    set.from[n].kind = kind;
                    set.from[n].value = *value;
                }
        }
        for (const auto& game : item["played"].Items())
        {
            TournamentPlayedGame played;
            played.home_captain = game["home_captain"].Text();
            played.away_captain = game["away_captain"].Text();
            played.home_score = int(game["home_score"].Integer().value_or(0));
            played.away_score = int(game["away_score"].Integer().value_or(0));
            played.interrupted = game["interrupted"].Bool();
            played.home_stats = ParseTeamStats(game["home_stats"]);
            played.away_stats = ParseTeamStats(game["away_stats"]);
            if (!played.home_stats || !played.away_stats) played.home_stats = played.away_stats = std::nullopt;
            set.played.push_back(std::move(played));
        }
        page.sets.push_back(std::move(set));
    }
    if (const auto& me = value["me"]; me.IsObject())
    {
        TournamentMe mine;
        mine.player = me["player"].Integer().value_or(0);
        mine.entrant = me["entrant"].Bool();
        mine.eligible = me["eligible"].Bool();
        mine.reason = me["reason"].Text();
        mine.dropped = me["dropped"].Bool();
        mine.place = int(me["place"].Integer().value_or(0));
        mine.set = me["set"].Integer().value_or(0);
        page.me = mine;
    }
    if (const auto interval = value["poll_interval"].Integer(); interval && *interval >= 1 && *interval <= 60)
        page.poll_interval = int(*interval);
    return page;
}

SignInResult ParseSignIn(const JsonValue& value)
{
    SignInResult result;
    const std::string& status = value["status"].Text();
    // A Mii sign-in's answer may carry the session alone.
    if (status == "signed_in" || (status.empty() && !value["token"].Text().empty()))
    {
        result.status = SignInResult::Status::SignedIn;
        result.token = value["token"].Text();
        result.player = ParsePlayer(value["player"]);
        if (result.token.empty()) throw ProfileError("The server sent no session", 200);
        const auto& discord = value["discord"];
        if (!discord["access_token"].Text().empty() && !discord["refresh_token"].Text().empty())
        {
            DiscordTokens tokens;
            tokens.access_token = discord["access_token"].Text();
            tokens.refresh_token = discord["refresh_token"].Text();
            tokens.expires_in = discord["expires_in"].Integer().value_or(0);
            result.discord = std::move(tokens);
        }
    }
    else if (status == "refused")
    {
        result.status = SignInResult::Status::Refused;
        result.message = value["message"].Text();
    }
    else if (status == "discord_has_profile")
    {
        result.status = SignInResult::Status::DiscordHasProfile;
        result.player = ParsePlayer(value["player"]);
        result.takeover = value["takeover"].Text();
        if (result.takeover.empty()) throw ProfileError("The server sent no choice", 200);
    }
    result.created = value["created"].Bool();
    result.welcome_back = value["welcome_back"].Bool();
    return result;
}

// `text` for a URL's query: unreserved characters as they are, others %XX.
std::string QueryValue(std::string_view text)
{
    std::string out;
    for (const unsigned char c : text)
    {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
        else
        {
            char escaped[4];
            std::snprintf(escaped, sizeof escaped, "%%%02X", unsigned(c));
            out += escaped;
        }
    }
    return out;
}

std::string SaveBody(std::uint64_t user_id, const std::string& gsbrcd)
{
    std::string body = "{\"user_id\":" + std::to_string(user_id) + ",\"gsbrcd\":";
    AppendJsonString(body, gsbrcd);
    body += '}';
    return body;
}
} // namespace

std::string RulesJson(const MatchRules& rules)
{
    std::string json = "{\"tweaks\":[";
    for (std::size_t n = 0; n < rules.tweaks.size(); ++n)
    {
        if (n) json += ",";
        AppendJsonString(json, rules.tweaks[n]);
    }
    json += "],\"skill\":";
    AppendJsonString(json, rules.skill.empty() ? std::string("rookie") : rules.skill);
    json += ",\"limit\":";
    AppendJsonString(json, rules.limit);
    json += ",\"time\":" + Integer(rules.time) + ",\"goals\":" + Integer(rules.goals) + ",\"games\":" + Integer(rules.games)
        + ",\"stadium\":";
    AppendJsonString(json, rules.stadium);
    for (const auto& [field, value] : {std::pair{",\"stadium_cheat\":", &rules.stadium_cheat},
                                       std::pair{",\"player_cheat\":", &rules.player_cheat},
                                       std::pair{",\"powerup_cheat\":", &rules.powerup_cheat}})
    {
        json += field;
        AppendJsonString(json, *value);
    }
    return json + "}";
}

std::optional<std::string> ProfileServerAddress(std::string_view text, std::string* error)
{
    auto fail = [error](const char* message) -> std::optional<std::string> {
        if (error) *error = message;
        return std::nullopt;
    };
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    if (!text.empty() && text.back() == '/') text.remove_suffix(1);
    const std::string address = Lower(text);
    const bool https = address.rfind("https://", 0) == 0, http = address.rfind("http://", 0) == 0;
    if (!https && !http) return fail("Give the server's address with https://, e.g. https://wfc.example.com");
    const std::string authority = address.substr(https ? 8 : 7);
    if (authority.empty() || authority.find_first_of("/?#@ \\") != std::string::npos)
        return fail("Give only the server's address, e.g. https://wfc.example.com");
    // host, [IPv6] or either with :port
    std::string host = authority, port;
    if (const auto colon = authority.rfind(':');
        colon != std::string::npos && authority.find(']', colon) == std::string::npos)
    {
        host = authority.substr(0, colon);
        port = authority.substr(colon + 1);
        unsigned number = 0;
        const auto [last, failed] = std::from_chars(port.data(), port.data() + port.size(), number);
        if (port.empty() || failed != std::errc() || last != port.data() + port.size() || number == 0
            || number > 65535)
            return fail("The server's port is not a number from 1 to 65535");
        if ((https && number == 443) || (http && number == 80)) port.clear();
    }
    if (host.empty() || (host.front() == '[') != (host.back() == ']'))
        return fail("The server's address is not complete");
    if (http && !LocalHost(host))
        return fail("Use https:// (http:// works only for a server on this computer or network)");
    return (https ? "https://" : "http://") + host + (port.empty() ? "" : ":" + port);
}

struct ProfileService::Answer
{
    long status = 0;
    JsonValue body;
};

ProfileService::ProfileService(std::string server, std::string token)
    : server_(std::move(server)), token_(std::move(token))
{
    if (ProfileServerAddress(server_) != server_) throw ProfileError("Not a profile server address: " + server_, 0);
}

namespace
{
std::mutex gPlayedGameMutex;
std::string gPlayedGame;   // SetPlayedGame
std::string gRankedSearch; // SetRankedSearch: "<AP> <RR>"
} // namespace

std::string MarioStrikersStanding::RankShown() const
{
    if (rank.empty() || placement_required <= 0) return rank;
    return rank + " (" + std::to_string(placement_played) + "/" + std::to_string(placement_required) + ")";
}

MarioStrikersTitleLook TitleLookOf(std::string_view style)
{
    struct Look
    {
        std::string_view style;
        MarioStrikersTitleLook look;
    };
    static constexpr Look kLooks[] = {
        {"season", {0xFF0000, 0xFF0000}},       {"special", {0xAEF7FF, 0x45A8FF}},
        {"developer", {0xBFFF72, 0x58E600}},    {"msl-world", {0xFFEB5C, 0xFF9400}},
        {"msl", {0xE8BC00, std::nullopt}},      {"tournament-x5", {0x77C300, std::nullopt}},
        {"hot-friday", {0xDA9000, std::nullopt}},
        // A title of shame, which a moderator there gives a player for a while
        // in place of their own (nobody picks one).
        {"shame", {0x8B5E34, std::nullopt}},
    };
    for (const Look& look : kLooks)
        if (look.style == style) return look.look;
    return {};
}

void ProfileService::SetPlayedGame(std::string game)
{
    if (game.size() > 4) game.resize(4);
    std::lock_guard<std::mutex> lock(gPlayedGameMutex);
    gPlayedGame = std::move(game);
}

void ProfileService::SetRankedSearch(std::uint32_t version, int rules)
{
    std::lock_guard<std::mutex> lock(gPlayedGameMutex);
    gRankedSearch = std::to_string(version) + " " + std::to_string(std::max(0, rules));
}

ProfileService::Answer ProfileService::Call(const char* method, const std::string& path, const std::string* body)
{
    HttpRequest request;
    request.url = server_ + path;
    request.method = method;
    // ProfileServerAddress let http:// through only for local addresses.
    request.allow_http = server_.rfind("http://", 0) == 0;
    request.headers.push_back("Accept: application/json");
    if (body)
    {
        request.body = *body;
        request.headers.push_back("Content-Type: application/json");
    }
    if (!token_.empty()) request.headers.push_back("Authorization: Bearer " + token_);
    if (!activity_.empty()) request.headers.push_back("Recharged-Activity: " + activity_);
    if (!match_kind_.empty()) request.headers.push_back("Recharged-Match: " + match_kind_);
    if (!screen_.empty()) request.headers.push_back("Recharged-Screen: " + screen_);
    if (set_game_ > 0) request.headers.push_back("Recharged-Set-Game: " + std::to_string(set_game_));
    {
        std::lock_guard<std::mutex> lock(gPlayedGameMutex);
        if (!gPlayedGame.empty()) request.headers.push_back("Recharged-Game: " + gPlayedGame);
        if (!gRankedSearch.empty()) request.headers.push_back("Recharged-Ranked-Search: " + gRankedSearch);
    }
    request.connect_timeout = 10;
    request.stall_timeout = 20;
    request.max_size = 1u << 20;
    request.cancel = cancel_;
    HttpResponse response;
    try
    {
        response = HttpGet(request);
    }
    catch (const HttpError& e)
    {
        throw ProfileError(e.Cancelled() ? "Cancelled" : std::string("No answer from the server: ") + e.what(), 0,
                           e.Cancelled());
    }
    // Names in it (players, Miis, leaderboards, chats) may need characters
    // the shipped font lacks: the fonts add them.
    NoteNameGlyphs(response.body);
    Answer answer;
    answer.status = response.status;
    const bool success = response.status >= 200 && response.status < 300;
    if (!response.body.empty())
    {
        try
        {
            answer.body = ParseJson(response.body);
        }
        catch (const std::exception&)
        {
            if (success) throw ProfileError("The server's answer is not understood", response.status);
        }
    }
    if (!success)
    {
        std::string message = answer.body["error"].Text();
        if (message.empty()) message = "The server answered " + std::to_string(response.status);
        else message[0] = char(std::toupper(static_cast<unsigned char>(message[0])));
        throw ProfileError(message, response.status, false, answer.body["code"].Text());
    }
    return answer;
}

ProfileServerInfo ProfileService::Info()
{
    try
    {
        const auto answer = Call("GET", "/api/v1/server", nullptr);
        ProfileServerInfo info;
        info.version = answer.body["version"].Text();
        info.discord = answer.body["sign_in"]["discord"].Bool();
        info.test = answer.body["sign_in"]["test"].Bool();
        info.mii = answer.body["sign_in"]["mii"].Bool();
        info.discord_application = answer.body["discord_application"].Text();
        info.ranked_needs_discord = answer.body["ranked_needs_discord"].Bool();
        return info;
    }
    catch (const ProfileError& e)
    {
        if (e.Status() == 404) throw ProfileError("This server has no profile service", 404);
        throw;
    }
}

SignInStart ProfileService::StartSignIn()
{
    const std::string empty = "{}";
    const auto answer = Call("POST", "/api/v1/sign-in", &empty);
    SignInStart start;
    start.id = answer.body["id"].Text();
    start.code = answer.body["code"].Text();
    start.url = answer.body["url"].Text();
    start.expires_in = int(answer.body["expires_in"].Integer().value_or(600));
    start.poll_interval = std::clamp(int(answer.body["poll_interval"].Integer().value_or(2)), 1, 30);
    start.link = answer.body["link"].Bool();
    if (start.id.empty() || start.url.empty()) throw ProfileError("The server's answer is not understood", 200);
    // Only a web page goes to the browser, never another kind of link.
    if (start.url.rfind("https://", 0) != 0 && start.url.rfind("http://", 0) != 0)
        throw ProfileError("The server's answer is not understood", 200);
    for (const char c : start.id)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_')
            throw ProfileError("The server's answer is not understood", 200);
    return start;
}

SignInResult ProfileService::PollSignIn(const std::string& id)
{
    try
    {
        return ParseSignIn(Call("GET", "/api/v1/sign-in/" + id, nullptr).body);
    }
    catch (const ProfileError& e)
    {
        // Refused in an error's words: a Discord account that has a profile
        // of its own, when connecting it to a Mii player's.
        const long code = e.Status();
        if (code == 400 || code == 403 || code == 409)
        {
            SignInResult result;
            result.status = SignInResult::Status::Refused;
            result.message = e.what();
            return result;
        }
        if (code != 404) throw;
        SignInResult result;
        result.status = SignInResult::Status::Expired;
        return result;
    }
}

SignInResult ProfileService::TestSignIn(const std::string& name)
{
    std::string body = "{\"name\":";
    AppendJsonString(body, name);
    body += '}';
    return ParseSignIn(Call("POST", "/api/v1/sign-in/test", &body).body);
}

SignInResult ProfileService::MiiSignIn(const std::string& name)
{
    std::string body = "{\"name\":";
    AppendJsonString(body, name);
    body += '}';
    return ParseSignIn(Call("POST", "/api/v1/sign-in/mii", &body).body);
}

bool ProfileServerInfo::AtLeast(int major, int minor, int patch) const
{
    int parts[3] = {0, 0, 0};
    if (std::sscanf(version.c_str(), "%d.%d.%d", &parts[0], &parts[1], &parts[2]) < 2) return false;
    if (parts[0] != major) return parts[0] > major;
    if (parts[1] != minor) return parts[1] > minor;
    return parts[2] >= patch;
}

SignInResult ProfileService::SaveSignIn(std::uint64_t user_id, const std::string& gsbrcd)
{
    const auto body = SaveBody(user_id, gsbrcd);
    return ParseSignIn(Call("POST", "/api/v1/sign-in/save", &body).body);
}

SignInResult ProfileService::TakeOver(const std::string& takeover)
{
    std::string body = "{\"takeover\":";
    AppendJsonString(body, takeover);
    body += '}';
    return ParseSignIn(Call("POST", "/api/v1/sign-in/take-over", &body).body);
}

bool ProfileService::NameFree(const std::string& name)
{
    return Call("GET", "/api/v1/names?name=" + QueryValue(name), nullptr).body["free"].Bool();
}

ProfilePlayer ProfileService::Rename(const std::string& name)
{
    std::string body = "{\"name\":";
    AppendJsonString(body, name);
    body += '}';
    return ParsePlayer(Call("PUT", "/api/v1/me/name", &body).body);
}

ProfilePlayer ProfileService::ChooseMii(const std::string& record)
{
    const std::string body = "{\"data\":\"" + Base64Encode(record) + "\"}";
    return ParsePlayer(Call("PUT", "/api/v1/me/mii", &body).body);
}

ProfilePlayer ProfileService::DisconnectDiscord()
{
    return ParsePlayer(Call("DELETE", "/api/v1/me/discord", nullptr).body);
}

ProfilePlayer ProfileService::TakeOverSave(std::uint64_t user_id, const std::string& gsbrcd)
{
    const auto body = SaveBody(user_id, gsbrcd);
    return ParsePlayer(Call("POST", "/api/v1/me/take-over-save", &body).body);
}

ProfileRestore ProfileService::Restore()
{
    const auto answer = Call("GET", "/api/v1/me/restore", nullptr);
    ProfileRestore restore;
    if (const auto mii = Base64Decode(answer.body["mii"].Text()); mii && mii->size() == 74) restore.mii = *mii;
    for (const auto& item : answer.body["slots"].Items())
    {
        ProfileRestore::Slot slot;
        slot.profile_id = std::int32_t(item["profile_id"].Integer().value_or(0));
        slot.game = item["game"].Text();
        slot.friend_code = item["friend_code"].Text();
        if (const auto bytes = Base64Decode(item["data"].Text())) slot.bytes = *bytes;
        if (slot.profile_id > 0 && !slot.bytes.empty()) restore.slots.push_back(std::move(slot));
    }
    return restore;
}

std::vector<std::pair<std::uint32_t, std::string>> ProfileService::KnownWfc(
    const std::vector<std::uint32_t>& profile_ids)
{
    std::string body = "{\"profile_ids\":[";
    for (std::size_t i = 0; i < profile_ids.size(); ++i)
        body += (i ? "," : "") + std::to_string(profile_ids[i]);
    body += "]}";
    const auto answer = Call("POST", "/api/v1/sign-in/wfc/known", &body);
    std::vector<std::pair<std::uint32_t, std::string>> known;
    for (const auto& profile : answer.body["profiles"].Items())
    {
        const auto id = profile["profile_id"].Integer().value_or(0);
        if (id > 0 && id <= 0xFFFFFFFFll) known.emplace_back(std::uint32_t(id), profile["sign_in"].Text());
    }
    return known;
}

std::vector<RuleSet> ProfileService::RuleSets()
{
    std::vector<RuleSet> sets;
    const auto answer = Call("GET", "/api/v1/rules", nullptr);
    for (const auto& value : answer.body["rule_sets"].Items())
    {
        RuleSet set;
        set.id = value["id"].Integer().value_or(0);
        set.name = value["name"].Text();
        set.rules = ParseRules(value["rules"]);
        set.hash = value["hash"].Text();
        set.official = value["official"].Bool();
        sets.push_back(std::move(set));
    }
    return sets;
}

ProfilePlayer ProfileService::Me() { return ParsePlayer(Call("GET", "/api/v1/me", nullptr).body); }

void ProfileService::SignOut()
{
    const std::string empty = "{}";
    Call("POST", "/api/v1/sign-out", &empty);
}

// This build's games play two against one (servers from 1.3.39 ask; older
// ones refuse such a set and don't mind).
static constexpr const char* kPlaysUneven = ",\"uneven\":true";
// The player lets anyone watch the set; left out when they don't.
static constexpr const char* kViewable = ",\"viewable\":true";

ProfileMatch ProfileService::Challenge(const std::string& opponent, std::int64_t rule_set)
{
    std::string body = "{\"opponent\":";
    AppendJsonString(body, opponent);
    body += ",\"rule_set\":" + Integer(rule_set) + kPlaysUneven + "}";
    return ParseMatch(Call("POST", "/api/v1/matches", &body).body);
}

ProfileMatch ProfileService::ChallengePlayer(std::int64_t opponent_id, const MatchRules& rules, const std::string& name,
                                             bool discord_friend, bool ready_check, bool viewable)
{
    std::string body = "{\"opponent_id\":" + Integer(opponent_id) + ",\"rules\":" + RulesJson(rules);
    if (!name.empty())
    {
        body += ",\"name\":";
        AppendJsonString(body, name);
    }
    if (discord_friend) body += ",\"discord_friend\":true";
    if (ready_check) body += ",\"ready_check\":true";
    if (viewable) body += kViewable;
    body += kPlaysUneven;
    body += "}";
    return ParseMatch(Call("POST", "/api/v1/matches", &body).body);
}

ProfileMatch ProfileService::ChallengePlayer(std::int64_t opponent_id, std::int64_t rule_set, bool discord_friend,
                                             bool ready_check, bool viewable)
{
    std::string body = "{\"opponent_id\":" + Integer(opponent_id) + ",\"rule_set\":" + Integer(rule_set);
    if (discord_friend) body += ",\"discord_friend\":true";
    if (ready_check) body += ",\"ready_check\":true";
    if (viewable) body += kViewable;
    body += kPlaysUneven;
    body += "}";
    return ParseMatch(Call("POST", "/api/v1/matches", &body).body);
}

ProfileMatch ProfileService::Coop(std::int64_t rule_set, const MatchRules& rules, const std::string& name,
                                  bool ready_check)
{
    std::string body = "{\"coop\":true";
    if (ready_check) body += ",\"ready_check\":true";
    if (rule_set > 0) body += ",\"rule_set\":" + Integer(rule_set);
    else
    {
        body += ",\"rules\":" + RulesJson(rules);
        if (!name.empty())
        {
            body += ",\"name\":";
            AppendJsonString(body, name);
        }
    }
    body += "}";
    return ParseMatch(Call("POST", "/api/v1/matches", &body).body);
}

static ProfileSearch ParseSearch(const JsonValue& value)
{
    ProfileSearch search;
    search.rule_set = value["rule_set"].Text();
    search.rules = ParseRules(value["rules"]);
    search.since = value["since"].Integer().value_or(0);
    search.asked = int(value["asked"].Integer().value_or(0));
    return search;
}

static RankedQueueStatus ParseRankedQueue(const JsonValue& body)
{
    RankedQueueStatus status;
    const auto& names = body.Names();
    status.known = std::find(names.begin(), names.end(), "ranked_queue") != names.end();
    if (const auto& entry = body["ranked_queue"]; entry.IsObject()) {
        RankedQueueEntry made;
        made.since = entry["since"].Integer().value_or(0);
        made.via = entry["via"].Text();
        made.state = entry["state"].Text();
        if (const auto& offer = entry["offer"]; offer.IsObject()) {
            made.offer = true;
            made.expires_in = int(std::max<std::int64_t>(0, offer["expires_in"].Integer().value_or(0)));
            made.accepted = offer["accepted"].Bool();
            made.opponent_accepted = offer["opponent_accepted"].Bool();
        }
        made.notice = entry["notice"].Text();
        status.entry = std::move(made);
    }
    if (const auto& ended = body["ranked_queue_ended"]; ended.IsObject())
        status.ended = RankedQueueEnded{ended["outcome"].Text(), ended["left_for"].Text(),
                                        int(ended["secs_ago"].Integer().value_or(0))};
    if (const auto& waiting = body["ranked_waiting"]; waiting.IsObject()) {
        status.others_waiting = int(waiting["count"].Integer().value_or(0));
        status.others_since = waiting["since"].Integer().value_or(0);
    }
    if (const auto& searching = body["ranked_searching"]; searching.IsObject()) {
        status.others_searching = int(searching["count"].Integer().value_or(0));
        status.searching_since = searching["since"].Integer().value_or(0);
    }
    return status;
}

std::optional<ProfileMatch> ProfileService::CurrentMatch(int* poll_interval, std::optional<ProfileSearch>* search,
                                                         std::int64_t* server_time, RankedQueueStatus* queue)
{
    const auto answer = Call("GET", "/api/v1/matches/current", nullptr);
    if (poll_interval)
        if (const auto interval = answer.body["poll_interval"].Integer(); interval && *interval >= 1 && *interval <= 60)
            *poll_interval = int(*interval);
    if (search)
    {
        search->reset();
        if (answer.body["search"].IsObject()) *search = ParseSearch(answer.body["search"]);
    }
    if (server_time) *server_time = answer.body["server_time"].Integer().value_or(0);
    if (queue) *queue = ParseRankedQueue(answer.body);
    const auto& match = answer.body["match"];
    if (!match.IsObject()) return std::nullopt;
    return ParseMatch(match);
}

ProfileSearch ProfileService::StartSearch(std::int64_t rule_set, const MatchRules& rules, const std::string& name,
                                          const std::string& game)
{
    std::string body = rule_set > 0 ? "{\"rule_set\":" + Integer(rule_set) : "{\"rules\":" + RulesJson(rules);
    if (rule_set <= 0 && !name.empty())
    {
        body += ",\"name\":";
        AppendJsonString(body, name);
    }
    body += ",\"game\":";
    AppendJsonString(body, game);
    body += "}";
    return ParseSearch(Call("POST", "/api/v1/search", &body).body["search"]);
}

void ProfileService::StopSearch() { Call("DELETE", "/api/v1/search", nullptr); }

RankedQueueStatus ProfileService::JoinRankedQueue(const std::string& game, const std::string& via)
{
    std::string body = "{\"game\":";
    AppendJsonString(body, game);
    body += ",\"via\":";
    AppendJsonString(body, via);
    body += "}";
    return ParseRankedQueue(Call("POST", "/api/v1/ranked/queue", &body).body);
}

void ProfileService::LeaveRankedQueue(const std::string& left_for)
{
    // (Lowercase letters only: nothing to escape.)
    Call("DELETE", left_for.empty() ? std::string("/api/v1/ranked/queue") : "/api/v1/ranked/queue?for=" + left_for,
         nullptr);
}

RankedQueueStatus ProfileService::AnswerRankedQueue(bool accept)
{
    std::string body = accept ? "{\"accept\":true}" : "{\"accept\":false}";
    return ParseRankedQueue(Call("POST", "/api/v1/ranked/queue/answer", &body).body);
}

RankedQueuePairing ProfileService::RankedQueueReady(unsigned profile_id, bool met)
{
    std::string body = "{\"profile_id\":" + std::to_string(profile_id) + ",\"met\":" + (met ? "true" : "false") + "}";
    const auto answer = Call("POST", "/api/v1/ranked/queue/ready", &body);
    return {answer.body["paired"].Bool(),
            unsigned(std::max<std::int64_t>(0, answer.body["opponent_profile"].Integer().value_or(0)))};
}

RankedQueueStatus ProfileService::RankedQueueFailed(const std::string& why)
{
    std::string body = "{\"why\":";
    AppendJsonString(body, why);
    body += "}";
    return ParseRankedQueue(Call("POST", "/api/v1/ranked/queue/failed", &body).body);
}

namespace
{
// A Rush as the server says it (its "rush"), and an answer's standings.
RankedRush ParseRush(const JsonValue& rush)
{
    RankedRush result;
    result.id = rush["id"].Integer().value_or(0);
    result.name = rush["name"].Text();
    result.stage = rush["stage"].Text();
    result.starts_at = rush["starts_at"].Integer().value_or(0);
    result.ends_at = rush["ends_at"].Integer().value_or(0);
    result.rule_set = rush["rule_set"]["name"].Text();
    // A server before 1.3.38 doesn't say: it shows every Rush's standings.
    const auto& names = rush.Names();
    result.published = std::find(names.begin(), names.end(), "published_at") == names.end()
        || !rush["published_at"].IsNull();
    return result;
}

RushRow ParseRushRow(const JsonValue& value)
{
    RushRow result;
    result.place = int(value["place"].Integer().value_or(0));
    result.player_id = value["player_id"].Integer().value_or(0);
    result.name = value["name"].Text();
    result.wins = int(value["wins"].Integer().value_or(0));
    result.losses = int(value["losses"].Integer().value_or(0));
    return result;
}

std::optional<RankedRush> ParseRushAnswer(const JsonValue& body)
{
    if (!body["rush"].IsObject()) return std::nullopt;
    RankedRush result = ParseRush(body["rush"]);
    result.now = body["now"].Integer().value_or(0);
    result.players = int(body["players"].Integer().value_or(0));
    for (const auto& value : body["standings"].Items()) result.standings.push_back(ParseRushRow(value));
    if (body["me"].IsObject()) result.me = ParseRushRow(body["me"]);
    return result;
}
} // namespace

std::optional<RankedRush> ProfileService::CurrentRush()
{
    return ParseRushAnswer(Call("GET", "/api/v1/rushes/current", nullptr).body);
}

std::vector<RankedRush> ProfileService::BoardRushes()
{
    const auto answer = Call("GET", "/api/v1/rushes", nullptr);
    std::vector<RankedRush> rushes;
    for (const auto& value : answer.body["rushes"].Items())
    {
        rushes.push_back(ParseRush(value));
        rushes.back().now = answer.body["now"].Integer().value_or(0);
    }
    return rushes;
}

RankedRush ProfileService::RushStandings(std::int64_t id)
{
    auto rush = ParseRushAnswer(Call("GET", "/api/v1/rushes/" + std::to_string(id), nullptr).body);
    if (!rush) throw std::runtime_error("The server answered with no Ranked Rush.");
    return std::move(*rush);
}

Leaderboard ProfileService::RankedLeaderboard()
{
    const auto answer = Call("GET", "/api/v1/leaderboard", nullptr);
    const auto entry = [](const JsonValue& value) {
        LeaderboardEntry row;
        row.rank = int(value["rank"].Integer().value_or(0));
        row.mii = value["mii"].Text();
        row.player = value["player"].Text();
        if (const auto wins = value["wins"].Integer()) row.wins = int(*wins);
        if (const auto losses = value["losses"].Integer()) row.losses = int(*losses);
        row.points = int(value["points"].Integer().value_or(0));
        row.region = int(value["region"].Integer().value_or(0));
        row.you = value["you"].Bool();
        return row;
    };
    const auto board = [&](const JsonValue& value) {
        LeaderboardBoard result;
        result.first_day = value["first_day"].Text();
        result.last_day = value["last_day"].Text();
        result.players = int(value["players"].Integer().value_or(0));
        for (const auto& row : value["top"].Items()) result.top.push_back(entry(row));
        if (value["you"].IsObject()) result.you = entry(value["you"]);
        return result;
    };
    Leaderboard leaderboard;
    leaderboard.season = board(answer.body["season"]);
    leaderboard.daily = board(answer.body["daily"]);
    if (const auto& ladder = answer.body["mariostrikers"]; ladder.IsObject())
    {
        Ladder result;
        result.season = ladder["season"]["name"].Text();
        result.ends_at = ladder["season"]["ends_at"].Text();
        result.players = int(ladder["players"].Integer().value_or(0));
        for (const auto& value : ladder["rows"].Items())
        {
            LadderRow row;
            row.position = int(value["position"].Integer().value_or(0));
            row.name = value["name"].Text();
            row.rank = value["rank"].Text();
            row.tier = value["tier"].Text();
            row.elo = int(value["elo"].Integer().value_or(0));
            row.wins = int(value["wins"].Integer().value_or(0));
            row.losses = int(value["losses"].Integer().value_or(0));
            row.you = value["you"].Bool();
            result.rows.push_back(std::move(row));
        }
        leaderboard.mariostrikers = std::move(result);
    }
    return leaderboard;
}

PlayerStats ProfileService::Stats()
{
    const auto answer = Call("GET", "/api/v1/me/stats", nullptr);
    const auto count = [](const JsonValue& value) { return int(value.Integer().value_or(0)); };
    const auto record = [&](const JsonValue& value) {
        StatsRecord record;
        const auto& series = value["series"];
        record.series_played = count(series["played"]);
        record.series_won = count(series["won"]);
        record.series_lost = count(series["lost"]);
        record.series_drawn = count(series["drawn"]);
        const auto& games = value["games"];
        record.games_played = count(games["played"]);
        record.games_won = count(games["won"]);
        record.games_lost = count(games["lost"]);
        record.games_drawn = count(games["drawn"]);
        record.goals_for = count(games["goals_for"]);
        record.goals_against = count(games["goals_against"]);
        return record;
    };
    PlayerStats stats;
    stats.today = answer.body["today"].Text();
    stats.season_first_day = answer.body["season"]["first_day"].Text();
    stats.season_last_day = answer.body["season"]["last_day"].Text();
    for (const auto& item : answer.body["modes"].Items())
        stats.modes.push_back(
            {item["mode"].Text(), record(item["all"]), record(item["season"]), record(item["today"])});
    return stats;
}

int ProfileService::UploadMiis(const std::vector<UploadedMii>& miis)
{
    std::string body = "{\"miis\":[";
    for (std::size_t n = 0; n < miis.size() && n < 32; ++n)
    {
        if (n) body += ",";
        body += "{\"profile_id\":" + std::to_string(miis[n].profile_id) + ",\"data\":\""
            + Base64Encode(miis[n].record) + "\"";
        if (!miis[n].slot.empty()) body += ",\"slot\":\"" + Base64Encode(miis[n].slot) + "\"";
        body += "}";
    }
    body += "]}";
    return int(Call("POST", "/api/v1/me/miis", &body).body["stored"].Integer().value_or(0));
}

PlayerLists ProfileService::Players()
{
    const auto answer = Call("GET", "/api/v1/players", nullptr);
    PlayerLists lists;
    lists.recent = ParsePlayers(answer.body["recent"]);
    lists.friends = ParsePlayers(answer.body["friends"]);
    lists.requests = ParsePlayers(answer.body["requests"]);
    lists.requests_sent = ParsePlayers(answer.body["requests_sent"]);
    if (answer.body["blocked"].IsArray()) lists.blocked = ParsePlayers(answer.body["blocked"]);
    lists.mii_friends = ParseMiis(answer.body["mii_friends"]);
    if (const auto count = answer.body["available_count"].Integer()) lists.available_count = int(*count);
    else if (answer.body["available"].IsArray()) lists.available_count = int(answer.body["available"].Items().size());
    return lists;
}

std::vector<MiiProfile> ProfileService::AddMiiFriend(std::int32_t profile_id)
{
    const std::string body = "{\"profile_id\":" + Integer(profile_id) + "}";
    return ParseMiis(Call("POST", "/api/v1/friends/miis", &body).body["mii_friends"]);
}

std::vector<MiiProfile> ProfileService::RemoveMiiFriend(std::int32_t profile_id)
{
    return ParseMiis(Call("DELETE", "/api/v1/friends/miis/" + Integer(profile_id), nullptr).body["mii_friends"]);
}

std::optional<ProfileParty> ProfileService::Party()
{
    try
    {
        return ParseParty(Call("GET", "/api/v1/party", nullptr).body);
    }
    catch (const ProfileError& e)
    {
        if (e.Status() == 404 || e.Status() == 405) return std::nullopt;
        throw;
    }
}

ProfileParty ProfileService::InviteToParty(std::int64_t player, bool discord_friend)
{
    std::string body = "{\"player_id\":" + Integer(player);
    if (discord_friend) body += ",\"discord_friend\":true";
    body += "}";
    return ParseParty(Call("POST", "/api/v1/party/invites", &body).body);
}

ProfileParty ProfileService::AcceptPartyInvite(std::int64_t player)
{
    return ParseParty(Call("POST", "/api/v1/party/invites/" + Integer(player) + "/accept", nullptr).body);
}

ProfileParty ProfileService::EndPartyInvite(std::int64_t player)
{
    return ParseParty(Call("DELETE", "/api/v1/party/invites/" + Integer(player), nullptr).body);
}

ProfileParty ProfileService::MakePartyLeader(std::int64_t player)
{
    const std::string body = "{\"player_id\":" + Integer(player) + "}";
    return ParseParty(Call("PUT", "/api/v1/party/leader", &body).body);
}

ProfileParty ProfileService::KickFromParty(std::int64_t player)
{
    return ParseParty(Call("DELETE", "/api/v1/party/members/" + Integer(player), nullptr).body);
}

ProfileParty ProfileService::LeaveParty()
{
    return ParseParty(Call("DELETE", "/api/v1/party", nullptr).body);
}

ProfileParty ProfileService::SetPartyGuest(bool guest)
{
    const std::string body = std::string("{\"guest\":") + (guest ? "true" : "false") + "}";
    return ParseParty(Call("PUT", "/api/v1/party/guest", &body).body);
}

bool ProfileService::SetAvailable(bool available)
{
    const std::string body = std::string("{\"available\":") + (available ? "true" : "false") + "}";
    return Call("PUT", "/api/v1/me/available", &body).body["available"].Bool();
}

ProfilePlayer ProfileService::ChooseCountry(const std::string& choice)
{
    std::string body = "{\"country\":";
    AppendJsonString(body, choice);
    body += '}';
    return ParsePlayer(Call("PUT", "/api/v1/me/country", &body).body);
}

namespace
{
StadiumPreferences ParseStadiums(const JsonValue& body)
{
    StadiumPreferences preferences;
    for (const auto& stadium : body["liked"].Items()) preferences.liked.push_back(stadium.Text());
    for (const auto& stadium : body["disliked"].Items()) preferences.disliked.push_back(stadium.Text());
    return preferences;
}
} // namespace

StadiumPreferences ProfileService::Stadiums()
{
    return ParseStadiums(Call("GET", "/api/v1/me/stadiums", nullptr).body);
}

StadiumPreferences ProfileService::ChooseStadiums(const StadiumPreferences& preferences)
{
    const auto list = [](const std::vector<std::string>& stadiums) {
        std::string text = "[";
        for (const auto& stadium : stadiums)
        {
            if (text.size() > 1) text += ',';
            AppendJsonString(text, stadium);
        }
        return text + ']';
    };
    const std::string body = "{\"liked\":" + list(preferences.liked) + ",\"disliked\":" + list(preferences.disliked)
        + '}';
    return ParseStadiums(Call("PUT", "/api/v1/me/stadiums", &body).body);
}

std::string ProfileService::RankedStadium(unsigned opponent_profile)
{
    const std::string body = "{\"opponent\":" + std::to_string(opponent_profile) + "}";
    return Call("POST", "/api/v1/ranked/stadium", &body).body["stadium"].Text();
}

std::vector<ProfilePlayer> ProfileService::AddFriend(std::int64_t player_id)
{
    const std::string body = "{\"player_id\":" + Integer(player_id) + "}";
    return ParsePlayers(Call("POST", "/api/v1/friends", &body).body["friends"]);
}

std::vector<ProfilePlayer> ProfileService::AddFriend(const std::string& name)
{
    std::string body = "{\"name\":";
    AppendJsonString(body, name);
    body += "}";
    return ParsePlayers(Call("POST", "/api/v1/friends", &body).body["friends"]);
}

std::vector<ProfilePlayer> ProfileService::RemoveFriend(std::int64_t player_id)
{
    return ParsePlayers(Call("DELETE", "/api/v1/friends/" + Integer(player_id), nullptr).body["friends"]);
}

void ProfileService::BlockPlayer(std::int64_t player_id)
{
    const std::string body = "{\"player_id\":" + Integer(player_id) + "}";
    Call("POST", "/api/v1/blocks", &body);
}

void ProfileService::UnblockPlayer(std::int64_t player_id)
{
    Call("DELETE", "/api/v1/blocks/" + Integer(player_id), nullptr);
}

namespace
{
DiscordTokens ParseDiscordTokens(const JsonValue& value)
{
    DiscordTokens tokens;
    tokens.access_token = value["access_token"].Text();
    tokens.refresh_token = value["refresh_token"].Text();
    tokens.expires_in = value["expires_in"].Integer().value_or(0);
    if (tokens.access_token.empty() || tokens.refresh_token.empty())
        throw ProfileError("The server's Discord tokens are incomplete", 0);
    return tokens;
}
} // namespace

DiscordTokens ProfileService::DiscordToken(const std::string& code, const std::string& verifier,
                                           const std::string& redirect_uri)
{
    std::string body = "{\"code\":";
    AppendJsonString(body, code);
    body += ",\"code_verifier\":";
    AppendJsonString(body, verifier);
    body += ",\"redirect_uri\":";
    AppendJsonString(body, redirect_uri);
    body += "}";
    return ParseDiscordTokens(Call("POST", "/api/v1/discord/token", &body).body);
}

DiscordTokens ProfileService::RefreshDiscordToken(const std::string& refresh_token)
{
    std::string body = "{\"refresh_token\":";
    AppendJsonString(body, refresh_token);
    body += "}";
    return ParseDiscordTokens(Call("POST", "/api/v1/discord/token", &body).body);
}

std::vector<ProfilePlayer> ProfileService::PlayersByDiscord(const std::vector<std::string>& discord_ids)
{
    std::string body = "{\"ids\":[";
    for (std::size_t i = 0; i < discord_ids.size(); ++i)
    {
        if (i) body += ',';
        AppendJsonString(body, discord_ids[i]);
    }
    body += "]}";
    return ParsePlayers(Call("POST", "/api/v1/players/discord", &body).body["players"]);
}

std::vector<ProfilePlayer> ProfileService::FindPlayers(const std::string& name)
{
    return ParsePlayers(Call("GET", "/api/v1/players/search?q=" + QueryValue(name), nullptr).body["players"]);
}

WfcPlayer ProfileService::WfcStanding(unsigned profile_id)
{
    const auto answer = Call("GET", "/api/v1/wfc/" + std::to_string(profile_id) + "/mariostrikers", nullptr);
    WfcPlayer player;
    if (auto standing = ParseMarioStrikers(answer.body["mariostrikers"]); !standing.Empty())
        player.standing = std::move(standing);
    player.country = CountryCode(answer.body["country"], answer.body["region"]);
    player.avatar_url = answer.body["avatar_url"].Text();
    player.name = answer.body["name"].Text();
    return player;
}

OwnStanding ProfileService::WfcOwnStanding(unsigned profile_id)
{
    const auto answer = Call("GET", "/api/v1/wfc/" + std::to_string(profile_id) + "/mariostrikers", nullptr);
    OwnStanding own;
    if (auto standing = ParseMarioStrikers(answer.body["mariostrikers"]); !standing.Empty())
        own.standing = std::move(standing);
    const auto ticket = Base64Decode(answer.body["ranked_ticket"]["ticket"].Text());
    const auto key = Base64Decode(answer.body["ranked_ticket"]["key"].Text());
    if (ticket && key && ticket->size() == kRankedTicketBytes && key->size() == kRankedTicketKeyBytes)
        own.ticket = SignedRankedTicket{*ticket, *key};
    own.needs_site_profile = answer.body["ranked_blocked"].Text() == "mariostrikers_profile";
    own.avatar_url = answer.body["avatar_url"].Text();
    return own;
}

MarioStrikersXpAnswer ProfileService::Xp(std::int64_t match)
{
    const auto answer = Call("GET", "/api/v1/me/mariostrikers/xp"
                                 + (match > 0 ? "?match_id=" + std::to_string(match) : std::string()), nullptr);
    MarioStrikersXpAnswer result;
    if (const JsonValue& value = answer.body["xp"]; value.IsObject())
    {
        MarioStrikersXp xp;
        xp.level = value["level"].Integer().value_or(0);
        xp.in_level = value["xp_in_level"].Integer().value_or(0);
        xp.for_level = value["xp_for_level"].Integer();
        xp.daily_bonus = value["daily_bonus_available"].Bool();
        xp.boosted_left = value["boosted_matches_left"].Integer().value_or(0);
        result.xp = xp;
    }
    if (const JsonValue& value = answer.body["match"]; value.IsObject())
    {
        MarioStrikersMatchXp gained;
        gained.status = value["status"].Text();
        gained.gained = value["gained"].Integer().value_or(0);
        const JsonValue& parts = value["parts"];
        gained.match = parts["match"].Integer().value_or(0);
        gained.goals = parts["goals"].Integer().value_or(0);
        gained.win = parts["win"].Integer().value_or(0);
        gained.boost = parts["boost"].Integer().value_or(0);
        gained.reduction = parts["reduction"].Integer().value_or(0);
        gained.daily_bonus = parts["daily_bonus"].Integer().value_or(0);
        for (const JsonValue& rule : value["reduced_by"].Items()) gained.reduced_by.push_back(rule.Text());
        gained.reason = value["reason"].Text();
        gained.level_before = value["level_before"].Integer().value_or(0);
        gained.level_after = value["level_after"].Integer().value_or(0);
        if (const JsonValue& title = value["title"]; !title["title"].Text().empty())
            gained.title = MarioStrikersTitle{title["code"].Text(), title["title"].Text(), title["title_style"].Text()};
        result.match = std::move(gained);
    }
    return result;
}

MarioStrikersTitles ProfileService::Titles()
{
    const auto answer = Call("GET", "/api/v1/me/mariostrikers/titles", nullptr);
    MarioStrikersTitles titles;
    titles.selected = answer.body["selected"].Text();
    titles.locked_until = answer.body["locked_until"].Text();
    for (const auto& entry : answer.body["titles"].Items())
    {
        MarioStrikersTitle title;
        title.code = entry["code"].Text();
        title.title = entry["title"].Text();
        title.title_style = entry["title_style"].Text();
        if (!title.code.empty() && !title.title.empty()) titles.titles.push_back(std::move(title));
    }
    return titles;
}

std::optional<MarioStrikersStanding> ProfileService::PickTitle(const std::string& discord_access_token,
                                                               const std::string& code)
{
    std::string body = "{\"discord_access_token\":";
    AppendJsonString(body, discord_access_token);
    body += ",\"title\":";
    AppendJsonString(body, code);
    body += '}';
    auto standing = ParseMarioStrikers(Call("PUT", "/api/v1/me/mariostrikers/title", &body).body["mariostrikers"]);
    if (standing.Empty()) return std::nullopt;
    return standing;
}

std::vector<ProfilePlayer> FindDiscordPlayers(ProfileService& api, const std::vector<std::string>& discord_ids)
{
    // As many at once as the server takes.
    constexpr std::size_t kPart = 200;
    const std::size_t count = std::min(discord_ids.size(), kDiscordFriendsLookedUp);
    std::vector<ProfilePlayer> found;
    try
    {
        for (std::size_t first = 0; first < count; first += kPart)
        {
            const std::vector<std::string> part(discord_ids.begin() + std::ptrdiff_t(first),
                                                discord_ids.begin() + std::ptrdiff_t(std::min(count, first + kPart)));
            for (auto& player : api.PlayersByDiscord(part)) found.push_back(std::move(player));
        }
    }
    catch (const ProfileError& e)
    {
        // A server before 1.2.0 can't tell.
        if (e.Status() != 404) throw;
    }
    std::sort(found.begin(), found.end(), [](const ProfilePlayer& a, const ProfilePlayer& b) {
        if (a.online != b.online) return a.online;
        return a.name < b.name;
    });
    return found;
}

ChatPage ProfileService::Chat(std::int64_t player_id, std::int64_t after)
{
    std::string path = "/api/v1/chat/" + Integer(player_id);
    if (after > 0) path += "?after=" + Integer(after);
    const auto answer = Call("GET", path, nullptr);
    ChatPage page;
    for (const auto& message : answer.body["messages"].Items()) page.messages.push_back(ParseChatMessage(message));
    page.can_send = answer.body["can_send"].Bool();
    return page;
}

ChatMessage ProfileService::SendChat(std::int64_t player_id, const std::string& body)
{
    std::string request = "{\"body\":";
    AppendJsonString(request, body);
    request += "}";
    return ParseChatMessage(Call("POST", "/api/v1/chat/" + Integer(player_id), &request).body);
}

std::string DescribeLastOnline(std::int64_t now, std::optional<std::int64_t> when)
{
    if (!when) return "Not online yet";
    const std::int64_t seconds = std::max<std::int64_t>(0, now - *when);
    const auto count = [](std::int64_t value, const char* unit) {
        return std::to_string(value) + " " + unit + (value == 1 ? "" : "s") + " ago";
    };
    std::string text;
    if (seconds < 120) text = "just now";
    else if (seconds < 3600) text = count(seconds / 60, "minute");
    else if (seconds < 86400) text = count(seconds / 3600, "hour");
    else if (seconds < 2 * 86400) text = "yesterday";
    else if (seconds < 30 * 86400) text = count(seconds / 86400, "day");
    else
    {
        // Longer ago: the day, and the year when it was another.
        const std::time_t then = std::time_t(*when), today = std::time_t(now);
        std::tm then_local{}, now_local{};
#ifdef _WIN32
        localtime_s(&then_local, &then);
        localtime_s(&now_local, &today);
#else
        localtime_r(&then, &then_local);
        localtime_r(&today, &now_local);
#endif
        char day[32];
        std::strftime(day, sizeof day, then_local.tm_year == now_local.tm_year ? "%d %B" : "%d %B %Y", &then_local);
        text = std::string("on ") + (day[0] == '0' ? day + 1 : day);
    }
    return "Last online " + text;
}

std::string DescribeChatTime(std::int64_t now, std::int64_t when)
{
    const auto local = [](std::int64_t seconds) {
        const std::time_t time = std::time_t(seconds);
        std::tm value{};
#ifdef _WIN32
        localtime_s(&value, &time);
#else
        localtime_r(&time, &value);
#endif
        return value;
    };
    const std::tm then = local(when), today = local(now), yesterday = local(now - 86400);
    char clock[16];
    std::strftime(clock, sizeof clock, "%H:%M", &then);
    const auto same_day = [&](const std::tm& a) { return a.tm_year == then.tm_year && a.tm_yday == then.tm_yday; };
    if (same_day(today)) return clock;
    if (same_day(yesterday)) return texts::T("common.dates.yesterday", {{"time", clock}});
    static constexpr std::array<const char*, 12> kMonths{"january", "february", "march",     "april",
                                                         "may",     "june",     "july",      "august",
                                                         "september", "october", "november", "december"};
    const std::string month = texts::T(std::string("common.dates.months.") + kMonths[std::size_t(then.tm_mon) % 12]);
    const std::string day = std::to_string(then.tm_mday);
    if (then.tm_year == today.tm_year)
        return texts::T("common.dates.day", {{"day", day}, {"month", month}, {"time", clock}});
    return texts::T("common.dates.day_year",
                    {{"day", day}, {"month", month}, {"year", std::to_string(1900 + then.tm_year)}, {"time", clock}});
}

std::vector<ProfileTournament> ProfileService::Tournaments()
{
    std::vector<ProfileTournament> tournaments;
    const auto answer = Call("GET", "/api/v1/tournaments", nullptr);
    for (const auto& item : answer.body["tournaments"].Items()) tournaments.push_back(ParseTournament(item));
    return tournaments;
}

TournamentPage ProfileService::Tournament(std::int64_t id)
{
    return ParseTournamentPage(Call("GET", "/api/v1/tournaments/" + Integer(id), nullptr).body);
}

TournamentPage ProfileService::JoinTournament(std::int64_t id)
{
    const std::string empty = "{}";
    return ParseTournamentPage(Call("POST", "/api/v1/tournaments/" + Integer(id) + "/join", &empty).body);
}

TournamentPage ProfileService::LeaveTournament(std::int64_t id)
{
    return ParseTournamentPage(Call("DELETE", "/api/v1/tournaments/" + Integer(id) + "/join", nullptr).body);
}

std::optional<ProfileMatch> ProfileService::TournamentReady(std::int64_t id, std::int64_t set, bool ready)
{
    const std::string body = ready ? "{\"ready\":true}" : "{\"ready\":false}";
    const auto answer
        = Call("POST", "/api/v1/tournaments/" + Integer(id) + "/sets/" + Integer(set) + "/ready", &body);
    const auto& match = answer.body["match"];
    if (!match.IsObject()) return std::nullopt;
    return ParseMatch(match);
}

ProfileMatch ProfileService::ReadyToPlay(std::int64_t match, bool ready)
{
    const std::string body = ready ? "{\"ready\":true}" : "{\"ready\":false}";
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/ready-to-play", &body).body);
}

namespace
{
// A rematch's body, or its accept's: the stadium the player picked, if any;
// `extra` (its own fields, each with its comma first) after it.
std::string StadiumPick(const std::string& stadium, const std::string& extra = {})
{
    if (stadium.empty()) return extra.empty() ? "{}" : "{" + extra.substr(1) + "}";
    std::string body = "{\"stadium\":";
    AppendJsonString(body, stadium);
    return body + extra + "}";
}
} // namespace

ProfileMatch ProfileService::Rematch(std::int64_t match, const std::string& stadium, bool ready_check, bool viewable)
{
    const std::string body = StadiumPick(
        stadium, std::string(ready_check ? ",\"ready_check\":true" : "") + (viewable ? kViewable : "") + kPlaysUneven);
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/rematch", &body).body);
}

ProfileMatch ProfileService::Accept(std::int64_t match, const std::string& stadium, bool viewable)
{
    const std::string body = StadiumPick(stadium, std::string(viewable ? kViewable : "") + kPlaysUneven);
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/accept", &body).body);
}

ProfileMatch ProfileService::AnswerReadyCheck(std::int64_t match, bool ready, const std::string& stadium,
                                              bool viewable)
{
    const std::string body =
        ready ? StadiumPick(stadium, std::string(",\"ready\":true") + (viewable ? kViewable : "") + kPlaysUneven)
              : StadiumPick({}, ",\"ready\":false");
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/ready-check", &body).body);
}

ProfileMatch ProfileService::Decline(std::int64_t match)
{
    const std::string empty = "{}";
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/decline", &empty).body);
}

ProfileMatch ProfileService::Cancel(std::int64_t match)
{
    const std::string empty = "{}";
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/cancel", &empty).body);
}

WfcProfile ProfileService::ProveWfcLogin(std::int64_t profile_id, const std::string& login_ticket)
{
    std::string body = "{\"profile_id\":" + Integer(profile_id) + ",\"login_ticket\":";
    AppendJsonString(body, login_ticket);
    body += '}';
    return ParseWfc(Call("POST", "/api/v1/wfc", &body).body);
}

ReadyAnswer ProfileService::Ready(std::int64_t match, std::int64_t profile_id, const std::string& rules_hash)
{
    std::string body = "{\"profile_id\":" + Integer(profile_id) + ",\"rules_hash\":";
    AppendJsonString(body, rules_hash);
    body += '}';
    const auto answer = Call("POST", "/api/v1/matches/" + Integer(match) + "/ready", &body);
    ReadyAnswer ready;
    ready.paired = answer.body["paired"].Bool();
    ready.other_release = answer.body["other_release"].Bool();
    ready.replaced = answer.body["replaced"].Bool();
    return ready;
}

namespace
{
// A report's or a forfeit's games ({"games": [...]}).
std::string GamesBody(const std::vector<MatchGame>& games)
{
    std::string body = "{\"games\":[";
    for (std::size_t n = 0; n < games.size(); ++n)
    {
        const auto& game = games[n];
        if (n) body += ',';
        body += "{\"my_score\":" + std::to_string(game.my_score)
            + ",\"opponent_score\":" + std::to_string(game.opponent_score) + ",\"my_captain\":";
        AppendJsonString(body, game.my_captain);
        body += ",\"opponent_captain\":";
        AppendJsonString(body, game.opponent_captain);
        body += ",\"stadium\":";
        AppendJsonString(body, game.stadium);
        // Only a game that broke off says so: older servers refuse fields
        // they don't know.
        if (game.interrupted)
        {
            char played[32];
            std::snprintf(played, sizeof played, "%.3f", std::clamp(double(game.played), 0.0, 1.0));
            body += ",\"interrupted\":true,\"played\":";
            body += played;
        }
        // Servers from 1.3.16 keep the stats (older ones refuse them).
        if (game.my_stats && game.opponent_stats)
        {
            body += ",\"my_stats\":";
            AppendTeamStats(body, *game.my_stats);
            body += ",\"opponent_stats\":";
            AppendTeamStats(body, *game.opponent_stats);
        }
        body += '}';
    }
    body += "]}";
    return body;
}
} // namespace

ProfileMatch ProfileService::Report(std::int64_t match, const std::vector<MatchGame>& games)
{
    const std::string body = GamesBody(games);
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/report", &body).body);
}

ProfileMatch ProfileService::Forfeit(std::int64_t match, const std::vector<MatchGame>& games)
{
    const std::string body = GamesBody(games);
    return ParseMatch(Call("POST", "/api/v1/matches/" + Integer(match) + "/forfeit", &body).body);
}

std::filesystem::path ProfileSessionFile(const std::filesystem::path& data_folder, const std::filesystem::path& config)
{
    auto name = config.stem();
    if (name.empty()) name = "recharged";
    return data_folder / "online" / name.concat(".session");
}

namespace
{
// Writes `text` to `file` through a new file that only this user can read
// (it holds a token) and a rename.
void WritePrivateFile(const std::filesystem::path& file, const std::string& text)
{
    std::filesystem::create_directories(file.parent_path());
    auto temporary = file;
    temporary += ".new";
#ifdef _WIN32
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        if (!stream.write(text.data(), std::streamsize(text.size())))
            throw std::runtime_error("Cannot write " + PathUtf8(temporary));
    }
#else
    // Made readable by this user only before the token is in it.
    std::filesystem::remove(temporary);
    const int descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (descriptor < 0) throw std::runtime_error("Cannot write " + PathUtf8(temporary));
    const bool written = ::write(descriptor, text.data(), text.size()) == ssize_t(text.size());
    if (::close(descriptor) != 0 || !written)
    {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("Cannot write " + PathUtf8(temporary));
    }
#endif
    std::filesystem::rename(temporary, file);
}

std::optional<JsonValue> ReadJsonFile(const std::filesystem::path& file)
{
    std::ifstream stream(file, std::ios::binary);
    if (!stream) return std::nullopt;
    std::ostringstream text;
    text << stream.rdbuf();
    try
    {
        return ParseJson(text.str());
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}
} // namespace

std::optional<SavedProfileSession> LoadProfileSession(const std::filesystem::path& file)
{
    const auto document = ReadJsonFile(file);
    if (!document) return std::nullopt;
    SavedProfileSession session;
    session.server = (*document)["server"].Text();
    session.token = (*document)["token"].Text();
    session.player_name = (*document)["player"].Text();
    if (session.server.empty() || session.token.empty()) return std::nullopt;
    return session;
}


void SaveProfileSession(const std::filesystem::path& file, const SavedProfileSession& session)
{
    std::string text = "{\"server\":";
    AppendJsonString(text, session.server);
    text += ",\"token\":";
    AppendJsonString(text, session.token);
    text += ",\"player\":";
    AppendJsonString(text, session.player_name);
    text += "}\n";
    WritePrivateFile(file, text);
}

std::filesystem::path KnownProfilesFile(const std::filesystem::path& data_folder,
                                        const std::filesystem::path& config)
{
    auto file = ProfileSessionFile(data_folder, config);
    return file.replace_extension(".profiles");
}

std::vector<KnownProfile> LoadKnownProfiles(const std::filesystem::path& file)
{
    std::vector<KnownProfile> profiles;
    const auto document = ReadJsonFile(file);
    if (!document) return profiles;
    for (const auto& value : (*document)["profiles"].Items())
    {
        KnownProfile profile;
        profile.server = value["server"].Text();
        profile.player_id = value["id"].Integer().value_or(0);
        profile.name = value["name"].Text();
        profile.account = value["account"].Text();
        for (const auto& code : value["friend_codes"].Items()) profile.friend_codes.push_back(code.Text());
        if (!profile.server.empty() && profile.player_id > 0) profiles.push_back(std::move(profile));
    }
    return profiles;
}

void SaveKnownProfiles(const std::filesystem::path& file, const std::vector<KnownProfile>& profiles)
{
    std::string text = "{\"profiles\":[";
    for (std::size_t n = 0; n < profiles.size(); ++n)
    {
        const auto& profile = profiles[n];
        text += n ? ",\n{\"server\":" : "\n{\"server\":";
        AppendJsonString(text, profile.server);
        text += ",\"id\":" + std::to_string(profile.player_id) + ",\"name\":";
        AppendJsonString(text, profile.name);
        text += ",\"account\":";
        AppendJsonString(text, profile.account);
        text += ",\"friend_codes\":[";
        for (std::size_t i = 0; i < profile.friend_codes.size(); ++i)
        {
            if (i) text += ',';
            AppendJsonString(text, profile.friend_codes[i]);
        }
        text += "]}";
    }
    text += "\n]}\n";
    WritePrivateFile(file, text);
}

std::filesystem::path DiscordLinkFile(const std::filesystem::path& data_folder, const std::filesystem::path& config)
{
    auto file = ProfileSessionFile(data_folder, config);
    return file.replace_extension(".discord");
}

std::optional<SavedDiscordLink> LoadDiscordLink(const std::filesystem::path& file)
{
    const auto document = ReadJsonFile(file);
    if (!document) return std::nullopt;
    SavedDiscordLink link;
    link.server = (*document)["server"].Text();
    link.refresh_token = (*document)["refresh_token"].Text();
    if (link.server.empty() || link.refresh_token.empty()) return std::nullopt;
    return link;
}

void SaveDiscordLink(const std::filesystem::path& file, const SavedDiscordLink& link)
{
    std::string text = "{\"server\":";
    AppendJsonString(text, link.server);
    text += ",\"refresh_token\":";
    AppendJsonString(text, link.refresh_token);
    text += "}\n";
    WritePrivateFile(file, text);
}

std::string FreshDiscordAccessToken(ProfileService& api, const std::filesystem::path& file)
{
    const auto link = LoadDiscordLink(file);
    if (!link || link->server != api.Server()) return {};
    const DiscordTokens tokens = api.RefreshDiscordToken(link->refresh_token);
    SaveDiscordLink(file, {link->server, tokens.refresh_token});
    return tokens.access_token;
}

std::optional<MarioStrikersStanding> PickTitleLinked(ProfileService& api, const std::filesystem::path& discord_link,
                                                     const std::string& code)
{
    const std::string token = FreshDiscordAccessToken(api, discord_link);
    if (token.empty()) throw ProfileError("no Discord link", 0, false, "discord_token");
    return api.PickTitle(token, code);
}

std::string TitleErrorCode(const std::exception& error)
{
    const auto* profile = dynamic_cast<const ProfileError*>(&error);
    if (!profile) return "unavailable";
    if (!profile->Code().empty()) return profile->Code();
    return profile->Status() == 404 ? "no_site" : "unavailable";
}

void ForgetProfileSession(const std::filesystem::path& file)
{
    std::error_code ignored;
    std::filesystem::remove(file, ignored);
}
} // namespace mscharged::platform
