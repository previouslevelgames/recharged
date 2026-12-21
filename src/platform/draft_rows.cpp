// The players' rows of the online draft screen as Recharged draws them (tweak
// patch 0136, draft_rows.h). The screen hands its rows over after each update;
// the host reads them, makes their pictures (runtime/draft_cards) and says
// where they go; FERender then draws a row's card instead of the row, and on a
// searching player's row their title and rank's icon over it. Without pictures
// (players the host doesn't know, no textures left, a build without the
// overlay) the rows stay the game's.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE) || !defined(MSCHARGED_TWEAKS)
#error The draft rows belong to the isolated original game module with tweaks
#endif

#include "platform/draft_rows.h"
#include "platform/front_end_text.h"
#include "platform/queue_match.h"

#include "Game/FE/feFinderDefault_impl.h"
#include "Game/FE/feFinderFind_impl.h"
#include "Game/FE/feInlineHasher.h"
#include "Game/FE/feOnlinePlayerRow.h"
#include "Game/FE/feRender.h"
#include "Game/FE/tlComponent.h"
#include "Game/FE/tlComponentInstance.h"
#include "Game/FE/tlImageInstance.h"
#include "Game/FE/tlSlide.h"
#include "Game/FE/tlTextInstance.h"
#include "Game/DB/CharacterInfo.h"
#include "Game/DB/PlayerStats.h"
#include "Game/GameInfo.h"
#include "Game/MiiManager.h"
#include "Game/NetworkDraft.h"
#include "Game/NetworkMessages.h"
#include "Game/Render/RLViewLayers.h"
#include "NL/gl/glDraw2.h"
#include "NL/gl/glMatrix.h"
#include "NL/gl/glMemory.h"
#include "NL/gl/glState.h"
#include "NL/gl/glTexture.h"
#include "NL/glx/glxTexture.h"
#include "NL/nlColour.h"
#include "NL/platvmath.h"
#include "mscharged_competitive.h"
#include "mscharged_tweaks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace
{
// A row's plate (its image's visible part) about the row's origin, in front
// end units, y up; a card is as tall and reaches as far to the right as to the
// left: over the room of the scroll bar too.
constexpr float kRowLeft = -271.0f, kRowTop = 31.67f, kRowHeight = 63.33f, kRowWidth = 480.0f;
constexpr float kCardWidth = -2.0f * kRowLeft;

// The textures whose replacements are the pictures: a tile of texels each,
// which Aurora knows by their address. The module's own memory: no other
// texture ever has one of these addresses.
constexpr int kTile = 4;
alignas(32) unsigned char sTexels[CHARGED_DRAFT_PICTURES][2][kTile * kTile * 4]; // RGBA8, clear
unsigned long sTextures[CHARGED_DRAFT_PICTURES][2] = {};
bool sMade = false;

// The screen's rows as it showed them last, and the instances FERender draws:
// the rows, and the searching player's status in their row's two looks.
ChargedDraftRows sRows{};
bool sKept = false; // its screen is gone, the rows are not (DropKeptDraftRows)
const void* sInstances[kChargedDraftRows] = {};
const void* sStatuses[2] = {};
// The TV's scan lines, which the scene has over its rows: the cards are drawn
// before them, so in front (Recharged's own pages have none over theirs). The
// rows' own alpha, from when they were drawn last.
const void* sScanlines = nullptr;
unsigned char sAlphas[kChargedDraftRows];

// The host's pictures of them. It asks for the rows after every frame: while
// it has not seen new ones yet, they show nothing.
ChargedDraftPictures sPictures{};
bool sShown = false, sHost = false, sUnseen = false;

TLInstance* Look(TLComponentInstance* row, const char* look)
{
    return FEFinder<TLInstance, 5>::FindOrDefault(row, look, "FRIEND_0");
}

int StatusOf(const FEOnlinePlayerRow& row)
{
    switch (row.mStatus)
    {
    case ONLINE_ROW_CHOOSE_CAPTAIN:
        return CHARGED_DRAFT_CHOOSING;
    case ONLINE_ROW_CAPTAIN_NAMES:
        return CHARGED_DRAFT_CHOSEN;
    case ONLINE_ROW_OFFLINE:
        return CHARGED_DRAFT_GONE;
    default:
        return CHARGED_DRAFT_WAITING;
    }
}

// The screen's scan lines: beside the rows on its slide.
const void* ScanlinesBeside(const TLInstance* row)
{
    const TLInstance* part = row->m_next;
    for (; part && part != row; part = part->m_next)
        if (part->GetType() == TLAT_COMPONENT && std::strcmp(part->m_szName, "scanlines") == 0) return part;
    return nullptr;
}

bool MiiShows(TLComponentInstance* instance)
{
    const TLImageInstance* mii = FEFinder<TLImageInstance, 2>::Find(Look(instance, "off"), "Mii_btn", "Mii");
    return mii && mii->m_bVisible;
}

// A team's kit colour (0xRRGGBB) as the match will show it, its captain
// `captain` on `side` against `opponent` (-1 none yet); -1 without a captain.
int KitColour(int captain, int opponent, int side)
{
    if (captain < TEAM_MARIO || captain > TEAM_PETEY) return -1;
    if (opponent < TEAM_MARIO || opponent > TEAM_PETEY) opponent = -1;
    const CharacterInfo& team = GetCharacterInfo(GetCharacterIndexFromCaptain(captain));
    // Alone, the team's own colour (as the game's screens show one team).
    const CharacterInfo& other = GetCharacterInfo(GetCharacterIndexFromCaptain(opponent >= 0 ? opponent : TEAM_MARIO));
    nlColour colour = GetTeamColour(team, other, opponent >= 0);
    if (side >= 0 && CaptainsWearAwayKit(side, captain, opponent)) colour = GetAwayKitColour(team);
    return int(unsigned(colour.c[0]) << 16 | unsigned(colour.c[1]) << 8 | unsigned(colour.c[2]));
}

// A draft with more players than teams (two parties of a set on three or four
// computers, a local player 2 against one player) as DOMINATION DRAFT shows
// it: a row for each player from the draft itself (the game's screens show one
// row a team, or none for a local player 2), the side each team will play on.
// False for a draft of one player a team.
bool TeamRows()
{
    NetworkDraft* draft = NetworkDraft::Instance();
    if (!draft || draft->mState == NET_DRAFT_IDLE || draft->mTeamCount != 2) return false;
    const NetMessageDraft& message = draft->GetDraftMessage();
    const auto entryOf = [&](int machine) -> const NetworkDraftMachineInfo* {
        for (int n = 0; n < message.mMachineCount && n < 4; ++n)
            if (message.mEntries[n].mMachineIndex == machine) return &message.mEntries[n];
        return nullptr;
    };
    const int drafting = draft->GetCurrentDraftingTeam();
    int count = 0, firstOf[3] = {0, 0, 0};
    for (int team = 0; team < 2; ++team)
    {
        firstOf[team] = count;
        NetworkDraftTeam* of = draft->GetDraftTeam(team);
        const int side = mscharged_competitive_draft_team_side(team);
        const int colour = KitColour(of->mCaptain, draft->GetDraftTeam(1 - team)->mCaptain, side);
        const auto add = [&](const NetworkDraftPlayer& player, bool guest, bool drafts, bool leads) {
            if (count >= kChargedDraftRows) return;
            ChargedDraftRow& to = sRows.rows[count++];
            to = {};
            const NetworkDraftMachineInfo* entry = entryOf(player.mPeerIndex);
            to.profile = entry ? entry->mProfileId : 0;
            to.guest = guest ? 1 : 0;
            static_assert(sizeof player.mName <= sizeof to.name);
            std::memcpy(to.name, player.mName, sizeof player.mName);
            to.name[std::size(player.mName) - 1] = 0;
            static_assert(sizeof to.mii_data == sizeof player.mMiiData);
            std::memcpy(to.mii_data, player.mMiiData, sizeof to.mii_data);
            to.who = guest ? -1 : mscharged::platform::DraftMember(to.profile, to.name, to.mii_data);
            to.side = side;
            to.captain = of->mCaptain;
            to.colour = colour;
            to.status = player.mDisconnected  ? CHARGED_DRAFT_GONE
                      : of->mCaptain != -1    ? CHARGED_DRAFT_CHOSEN
                      : team == drafting && drafts ? CHARGED_DRAFT_CHOOSING
                                              : CHARGED_DRAFT_WAITING;
            to.mii = guest ? 0 : 1;
            to.leader = leads ? 1 : 0;
        };
        // The team's leader, who picks its captain: its drafter (a set's
        // party leader, tweak patch 0131); in RANKED's draft (none) the
        // computer's own player. (The draft's mCurrentDraftingPeer says who
        // picks now on the picking computer alone.)
        const auto leads = [&](const NetworkDraftPlayer& player) {
            const int machine = draft->mDraftingMachines[team];
            return machine >= 0 ? player.mPeerIndex == machine && player.mGuest == draft->mDraftingGuests[team]
                                : !player.mGuest;
        };
        // RANKED's draft (one computer a team) leaves a local player 2 out of
        // its team: they play on it.
        const NetworkDraftMachineInfo* host = of->mPlayerCount == 1 ? entryOf(of->mPlayers[0].mPeerIndex) : nullptr;
        bool guests = false;
        for (int n = 0; n < of->mPlayerCount && n < 3; ++n) guests = guests || of->mPlayers[n].mGuest;
        const bool withGuest = !guests && host && host->mGuestEnabled;
        const bool party = of->mPlayerCount > 1 || withGuest;
        for (int n = 0; n < of->mPlayerCount && n < 3; ++n)
            add(of->mPlayers[n], of->mPlayers[n].mGuest, leads(of->mPlayers[n]), party && leads(of->mPlayers[n]));
        if (withGuest)
        {
            NetworkDraftPlayer guest = of->mPlayers[0];
            guest.mGuest = true;
            add(guest, true, false, false);
        }
    }
    firstOf[2] = count;
    if (count <= 2) return false;
    // The numbers the games give them (as NumberPlayers, competitive_match.
    // cpp): this player's team P1 and P2, the other P3 and P4, each leader
    // first.
    if (mscharged::platform::DraftNumbers())
    {
        int own = -1;
        for (int n = 0; n < count; ++n)
            if (sRows.rows[n].who == 0) own = n < firstOf[1] ? 0 : 1;
        for (int team = 0; team < 2 && own >= 0; ++team)
        {
            int next = team == own ? 1 : 3;
            for (int pass = 0; pass < 2; ++pass)
                for (int n = firstOf[team]; n < firstOf[team + 1]; ++n)
                    if ((pass == 0) == (sRows.rows[n].leader != 0) && next <= (team == own ? 2 : 4))
                        sRows.rows[n].number = next++;
        }
    }
    sRows.count = count;
    sRows.teams = 1;
    sRows.phase = CHARGED_DRAFT_TEAMS;
    return true;
}

// What the screen shows: where Recharged's DOMINATION DRAFT stands in for it,
// whoever its players are; else CHARGED_DRAFT_NONE unless the host knows all
// of them (its pictures go in the game's rows).
void Read(bool draft, TLComponentInstance* const* instances, const FEOnlinePlayerRow* rows)
{
    const bool standIn = mscharged::platform::DraftStandsIn();
    sRows.phase = CHARGED_DRAFT_NONE;
    sRows.stand_in = standIn ? 1 : 0;
    sRows.teams = 0;
    sRows.local_players = rows[0].mVisible && rows[0].mSide == ONLINE_ROW_GUEST ? 2 : 1;
    sRows.count = 0;
    if (standIn && draft && TeamRows()) return;
    for (int n = 0; n < kChargedDraftRows; ++n)
    {
        const FEOnlinePlayerRow& row = rows[n];
        const bool player = row.mVisible && row.mSearchState == ONLINE_ROW_SEARCH_OFF;
        if (!player && (draft || n == 0)) break;
        if (!player) continue;
        const bool guest = row.mGuest || row.mSide == ONLINE_ROW_GUEST;
        if (guest && !standIn) return;
        const int who = mscharged::platform::DraftPlayer(row.mName, row.mMiiData);
        if (who < 0 && !standIn) return;
        ChargedDraftRow& to = sRows.rows[n];
        to = {};
        to.colour = -1;
        to.who = who;
        to.side = row.mSide == ONLINE_ROW_HOME ? 0 : row.mSide == ONLINE_ROW_AWAY ? 1 : -1;
        to.status = StatusOf(row);
        to.captain = to.status == CHARGED_DRAFT_CHOSEN ? row.mCaptain : -1;
        to.mii = MiiShows(instances[n]) ? 1 : 0;
        static_assert(sizeof to.name == sizeof row.mName);
        std::memcpy(to.name, row.mName, sizeof to.name);
        to.name[std::size(to.name) - 1] = 0;
        static_assert(sizeof to.mii_data == sizeof row.mMiiData);
        std::memcpy(to.mii_data, row.mMiiData, sizeof to.mii_data);
        sRows.count = n + 1;
    }
    // A search shows this player's row first, and only theirs.
    if (sRows.count > 0 && (draft || standIn || (sRows.count == 1 && sRows.rows[0].who == 0)))
        sRows.phase = draft ? CHARGED_DRAFT_TEAMS : CHARGED_DRAFT_SEARCH;
}

// The colour FERender draws an instance in.
unsigned char Alpha(const void* colour)
{
    const float alpha = static_cast<const nlFloatColour*>(colour)->c[3];
    return static_cast<unsigned char>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
}

// `place` of a row drawn with `matrix` (with the view's translation), on whole
// pixels of the screen, when the row stands straight in it.
void Draw(unsigned long texture, const ChargedDraftPlace& place, const nlMatrix4& matrix, unsigned char alpha,
          void* view)
{
    float left = kRowLeft + place.left, right = kRowLeft + place.right;
    float top = kRowTop - place.top, bottom = kRowTop - place.bottom;
    const float across = sPictures.width / sRows.units_across, up = sPictures.height / sRows.units_up;
    const auto snap = [](float& from, float& to, float scale, float origin, float pixels, float middle)
    {
        // Where `from` is in pixels from the picture's edge, moved to a whole
        // one; the picture's own whole pixels from there.
        const float at = (from * scale + origin) * pixels + middle;
        const float size = std::round((to - from) * scale * pixels);
        const float moved = std::round(at);
        from = ((moved - middle) / pixels - origin) / scale;
        to = ((moved + size - middle) / pixels - origin) / scale;
    };
    if (matrix.m12 == 0.0f && matrix.m21 == 0.0f && matrix.m11 > 0.0f && matrix.m22 > 0.0f && across > 0.0f
        && up > 0.0f)
    {
        snap(left, right, matrix.m11, matrix.m41, across, sPictures.width / 2.0f);
        // (y up: the picture's bottom edge counts its pixels.)
        snap(bottom, top, matrix.m22, matrix.m42, up, sPictures.height / 2.0f);
    }
    mscharged::platform::DrawRowTexture(texture, left, top, right, bottom, &matrix, alpha, view);
}

void DrawPicture(int picture, const nlMatrix4& matrix, unsigned char alpha, void* view)
{
    const ChargedDraftPictures::Picture& shown = sPictures.pictures[picture];
    if (shown.texture >= 0 && shown.texture < 2)
        Draw(sTextures[picture][shown.texture], shown.place, matrix, alpha, view);
}

// Row `row`'s card, `placed` as Draw has it.
void DrawCard(int row, const nlMatrix4& placed, unsigned char alpha, void* view)
{
    // The front end's view draws what was attached last at the back.
    const ChargedDraftPlace& mii = sPictures.miis[row];
    if (mii.right > mii.left && sRows.rows[row].mii && MiiManager::s_pInstance)
        Draw(MiiManager::s_pInstance->GetIconTextureId(row), mii, placed, alpha, view);
    DrawPicture(CHARGED_DRAFT_CARD + row, placed, alpha, view);
}

// The rows' cards where the rows are on the scene's own slide.
void DrawCards(const nlMatrix4& eye, void* view)
{
    for (int row = 0; row < sRows.count; ++row)
    {
        const auto* instance = static_cast<const TLInstance*>(sInstances[row]);
        if (!instance || !instance->IsVisible()) continue;
        nlMatrix4 placed;
        placed.SetIdentity();
        placed.m11 = instance->GetScale().f.x;
        placed.m22 = instance->GetScale().f.y;
        placed.m41 = instance->GetPosition().f.x + eye.m41;
        placed.m42 = instance->GetPosition().f.y + eye.m42;
        placed.m43 = instance->GetPosition().f.z + eye.m43;
        DrawCard(row, placed, sAlphas[row], view);
    }
}

// The searching player's status ends where the host wants it.
void MoveStatus(TLComponentInstance* status, nlMatrix4& matrix)
{
    TLSlide* slide = status->GetActiveSlide();
    if (!slide || !slide->pChildren || sPictures.status_right <= 0.0f) return;
    const TLInstance* last = slide->pChildren;
    for (TLInstance* part = last->m_next;; part = part->m_next)
    {
        if (part->GetType() == TLAT_TEXT)
        {
            const auto* text = static_cast<const TLTextInstance*>(part);
            const nlFont* font = mscharged::platform::FontOf(text);
            const unsigned short* string = text->GetString();
            if (!font || !string || (text->m_DrawOptions & 0xF) != nlTextBox::AlignLeft) return;
            const float end = status->GetPosition().f.x + part->GetPosition().f.x
                + float(mscharged::platform::TextWidth(font, string)) * part->GetScale().f.x;
            const float shift = (kRowLeft + sPictures.status_right - end) * matrix.m11;
            if (shift > 0.0f) matrix.m41 += shift;
            return;
        }
        if (part == last) return;
    }
}
} // namespace

