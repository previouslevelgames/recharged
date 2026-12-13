#pragma once

#include "ui/draw_raster.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The players' rows of the game's online draft screen (platform/draft_rows.h)
// in the look of Recharged's player card, as pictures: the game's scene shows
// them, not the menus' overlay. Drawn with the UI kit on the CPU
// (ui/draw_raster.h), at the size in pixels they are shown in, from a font
// atlas of their own with the letters they need. They need a current ImGui
// context (its draw list data).
namespace mscharged::ui
{
// A row of the draft. The pictures are borrowed while it is drawn.
struct DraftCard
{
    std::string name;
    int flag = -1; // overlay::FlagCell in `flags`
    // The player's title (empty: its line stays free), its colour and its glow.
    std::string title;
    std::uint32_t title_colour = 0xFFFFFF;
    std::optional<std::uint32_t> title_glow;
    // Their picture; without one the circle is left to what the game shows of
    // them in it (DraftCardCircle).
    const Picture* avatar = nullptr;
    // Their captain's head, or without one a box with a question mark; what
    // they do, in capitals.
    const Picture* captain = nullptr;
    std::string status;
    int rank = -1;   // overlay::RankCell in `ranks`
    std::string elo; // under the rank's icon; empty for none
    const Picture* flags = nullptr; // the flags' atlas
    const Picture* ranks = nullptr; // the ranks' atlas
};
// The card, `width` x `height` pixels. `font`: the menus' font file (empty:
// ImGui's own font).
Picture DrawDraftCard(const DraftCard& card, const std::vector<unsigned char>& font, int width, int height);

// The circle of the player's picture in a card of that height, in pixels from
// its top left corner.
struct CardCircle
{
    float x, y, radius;
};
CardCircle DraftCardCircle(float height);

// A player's title alone, over its glow: capitals `capitals` pixels tall, at
// most `width` pixels wide (smaller where it would be wider). (x, y): where
// its first letter's left end and its baseline are in the picture.
struct TitlePicture
{
    Picture picture;
    float x = 0.0f, y = 0.0f;
};
TitlePicture DrawTitle(const std::string& title, std::uint32_t colour, std::optional<std::uint32_t> glow,
                       const std::vector<unsigned char>& font, float capitals, float width);

// A rank's icon (overlay::RankCell in the atlas `ranks`) `height` pixels
// tall, with its tier's glow about it: the icon's own place is (left, top) to
// (right, bottom) in the picture.
struct RankPicture
{
    Picture picture;
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
};
RankPicture DrawRank(const Picture& ranks, int cell, float height);
} // namespace mscharged::ui
