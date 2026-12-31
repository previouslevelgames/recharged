#pragma once

#include "overlay/overlay_images.h"
#include "platform/draft_rows.h"
#include "platform/menu_snapshot.h"
#include "platform/profile_service.h"
#include "ui/draft_card.h"
#include "ui/draw_raster.h"

#include <dolphin/gx.h>
#include <aurora/texture.hpp>

#include <array>
#include <deque>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The players' rows of the online draft screen as Recharged's cards
// (platform/draft_rows.h): which rows there are comes from the game module,
// who their players are from the host (SetPlayers); their pictures are drawn
// (ui/draft_card.h) when something on them changes, at the size they have on
// the screen, and given to Aurora as the replacements of the module's small
// textures. On the owner's thread.
namespace mscharged::runtime
{
class DraftCards
{
public:
    // The game module's entries; without one of them the rows stay the game's.
    struct Game
    {
        ChargedDraftRowsFunction rows = nullptr;
        ChargedShowDraftPicturesFunction show = nullptr;
        ChargedMenuTextureFunction texture = nullptr; // the captains' heads
    };
    // A player of the match or the search.
    struct Player
    {
        std::string name;    // none: their Mii's
        std::string country; // its flag's code (overlay/flags.h), or empty
        std::string avatar;  // their Discord picture's URL; empty: their Mii shows
        platform::MarioStrikersStanding standing;

        bool operator==(const Player&) const = default;
    };
    struct Players
    {
        Player own, opponent;
        // A set between parties: this player's partner and the opponent's
        // (no name: their Mii's).
        Player partner, opponent_partner;
        // RANKED's match (its ranks and ELO show); a set is a private match.
        bool ranked = true;
        // The match's players at all its computers (0: as many as computers).
        int players = 0;

        bool operator==(const Players&) const = default;
    };

    // `assets`: the program's folder of them (the flags, the ranks, the font).
    DraftCards(const Game& game, const std::filesystem::path& assets);
    ~DraftCards();
    DraftCards(const DraftCards&) = delete;
    DraftCards& operator=(const DraftCards&) = delete;

    void SetPlayers(std::optional<Players> players);
    // After each of the game's frames.
    void Service();
    // Recharged's DOMINATION DRAFT stands in for the screen (Recharged's
    // menus on): its rows as the page's cards, the player's own alone in a
    // search, their pictures from `image` (a picture's URL, "miidata:<record>",
    // the flags' and the ranks' atlases: the menus' textures) and the
    // captains' heads made here. Empty while it doesn't.
    // A draft of more players than teams (two parties, a local player 2):
    // the cards a team at a time, home first, each team with its captain's
    // team name and kit colour (ui::DraftTeam).
    // `looking`: what the player's own card says in a search.
    struct Menu
    {
        std::vector<ui::DraftCardPaint> cards;
        std::vector<ui::DraftTeam> teams; // none: the cards as the screen has its rows
        // A search: the match's players at all its computers (0: one a
        // computer), and this computer's cards among them.
        int players = 0;
        bool search = false;
        bool compact = false; // the cards and the search's rows compact
    };
    Menu MenuCards(const std::function<ImTextureID(const std::string&)>& image, const std::string& looking);

private:
    // One of the module's pictures: what it shows, and the one before it,
    // which the frame on its way may still draw.
    struct Shown
    {
        std::string content; // what it is made of; empty: nothing
        int texture = -1;
        ui::Picture pictures[2];
        aurora::texture::ReplacementRegistration registrations[2];
        // A title's start and baseline in it, a rank's icon's edges.
        float left = 0.0f, top = 0.0f, right = 0.0f;
    };

    const Player* PlayerOf(const ChargedDraftRow& row) const;
    void ReadAssets();
    // Shows `picture` in `slot`'s other texture.
    void Give(int slot, std::string content, ui::Picture picture);
    void Drop(Shown& shown);
    void Cards(ChargedDraftPictures& pictures, float across, float up);
    void Search(ChargedDraftPictures& pictures, float across, float up);
    const ui::Picture* Avatar(const std::string& url, std::size_t& key);
    const ui::Picture* CaptainHead(int captain);
    // A captain's head as a menus' texture, with the part of it that is the
    // head (made once: they stay).
    struct HeadTexture
    {
        ImTextureID texture = 0;
        ImVec2 uv0{0.0f, 0.0f}, uv1{1.0f, 1.0f};
        float aspect = 1.0f;
    };
    const HeadTexture* MenuHead(int captain);

    Game game_;
    std::filesystem::path assets_;
    std::optional<Players> players_;
    ChargedDraftRows rows_{};
    int showing_ = 0; // frames until the pictures can go, once the screen has

    bool read_ = false;
    std::vector<unsigned char> font_;
    ui::Picture flags_, ranks_;
    std::deque<ui::Picture> avatars_;
    overlay::OverlayImageCache avatarCache_;
    std::array<std::optional<ui::Picture>, 12> heads_;
    std::array<std::optional<HeadTexture>, 12> menuHeads_;
    std::array<Shown, CHARGED_DRAFT_PICTURES> shown_;
};
} // namespace mscharged::runtime