void mscharged::platform::DrawRowTexture(unsigned long texture, float left, float top, float right, float bottom,
                                         const void* matrix, unsigned char alpha, void* view)
{
    glPoly2 quad;
    quad.m_pos[0] = {left, top};
    quad.m_pos[1] = {left, bottom};
    quad.m_pos[2] = {right, bottom};
    quad.m_pos[3] = {right, top};
    quad.m_uv[0] = {0.0f, 0.0f};
    quad.m_uv[1] = {0.0f, 1.0f};
    quad.m_uv[2] = {1.0f, 1.0f};
    quad.m_uv[3] = {1.0f, 0.0f};
    quad.depth = 0.0f;
    const nlColour tint = {{255, 255, 255, alpha}};
    quad.SetColour(tint);
    glSetDefaultState(false);
    glSetRasterState(GLS_AlphaBlend, 1);
    glSetRasterState(GLS_AlphaTest, 1);
    glSetRasterState(GLS_AlphaTestRef, 0);
    glSetRasterState(GLS_Culling, 0);
    glSetCurrentRasterState(glHandleizeRasterState());
    glSetCurrentTexture(texture, GLTT_Diffuse);
    glMatrixHandle handle = glAllocMatrix();
    if (handle == GL_INVALID_MATRIX) return;
    glSetMatrix(handle, *static_cast<const nlMatrix4*>(matrix));
    glAttachPoly2(static_cast<GLView*>(view), 0, 1, &quad, &handle);
}

