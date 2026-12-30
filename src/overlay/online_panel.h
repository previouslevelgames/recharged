#pragma once

#include "overlay/online_panel_model.h"

#include <cstdint>
#include <optional>
#include <string>

// What the menus' online pages (src/ui/rui_pages.cpp) hand the host: what the
// player did, and the challenge setup they keep between frames.
namespace mscharged::overlay
{
// A challenge as its setup sends it: by one of the server's rule sets as it
// is (`rule_set`), else by `rules`, under the preset's name.
struct OnlinePanelChallenge
{
    std::int64_t player = 0;
    std::string name;
    platform::MatchRules rules;
    std::int64_t rule_set = 0;
    // The player is a Discord friend: past their Do not disturb.
    bool discord_friend = false;
    std::string opponent; // their name (a challenge's), for the box while it waits
};

// What the player did on the online pages this frame; the host acts on it
// (asks the profile service). Fresh for every frame.
struct OnlinePanelActions
{
    std::optional<OnlinePanelChallenge> challenge;
    // A search for a random opponent by these rules (`player` 0), or its stop.
    std::optional<OnlinePanelChallenge> search;
    bool stop_search = false;
    // A co-op set with the party partner against the CPU by these rules
    // (`player` 0; `rules.skill` the CPU's).
    std::optional<OnlinePanelChallenge> coop;
    std::optional<std::int64_t> add_friend;    // a player's id
    std::optional<std::int64_t> remove_friend; // a player's id
    std::optional<std::int64_t> block, unblock; // a player's id
    std::optional<std::int32_t> add_mii_friend;    // a Mii profile
    std::optional<std::int32_t> remove_mii_friend; // a Mii profile
    std::optional<bool> set_available; // open to challenges, or not
    // The preset a challenge's setup opens with from now on (its name, one
    // of OnlinePanelModel::presets): the one a challenge was sent with.
    std::optional<std::string> set_challenge_rules;
    // The player lets anyone watch their friends' sets, or not (ANYONE CAN
    // WATCH, OnlinePanelModel::viewable): for the challenge, rematch or
    // answer that goes out next, and from now on.
    std::optional<bool> set_viewable;
    // The set's (OnlinePanelSet::match): accept or decline its challenge,
    // Ready to play!, withdraw or cancel it, play it again.
    bool accept = false, decline = false, ready = false, cancel = false, rematch = false;
    // With an accept or a rematch that is the player's turn: the stadium they
    // picked (empty: none).
    std::string stadium;
    // What the player waits for (OnlinePanelRequest) is called off.
    bool cancel_request = false;
    // The player's title on mariostrikers.gg: a title's code, empty for none.
    std::optional<std::string> pick_title;
    // The party (2v2), by a player's id: invite a friend, answer their invite
    // or withdraw the player's, hand the lead over, kick the partner; leave
    // it; P2 (the second player at this computer) out.
    std::optional<std::int64_t> party_invite, party_accept, party_decline, party_withdraw, party_leader, party_kick;
    bool party_leave = false;
    bool party_guest_out = false;

    bool Any() const
    {
        return challenge || search || stop_search || coop || add_friend || remove_friend || block || unblock
            || add_mii_friend || remove_mii_friend || set_available || set_challenge_rules || set_viewable || accept
            || decline || ready || cancel || rematch || cancel_request || pick_title || party_invite || party_accept || party_decline
            || party_withdraw || party_leader || party_kick || party_leave || party_guest_out;
    }
};

// What the pages keep between frames: the challenge being set up, its player's
// key, the preset it started from (in OnlinePanelModel::presets) and its
// rules as the player changed them.
struct OnlinePanelState
{
    std::string setup_for;
    int preset = 0;
    platform::MatchRules rules;
    // When the search's setup asked for the search (ImGui::GetTime()), until
    // the pages show it running; negative: not waiting for one.
    double search_sent = -100.0;
    // The stadium the player picks for their set's rematch (OnlinePanelSet::
    // you_pick), and the set it is for.
    std::int64_t pick_for = 0;
    std::string pick_stadium;
};

// The key of the setup of a search for a random opponent (OnlinePanelState::
// setup_for; a challenge's is its player's row key).
inline constexpr const char* kOnlinePanelSearchKey = "search";
// The key of the setup of a co-op set against the CPU.
inline constexpr const char* kOnlinePanelCoopKey = "coop";
// The preset a setup starts from: the one chosen last (0 without presets).
int ChosenOnlinePanelPreset(const OnlinePanelModel& model);
// A setup for `key` starts from that preset, with its rules.
void StartOnlinePanelSetup(OnlinePanelState& state, const OnlinePanelModel& model, const std::string& key);
// Whether the search runs, or was asked for at most 10 s ago (`now`:
// ImGui::GetTime()) and the server has not said yet; forgets the request
// once it shows or is that old.
bool OnlinePanelSearchRunning(const OnlinePanelModel& model, OnlinePanelState& state, double now);
// The challenge (or search, player 0) `rules` make from `preset`: by the
// server's rule set itself while nothing changed (servers before 1.2.3 take
// only theirs), else the preset's name marked changed.
OnlinePanelChallenge MakeOnlinePanelChallenge(const OnlinePanelPreset& preset, const platform::MatchRules& rules,
                                              std::int64_t player);

} // namespace mscharged::overlay
