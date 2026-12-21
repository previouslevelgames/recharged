#pragma once

// The players' rows of the game's online draft screen (DOMINATION DRAFT, where
// a RANKED search waits too) as Recharged draws them: the host reads which
// rows there are (ChargedDraftRowsFunction), makes their pictures and says
// where they go (ChargedShowDraftPicturesFunction); the game module draws them
// in its scene in the rows' places (tweak patch 0136), so they move and fade
// with them, under its popups and its players' hands.
//
// A picture's texture is a small one of the game's whose texels' address names
// it: the host gives Aurora the picture as that texture's replacement
// (TexturePointerKey), at the screen's own size.
enum ChargedDraftPhase {
    CHARGED_DRAFT_NONE = 0,   // the screen is not up, or shows rows of players the host didn't name
    CHARGED_DRAFT_SEARCH = 1, // a search: this player's row, the others' "searching"
    CHARGED_DRAFT_TEAMS = 2,  // the draft: a row for each player
};

enum ChargedDraftStatus {
    CHARGED_DRAFT_WAITING = 0,  // another player chooses first
    CHARGED_DRAFT_CHOOSING = 1, // chooses their captain now
    CHARGED_DRAFT_CHOSEN = 2,   // has one (ChargedDraftRow::captain)
    CHARGED_DRAFT_GONE = 3,     // the connection to them is lost
};

constexpr int kChargedDraftRows = 4;
// Their pictures: a card for each row, and on the searching player's row
// their title and their rank's icon. Two textures each: one shows while the
// next picture is made in the other.
enum ChargedDraftPicture {
    CHARGED_DRAFT_CARD = 0, // + the row
    CHARGED_DRAFT_TITLE = kChargedDraftRows,
    CHARGED_DRAFT_RANK,
    CHARGED_DRAFT_PICTURES,
};

struct ChargedDraftRow {
    // 0 this player, 1 the opponent (charged_configure_display_names); in a
    // team draft also 2 this player's partner, 3 the opponent's (DraftMember)
    int who;
    int side;    // 0 home, 1 away, -1 not said
    int status;  // ChargedDraftStatus
    int captain; // eTeamID, -1 none yet
    int mii;     // 1: the player's Mii has its icon
    unsigned short name[14]; // the Mii's
    unsigned char mii_data[76]; // its record (RFLStoreData), for DOMINATION DRAFT's picture of it
    // A team draft's (ChargedDraftRows::teams): a local player 2 (the name and
    // Mii are their computer's player's), the computer's WFC profile, and
    // the team's kit colour as the match will show it (0xRRGGBB; -1 before
    // its captain).
    int guest;
    unsigned profile;
    int colour;
    // 1: they lead a team of two or more, and pick its captain.
    int leader;
    // Their number in the set's games, 1 to 4 for P1 to P4, as over their
    // character (tweak patch 0133: by party, this player's P1 and P2); 0
    // where the game numbers them itself.
    int number;
};

// A rectangle in front end units from a row's top left corner, y down.
struct ChargedDraftPlace {
    float left, top, right, bottom;
};

struct ChargedDraftRows {
    int phase; // ChargedDraftPhase
    // Recharged's DOMINATION DRAFT stands in for the screen (Recharged's
    // menus on, tweak patch 0140): its scene is undrawn, the menus draw the
    // rows; the phase is then the screen's whoever its players are (`who`
    // -1 for one the host didn't name), and no pictures are shown.
    int stand_in;
    // Where DOMINATION DRAFT stands in, a draft with more players than teams
    // (two parties of a set, a local player 2): a row for each player, the
    // teams' own together (their side), from the draft itself.
    int teams;
    // The players at this computer in a search: 2 with a local player 2.
    int local_players;
    int count;
    ChargedDraftRow rows[kChargedDraftRows];
    // The front end's units in the game's picture; a card's size and the
    // searching player's row's in them.
    float units_across, units_up;
    float card_width, card_height, row_width, row_height;
    const void* texels[CHARGED_DRAFT_PICTURES][2]; // all null: no pictures can show
};

struct ChargedDraftPictures {
    // The game's picture on the screen, in pixels: the pictures go on whole ones.
    float width, height;
    struct Picture {
        int texture; // which of its two, -1 none
        ChargedDraftPlace place;
    } pictures[CHARGED_DRAFT_PICTURES];
    // Where a card leaves room for its player's Mii (a row without another
    // picture of them); empty: none.
    ChargedDraftPlace miis[kChargedDraftRows];
    // A search: where the row's "waiting for opponent" ends (0: as the game has it).
    float status_right;
};

// Game module entry, between frames: fills `rows` when `size` matches this
// build's struct; false otherwise.
typedef bool (*ChargedDraftRowsFunction)(ChargedDraftRows* rows, unsigned size);
// Game module entry, between frames: what the rows show from now on (null:
// the game's own rows).
typedef void (*ChargedShowDraftPicturesFunction)(const ChargedDraftPictures* pictures, unsigned size);

#if defined(MSCHARGED_GAME_MODULE)
class GLResourcePool;
namespace mscharged::platform {
// The front end makes its textures (the flags' go with them,
// competitive_match.cpp) and drops them.
void MakeDraftTextures(GLResourcePool* pool);
void DropDraftTextures();
// Recharged's DOMINATION DRAFT stands in for the screen (ChargedDraftRows::
// stand_in): Recharged's menus on, with a host that reads the rows.
bool DraftStandsIn();
// The search's rows, which stay when its screen goes on the way to the RANKED
// queue's match (its connection's check runs under the same page, tweak patch
// 0146), go as well.
void DropKeptDraftRows();
// Which player a row's Mii is, of a set or RANKED's match the host gave the
// names of: 0 this player, 1 the opponent, -1 none (competitive_match.cpp).
int DraftPlayer(const unsigned short* mii_name, const unsigned char* mii_data);
// As DraftPlayer, and of a set between parties also the partners by their
// WFC profile `profile`: 2 this player's partner, 3 the opponent's.
int DraftMember(unsigned profile, const unsigned short* mii_name, const unsigned char* mii_data);
// The set numbers its players by party in its games (tweak patch 0133):
// ChargedDraftRow::number says theirs.
bool DraftNumbers();
// A texture over the rectangle (left, top) to (right, bottom), y up, of what
// FERender draws with `matrix` (an nlMatrix4) into `view`: in its own colours,
// with `alpha`.
void DrawRowTexture(unsigned long texture, float left, float top, float right, float bottom, const void* matrix,
                    unsigned char alpha, void* view);
} // namespace mscharged::platform
#endif