void mscharged::platform::MakeDraftTextures(GLResourcePool* pool)
{
    for (int picture = 0; picture < CHARGED_DRAFT_PICTURES; ++picture)
        for (int n = 0; n < 2; ++n)
        {
            char name[32];
            std::snprintf(name, sizeof name, "recharged draft %d", picture * 2 + n);
            sTextures[picture][n] = glGetTexture(name);
            PlatTexture* texture = glx_CreatePlatTexture(pool);
            glRegisterTexture(sTextures[picture][n], texture, pool);
            texture->CreateWithMemory(kTile, kTile, GXTex_RGBA8, 1, sTexels[picture][n]);
            texture->Prepare();
        }
    sMade = true;
}

void mscharged::platform::DropDraftTextures()
{
    sMade = false;
    mscharged_competitive_draft_rows_gone();
}

bool mscharged::platform::DraftStandsIn() { return sHost && mscharged_tweak_pause_menu_replaced(); }

void mscharged::platform::DropKeptDraftRows()
{
    if (sKept) sRows = ChargedDraftRows{};
    sKept = false;
}

extern "C" void mscharged_competitive_draft_rows(bool draft, const void* instances, const void* rows, void* scrollbar)
{
    const auto* row = static_cast<TLComponentInstance* const*>(instances);
    const int was = sRows.phase;
    sKept = false;
    Read(draft, row, static_cast<const FEOnlinePlayerRow*>(rows));
    if (!sMade && !sRows.stand_in) sRows.phase = CHARGED_DRAFT_NONE;
    std::copy(row, row + kChargedDraftRows, sInstances);
    // Recharged's DOMINATION DRAFT draws the rows: the screen is undrawn.
    if (sRows.stand_in)
    {
        sShown = sUnseen = false;
        sStatuses[0] = sStatuses[1] = sScanlines = nullptr;
        return;
    }
    if (sRows.phase != was)
    {
        sShown = false;
        sUnseen = sRows.phase != CHARGED_DRAFT_NONE;
        sScanlines = ScanlinesBeside(row[0]);
        std::fill(std::begin(sAlphas), std::end(sAlphas), 255);
    }
    const bool cards = sRows.phase == CHARGED_DRAFT_TEAMS && (sShown || (sUnseen && sHost));
    static_cast<TLComponentInstance*>(scrollbar)->SetVisible(!cards);

    sStatuses[0] = sStatuses[1] = nullptr;
    if (sRows.phase != CHARGED_DRAFT_SEARCH || !(sShown || (sUnseen && sHost))) return;
    // The searching player's row: their title and the rank's icon are
    // pictures, in place of the row's texts.
    static const char* const kLooks[] = {"off", "over"};
    for (int look = 0; look < 2; ++look)
    {
        TLInstance* part = Look(row[0], kLooks[look]);
        FEFinder<TLTextInstance, 3>::FindOrDefault(part, "STATS", "Slide1", "RANK", "RANK")->SetVisible(false);
        FEFinder<TLTextInstance, 3>::FindOrDefault(part, "STATS", "Slide1", "RECORD", "RECORD")->SetVisible(false);
        sStatuses[look] = FEFinder<TLInstance, 4>::FindOrDefault(part, "STATUS");
    }
}

