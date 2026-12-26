#include "runtime/draft_cards.h"

#include "bootstrap/texts.h"
#include "launcher/fallback_fonts.h"
#include "launcher/game_pictures.h"
#include "overlay/flags.h"
#include "overlay/ranks.h"
#include "platform/base64.h"
#include "platform/competitive_rules.h"
#include "platform/path.h"
#include "platform/session_log.h"
#include "ui/draft_card.h"

#include <aurora/imgui.h>
#include <aurora/video.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <utility>

namespace mscharged::runtime
{
namespace
{
// A searching player's row (its visible plate), in parts of its width and its
// height: their title's capitals on their line under the name, from the
// name's column on; the rank's icon beside both at the right, where the
// row's status ends too.
constexpr float kTitleLeft = 0.165f, kTitleTop = 0.439f, kTitleBase = 0.610f;
constexpr float kRankTop = 0.073f, kRankBottom = 0.606f, kRowRight = 0.980f;
constexpr float kRoomBeforeRank = 0.015f;

std::vector<unsigned char> Bytes(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

ui::Picture Png(const std::filesystem::path& path)
{
    const auto bytes = Bytes(path);
    overlay::OverlayImage image;
    if (!overlay::DecodeOverlayPng({bytes.begin(), bytes.end()}, image, 8192))
    {
        platform::SessionLogLine("Draft screen: " + PathUtf8(path) + " cannot be read");
        return {};
    }
    return {image.width, image.height, std::move(image.rgba)};
}

// A Mii's name (UTF-16, ended by a 0) in UTF-8.
std::string MiiName(const unsigned short* name)
{
    std::string text;
    for (; *name; ++name)
    {
        const unsigned c = *name;
        if (c >= 0xD800 && c < 0xE000) continue; // no halves of pairs: none of the fonts have them
        if (c < 0x80)
            text += char(c);
        else if (c < 0x800)
            text += {char(0xC0 | c >> 6), char(0x80 | (c & 0x3F))};
        else
            text += {char(0xE0 | c >> 12), char(0x80 | (c >> 6 & 0x3F)), char(0x80 | (c & 0x3F))};
    }
    return text;
}

const char* StatusText(const ChargedDraftRow& row)
{
    using texts::T;
    if (row.status == CHARGED_DRAFT_GONE) return T("menus.draft.offline");
    if (row.status == CHARGED_DRAFT_CHOOSING) return T("menus.draft.choosing");
    return row.side == 0 ? T("menus.draft.home") : row.side == 1 ? T("menus.draft.away") : "";
}

// The pixels to a unit across that pictures are drawn with: the screen's, so
// they show pixel for pixel; in a stretched picture those of its height (they
// are stretched with the rest).
float DrawnAcross(float across, float up) { return std::abs(across / up - 1.0f) < 0.01f ? across : up; }

// A card's picture is made of these.
void Add(std::string& content, const std::string& part) { content.append(part).push_back('\n'); }
void Add(std::string& content, long long part) { Add(content, std::to_string(part)); }
} // namespace

DraftCards::DraftCards(const Game& game, const std::filesystem::path& assets)
    : game_(game), assets_(assets),
      avatarCache_(
          [this](int width, int height, const void* rgba) {
              const auto* bytes = static_cast<const std::uint8_t*>(rgba);
              avatars_.push_back({width, height, {bytes, bytes + std::size_t(width) * std::size_t(height) * 4}});
              return ImTextureID(avatars_.size());
          },
          [] {
              overlay::OverlayImageLimits limits;
              limits.textures = 16; // a run's opponents, kept
              limits.keys = 64;
              limits.size = 256;
              return limits;
          }())
{
}

DraftCards::~DraftCards()
{
    for (Shown& shown : shown_) Drop(shown);
}

void DraftCards::SetPlayers(std::optional<Players> players) { players_ = std::move(players); }

void DraftCards::ReadAssets()
{
    if (read_) return;
    read_ = true;
    font_ = Bytes(launcher::MenuFont(assets_ / "launcher"));
    flags_ = Png(assets_ / "flags" / "flags_large.png");
    ranks_ = Png(assets_ / "ranks" / "ranks.png");
}

const DraftCards::Player* DraftCards::PlayerOf(const ChargedDraftRow& row) const
{
    if (!players_ || row.guest) return nullptr;
    switch (row.who)
    {
    case 0: return &players_->own;
    case 1: return &players_->opponent;
    // A party's partner the server named (else their Mii's name).
    case 2: return players_->partner.name.empty() ? nullptr : &players_->partner;
    case 3: return players_->opponent_partner.name.empty() ? nullptr : &players_->opponent_partner;
    default: return nullptr;
    }
}

void DraftCards::Drop(Shown& shown)
{
    for (int n = 0; n < 2; ++n)
    {
        if (shown.registrations[n].id) aurora::texture::unregister_replacement(shown.registrations[n]);
        shown.registrations[n] = {};
        shown.pictures[n] = {};
    }
    shown.content.clear();
    shown.texture = -1;
}

void DraftCards::Give(int slot, std::string content, ui::Picture picture)
{
    Shown& shown = shown_[std::size_t(slot)];
    shown.content = std::move(content);
    if (!picture)
    {
        shown.texture = -1;
        return;
    }
    const int next = shown.texture == 0 ? 1 : 0;
    if (shown.registrations[next].id) aurora::texture::unregister_replacement(shown.registrations[next]);
    shown.pictures[next] = std::move(picture); // Aurora borrows its bytes
    const ui::Picture& kept = shown.pictures[next];
    shown.registrations[next] = aurora::texture::register_replacement(
        aurora::texture::TexturePointerKey{rows_.texels[slot][next]},
        aurora::texture::RawTextureReplacement{kept.rgba, std::uint32_t(kept.width), std::uint32_t(kept.height), 1,
                                               GX_TF_RGBA8_PC, "Draft screen"},
        {.synchronous = true});
    shown.texture = shown.registrations[next].id ? next : -1;
}

const ui::Picture* DraftCards::Avatar(const std::string& url, std::size_t& key)
{
    key = url.empty() ? 0 : std::size_t(avatarCache_.Get(url));
    return key ? &avatars_[key - 1] : nullptr;
}

const ui::Picture* DraftCards::CaptainHead(int captain)
{
    if (captain < 0 || captain >= int(heads_.size()) || !game_.texture) return nullptr;
    auto& head = heads_[std::size_t(captain)];
    if (!head)
    {
        // From the game's own textures (the front end's, which this screen
        // is part of).
        ui::Picture picture;
        int format = 0;
        const unsigned hash = launcher::CaptainHeadHash(captain);
        if (!hash || !game_.texture(hash, &picture.width, &picture.height, &format, nullptr, 0)) return nullptr;
        picture.rgba.resize(std::size_t(picture.width) * std::size_t(picture.height) * 4);
        if (!game_.texture(hash, &picture.width, &picture.height, &format, picture.rgba.data(),
                           unsigned(picture.rgba.size())))
            picture = {};
        head = std::move(picture);
    }
    return *head ? &*head : nullptr;
}

void DraftCards::Cards(ChargedDraftPictures& pictures, float across, float up)
{
    const int width = int(std::round(rows_.card_width * across)), height = int(std::round(rows_.card_height * up));
    if (width <= 0 || height <= 0) return;
    // A stretched picture stretches its cards as it does the rest: their
    // pictures keep the shape they are drawn in.
    const int drawn = int(std::round(rows_.card_width * DrawnAcross(across, up)));
    for (int n = 0; n < rows_.count && n < kChargedDraftRows; ++n)
    {
        const ChargedDraftRow& row = rows_.rows[n];
        const Player* player = PlayerOf(row);
        ui::DraftCard card;
        card.name = player && !player->name.empty() ? player->name : MiiName(row.name);
        card.status = StatusText(row);
        card.flags = &flags_;
        card.ranks = &ranks_;
        std::size_t avatar = 0;
        if (player)
        {
            const auto& standing = player->standing;
            const auto look = platform::TitleLookOf(standing.title_style);
            card.flag = player->country.empty() ? -1 : overlay::FlagCell(player->country);
            card.title = standing.title;
            card.title_colour = look.colour;
            card.title_glow = look.glow;
            // A set is a private match: no ranks or ELO there.
            const bool ranked = players_->ranked;
            card.rank = !ranked || standing.rank.empty() ? -1 : overlay::RankCell(standing.rank, standing.tier);
            if (ranked && row.who == 0 && standing.elo) card.elo = std::to_string(*standing.elo);
            card.avatar = Avatar(player->avatar, avatar);
        }
        card.captain = CaptainHead(row.captain);

        std::string content;
        for (const std::string& part : {card.name, card.title, card.status, card.elo}) Add(content, part);
        for (const long long part : {(long long)(card.title_colour), (long long)(card.title_glow.value_or(0xFFFFFFFF)),
                                     (long long)(card.flag), (long long)(card.rank), (long long)(avatar),
                                     (long long)(card.captain ? row.captain : -1), (long long)(drawn), (long long)(height)})
            Add(content, part);
        Shown& shown = shown_[std::size_t(CHARGED_DRAFT_CARD + n)];
        if (shown.content != content)
            Give(CHARGED_DRAFT_CARD + n, std::move(content), ui::DrawDraftCard(card, font_, drawn, height));
        pictures.pictures[CHARGED_DRAFT_CARD + n] = {shown.texture, {0.0f, 0.0f, float(width) / across, float(height) / up}};
        if (!card.avatar)
        {
            // Their Mii's icon: its head, with the room about it, fills the circle.
            const ui::CardCircle circle = ui::DraftCardCircle(rows_.card_height);
            const float half = circle.radius * 1.1f;
            pictures.miis[n] = {circle.x - half, circle.y - half, circle.x + half, circle.y + half};
        }
    }
}

void DraftCards::Search(ChargedDraftPictures& pictures, float across, float up)
{
    const Player* player = rows_.count > 0 ? PlayerOf(rows_.rows[0]) : nullptr;
    across = DrawnAcross(across, up);
    const float height = rows_.row_height * up, width = rows_.row_width * across;
    pictures.status_right = kRowRight * rows_.row_width;
    if (!player || height < 1.0f) return;
    const auto place = [&](int slot, float left, float top) {
        const Shown& shown = shown_[std::size_t(slot)];
        if (shown.texture < 0) return;
        const ui::Picture& picture = shown.pictures[shown.texture];
        pictures.pictures[slot] = {shown.texture,
                                   {left / across, top / up, (left + float(picture.width)) / across,
                                    (top + float(picture.height)) / up}};
    };

    float end = kRowRight * width;
    const auto& standing = player->standing;
    Shown& rank = shown_[CHARGED_DRAFT_RANK];
    const int cell = !players_->ranked || standing.rank.empty() ? -1 : overlay::RankCell(standing.rank, standing.tier);
    const float tall = (kRankBottom - kRankTop) * height;
    std::string content;
    for (const long long part : {(long long)(cell), (long long)(std::lround(tall * 16.0f))}) Add(content, part);
    if (rank.content != content)
    {
        ui::RankPicture icon = ui::DrawRank(ranks_, cell, tall);
        Give(CHARGED_DRAFT_RANK, std::move(content), std::move(icon.picture));
        rank.left = icon.left, rank.top = icon.top, rank.right = icon.right;
    }
    if (rank.texture >= 0)
    {
        place(CHARGED_DRAFT_RANK, end - rank.right, kRankTop * height - rank.top);
        end -= rank.right - rank.left;
    }

    Shown& title = shown_[CHARGED_DRAFT_TITLE];
    const auto look = platform::TitleLookOf(standing.title_style);
    const float capitals = (kTitleBase - kTitleTop) * height;
    const float room = end - (kTitleLeft + kRoomBeforeRank) * width;
    content.clear();
    Add(content, standing.title);
    for (const long long part : {(long long)(look.colour), (long long)(look.glow.value_or(0xFFFFFFFF)),
                                 (long long)(std::lround(capitals * 16.0f)), (long long)(std::lround(room))})
        Add(content, part);
    if (title.content != content)
    {
        ui::TitlePicture drawn = ui::DrawTitle(standing.title, look.colour, look.glow, font_, capitals, room);
        Give(CHARGED_DRAFT_TITLE, std::move(content), std::move(drawn.picture));
        title.left = drawn.x, title.top = drawn.y;
    }
    place(CHARGED_DRAFT_TITLE, kTitleLeft * width - title.left, kTitleBase * height - title.top);
}

const DraftCards::HeadTexture* DraftCards::MenuHead(int captain)
{
    if (captain < 0 || captain >= int(menuHeads_.size())) return nullptr;
    auto& made = menuHeads_[std::size_t(captain)];
    if (!made)
    {
        HeadTexture head;
        if (const ui::Picture* picture = CaptainHead(captain))
        {
            // The part that is not clear: the head, as large as the box.
            if (const ImVec4 ink = ui::Ink(*picture); ink.z > 0.0f && ink.w > 0.0f)
            {
                const float w = float(picture->width), h = float(picture->height);
                head.texture = aurora_imgui_add_texture(std::uint32_t(picture->width), std::uint32_t(picture->height),
                                                        picture->rgba.data());
                head.uv0 = {ink.x / w, ink.y / h};
                head.uv1 = {(ink.x + ink.z) / w, (ink.y + ink.w) / h};
                head.aspect = ink.z / ink.w;
            }
        }
        made = head;
    }
    return made->texture ? &*made : nullptr;
}

DraftCards::Menu DraftCards::MenuCards(const std::function<ImTextureID(const std::string&)>& image,
                                       const std::string& looking)
{
    Menu menu;
    if (!rows_.stand_in || rows_.phase == CHARGED_DRAFT_NONE) return menu;
    const bool search = rows_.phase == CHARGED_DRAFT_SEARCH;
    // A draft of teams: their headers say their sides.
    const bool teams = rows_.teams && !search
        && std::all_of(rows_.rows, rows_.rows + std::min(rows_.count, kChargedDraftRows),
                       [](const ChargedDraftRow& row) { return row.side == 0 || row.side == 1; });
    // A set is a private match: no ranks or ELO there.
    const bool ranked = !players_ || players_->ranked;
    const int players = players_ ? players_->players : 0;
    // Compact where four players' cards (or rows) would not fit.
    const bool compact = teams || (search && players > 2);
    const ImTextureID flags = image(std::string(overlay::kFlagAtlas)), ranks = image(std::string(overlay::kRankAtlas));
    const auto paint = [&](const ChargedDraftRow& row) {
        const Player* player = row.who >= 0 ? PlayerOf(row) : nullptr;
        ui::DraftCardPaint card;
        card.compact = compact;
        card.leader = teams && row.leader;
        if (teams && row.number > 0) card.number = "P" + std::to_string(row.number);
        card.name = row.guest ? texts::T("menus.party.guest_name")
                  : player && !player->name.empty() ? player->name
                                                    : MiiName(row.name);
        card.status = search ? (row.guest ? std::string() : looking)
                    : !teams ? StatusText(row)
                    : row.status == CHARGED_DRAFT_GONE     ? texts::T("menus.draft.offline")
                    : row.status == CHARGED_DRAFT_CHOOSING ? texts::T("menus.draft.choosing")
                                                           : "";
        if (player)
        {
            const auto& standing = player->standing;
            const auto look = platform::TitleLookOf(standing.title_style);
            card.title = standing.title;
            card.title_colour = look.colour;
            card.title_glow = look.glow;
            if (ranked && row.who == 0 && standing.elo) card.elo = std::to_string(*standing.elo);
            if (const int cell = player->country.empty() ? -1 : overlay::FlagCell(player->country); cell >= 0 && flags)
            {
                const overlay::FlagUv uv = overlay::FlagCellUv(cell);
                card.flag = flags;
                card.flag_uv0 = {uv.u0, uv.v0};
                card.flag_uv1 = {uv.u1, uv.v1};
            }
            if (const int cell = !ranked || standing.rank.empty() ? -1 : overlay::RankCell(standing.rank, standing.tier);
                cell >= 0 && ranks)
                card.rank = [ranks, cell](const ui::Painter& p, float x, float y, float height) {
                    ui::DrawRankIcon(p, ranks, cell, x, y, height);
                };
            if (!player->avatar.empty()) card.avatar = image(player->avatar);
        }
        // Their Mii's head where they have no other picture (yet); a local
        // player 2 has none of their own.
        if (!card.avatar && !row.guest)
            card.avatar = image("miidata:"
                                + platform::Base64Encode({reinterpret_cast<const char*>(row.mii_data), 74}));
        if (const HeadTexture* head = row.status == CHARGED_DRAFT_CHOSEN ? MenuHead(row.captain) : nullptr)
        {
            card.captain = head->texture;
            card.captain_uv0 = head->uv0;
            card.captain_uv1 = head->uv1;
            card.captain_aspect = head->aspect;
        }
        return card;
    };
    const int count = std::min(rows_.count, kChargedDraftRows);
    menu.compact = compact;
    if (search)
    {
        // A search shows this computer's players alone: the player's row,
        // and a local player 2's with it.
        menu.search = true;
        menu.players = players;
        if (count > 0) menu.cards.push_back(paint(rows_.rows[0]));
        if (count > 0 && rows_.local_players == 2)
        {
            ChargedDraftRow guest = rows_.rows[0];
            guest.guest = 1;
            menu.cards.push_back(paint(guest));
        }
        return menu;
    }
    if (!teams)
    {
        for (int n = 0; n < count; ++n) menu.cards.push_back(paint(rows_.rows[n]));
        return menu;
    }
    // Home first, then away: each team's captain's name for it (before
    // its captain, its side) and kit colour, its players.
    for (const int side : {0, 1})
    {
        ui::DraftTeam team;
        int captain = -1;
        for (int n = 0; n < count; ++n)
        {
            const ChargedDraftRow& row = rows_.rows[n];
            if (row.side != side) continue;
            menu.cards.push_back(paint(row));
            if (row.captain >= 0) captain = row.captain;
            if (row.colour >= 0) team.colour = std::uint32_t(row.colour);
            // Its captain on its header (the cards have none).
            if (const HeadTexture* head = row.status == CHARGED_DRAFT_CHOSEN ? MenuHead(row.captain) : nullptr)
            {
                team.captain = head->texture;
                team.captain_uv0 = head->uv0;
                team.captain_uv1 = head->uv1;
                team.captain_aspect = head->aspect;
            }
            ++team.cards;
        }
        if (!team.cards) continue;
        team.side = texts::T(side == 0 ? "menus.draft.home" : "menus.draft.away");
        if (const std::string key = platform::CaptainKey(captain); !key.empty())
            team.name = texts::T("menus.draft.teams." + key);
        else
            team.name = std::exchange(team.side, std::string());
        menu.teams.push_back(std::move(team));
    }
    return menu;
}

void DraftCards::Service()
{
    if (!game_.rows || !game_.show || !game_.rows(&rows_, sizeof rows_)) return;
    AuroraVIPresentedGeometry geometry{};
    // (Not where Recharged's DOMINATION DRAFT draws the rows: MenuCards.)
    const bool shows = rows_.phase != CHARGED_DRAFT_NONE && !rows_.stand_in && rows_.texels[0][0]
        && rows_.units_across > 0.0f
        && rows_.units_up > 0.0f && aurora_get_presented_video_geometry(&geometry) && geometry.viewport_width > 0.0f
        && geometry.viewport_height > 0.0f;
    if (!shows)
    {
        // The screen is gone (or not Recharged's to draw): its pictures go a
        // frame later, when nothing draws them any more.
        if (showing_ > 0 || rows_.phase != CHARGED_DRAFT_NONE) game_.show(nullptr, 0);
        if (showing_ > 0 && --showing_ == 0)
            for (Shown& shown : shown_) Drop(shown);
        return;
    }
    ReadAssets();
    ChargedDraftPictures pictures{};
    pictures.width = geometry.viewport_width;
    pictures.height = geometry.viewport_height;
    for (auto& picture : pictures.pictures) picture.texture = -1;
    const float across = geometry.viewport_width / rows_.units_across, up = geometry.viewport_height / rows_.units_up;
    if (rows_.phase == CHARGED_DRAFT_TEAMS)
        Cards(pictures, across, up);
    else
        Search(pictures, across, up);
    game_.show(&pictures, sizeof pictures);
    showing_ = 2;
}
} // namespace mscharged::runtime
