#pragma once

#include "ui/draw_raster.h"
#include "ui/rui_kit.h"

#include <cstdint>
#include <functional>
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

// A card's height in its own units, those PaintDraftCard lays it out in.
inline constexpr float kDraftCardHeight = 190.0f;
// A compact card's (DraftCardPaint::compact), as wide: a draft of four
// players fits the page without scrolling.
inline constexpr float kDraftCompactHeight = 140.0f, kDraftCompactTextX = 164.0f;
// Its orange bar along the top, and the column of its name and title (at
// that height).
inline constexpr float kDraftCardBar = 5.0f, kDraftCardTextX = 231.0f;

// A card as PaintDraftCard draws it: its pictures are textures of the draw
// list it goes on.
struct DraftCardPaint
{
    std::string name, title, status, elo; // as DraftCard's
    std::uint32_t title_colour = 0xFFFFFF;
    std::optional<std::uint32_t> title_glow;
    ImTextureID avatar = 0;  // the circle's picture; 0: the ring alone
    ImTextureID flag = 0;    // the flag's picture (0: none), the part of it that is the flag
    ImVec2 flag_uv0{0.0f, 0.0f}, flag_uv1{1.0f, 1.0f};
    // The captain's head, as large as the box it stands in for: its
    // picture's part (its ink) and that part's shape. 0: the box with "?".
    ImTextureID captain = 0;
    ImVec2 captain_uv0{0.0f, 0.0f}, captain_uv1{1.0f, 1.0f};
    float captain_aspect = 1.0f; // width / height
    ImVec2 captain_pixels{0.0f, 0.0f}; // drawn this large on the screen (a picture made for it); 0: by the box
    // Draws the rank's icon `height` units tall about (x, y); none: no icon.
    std::function<void(const Painter&, float x, float y, float height)> rank;
    // Compact (kDraftCompactHeight tall): the picture, the name with its
    // flag, the title and the status at the right; no captain, rank or ELO
    // (a team's header shows its captain).
    bool compact = false;
    // A compact card's player leads their party (picks its captain): a crown
    // over their picture.
    bool leader = false;
    // A compact card's player's number in the games ("P1"), at its right
    // (the status before it); empty: none.
    std::string number;
};
// A team of DOMINATION DRAFT's cards in a draft of more players than teams
// (a set's two parties, a local player 2): its header over its players' cards.
struct DraftTeam
{
    std::string name; // its captain's team's (menus.draft.teams), else its side
    std::string side; // HOME or AWAY; empty when the name says it
    std::optional<std::uint32_t> colour; // its captain's kit colour (0xRRGGBB); none before its captain
    // Its captain's head (as DraftCardPaint's); 0 none yet.
    ImTextureID captain = 0;
    ImVec2 captain_uv0{0.0f, 0.0f}, captain_uv1{1.0f, 1.0f};
    float captain_aspect = 1.0f;
    int cards = 0;    // its players' cards: the next ones after the teams' before it
};

// The fonts of a card's name, title and smaller lines, and their ems in its
// units (the card's own: kNameEm and the others where they fit). `fit`: the
// name and the title shrink to the room they have (the fonts' measures at
// their size).
struct DraftCardFonts
{
    ImFont* name = nullptr;
    ImFont* title = nullptr;
    ImFont* line = nullptr;
    float name_em = 0.0f, title_em = 0.0f, line_em = 0.0f; // 0: the card's own
    bool fit = true;
};
// The card with its top left corner at the painter's (0, 0), in its own units
// (kDraftCardHeight tall, a compact one kDraftCompactHeight), `width` of them wide: as DrawDraftCard draws it, on
// any draw list (Recharged's DOMINATION DRAFT page draws it in the menus).
void PaintDraftCard(const Painter& p, float width, const DraftCardPaint& card, const DraftCardFonts& fonts);

// The part of a picture that is not clear (alpha 16 or more), as (x, y,
// width, height); all 0 for a clear one. A captain's head is cut so.
ImVec4 Ink(const Picture& picture);

// The circle of the player's picture in a card of that height, in pixels from
// its top left corner.
struct CardCircle
{
    float x, y, radius;
};
CardCircle DraftCardCircle(float height);
CardCircle DraftCompactCircle(float height); // a compact card's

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
