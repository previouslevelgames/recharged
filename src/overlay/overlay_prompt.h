#pragma once

#include "overlay/online_panel_model.h"

#include <optional>
#include <string>
#include <vector>

// A question over the game (the menus' prompt page, src/ui/rui_pages.cpp):
// when a set ends (to play it again), when it stopped, when someone
// challenges the player or asks for a rematch. A kicker and a title, the
// opponent (with the series' score for a played set), a line of detail, and
// two buttons: the primary answer and the secondary one ("Not now",
// "Decline"), which B and BACK give too (else `back` says so).
namespace mscharged::overlay
{
struct OverlayPrompt
{
    enum class Kind
    {
        SetOver,    // the set was played: the score, and a rematch
        SetStopped, // the set ended without a result: play it again
        Challenge,  // someone challenges the player
        Rematch,    // the last opponent asks for a rematch
        PartyInvite, // a friend invites the player to their party (2v2)
        ReadyCheck,  // a party's set waits until every computer says READY (2v2)
        Queue,       // the RANKED queue: an opponent found, or the last one gone (nobody shown)
    };
    Kind kind = Kind::SetOver;
    std::string kicker, title, detail; // "SET OVER", "You won the set", the rules or why it stopped
    // Whose turn the set is or its rematch would be ("Mario picked the
    // stadium and drafts first"), a line under the detail; empty: none.
    std::string turn;
    // Its first answer picks the stadium (a rematch that is the player's
    // turn): a row to choose it under that button, on this key ("random" or
    // a stadium's, as the rules have it); empty: no row.
    std::string stadium;
    // Who may watch the set, a line under those: who asks to let anyone
    // watch, or that anyone can once everybody agrees; empty: none.
    std::string watch;
    // Its first answer says whether the player lets anyone watch: ANYONE CAN
    // WATCH under that button, on or off (OnlinePanelActions::set_viewable),
    // with what it does; none: no switch.
    std::optional<bool> viewable;
    std::string viewable_about;
    OnlinePanelRow opponent; // name, image key, initials, tint as in the rows; status optional
    // The series as this game counted it (best of `games`).
    bool has_score = false;
    int won = 0, lost = 0, games = 0;
    std::string primary, secondary; // the buttons' labels; no secondary: one button
    int back = 2;                   // the answer B and BACK give: 1 the primary, 2 the secondary
    std::string note;               // a small line under the buttons (optional)

    // A ready check (Kind::ReadyCheck): `opponent` is who it is about (the
    // starter, or the player who answered NOT NOW), `title` and `detail` its
    // lines beside them; `primary` READY or CANCEL, `secondary` NOT NOW, none
    // once the player answered.
    struct ReadyPlayer
    {
        OnlinePanelRow person; // its picture (empty `initials` and `image`: none)
        std::string name, note; // "Bob", "(you)", "one answer for both"
        std::string tag;        // "READY", "WAITING…", "NOT NOW", "NO ANSWER"
        Tone tone = Tone::Neutral;
        bool you = false;
    };
    struct ReadySide
    {
        std::string label; // "ALICE'S PARTY", "YOUR PARTY", "OPPONENT"
        std::string aside; // "2 computers"
        std::vector<ReadyPlayer> players;
        std::string cpu;   // a side the CPU plays: "CPU · LEGEND"
    };
    struct ReadyCard
    {
        std::string mode;               // "FRIENDLY 2V2", "REMATCH", "CO-OP VS CPU"
        std::string clock_label, clock; // "cancels in", "0:48"; no clock once it ended
        float left = 0.0f;              // the part of its time left (0-1)
        std::string versus;             // "VS"
        ReadySide top, bottom;          // the starter's side on top
        std::string banner;             // how it ended ("EVERYONE IS READY"); none while it waits
        Tone banner_tone = Tone::Neutral;
    } ready;
};

} // namespace mscharged::overlay
