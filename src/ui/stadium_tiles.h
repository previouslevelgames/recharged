#pragma once

#include "platform/stadium_preferences.h"
#include "ui/rui_kit.h"

#include <string>

// STADIUM PREFERENCES' parts (issue #278): a stadium's tile, and the thumbs.
namespace mscharged::ui
{
// A thumb up (liked) or down (disliked), `size` design pixels tall, centred
// on (x, y), in `fill` on a black edge.
void DrawThumb(const Painter& content, float x, float y, float size, bool up, ImU32 fill);
// The same in pixels (the launcher's).
void DrawThumb(ImDrawList* draw, ImVec2 center, float size, bool up, ImU32 fill, ImU32 edge);
// Their colours: a green and a red.
ImU32 ThumbColour(const Painter& content, bool up);

struct StadiumTile
{
    std::string name;        // in capitals
    ImTextureID picture = 0; // a view of it from the player's disc; 0: none yet
    platform::StadiumChoice choice = platform::StadiumChoice::Neutral;
    const char* off = nullptr; // why it can't be chosen (its tile grey)
};
void DrawStadiumTile(const Painter& content, const Fonts& fonts, const List::Cell& cell, const StadiumTile& tile);
} // namespace mscharged::ui
