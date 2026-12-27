#include "overlay/online_panel_model.h"

#include "bootstrap/texts.h"
#include "platform/competitive_rules.h"
#include "platform/path.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <tuple>

namespace mscharged::overlay
{
namespace
{
using platform::MiiProfile;
using platform::ProfileMatch;
using platform::ProfilePlayer;
using platform::RuleSet;
using texts::T;

// The last opponents of a set the friends page lists, at most.
constexpr std::size_t kRecentOpponents = 5;

std::string Lower(std::string text)
{
    for (auto& c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// The rows say what a player is doing in the game's words: the mode first,
// then where in it ("Striker Cup · choosing a team").

// A match by its kind (the server's `match`); any other (an older game or
// server) just a match.
std::string MatchText(const std::string& kind)
{
    if (kind == "training") return T("menus.presence.match.training");
    if (kind == "ranked") return T("menus.presence.match.ranked");
    if (kind == "friends") return T("menus.presence.match.friends");
    if (kind == "tournament") return T("menus.presence.match.tournament");
    if (kind == "cpu") return T("menus.presence.match.cpu");
    if (kind == "local") return T("menus.presence.match.local");
    if (kind == "cup") return T("menus.presence.match.cup");
    if (kind == "challenge") return T("menus.presence.match.challenge");
    return T("menus.presence.match.other");
}

// The screens a player's game shows (the server's `screen`, ScreenOf), or
// nothing for one this build doesn't know.
std::string ScreenText(const std::string& screen)
{
    if (screen == "starting") return T("menus.presence.screen.starting");
    if (screen == "menus") return T("menus.presence.screen.menus");
    if (screen == "domination") return T("menus.presence.screen.domination");
    if (screen == "cup") return T("menus.presence.screen.cup");
    if (screen == "cup_team") return T("menus.presence.screen.cup_team");
    if (screen == "challenges") return T("menus.presence.screen.challenges");
    if (screen == "lessons") return T("menus.presence.screen.lessons");
    if (screen == "results") return T("menus.presence.screen.results");
    if (screen == "online") return T("menus.presence.screen.online");
    if (screen == "ranked") return T("menus.presence.screen.ranked");
    if (screen == "room") return T("menus.presence.screen.room");
    if (screen == "draft") return T("menus.presence.screen.draft");
    return {};
}

// Where a set is, as its player's row says it: the challenge, then the set
// against its opponent ("Set vs Mario · game 2 of 3").
std::string SetText(const platform::ListedSet& set, const ProfilePlayer& player)
{
    const texts::Arg name{"name", set.opponent};
    if (set.stage == "invited")
        return set.challenger ? T("menus.presence.set.waiting_answer", {name})
                              : T("menus.presence.set.challenged_by", {name});
    if (set.stage == "open") return T("menus.presence.set.getting_ready", {name});
    // Both are ready: the games start, sign in and look for each other.
    if (set.stage != "playing") return T("menus.presence.set.connecting", {name});
    if (player.activity == "match")
        return set.game > 0 && set.games > 1
            ? T("menus.presence.set.game", {name, {"game", std::to_string(set.game)},
                                            {"games", std::to_string(set.games)}})
            : T("menus.presence.set.playing", {name});
    if (player.screen == "draft") return T("menus.presence.set.choosing_teams", {name});
    return set.game > 0 ? T("menus.presence.set.between_games", {name}) : T("menus.presence.set.connecting", {name});
}

// What the lists say about a player, each in its own colour.
void SetState(OnlinePanelRow& row, std::string state, Tone tone)
{
    row.state = std::move(state);
    row.tone = tone;
}

// In a match of this kind (the server's `match`).
void SetMatchState(OnlinePanelRow& row, const std::string& kind)
{
    if (kind == "ranked") SetState(row, T("menus.presence.state.ranked"), Tone::Ranked);
    else if (kind == "friends" || kind == "tournament")
        SetState(row, T("menus.presence.state.private"), Tone::Private);
    else if (kind == "cpu" || kind == "local" || kind == "cup" || kind == "challenge" || kind == "training")
        SetState(row, T("menus.presence.state.offline_play"), Tone::Solo);
    else SetState(row, T("menus.presence.match.other"), Tone::Busy); // an older game
}

// Just in the launcher or the game.
std::string ActivityText(const ProfilePlayer& player)
{
    return player.activity == "game"     ? T("menus.presence.in_game")
        : player.activity == "launcher" ? T("menus.presence.in_launcher")
                                        : T("menus.presence.online");
}

// On one of the game's screens (the server's `screen`), else by its activity.
void SetScreenState(OnlinePanelRow& row, const ProfilePlayer& player)
{
    const std::string& screen = player.screen;
    if (screen == "domination" || screen == "cup" || screen == "cup_team" || screen == "challenges"
        || screen == "lessons")
        SetState(row, T("menus.presence.state.offline_play"), Tone::Solo);
    else if (!ScreenText(screen).empty()) SetState(row, T("menus.presence.state.main_menu"), Tone::Good);
    else SetState(row, ActivityText(player), Tone::Good);
}

// A player's standing on mariostrikers.gg as their screen shows it.
OnlinePanelStanding StandingOf(const platform::MarioStrikersStanding& standing)
{
    OnlinePanelStanding shown;
    if (!standing.rank.empty())
        shown.rank = standing.elo ? T("menus.player.mariostrikers_elo",
                                      {{"rank", standing.RankShown()}, {"elo", std::to_string(*standing.elo)}})
                                  : T("menus.player.mariostrikers", {{"rank", standing.RankShown()}});
    shown.title = standing.title;
    if (!shown.title.empty()) shown.title_look = platform::TitleLookOf(standing.title_style);
    shown.site = standing;
    return shown;
}

// What a Recharged player is doing, as the launcher's lists say it.
OnlinePanelRow PlayerRow(const ProfilePlayer& player)
{
    OnlinePanelRow row;
    row.kind = OnlinePanelRow::Kind::Player;
    row.player_id = player.id;
    row.key = "p" + std::to_string(player.id);
    row.name = player.name.empty() ? player.discord : player.name;
    row.image = PictureKey(player.avatar_url, player.mii_data);
    row.initials = Initials(row.name);
    row.tint_seed = player.id;
    row.country = player.country;
    row.standing = StandingOf(player.mariostrikers);
    if (!player.discord.empty()) row.detail = "@" + player.discord;
    row.is_friend = player.is_friend;
    row.request = player.request == "sent" ? OnlinePanelRow::Request::Sent
        : player.request == "received"     ? OnlinePanelRow::Request::Received
                                           : OnlinePanelRow::Request::None;
    const auto busy = [&](std::string status, const char* why) {
        row.presence = Presence::Busy;
        row.status = std::move(status);
        row.blocked = why;
    };
    if (!player.online)
    {
        row.presence = Presence::Offline;
        row.status = T("menus.presence.offline");
        SetState(row, row.status, Tone::Away);
        row.blocked = T("menus.blocked.offline");
        return row;
    }
    // A set that stopped before its games met (the server's `open`) keeps
    // nobody from a challenge, as the server has it (`busy`).
    if (player.set && player.busy)
    {
        busy(SetText(*player.set, player), T("menus.blocked.in_set"));
        // A challenge waiting for its answer keeps them where they are.
        if (player.set->stage == "invited") SetScreenState(row, player);
        else SetState(row, T("menus.presence.state.private"), Tone::Private);
    }
    else if (player.busy) // a server before 1.2.12
    {
        busy(T("menus.presence.in_set"), T("menus.blocked.in_set"));
        SetState(row, T("menus.presence.state.private"), Tone::Private);
    }
    else if (player.activity == "match")
    {
        busy(MatchText(player.match_kind), T("menus.blocked.in_match"));
        SetMatchState(row, player.match_kind);
    }
    else if (player.screen == "draft")
    {
        // The draft doesn't say which match it is for.
        busy(ScreenText(player.screen), T("menus.blocked.in_online_match"));
        SetState(row, row.status, Tone::Busy);
    }
    else
    {
        row.presence = Presence::Free;
        // In a party of two (2v2): blue, as their friends see it.
        const bool party = player.party && !player.set && !player.searching;
        if (party) row.status = T("menus.presence.in_party");
        else if (player.set) row.status = SetText(*player.set, player);
        else if (player.searching) row.status = T("menus.presence.searching");
        else if (const std::string screen = ScreenText(player.screen); !screen.empty()) row.status = screen;
        else row.status = ActivityText(player);
        if (party) SetState(row, T("menus.presence.state.party"), Tone::Party);
        else SetScreenState(row, player);
    }
    return row;
}

// A player the player blocked: who they are, not how they are.
OnlinePanelRow BlockedRow(const ProfilePlayer& player)
{
    ProfilePlayer away = player;
    away.online = false;
    away.request.clear();
    OnlinePanelRow row = PlayerRow(away);
    row.is_friend = false;
    row.is_blocked = true;
    row.status = T("menus.friends.is_blocked");
    SetState(row, row.status, Tone::Away);
    row.blocked = row.status;
    return row;
}

// A player of the game's online mode, from DWC's status. Sets are for
// Recharged players: a Mii is played in the game's own online menu.
OnlinePanelRow MiiRow(const MiiProfile& mii)
{
    OnlinePanelRow row;
    row.kind = OnlinePanelRow::Kind::Mii;
    row.mii_profile = mii.profile_id;
    row.key = "m" + std::to_string(mii.profile_id);
    row.name = mii.mii.empty() ? std::string("Mii") : mii.mii;
    row.image = MiiImageKey(mii.mii_data);
    row.initials = Initials(row.name);
    row.tint_seed = mii.profile_id;
    row.detail = mii.friend_code;
    row.is_friend = mii.is_friend;
    row.can_befriend = true;
    if (!mii.online)
    {
        row.presence = Presence::Offline;
        row.status = T("menus.presence.offline");
        SetState(row, row.status, Tone::Away);
    }
    else if (mii.status == "match")
    {
        row.presence = Presence::Busy;
        row.status = MatchText(mii.match_kind);
        SetMatchState(row, mii.match_kind);
    }
    else
    {
        row.presence = Presence::Free;
        row.status = mii.status != "matchmaking" ? ScreenText("online")
            : mii.match_kind == "ranked"        ? ScreenText("ranked")
            : mii.match_kind == "friends"       ? ScreenText("room")
                                                : std::string(T("menus.presence.online_searching"));
        SetState(row, T("menus.presence.state.main_menu"), Tone::Good);
    }
    return row;
}

// Free first, then busy, by name.
void SortRows(std::vector<OnlinePanelRow>& rows)
{
    std::stable_sort(rows.begin(), rows.end(), [](const OnlinePanelRow& a, const OnlinePanelRow& b) {
        return std::make_tuple(a.presence == Presence::Busy, Lower(a.name))
            < std::make_tuple(b.presence == Presence::Busy, Lower(b.name));
    });
}

// The games this player won and lost in the server's report of a set.
OnlinePanelContext::Score Reported(const ProfileMatch& match)
{
    OnlinePanelContext::Score score;
    for (const auto& game : match.games)
    {
        if (game.my_score > game.opponent_score) ++score.won;
        else if (game.my_score < game.opponent_score) ++score.lost;
    }
    return score;
}

OnlinePanelSet MakeSet(const ProfileMatch& match, const OnlinePanelContext& context)
{
    const bool locked = context.update_lock != UpdateLock::None;
    OnlinePanelSet set;
    set.match = match.id;
    set.opponent = PlayerRow(match.opponent);
    if (match.opponent_online && set.opponent.presence == Presence::Offline)
    {
        // The set knows they are online even when its copy of them is short.
        set.opponent.presence = Presence::Free;
        set.opponent.status = T("menus.presence.online");
        set.opponent.tone = Tone::Good;
    }
    const texts::Arg opponent{"name", set.opponent.name};
    const std::string rules = platform::DescribeRules(match.rules);
    set.rules = match.rule_set.empty() ? rules
        : rules.empty()                ? match.rule_set
                                       : T("menus.sets.rules", {{"rule_set", match.rule_set}, {"rules", rules}});
    set.games = match.rules.games;
    // A co-op set: the player and their partner against the CPU at its skill.
    if (match.coop)
    {
        const std::string skill = platform::RuleChoiceLabel(platform::CpuSkillChoices(), match.rules.skill);
        set.rules = set.rules.empty() ? T("menus.coop.cpu_at", {{"skill", skill}})
                                      : T("menus.coop.rules", {{"rules", set.rules}, {"skill", skill}});
    }
    const OnlinePanelContext::Score reported = Reported(match);
    set.won = reported.won;
    set.lost = reported.lost;
    const bool sets = !match.stage.empty(); // a server with sets
    if (match.state == "challenged")
    {
        set.games = 0; // no score before it starts
        if (match.Partner() || match.CoopPartner())
        {
            // A partner's view: their leader answers for the party (the
            // server takes no answer of theirs), or its ready check, on its
            // card, asks every computer.
            set.stage = OnlinePanelSet::Stage::Waiting;
            set.title = match.coop                ? T("menus.coop.set_title", {opponent})
                      : match.side == "challenged" ? T("menus.sets.challenges_you", {opponent})
                                                   : T("menus.sets.your_challenge", {opponent});
            set.status = match.ready_check.shown ? T("menus.sets.ready_check_asks") : T("menus.sets.leader_answers");
            set.tone = Tone::Busy;
            return set;
        }
        if (match.side == "challenged")
        {
            set.stage = OnlinePanelSet::Stage::Challenged;
            set.title = T("menus.sets.challenges_you", {opponent});
            set.status = context.in_match ? std::string(T("menus.sets.answer_later"))
                : locked                  ? UpdateLockReason(context.update_lock)
                                          : std::string(T("menus.sets.accept_to_start"));
            set.tone = Tone::Neutral;
            set.can_accept = !context.in_match && !locked;
            set.can_decline = true;
            set.you_pick = match.rematch_of != 0 && match.first_pick == "you" && match.tournament.id == 0;
            set.stadium = match.rules.stadium;
            if (match.viewable)
            {
                set.watch = T("menus.watchable.asks", {opponent});
                set.viewable_about = T("menus.watchable.answer_about");
            }
        }
        else
        {
            set.stage = OnlinePanelSet::Stage::Waiting;
            set.title = T("menus.sets.your_challenge", {opponent});
            set.status = T("menus.sets.waiting_accept", {opponent});
            set.tone = Tone::Busy;
            set.can_cancel = true;
            set.cancel_label = T("menus.sets.withdraw");
            if (match.viewable) set.watch = T("menus.watchable.if_they_agree", {opponent});
        }
        return set;
    }
    if (match.viewable && match.state == "accepted") set.watch = T("menus.watchable.agreed");
    if (match.state == "accepted")
    {
        set.title = match.coop ? T("menus.coop.set_title", {opponent}) : T("menus.sets.your_set", {opponent});
        set.can_cancel = true;
        set.cancel_label = T("menus.sets.cancel_set");
        if (match.stage == "open")
        {
            set.stage = OnlinePanelSet::Stage::Ready;
            set.games = 0;
            if (!match.opponent_online)
            {
                set.status = T("menus.sets.closed_recharged", {opponent});
                set.tone = Tone::Bad;
            }
            else if (match.you_ready && match.opponent_ready)
            {
                set.status = T("menus.sets.both_ready");
                set.tone = Tone::Good;
            }
            else if (match.you_ready)
            {
                set.status = T("menus.sets.waiting_ready", {opponent});
                set.tone = Tone::Busy;
            }
            else
            {
                set.status = locked ? UpdateLockReason(context.update_lock)
                    : match.opponent_ready ? T("menus.sets.opponent_ready", {opponent})
                                           : std::string(T("menus.sets.ready_when_you_are"));
                set.tone = match.opponent_ready && !locked ? Tone::Good : Tone::Neutral;
                set.can_ready = !context.in_match && !locked;
            }
            // A tournament set's game: its READY (and the take-back) is the
            // trophy room's, where the set goes on from; the card sends the
            // player there.
            if (match.tournament.id != 0)
            {
                set.can_ready = false;
                set.trophy_room = !locked;
                if (match.opponent_online && !match.you_ready && !locked)
                    set.status = match.opponent_ready
                        ? T("menus.sets.tournament_opponent_ready", {opponent, {"tournament", match.tournament.name}})
                        : T("menus.sets.tournament_ready_in_room", {{"tournament", match.tournament.name}});
            }
        }
        else if (match.stage == "go")
        {
            set.stage = OnlinePanelSet::Stage::Starting;
            set.games = 0;
            set.status = T("menus.sets.starting");
            set.tone = Tone::Good;
        }
        else
        {
            set.stage = OnlinePanelSet::Stage::Playing;
            if (context.score)
            {
                set.won = context.score->won;
                set.lost = context.score->lost;
            }
            if (!sets)
            {
                // A server before sets: both play RANKED themselves.
                set.games = 0;
                set.status = T("menus.sets.play_ranked");
                set.tone = Tone::Neutral;
                set.cancel_label = T("menus.sets.cancel");
            }
            else if (match.reported)
            {
                set.status = T("menus.sets.waiting_result", {opponent});
                set.tone = Tone::Busy;
                set.can_cancel = false;
            }
            else
            {
                const int game = set.games > 0 ? std::min(set.won + set.lost + 1, set.games) : set.won + set.lost + 1;
                set.status = set.games > 0
                    ? texts::Count("menus.sets.game_best_of", set.games, {{"game", std::to_string(game)}})
                    : T("menus.sets.game", {{"game", std::to_string(game)}});
                set.tone = Tone::Good;
                set.can_cancel = false;
            }
        }
        // A tournament's set is not called off from here: a game is given up
        // with its forfeit, READY taken back in the trophy room.
        if (match.tournament.id != 0) set.can_cancel = false;
        return set;
    }
    if (match.state == "finished" || match.state == "disputed")
    {
        set.stage = OnlinePanelSet::Stage::Ended;
        if (match.state == "disputed")
        {
            set.title = T("menus.sets.results_differ");
            set.status = T("menus.sets.results_differ_about");
            set.tone = Tone::Bad;
        }
        else if (const auto& tournament = match.tournament; tournament.id != 0)
        {
            // A tournament set's game (one match each): the set goes on from
            // the trophy room until it has its winner.
            const std::string won = std::to_string(tournament.won), lost = std::to_string(tournament.lost);
            if (tournament.state == "finished")
            {
                set.title = tournament.winner == "you" ? T("menus.sets.won") : T("menus.sets.lost");
                set.status = T("menus.sets.tournament_set_over", {{"tournament", tournament.name}, {"won", won}, {"lost", lost}});
            }
            else
            {
                const bool draw = match.winner != "you" && match.winner != "opponent";
                const std::string game = std::to_string(tournament.won + tournament.lost + (draw ? 1 : 0));
                set.title = match.winner == "you"    ? T("menus.sets.tournament_game_won", {{"game", game}})
                    : match.winner == "opponent"     ? T("menus.sets.tournament_game_lost", {{"game", game}})
                                                     : T("menus.sets.tournament_game_draw", {{"game", game}});
                set.status = T("menus.sets.tournament_set_goes_on",
                               {{"tournament", tournament.name}, {"won", won}, {"lost", lost}});
                set.trophy_room = !locked;
            }
            set.tone = match.winner == "you" ? Tone::Good : match.winner == "opponent" ? Tone::Bad : Tone::Neutral;
            return set;
        }
        else if (match.coop)
        {
            // Won or lost together against the CPU.
            const bool won = match.coop_result.empty() ? match.winner == "you" : match.coop_result == "players";
            const bool lost = match.coop_result.empty() ? match.winner == "opponent" : match.coop_result == "cpu";
            set.title = won ? T("menus.sets.won") : lost ? T("menus.sets.lost") : T("menus.sets.draw");
            set.status = T("menus.coop.against_cpu", {opponent});
            set.tone = won ? Tone::Good : lost ? Tone::Bad : Tone::Neutral;
        }
        else
        {
            set.title = match.winner == "you" ? T("menus.sets.won")
                : match.winner == "opponent"  ? T("menus.sets.lost")
                                              : T("menus.sets.draw");
            set.status = T("menus.sets.against", {opponent});
            set.tone = match.winner == "you" ? Tone::Good : match.winner == "opponent" ? Tone::Bad : Tone::Neutral;
        }
        set.can_rematch = sets && match.opponent_online && !context.in_match && !locked;
        // A co-op set's rematch is its leader's, who picks the stadium.
        if (match.coop)
        {
            set.can_rematch = set.can_rematch && !match.CoopPartner();
            set.stadium = match.rules.stadium;
            return set;
        }
        if (set.can_rematch) set.viewable_about = T("menus.watchable.ask_about", {opponent});
        // The rematch is the other player's turn.
        set.you_pick = set.can_rematch && match.first_pick == "opponent";
        set.stadium = match.rules.stadium;
        return set;
    }
    // Declined, cancelled, expired or dissolved: nothing to show.
    return {};
}

// The player's party has an online partner (not P2).
bool HasPartner(const OnlinePanelContext& context)
{
    if (!context.party) return false;
    for (const auto& member : context.party->members)
        if (member.id != context.me.id) return true;
    return false;
}

// The party's buttons on a player's screen: INVITE TO PARTY (a friend, or a
// Discord friend where the server takes those, who is online, free and in no
// party, while the player's party has room and no P2), or the invite waiting
// either way, or their place in the player's party.
void PartyFields(OnlinePanelRow& row, const ProfilePlayer& player, const OnlinePanelContext& context)
{
    if (row.kind != OnlinePanelRow::Kind::Player || !context.party) return;
    const platform::ProfileParty& party = *context.party;
    row.in_party = player.party;
    for (const auto& member : party.members)
        if (member.id == player.id) row.party_member = row.in_party = true;
    for (const auto& invite : party.invites)
        if (invite.player.id == player.id) row.party_invites_you = true;
    for (const auto& invite : party.invites_sent)
        if (invite.player.id == player.id) row.party_invited = true;
    if (row.party_member || row.party_invites_you || row.party_invited) return;
    const bool is_friend = row.is_friend || (row.discord && context.discord_party);
    if (!is_friend) row.party_blocked = T("menus.party.blocked.not_friend");
    else if (row.presence == Presence::Offline) row.party_blocked = T("menus.party.blocked.offline");
    else if (party.guest || context.guest_here) row.party_blocked = T("menus.party.blocked.local_player");
    else if (HasPartner(context)) row.party_blocked = T("menus.party.blocked.full");
    else if (row.in_party) row.party_blocked = T("menus.party.blocked.in_party");
    else if (row.presence == Presence::Busy) row.party_blocked = T("menus.party.blocked.busy");
    else if (context.update_lock != UpdateLock::None) row.party_blocked = UpdateLockReason(context.update_lock);
    else row.can_party_invite = true;
}

// The party as the bar and the pages show it: the player, then their
// partner or P2, the invites either way, and who starts a match.
OnlinePanelParty MakeParty(const OnlinePanelContext& context, const OnlinePanelPlayer& me)
{
    OnlinePanelParty shown;
    if (!context.party) return shown;
    const platform::ProfileParty& party = *context.party;
    shown.known = true;
    const bool partner = HasPartner(context);
    shown.guest = party.guest || context.guest_here;
    shown.you_lead = !partner || party.leader == context.me.id;
    OnlinePanelParty::Member you;
    you.you = true;
    you.leader = shown.you_lead && (partner || shown.guest);
    you.row.key = "me";
    you.row.player_id = context.me.id;
    you.row.name = me.name;
    you.row.image = me.image;
    you.row.initials = me.initials;
    you.row.tint_seed = me.tint_seed;
    you.row.country = me.country;
    you.row.party_member = true;
    shown.members.push_back(std::move(you));
    for (const auto& player : party.members)
    {
        if (player.id == context.me.id) continue;
        OnlinePanelParty::Member member;
        member.row = PlayerRow(player);
        member.row.party_member = member.row.in_party = true;
        member.leader = party.leader == player.id;
        shown.members.push_back(std::move(member));
        break;
    }
    if (!partner && shown.guest)
    {
        OnlinePanelParty::Member guest;
        guest.guest = true;
        guest.row.key = "guest";
        guest.row.name = T("menus.party.guest_name");
        guest.row.initials = T("menus.party.guest_initials");
        guest.row.tint_seed = 4;
        guest.row.party_member = true;
        guest.row.status = T("menus.party.guest_status");
        shown.members.push_back(std::move(guest));
    }
    if (partner) shown.guest_blocked = T("menus.party.blocked.guest_partner");
    else shown.can_guest = !shown.guest;
    for (const auto& invite : party.invites)
    {
        OnlinePanelRow row = PlayerRow(invite.player);
        row.party_invites_you = true;
        shown.invites.push_back(std::move(row));
    }
    for (const auto& invite : party.invites_sent)
    {
        OnlinePanelRow row = PlayerRow(invite.player);
        row.party_invited = true;
        shown.invites_sent.push_back(std::move(row));
    }
    shown.two_vs_two = shown.full();
    if (partner && !shown.you_lead) shown.start_blocked = T("menus.party.only_leader");
    return shown;
}
// Whether the player can challenge anyone from this game now, and if not why.
std::string ChallengeBlocker(const std::optional<ProfileMatch>& match, const OnlinePanelContext& context)
{
    if (context.in_match) return T("menus.blocked.you_in_match");
    if (context.update_lock != UpdateLock::None) return UpdateLockReason(context.update_lock);
    if (match && match->Busy()) return T("menus.blocked.finish_set");
    if (!context.can_challenge) return T("menus.blocked.no_rules");
    if (HasPartner(context) && context.party->leader != context.me.id) return T("menus.party.only_leader");
    return {};
}

// A game id's version as the panel tags it ("EU").
std::string VersionTag(const std::string& game)
{
    const char region = game.size() >= 4 ? game[3] : '?';
    return region == 'E' ? "US" : region == 'P' ? "EU" : region == 'J' ? "JP" : region == 'K' ? "KR" : game;
}

// Whether `player`'s row can be challenged to a set from this game: the
// player is free and nothing keeps this game from a set (`blocker`). A
// player of another version is tagged with it and can be challenged too: a
// set between two versions plays by the European one.
// A Mii whose profile is a Recharged player's is challenged as that player,
// while their Recharged is open and outside a match; else greyed, and why.
void ChallengeableMii(OnlinePanelRow& row, const MiiProfile& mii, const std::string& blocker)
{
    if (!mii.player_id)
    {
        row.blocked = T("menus.blocked.not_recharged");
        return;
    }
    row.player_id = mii.player_id;
    if (mii.player_activity.empty()) row.blocked = T("menus.blocked.recharged_closed");
    else if (mii.player_activity == "match") row.blocked = T("menus.blocked.in_match");
    else if (!blocker.empty()) row.blocked = blocker;
    else row.can_challenge = true;
}

// Only friends challenge each other: the server says who takes no challenge
// from the player (`do_not_disturb`); a Discord friend's goes through on the
// challenger's word, which its challenge gives. A friend request waiting
// for its answer says so instead of how they are, greyed when the player
// sent it; not to a Discord friend, who is a friend already.
void Challengeable(OnlinePanelRow& row, const ProfilePlayer& player, const std::string& blocker,
                   const OnlinePanelContext& context)
{
    if (row.kind != OnlinePanelRow::Kind::Player) return;
    const bool other = player.game.size() >= 4 && context.game.size() >= 4
        && player.game.compare(0, 4, context.game, 0, 4) != 0;
    if (other) row.version = VersionTag(player.game);
    row.stranger = player.do_not_disturb && !row.discord;
    if (row.request == OnlinePanelRow::Request::Sent && !row.discord)
    {
        row.presence = Presence::Offline;
        row.status = T("menus.friends.request_sent");
        SetState(row, row.status, Tone::Away);
    }
    else if (row.request == OnlinePanelRow::Request::Received)
    {
        row.status = T("menus.friends.request_received");
        SetState(row, row.status, Tone::Good);
    }
    PartyFields(row, player, context);
    // The player's own partner plays on their side.
    if (row.presence != Presence::Free || row.party_member) return;
    if (!blocker.empty()) row.blocked = blocker;
    else if (row.stranger) row.blocked = T("menus.blocked.not_friend");
    else row.can_challenge = true;
}
} // namespace

std::string UpdateLockReason(UpdateLock lock)
{
    using Lock = UpdateLock;
    const bool recomp = StartedByRecompLauncher(); // it installs the releases
    return lock == Lock::Checking ? T("menus.blocked.update_checking")
        : lock == Lock::Outdated  ? (recomp ? T("menus.blocked.update_outdated_recomplauncher")
                                            : T("menus.blocked.update_outdated"))
        : lock == Lock::Unchecked ? (recomp ? T("menus.blocked.update_unchecked_recomplauncher")
                                            : T("menus.blocked.update_unchecked"))
                                  : "";
}

std::string UpdateLockNote(UpdateLock lock)
{
    using Lock = UpdateLock;
    const bool recomp = StartedByRecompLauncher();
    return lock == Lock::Checking ? T("menus.players.update_checking")
        : lock == Lock::Outdated  ? (recomp ? T("menus.players.update_outdated_recomplauncher")
                                            : T("menus.players.update_outdated"))
        : lock == Lock::Unchecked ? (recomp ? T("menus.players.update_unchecked_recomplauncher")
                                            : T("menus.players.update_unchecked"))
                                  : "";
}

std::string Initials(const std::string& name)
{
    if (name.empty()) return "?";
    const auto byte = static_cast<unsigned char>(name[0]);
    if (byte >= 0x80)
        return name.substr(0, std::min<std::size_t>(byte >= 0xF0 ? 4 : byte >= 0xE0 ? 3 : 2, name.size()));
    return std::string(1, char(std::toupper(byte)));
}

OnlinePanelModel MakeOnlinePanelModel(const platform::PlayerLists& lists,
                                      const std::optional<platform::ProfileMatch>& match,
                                      const OnlinePanelContext& context)
{
    OnlinePanelModel model;
    model.update_lock = context.update_lock;
    if (context.signed_out)
    {
        model.signed_out = true;
        return model;
    }
    const ProfilePlayer& me = context.me;
    model.me.name = me.name.empty() ? me.discord : me.name;
    if (!me.discord.empty()) model.me.detail = "@" + me.discord;
    model.me.image = PictureKey(me.avatar_url, me.mii_data);
    model.me.initials = Initials(model.me.name);
    model.me.country = me.country;
    model.me.standing = StandingOf(me.mariostrikers);
    model.me.tint_seed = me.id;
    model.me.available = me.available;
    model.me.can_set_available = context.random_games;
    model.party = MakeParty(context, model.me);
    model.viewable = context.viewable;
    // Only where the server has rule sets to play by: the built-in presets,
    // the server's other rule sets, the player's own presets.
    if (!context.rule_sets.empty())
    {
        for (OnlinePanelPreset preset : context.built_in_presets)
        {
            for (const RuleSet& rule_set : context.rule_sets)
                if (rule_set.name == preset.name && rule_set.rules == preset.rules)
                {
                    preset.rule_set = rule_set.id;
                    preset.official = rule_set.official;
                }
            model.presets.push_back(std::move(preset));
        }
        for (const RuleSet& rule_set : context.rule_sets)
            if (std::none_of(context.built_in_presets.begin(), context.built_in_presets.end(),
                             [&](const OnlinePanelPreset& preset) { return preset.name == rule_set.name; }))
                model.presets.push_back({rule_set.name, rule_set.rules, rule_set.id, rule_set.official});
        model.presets.insert(model.presets.end(), context.my_presets.begin(), context.my_presets.end());
    }
    for (std::size_t n = 0; n < model.presets.size(); ++n)
        if (model.presets[n].name == context.chosen_rules)
        {
            model.chosen_preset = int(n);
            break;
        }
    model.message = context.message;
    model.message_tone = context.error ? Tone::Bad : Tone::Neutral;
    if (context.search)
    {
        model.search.active = true;
        model.search.rules = context.search->rule_set;
        model.search.seconds = std::max(0, context.search_seconds);
        model.search.asked = context.search->asked;
    }
    model.can_search = context.searches && !context.search && !context.in_match
        && context.update_lock == UpdateLock::None && !model.presets.empty()
        && !(match && match->Busy()) && model.party.start_blocked.empty();
    // A party with a partner online plays sets it challenges: the server
    // searches for one player or a pair at one computer.
    if (HasPartner(context))
    {
        model.can_search = false;
        model.search_blocked = T("menus.party.search_later");
    }

    if (match) model.set = MakeSet(*match, context);
    const std::string blocker = ChallengeBlocker(match, context);
    // CO-OP VS CPU: the party's partner online, the rules a match plays by.
    if (HasPartner(context) && !model.presets.empty())
    {
        auto& party = model.party;
        party.coop = true;
        const OnlinePanelParty::Member* partner = nullptr;
        for (const auto& member : party.members)
            if (!member.you && !member.guest) partner = &member;
        if (partner) party.coop_partner = partner->row.name;
        if (!blocker.empty()) party.coop_blocked = blocker;
        else if (!partner || partner->row.presence == Presence::Offline)
            party.coop_blocked = T("menus.coop.partner_offline",
                                   {{"name", partner ? partner->row.name : std::string()}});
        party.can_coop = party.coop_blocked.empty();
    }
    if (context.in_match) model.note = T("menus.players.in_match");
    else if (context.update_lock != UpdateLock::None)
        model.note = UpdateLockNote(context.update_lock);
    else if (!context.can_challenge) model.note = T("menus.players.no_rules");

    // The players the player blocked show among the blocked ones alone, a
    // Discord friend or Mii friend too.
    std::set<std::int64_t> blocked;
    if (lists.blocked)
        for (const auto& player : *lists.blocked) blocked.insert(player.id);
    const auto hidden = [&](std::int64_t player) { return blocked.count(player) != 0; };

    // Online now: the friends with Recharged open, the Discord friends who
    // play it, and the Mii friends in the game's online mode.
    OnlinePanelSection online;
    online.id = OnlinePanelSection::Id::Online;
    online.title = T("menus.players.online_now");
    online.empty = context.loading ? T("menus.common.loading") : T("menus.players.no_friends_online");
    std::set<std::int64_t> listed = blocked;
    listed.insert(me.id);
    // The others are offline: each player once (as the lists below take
    // them), the player not among them.
    if (!context.loading)
    {
        std::set<std::int64_t> seen = blocked;
        seen.insert(me.id);
        for (const auto* list : {&lists.friends, &context.discord_friends})
            for (const auto& player : *list)
                if (seen.insert(player.id).second && !player.online) ++model.friends_offline;
        if (model.friends_offline > 0)
            online.aside = texts::Count("menus.players.friends_offline", model.friends_offline);
    }
    std::set<std::int64_t> discord;
    for (const auto& player : context.discord_friends) discord.insert(player.id);
    for (const auto& player : lists.friends)
    {
        if (!listed.insert(player.id).second || !player.online) continue;
        OnlinePanelRow row = PlayerRow(player);
        row.discord = discord.count(player.id) != 0;
        row.can_befriend = !row.discord;
        Challengeable(row, player, blocker, context);
        online.rows.push_back(std::move(row));
    }
    for (const auto& player : context.discord_friends)
    {
        if (!listed.insert(player.id).second || !player.online) continue;
        OnlinePanelRow row = PlayerRow(player);
        row.discord = true;
        Challengeable(row, player, blocker, context);
        online.rows.push_back(std::move(row));
    }
    std::set<std::int32_t> miis;
    for (const auto& mii : lists.mii_friends)
    {
        if (!miis.insert(mii.profile_id).second || !mii.online) continue;
        if (mii.player_id && !listed.insert(mii.player_id).second) continue;
        OnlinePanelRow row = MiiRow(mii);
        ChallengeableMii(row, mii, blocker);
        online.rows.push_back(std::move(row));
    }
    SortRows(online.rows);
    model.sections.push_back(std::move(online));

    // The friend requests sent to the player, the latest first, before the
    // friends (a player's screen takes the first row of theirs): ACCEPT or
    // DECLINE on their screen. A Discord friend's too: it makes them friends
    // on the server as well.
    OnlinePanelSection requests;
    requests.id = OnlinePanelSection::Id::Requests;
    requests.title = T("menus.friends.requests");
    for (const auto& player : lists.requests)
    {
        if (player.id == me.id || hidden(player.id)) continue;
        OnlinePanelRow row = PlayerRow(player);
        row.discord = discord.count(player.id) != 0;
        row.can_befriend = true;
        Challengeable(row, player, blocker, context);
        requests.rows.push_back(std::move(row));
    }
    if (!context.loading) model.friend_requests = int(requests.rows.size());
    model.sections.push_back(std::move(requests));

    // All of the friends, for the player's profile: online first (free, then
    // busy), then offline, each by name; then the requests the player sent,
    // greyed, the latest first. Only friends made in the game can be taken
    // off again: Discord friends stay Discord's.
    OnlinePanelSection friends;
    friends.id = OnlinePanelSection::Id::Friends;
    friends.title = T("menus.profile.friends");
    friends.empty = context.loading ? T("menus.common.loading") : T("menus.profile.no_friends");
    std::set<std::int64_t> befriended = blocked;
    befriended.insert(me.id);
    for (const auto* list : {&lists.friends, &context.discord_friends})
        for (const auto& player : *list)
        {
            if (!befriended.insert(player.id).second) continue;
            OnlinePanelRow row = PlayerRow(player);
            row.discord = discord.count(player.id) != 0;
            row.can_befriend = !row.discord;
            Challengeable(row, player, blocker, context);
            friends.rows.push_back(std::move(row));
        }
    std::set<std::int32_t> miiFriends;
    for (const auto& mii : lists.mii_friends)
    {
        if (!miiFriends.insert(mii.profile_id).second) continue;
        if (mii.player_id && !befriended.insert(mii.player_id).second) continue;
        OnlinePanelRow row = MiiRow(mii);
        ChallengeableMii(row, mii, blocker);
        friends.rows.push_back(std::move(row));
    }
    std::stable_sort(friends.rows.begin(), friends.rows.end(), [](const OnlinePanelRow& a, const OnlinePanelRow& b) {
        return std::make_tuple(int(a.presence), Lower(a.name)) < std::make_tuple(int(b.presence), Lower(b.name));
    });
    for (const auto& player : lists.requests_sent)
    {
        if (!befriended.insert(player.id).second) continue;
        OnlinePanelRow row = PlayerRow(player);
        row.can_befriend = true;
        Challengeable(row, player, blocker, context);
        friends.rows.push_back(std::move(row));
    }
    model.sections.push_back(std::move(friends));

    // The last players a set was played with who aren't friends of any kind
    // nor asked to be (those show among the friends, once): at most five, the
    // latest first, online or not.
    for (const auto& player : lists.requests) befriended.insert(player.id);
    OnlinePanelSection recent;
    recent.id = OnlinePanelSection::Id::Recent;
    recent.title = T("menus.friends.recent");
    recent.empty = context.loading ? T("menus.common.loading") : T("menus.friends.no_recent");
    for (const auto& player : lists.recent)
    {
        if (recent.rows.size() >= kRecentOpponents) break;
        if (!befriended.insert(player.id).second) continue;
        OnlinePanelRow row = PlayerRow(player);
        row.can_befriend = true;
        Challengeable(row, player, blocker, context);
        recent.rows.push_back(std::move(row));
    }
    model.sections.push_back(std::move(recent));

    // The players the player blocked, as the server lists them, to take it
    // back; how they are is nobody's business any more.
    OnlinePanelSection blocked_players;
    blocked_players.id = OnlinePanelSection::Id::Blocked;
    blocked_players.title = T("menus.friends.blocked");
    if (lists.blocked)
        for (const auto& player : *lists.blocked)
            if (player.id != me.id) blocked_players.rows.push_back(BlockedRow(player));
    model.sections.push_back(std::move(blocked_players));

    // FIND A PLAYER's players, in the server's order (the name itself
    // first): anyone who has signed in, online or not, a friend or not, each
    // as the lists show them (a Discord friend stays Discord's).
    OnlinePanelSection found;
    found.id = OnlinePanelSection::Id::Found;
    if (context.found_missing) found.empty = T("menus.find.missing");
    else if (!context.find_name.empty())
        found.empty = context.found_answered ? T("menus.find.nobody", {{"name", context.find_name}})
                                             : T("menus.find.searching");
    if (context.found_answered && !context.found_missing)
        for (const auto& player : context.found)
        {
            if (player.id == me.id) continue;
            if (hidden(player.id))
            {
                found.rows.push_back(BlockedRow(player));
                continue;
            }
            OnlinePanelRow row = PlayerRow(player);
            row.discord = discord.count(player.id) != 0;
            row.can_befriend = !row.discord;
            Challengeable(row, player, blocker, context);
            found.rows.push_back(std::move(row));
        }
    model.sections.push_back(std::move(found));

    // BLOCK PLAYER, for everyone but the blocked, where the server can.
    const auto blockable = [&](OnlinePanelRow& row) {
        row.can_block = lists.blocked && !row.is_blocked && row.player_id != 0 && row.player_id != me.id;
    };
    for (auto& section : model.sections)
        for (auto& row : section.rows) blockable(row);
    for (auto* rows : {&model.party.invites, &model.party.invites_sent})
        for (auto& row : *rows) blockable(row);
    for (auto& member : model.party.members) blockable(member.row);
    if (!context.loading) model.available_count = lists.available_count;
    return model;
}

int OnlinePanelWaiting(const OnlinePanelModel& model)
{
    const OnlinePanelSet& set = model.set;
    if (set.stage == OnlinePanelSet::Stage::Challenged && (set.can_accept || set.can_decline)) return 1;
    if (set.stage == OnlinePanelSet::Stage::Ready && set.can_ready) return 1;
    return 0;
}

const OnlinePanelRow* FindRow(const OnlinePanelModel& model, const std::string& key)
{
    for (const auto& section : model.sections)
        for (const auto& row : section.rows)
            if (row.key == key) return &row;
    if (model.set.stage != OnlinePanelSet::Stage::None && model.set.opponent.key == key) return &model.set.opponent;
    for (const auto& member : model.party.members)
        if (member.row.key == key) return &member.row;
    for (const auto* list : {&model.party.invites, &model.party.invites_sent})
        for (const auto& row : *list)
            if (row.key == key) return &row;
    return nullptr;
}

void FriendNews::Update(const platform::PlayerLists& lists)
{
    const auto has = [](const std::vector<std::int64_t>& ids, std::int64_t id) {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    };
    // Requests: those waiting now that FRIEND LIST didn't show (one taken
    // back and sent again is news again).
    std::vector<std::int64_t> seen;
    waiting_.clear();
    for (const auto& player : lists.requests)
    {
        if (has(seen_, player.id)) seen.push_back(player.id);
        else waiting_.push_back({player.id, player.name});
    }
    seen_ = std::move(seen);
    // Accepted: a request of the last answer's that is a friendship now (not
    // one taken back, or declined: gone from both lists). Those told before
    // stay while they are friends, the new ones come after them.
    std::vector<std::int64_t> friends;
    for (const auto& player : lists.friends) friends.push_back(player.id);
    std::vector<Name> accepted;
    for (const auto& told : accepted_)
        if (has(friends, told.id)) accepted.push_back(told);
    if (answered_)
        for (const auto& player : lists.friends)
            if (has(sent_, player.id)
                && std::none_of(accepted.begin(), accepted.end(), [&](const Name& n) { return n.id == player.id; }))
                accepted.push_back({player.id, player.name});
    accepted_ = std::move(accepted);
    sent_.clear();
    for (const auto& player : lists.requests_sent) sent_.push_back(player.id);
    answered_ = true;
}

void FriendNews::Seen()
{
    for (const auto& name : waiting_) seen_.push_back(name.id);
    waiting_.clear();
    accepted_.clear();
}

std::optional<FriendNews::Box> FriendNews::Shown() const
{
    // Accepted first: the player can challenge them now.
    if (!accepted_.empty())
    {
        const auto count = static_cast<long long>(accepted_.size());
        return Box{true, texts::Count("menus.status.friend_accepted_title", count),
                   count == 1 ? T("menus.status.friend_accepted", {{"name", accepted_.front().name}})
                              : texts::Count("menus.status.friends_accepted", count)};
    }
    if (!waiting_.empty())
    {
        const auto count = static_cast<long long>(waiting_.size());
        return Box{false, texts::Count("menus.status.friend_request_title", count),
                   count == 1 ? T("menus.status.friend_request", {{"name", waiting_.front().name}})
                              : texts::Count("menus.status.friend_requests", count)};
    }
    return std::nullopt;
}
} // namespace mscharged::overlay
