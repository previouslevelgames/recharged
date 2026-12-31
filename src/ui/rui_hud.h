#pragma once

#include "imgui.h"

#include <cstdint>
#include <string>

// Recharged's HUD: the match's scoreboard in Recharged's look (the user's
// mock-up), a bar across the top of the picture, 1456 x 56 design pixels 8
// below its top edge. From the middle out, each side: its score in the side's
// colour (home orange, away blue, or the captains' colours), the player's
// name under a bar of that colour with a set's lamps under it (one a game the
// set needs, lit for each won, from the score out), the captain's portrait
// on black, then the items the team holds (the next one beside the captain,
// how many of it when more than one), a running super ability's tank under the
// first. In the middle the clock (red in its last 30 seconds, tenths there),
// the goals to reach, TRAINING or SUDDEN DEATH. Straight, or slanted: every
// cut leaning 15.4 degrees, its upper end outwards, the texts and the pictures
// upright at the same places. Pure ImGui drawing.
//
// Laid out in design pixels of a 1080-row picture, from its top middle; a
// picture narrower than the bar makes it smaller to fit.
namespace mscharged::ui
{
struct HudItem
{
    ImTextureID texture = 0; // none: an empty slot
    int count = 1;
    bool fresh = false; // just came: it pops in
    bool operator==(const HudItem&) const = default;
};

struct HudSide
{
    std::string name;
    int captain = -1; // eTeamID (its colours), -1 unknown
    bool away_kit = false;              // the game dresses the team in its away kit
    std::uint32_t made_away_colour = 0; // that kit's colour when the port makes it (0xRRGGBB)
    ImTextureID head = 0; // the captain's icon
    bool head_mirrored = false;
    int score = 0;
    int wins = 0; // games of the set won
    HudItem items[2];
    float meter = -1.0f; // a running super ability's tank, 0..1; below 0 none
    bool operator==(const HudSide&) const = default;
};

struct HudModel
{
    HudSide home, away;
    std::string centre;      // the clock, "7 GOALS", TRAINING, SUDDEN DEATH
    bool centre_red = false; // the clock's last 30 seconds, sudden death
    bool centre_small = false; // a longer word (SUDDEN DEATH): smaller
    int needed = 0;          // the games a set needs to win (0: no set)
    bool slanted = false;         // the slanted bar, else the straight one
    bool captain_colours = false; // the captains' colours in place of orange and blue
    float shown = 1.0f;      // 0 off the screen above, 1 in place (it slides in)
    float pop = 0.0f;        // fresh items' pop, 0..1 (the host's clock)
    bool operator==(const HudModel&) const = default;
};

struct HudFonts
{
    // Arial Bold (Liberation Sans Bold where it is missing), as the menus':
    // at the sizes the menus made them, each drawn at the HUD's own.
    ImFont* number = nullptr; // the scores and the clock (the menus' title font)
    // The names: a large one too. Made smaller, a small one loses an underscore,
    // a single row of it, in a small window.
    ImFont* name = nullptr;
    ImFont* small = nullptr; // an item's count
};

// The bar over the picture `area` (left, top, right, bottom in screen pixels).
void DrawHud(ImDrawList* draw, const HudFonts& fonts, ImVec2 area_min, ImVec2 area_max, const HudModel& hud);

// What the bar covers there (left, top, right, bottom in screen pixels), down
// to a super ability's tank whether one runs or not. Its bottom follows it as
// it slides in; the rest is where it comes to stand.
ImVec4 HudArea(ImVec2 area_min, ImVec2 area_max, const HudModel& hud);
} // namespace mscharged::ui