extern "C" void mscharged_competitive_draft_rows_gone(void)
{
    // The RANKED queue's match goes on from the search under the same page.
    sKept = sRows.stand_in && sRows.phase == CHARGED_DRAFT_SEARCH && mscharged::queue_match::On();
    if (!sKept) sRows = ChargedDraftRows{};
    std::fill(std::begin(sInstances), std::end(sInstances), nullptr);
    sStatuses[0] = sStatuses[1] = sScanlines = nullptr;
    sShown = sUnseen = false;
}

extern "C" bool mscharged_competitive_draft_row(void* instance, void* matrix, const void* view_matrix,
                                                const void* colour, void* view)
{
    if (sRows.phase == CHARGED_DRAFT_NONE || sRows.stand_in || !(sShown || (sUnseen && sHost))) return false;
    nlMatrix4& drawn = *static_cast<nlMatrix4*>(matrix);
    if (sRows.phase == CHARGED_DRAFT_SEARCH && sShown && (instance == sStatuses[0] || instance == sStatuses[1]))
    {
        MoveStatus(static_cast<TLComponentInstance*>(instance), drawn);
        return false;
    }
    const bool card = sRows.phase == CHARGED_DRAFT_TEAMS;
    const nlMatrix4& eye = *static_cast<const nlMatrix4*>(view_matrix);
    if (card && sShown && instance == sScanlines)
    {
        DrawCards(eye, view);
        return false;
    }
    const auto* at = std::find(sInstances, sInstances + sRows.count, instance);
    const int row = int(at - sInstances);
    if (row == sRows.count) return false;
    const unsigned char alpha = Alpha(colour);
    sAlphas[row] = alpha;
    // (Not seen by the host yet: its pictures come with the next frame. A
    // card is drawn already, before the scan lines.)
    if (!sShown || (card && sScanlines)) return card;
    nlMatrix4 placed = drawn;
    placed.m41 += eye.m41;
    placed.m42 += eye.m42;
    placed.m43 += eye.m43;
    if (card)
        DrawCard(row, placed, alpha, view);
    else
    {
        DrawPicture(CHARGED_DRAFT_TITLE, placed, alpha, view);
        DrawPicture(CHARGED_DRAFT_RANK, placed, alpha, view);
    }
    return card;
}

extern "C" __attribute__((visibility("default"))) bool charged_draft_rows(ChargedDraftRows* rows, unsigned size)
{
    if (!rows || size != sizeof(ChargedDraftRows)) return false;
    sHost = true;
    sRows.units_across = IsWidescreen() ? 854.0f : 640.0f;
    sRows.units_up = 480.0f;
    mscharged_tweak_view_extend(&sRows.units_across, &sRows.units_up);
    sRows.card_width = kCardWidth;
    sRows.row_width = kRowWidth;
    sRows.card_height = sRows.row_height = kRowHeight;
    for (int picture = 0; picture < CHARGED_DRAFT_PICTURES; ++picture)
        for (int n = 0; n < 2; ++n) sRows.texels[picture][n] = sMade ? sTexels[picture][n] : nullptr;
    *rows = sRows;
    return true;
}

extern "C" __attribute__((visibility("default"))) void charged_show_draft_pictures(const ChargedDraftPictures* pictures,
                                                                                   unsigned size)
{
    sShown = pictures && size == sizeof(ChargedDraftPictures) && sRows.phase != CHARGED_DRAFT_NONE && !sRows.stand_in;
    sUnseen = false;
    if (sShown) sPictures = *pictures;
}
