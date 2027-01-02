#include "runtime/host_overlay.h"

#include "launcher/fallback_fonts.h"
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
#include "launcher/ui_kit.h"
#endif
#include "overlay/flags.h"
#include "platform/name_glyphs.h"
#include "platform/path.h"
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
#include "runtime/host_menus.h"
#include "ui/side_buttons.h"
#endif

#include <aurora/imgui.h>
#include <aurora/video.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/freetype/imgui_freetype.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace mscharged::runtime {
namespace {
// Printable ASCII and the multiplication sign of sizes (1920 × 1080).
constexpr ImWchar kGlyphs[] = {0x0020, 0x007E, 0x00D7, 0x00D7, 0};
// Messages and the menus show players' names and Recharged's texts: what the
// font has for them (Latin letters with accents, Greek, Cyrillic), the general
// punctuation, currency and letterlike symbols; other characters come from
// the system's fonts.
constexpr ImWchar kTextGlyphs[] = {0x0020, 0x024F, 0x0370, 0x03FF, 0x0400, 0x052F, 0x2000, 0x206F,
                                   0x20A0, 0x20CF, 0x2100, 0x214F, 0};
constexpr ImU32 kNumber = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kLabel = IM_COL32(211, 215, 221, 255);
constexpr ImU32 kDivider = IM_COL32(211, 215, 221, 190);
constexpr ImU32 kShadow = IM_COL32(0, 0, 0, 200);
constexpr ImU32 kGold = IM_COL32(255, 200, 60, 255); // the plates' edge, a status's title
// A message stays this long, then fades out over the last part.
constexpr auto kMessageFade = std::chrono::milliseconds(500);
// A hint with an end fades out over this long after it.
constexpr auto kHintFade = std::chrono::milliseconds(1000);
// Fade steps: the overlay is rebuilt once per step, not every frame.
constexpr int kOpacitySteps = 16;
// The main menu's side buttons fade in over this long, and reach out (or
// back) over this many seconds under the pointer.
constexpr auto kSideFade = std::chrono::milliseconds(300);
constexpr float kSideReach = 0.12f;
// A status card fades in and out over these; the cards over one that comes or
// goes move over kCardSlide; and a card's button takes a click once the card
// stood still for kCardClickGuard (not a click meant for what was there).
constexpr auto kCardFadeIn = std::chrono::milliseconds(250);
constexpr auto kCardFadeOut = std::chrono::milliseconds(500);
constexpr auto kCardSlide = std::chrono::milliseconds(300);
constexpr auto kCardClickGuard = std::chrono::milliseconds(350);
// At most this many cards show: older news give way.
constexpr std::size_t kMaxCards = 4;
// A tip shows this long (fading in and out over kTipFade), then is away for
// kTipAway; its words are this many message sizes.
constexpr auto kTipShown = std::chrono::seconds(15), kTipAway = std::chrono::seconds(30);
constexpr auto kTipFade = std::chrono::milliseconds(800);
constexpr float kTipScale = 1.15f;
// The catch-up screen's score, in message sizes.
constexpr float kCatchUpScoreScale = 2.0f;
// The scorebug's names and games won, in message sizes; a name is cut to
// this many message sizes.
constexpr float kScorebugNameScale = 1.35f, kScorebugNumberScale = 1.8f, kScorebugNameWidth = 12.0f;
// The results screen's names, captains and stats' labels, games won and
// stats, and score, in message sizes.
constexpr float kResultsNameScale = 2.0f, kResultsRowScale = 1.2f, kResultsNumberScale = 2.0f,
                kResultsScoreScale = 5.5f;
// Each of its pages shows this long; its parts fly in over the page's first
// moments (one after the other) and it fades out over its last.
constexpr double kResultsPage = 10.0, kResultsEnter = 0.45, kResultsStagger = 0.08, kResultsLeave = 0.35;

ImU32 WithAlpha(ImU32 color, int opacity)
{
    const auto alpha = (color >> IM_COL32_A_SHIFT) & 0xFF;
    return (color & ~IM_COL32_A_MASK) | (ImU32(alpha * opacity / kOpacitySteps) << IM_COL32_A_SHIFT);
}

// How far below the top of a line of `font`'s text at `pixels` the middle of
// its capitals lies. A name, a number and a flag side by side centre on one
// line through that: placed by their line boxes, the letters stand above a
// flag's middle.
float CapitalsMiddle(ImFont* font, float pixels)
{
    const ImFontGlyph* glyph = font ? font->FindGlyphNoFallback('H') : nullptr;
    if (!glyph || font->FontSize <= 0) return pixels * 0.5f;
    return (glyph->Y0 + glyph->Y1) * 0.5f * pixels / font->FontSize;
}

// A plate in the look of Recharged's menus for a message or the hint: dark
// glass with a soft shadow and a gold edge at its left.
void Plate(ImDrawList* draw, ImVec2 min, ImVec2 max, float size, int opacity)
{
    const float round = std::round(size * 0.3f), edge = std::max(2.0f, std::round(size * 0.16f));
    const float drop = std::max(1.0f, std::round(size * 0.12f));
    draw->AddRectFilled({min.x, min.y + drop}, {max.x, max.y + drop}, WithAlpha(IM_COL32(0, 0, 0, 110), opacity), round);
    draw->AddRectFilled(min, max, WithAlpha(IM_COL32(18, 20, 26, 215), opacity), round);
    draw->AddRect(min, max, WithAlpha(IM_COL32(255, 255, 255, 34), opacity), round, 0, 1.0f);
    draw->AddRectFilled(min, {min.x + edge, max.y}, WithAlpha(kGold, opacity), round,
                        ImDrawFlags_RoundCornersLeft);
}

// A button of the host's: a gold outline, filled while it is lit (under the
// mouse, or selected), its label `size` tall in its middle.
void Button(ImDrawList* draw, ImFont* font, float size, ImVec2 min, ImVec2 max, const std::string& label, bool lit,
            int opacity = kOpacitySteps)
{
    const float height = max.y - min.y, round = std::round(height * 0.3f);
    const float stroke = std::max(1.0f, std::round(size * 0.1f));
    draw->AddRectFilled(min, max, WithAlpha(lit ? kGold : IM_COL32(255, 255, 255, 18), opacity), round);
    draw->AddRect(min, max, WithAlpha(kGold, opacity), round, 0, stroke);
    const float width = font->CalcTextSizeA(size, FLT_MAX, 0, label.c_str()).x;
    draw->AddText(font, size,
                  {std::round((min.x + max.x - width) * 0.5f), std::round(min.y + (height - size) * 0.5f)},
                  WithAlpha(lit ? IM_COL32(18, 20, 26, 255) : kNumber, opacity), label.c_str());
}

// The width of a key's glyph (KeyGlyph) at text size `size`.
float KeyGlyphWidth(ImFont* font, float size, const std::string& key)
{
    const float height = std::round(size * 1.45f);
    if (key == "HOME" || key == "L3" || key == "R3") return height;
    if (key == " + ") return std::round(font->CalcTextSizeA(size, FLT_MAX, 0, "+").x);
    return std::max(height, std::round(font->CalcTextSizeA(size * 0.82f, FLT_MAX, 0, key.c_str()).x + size * 0.9f));
}

// A key as the player presses it, left-aligned at `at` and centred on
// `middle`: the Wii Remote's round HOME button with its house; a stick pressed
// in (L3, R3: a Steam Deck's buttons for HOME) and the + between two keys
// pressed together; else a key of the keyboard, with depth, its name on its
// top face.
void KeyGlyph(ImDrawList* draw, ImFont* font, float size, float x, float middle, const std::string& key,
              int opacity = kOpacitySteps)
{
    const auto color = [opacity](ImU32 value) { return WithAlpha(value, opacity); };
    const float height = std::round(size * 1.45f), width = KeyGlyphWidth(font, size, key);
    const float top = std::round(middle - height * 0.5f), bottom = top + height;
    if (key == "HOME")
    {
        const ImVec2 centre{x + height * 0.5f, middle};
        const float radius = height * 0.5f;
        draw->AddCircleFilled({centre.x, centre.y + size * 0.08f}, radius, color(IM_COL32(0, 0, 0, 120)), 32);
        draw->AddCircleFilled(centre, radius, color(IM_COL32(150, 156, 166, 255)), 32);
        draw->AddCircleFilled(centre, radius * 0.86f, color(IM_COL32(236, 238, 242, 255)), 32);
        // The house: its roof and its body, in the Remote's blue.
        const float w = radius * 0.95f, h = radius * 0.8f;
        const ImU32 blue = color(IM_COL32(52, 118, 210, 255));
        const float roof = centre.y - h * 0.08f, ground = centre.y + h * 0.5f;
        draw->AddTriangleFilled({centre.x - w * 0.6f, roof}, {centre.x, centre.y - h * 0.62f},
                                {centre.x + w * 0.6f, roof}, blue);
        draw->AddRectFilled({centre.x - w * 0.38f, roof - 0.5f}, {centre.x + w * 0.38f, ground}, blue);
        draw->AddRectFilled({centre.x - w * 0.1f, centre.y + h * 0.12f}, {centre.x + w * 0.1f, ground},
                            color(IM_COL32(236, 238, 242, 255)));
        return;
    }
    if (key == "L3" || key == "R3")
    {
        // The stick's round top with its grip ring, the click's name on it.
        const ImVec2 centre{x + height * 0.5f, middle};
        const float radius = height * 0.5f;
        draw->AddCircleFilled({centre.x, centre.y + size * 0.08f}, radius, color(IM_COL32(0, 0, 0, 120)), 32);
        draw->AddCircleFilled(centre, radius, color(IM_COL32(86, 91, 102, 255)), 32);
        draw->AddCircleFilled(centre, radius * 0.86f, color(IM_COL32(30, 33, 40, 255)), 32);
        draw->AddCircle(centre, radius * 0.7f, color(IM_COL32(150, 156, 168, 200)), 32, 1.0f);
        const float text = size * 0.66f;
        const ImVec2 measured = font->CalcTextSizeA(text, FLT_MAX, 0, key.c_str());
        draw->AddText(font, text, {std::round(centre.x - measured.x * 0.5f), std::round(centre.y - measured.y * 0.5f)},
                      color(IM_COL32(250, 250, 250, 255)), key.c_str());
        return;
    }
    if (key == " + ")
    {
        const ImVec2 measured = font->CalcTextSizeA(size, FLT_MAX, 0, "+");
        draw->AddText(font, size, {x, std::round(middle - measured.y * 0.5f)}, color(IM_COL32(250, 250, 250, 255)),
                      "+");
        return;
    }
    const float round = std::round(size * 0.28f), lip = std::max(2.0f, std::round(size * 0.2f));
    draw->AddRectFilled({x, top + size * 0.08f}, {x + width, bottom + size * 0.08f}, color(IM_COL32(0, 0, 0, 120)),
                        round);
    draw->AddRectFilled({x, top}, {x + width, bottom}, color(IM_COL32(30, 33, 40, 255)), round);
    const ImU32 light = color(IM_COL32(86, 91, 102, 255)), dark = color(IM_COL32(60, 64, 73, 255));
    draw->AddRectFilledMultiColor({x + 2, top + 2}, {x + width - 2, bottom - lip}, light, light, dark, dark);
    draw->AddRect({x, top}, {x + width, bottom}, color(IM_COL32(150, 156, 168, 200)), round, 0, 1.0f);
    const float text = size * 0.82f;
    const ImVec2 measured = font->CalcTextSizeA(text, FLT_MAX, 0, key.c_str());
    draw->AddText(font, text, {std::round(x + (width - measured.x) * 0.5f),
                               std::round(top + (height - lip - measured.y) * 0.5f + 1.0f)},
                  color(IM_COL32(250, 250, 250, 255)), key.c_str());
}
} // namespace

HostOverlay::HostOverlay(const std::filesystem::path& font, const std::filesystem::path& menuFont,
                         std::optional<OverlayCorner> performance)
    : performance_(performance)
{
    if (performance_) usage_.emplace();
    const auto read = [](const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary);
        std::vector<unsigned char> data;
        if (input) data.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        return data;
    };
    fontData_ = read(font);
    menuFontData_ = read(menuFont);
    if (menuFontData_.empty())
        std::fprintf(stderr, "Host overlay: menu font %s unavailable.\n", PathUtf8(menuFont).c_str());
    if (fontData_.empty())
        std::fprintf(stderr, "Host overlay: font %s unavailable; using the built-in font.\n", PathUtf8(font).c_str());
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    // The UI kit's own pictures (Discord's logo) as Aurora's textures.
    launcher::SetTextureMaker(
        [](void*, int width, int height, const unsigned char* rgba) {
            return aurora_imgui_add_texture(std::uint32_t(width), std::uint32_t(height), rgba);
        },
        nullptr);
#endif
}

HostOverlay::~HostOverlay()
{
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    launcher::SetTextureMaker(nullptr, nullptr);
#endif
    aurora_imgui_clear_overlay();
}

void HostOverlay::SetRate(double rate) { value_ = OverlayNumber(rate, 999); }

void HostOverlay::SetNetwork(const Network& network) { network_ = network; }

void HostOverlay::ShowMessage(std::string text, Clock::time_point now, Clock::duration time)
{
    message_ = std::move(text);
    messageShown_ = now;
    messageTime_ = time;
}

void HostOverlay::SetMenus(HostMenus* menus) { menus_ = menus; }

void HostOverlay::SetPerformance(std::optional<OverlayCorner> corner)
{
    performance_ = corner;
    if (performance_ && !usage_) usage_.emplace();
    else if (!performance_) usage_.reset();
}

void HostOverlay::SetHint(std::optional<Hint> hint) { hint_ = std::move(hint); }

void HostOverlay::SetStatuses(std::vector<Status> statuses) { statuses_ = std::move(statuses); }

void HostOverlay::RenewNews(Clock::time_point now)
{
    spent_.clear();
    const auto t = cardsHidden_ ? *cardsHidden_ : now;
    for (auto& card : cards_)
        if (!card.status.lasting && !card.leaving) card.news = t;
}

void HostOverlay::SetStatusHover(std::string key) { statusHover_ = std::move(key); }

void HostOverlay::UpdateCards(Clock::time_point now, bool shown, float cardSize)
{
    // Hidden, the cards' clock waits; shown again, it goes on from there.
    if (!shown && !cardsHidden_) cardsHidden_ = now;
    else if (shown && cardsHidden_) {
        const auto away = now - *cardsHidden_;
        for (auto& card : cards_) {
            card.since += away;
            card.news += away;
            card.moved += away;
            if (card.leaving) *card.leaving += away;
        }
        cardsHidden_.reset();
    }
    const auto t = cardsHidden_ ? *cardsHidden_ : now;
    // The host's cards: their words; new ones come (news that faded out not
    // again while the host gives them), the others go.
    for (auto& card : cards_) card.given = false;
    for (const auto& status : statuses_) {
        const auto card = std::find_if(cards_.begin(), cards_.end(),
                                       [&](const Card& held) { return held.status.key == status.key; });
        if (card != cards_.end()) {
            card->status = status;
            card->given = true;
            if (card->leaving && !card->spent) card->leaving.reset();
        } else if (status.lasting || std::find(spent_.begin(), spent_.end(), status.key) == spent_.end()) {
            Card made;
            made.status = status;
            made.since = made.news = t;
            cards_.push_back(std::move(made));
        }
    }
    std::erase_if(spent_, [&](const std::string& key) {
        return std::none_of(statuses_.begin(), statuses_.end(), [&](const Status& given) { return given.key == key; });
    });
    const auto spend = [&](Card& card) {
        card.leaving = t;
        card.spent = true;
        spent_.push_back(card.status.key);
    };
    for (auto& card : cards_) {
        if (!card.given && !card.leaving) card.leaving = t;
        else if (!card.status.lasting && !card.leaving && t - card.news >= kNewsTime) spend(card);
    }
    // Faded out, or gone while hidden (nobody saw them go).
    std::erase_if(cards_, [&](const Card& card) {
        return card.leaving && (cardsHidden_ || t - *card.leaving >= kCardFadeOut);
    });
    // Bottom first: the lasting cards, then the news, the newest lowest.
    std::stable_sort(cards_.begin(), cards_.end(), [](const Card& a, const Card& b) {
        if (a.status.lasting != b.status.lasting) return a.status.lasting;
        return a.status.lasting ? a.since < b.since : a.since > b.since;
    });
    std::size_t staying = 0;
    for (auto& card : cards_)
        if (!card.leaving && ++staying > kMaxCards && !card.status.lasting) spend(card);
    // Their places: each above those under it, a card that has to move
    // easing there; whole once faded in, fading out once it goes.
    const auto along = [](Clock::duration part, Clock::duration whole) {
        return std::clamp(std::chrono::duration<double>(part).count() / std::chrono::duration<double>(whole).count(),
                          0.0, 1.0);
    };
    const float titleSize = std::round(cardSize * 0.78f);
    const float buttonHeight = StatusButtonHeight(titleSize);
    float lift = 0;
    for (auto& card : cards_) {
        if (!card.placed) {
            card.placed = true;
            card.raise = card.from = card.target = lift;
            card.moved = t - kCardSlide;
        } else if (card.target != lift) {
            card.from = card.raise;
            card.target = lift;
            card.moved = t;
        }
        const double moved = 1.0 - std::pow(1.0 - along(t - card.moved, kCardSlide), 3.0);
        card.raise = std::round(card.from + float((card.target - card.from) * moved));
        const double in = along(t - card.since, kCardFadeIn);
        const double out = card.leaving ? 1.0 - along(t - *card.leaving, kCardFadeOut) : 1.0;
        card.opacity = std::clamp(int(std::ceil(std::min(in, out) * kOpacitySteps)), 0, kOpacitySteps);
        card.ready = shown && !card.leaving && t >= std::max(card.since + kCardFadeIn, card.moved + kCardSlide)
                                                        + kCardClickGuard;
        lift += OverlayStatusHeight(cardSize, titleSize, card.status.action.empty() ? 0.0f : buttonHeight)
              + OverlayStatusGap(cardSize);
    }
    if (!shown) statusButtons_.clear();
    for (auto& button : statusButtons_) {
        const auto card = std::find_if(cards_.begin(), cards_.end(),
                                       [&](const Card& held) { return held.status.key == button.key; });
        button.ready = card != cards_.end() && card->ready;
    }
}

void HostOverlay::SetSideButtons(std::optional<SideButtons> buttons, Clock::time_point now)
{
    if (buttons && !sideButtons_) {
        sideSince_ = now;
        sideLit_ = {};
    }
    sideButtons_ = std::move(buttons);
}

void HostOverlay::SetTips(std::string label, std::vector<std::string> tips, Clock::time_point now)
{
    if (tips == tips_ && label == tipLabel_) return;
    if (!tips.empty()) tipsSince_ = now;
    tipLabel_ = std::move(label);
    tips_ = std::move(tips);
}

void HostOverlay::SetCatchUp(std::optional<CatchUp> catchUp) { catchUp_ = std::move(catchUp); }

void HostOverlay::SetScorebug(std::optional<Scorebug> scorebug) { scorebug_ = std::move(scorebug); }

void HostOverlay::SetWatchBar(std::optional<WatchBar> bar)
{
    // Its fade in the steps of the plates'.
    if (bar) bar->level = std::ceil(std::clamp(bar->level, 0.0f, 1.0f) * float(kOpacitySteps)) / float(kOpacitySteps);
    watchBar_ = bar && bar->level > 0.0f ? std::move(bar) : std::nullopt;
}

void HostOverlay::SetResults(std::optional<Results> results) { results_ = std::move(results); }

#if defined(MSCHARGED_HAS_GAME_OVERLAY)
void HostOverlay::SetHud(std::optional<ui::HudModel> hud) { hud_ = std::move(hud); }

void HostOverlay::ShowHudAlone() { hudAlone_ = true; }
#endif

void HostOverlay::BuildFonts(float size, float menuScale)
{
    ImGuiIO& io = ImGui::GetIO();
    for (;;) {
        io.Fonts->Clear();
        io.Fonts->Flags |= ImFontAtlasFlags_NoMouseCursors;
        // Names and texts may need characters the font lacks: from the system's fonts.
        launcher::PrepareNameGlyphs();
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        config.FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;
        const auto add = [&](float pixels) {
            config.SizePixels = pixels;
            if (fontData_.empty()) return io.Fonts->AddFontDefault(&config);
            return io.Fonts->AddFontFromMemoryTTF(fontData_.data(), static_cast<int>(fontData_.size()), pixels,
                                                  &config, kGlyphs);
        };
        const auto addFace = [&](std::vector<unsigned char>& data, float pixels) {
            config.SizePixels = pixels;
            if (data.empty()) return io.Fonts->AddFontDefault(&config);
            ImFont* font = io.Fonts->AddFontFromMemoryTTF(data.data(), static_cast<int>(data.size()), pixels, &config,
                                                          kTextGlyphs);
            if (font) launcher::MergeNameGlyphs(*io.Fonts, pixels);
            return font;
        };
        const auto addText = [&](float pixels) { return addFace(fontData_, pixels); };
        label_ = add(size);
        messageFont_ = addText(MessageFontSize(size));
        config.FontBuilderFlags |= ImGuiFreeTypeBuilderFlags_Bold;
        number_ = add(size);
        // A watched match's screens and the menus: Arial Bold, which is bold
        // itself; without it the overlay's font, emboldened.
        auto& face = menuFontData_.empty() ? fontData_ : menuFontData_;
        if (!menuFontData_.empty()) config.FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LightHinting;
        const auto addWatched = [&](float scale) { return addFace(face, std::round(MessageFontSize(size) * scale)); };
        // (Its numbers need no more than the digits' range: they are large.)
        const auto addNumber = [&](float scale) {
            config.SizePixels = std::round(MessageFontSize(size) * scale);
            if (face.empty()) return io.Fonts->AddFontDefault(&config);
            return io.Fonts->AddFontFromMemoryTTF(face.data(), static_cast<int>(face.size()), config.SizePixels,
                                                  &config, kGlyphs);
        };
        watchedText_ = addWatched(1.0f);
        catchUpFont_ = addWatched(kCatchUpScoreScale);
        scorebugName_ = addWatched(kScorebugNameScale);
        resultsRow_ = addWatched(kResultsRowScale);
        resultsName_ = addWatched(kResultsNameScale);
        scorebugNumber_ = addNumber(kScorebugNumberScale);
        resultsNumber_ = addNumber(kResultsNumberScale);
        resultsScore_ = addNumber(kResultsScoreScale);
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        // Recharged's menus' (when there are any), at the size they draw
        // them (a lit plate's a little larger than the rest).
        menuFonts_ = {};
        if (menuScale > 0.0f) {
            menuFonts_.title = addFace(face, std::round(ui::kTitleSize * menuScale));
            menuFonts_.small = addFace(face, std::round(ui::kSmallSize * menuScale));
        }
        // (The scoreboard alone, over a watched match, needs no more.)
        if (menuScale > 0.0f && menus_) {
            menuFonts_.plate = addFace(face, std::round(ui::kPlateSize * ui::kLitPlateScale * menuScale));
            menuFonts_.name = addFace(face, std::round(ui::kNameSize * menuScale));
            menuFonts_.row = addFace(face, std::round(ui::kRowSize * menuScale));
        }
#endif
        if (io.Fonts->Build() || (fontData_.empty() && menuFontData_.empty())) break;
        std::fprintf(stderr, "Host overlay: unreadable font; using another.\n");
        (menuFontData_.empty() ? fontData_ : menuFontData_).clear();
    }
    // Waits for presentations that still show the previous atlas.
    aurora_imgui_update_overlay_fonts();
    builtSize_ = size;
    builtMenuScale_ = menuScale;
}

void HostOverlay::DrawCatchUp(const CatchUp& catchUp, std::uint32_t surface_width, std::uint32_t surface_height,
                              float size)
{
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float width = float(surface_width), height = float(surface_height);
    // The match draws nothing behind it: a dark screen in the menus' colours.
    draw->AddRectFilledMultiColor({0, 0}, {width, height}, IM_COL32(18, 22, 32, 255), IM_COL32(18, 22, 32, 255),
                                  IM_COL32(8, 9, 14, 255), IM_COL32(8, 9, 14, 255));
    const float titleSize = std::round(size * 0.9f), scoreSize = std::round(size * kCatchUpScoreScale);
    const float gap = std::round(size * 0.9f), barHeight = std::max(4.0f, std::round(size * 0.35f));
    const float barWidth = std::round(std::min(width * 0.6f, size * 26.0f));
    const auto measure = [&](ImFont* font, float pixels, const std::string& text) {
        return font->CalcTextSizeA(pixels, FLT_MAX, 0, text.c_str());
    };
    const ImVec2 title = measure(watchedText_, titleSize, catchUp.title);
    const ImVec2 score = catchUp.score.empty() ? ImVec2{0, 0} : measure(catchUpFont_, scoreSize, catchUp.score);
    const ImVec2 progress = measure(watchedText_, size, catchUp.progress);
    const float total = title.y + (catchUp.score.empty() ? 0 : gap + score.y) + gap * 1.4f + barHeight + gap * 0.7f
                      + progress.y;
    float y = std::round((height - total) * 0.5f);
    const auto centred = [&](ImFont* font, float pixels, const ImVec2& extent, ImU32 colour, const std::string& text) {
        const float x = std::round((width - extent.x) * 0.5f);
        draw->AddText(font, pixels, {x + 1, y + 1}, kShadow, text.c_str());
        draw->AddText(font, pixels, {x, y}, colour, text.c_str());
        y += extent.y;
    };
    centred(watchedText_, titleSize, title, kGold, catchUp.title);
    if (!catchUp.score.empty()) {
        y += gap;
        centred(catchUpFont_, scoreSize, score, kNumber, catchUp.score);
    }
    y += gap * 1.4f;
    // The bar: how far it got towards the live match.
    const float left = std::round((width - barWidth) * 0.5f), round = barHeight * 0.5f;
    draw->AddRectFilled({left, y}, {left + barWidth, y + barHeight}, IM_COL32(255, 255, 255, 40), round);
    const float filled = std::round(barWidth * float(std::clamp(catchUp.percent, 0, 100)) / 100.0f);
    if (filled > 0) draw->AddRectFilled({left, y}, {left + std::max(filled, barHeight), y + barHeight}, kGold, round);
    y += barHeight + gap * 0.7f;
    centred(watchedText_, size, progress, kLabel, catchUp.progress);
}

void HostOverlay::DrawScorebug(const Scorebug& scorebug, std::uint32_t surface_width, std::uint32_t surface_height,
                               float size)
{
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const float width = float(surface_width), height = float(surface_height);
    const float nameSize = std::round(size * kScorebugNameScale), numberSize = std::round(size * kScorebugNumberScale);
    const float captionSize = std::round(size * 0.85f);
    const float pad = std::round(size * 0.8f), gap = std::round(size * 0.55f);
    const float rowHeight = std::round(size * 2.7f), round = std::round(size * 0.35f);
    const float edge = std::max(2.0f, std::round(size * 0.16f)), shadow = std::max(1.0f, std::round(size / 12.0f));
    const float flagHeight = std::round(nameSize * 0.8f), flagWidth = std::round(flagHeight * 4.0f / 3.0f);
    const auto measure = [](ImFont* font, float pixels, const std::string& text) {
        return font->CalcTextSizeA(pixels, FLT_MAX, 0, text.c_str()).x;
    };
    // A name no wider than kScorebugNameWidth message sizes: longer ones are
    // cut, whole characters, with an ellipsis.
    const auto fit = [&](const std::string& name) {
        const float most = std::round(size * kScorebugNameWidth);
        if (measure(scorebugName_, nameSize, name) <= most) return name;
        std::string cut = name;
        while (!cut.empty() && measure(scorebugName_, nameSize, cut + "\xE2\x80\xA6") > most) {
            while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
            if (!cut.empty()) cut.pop_back();
        }
        return cut + "\xE2\x80\xA6";
    };
    // A country: its flag, else its letters in an outlined box (no atlas, or
    // none for it).
    struct Country {
        float width = 0.0f;
        bool flag = false;
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    };
    const auto country = [&](const std::string& code) {
        Country out;
        if (code.empty()) return out;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        if (const int cell = overlay::FlagCell(code); flagAtlas_ && cell >= 0) {
            const auto uv = overlay::FlagCellUv(cell);
            out = {flagWidth, true, uv.u0, uv.v0, uv.u1, uv.v1};
            return out;
        }
#endif
        const std::string letters(overlay::FlagLetters(code));
        out.width = std::round(measure(watchedText_, captionSize, letters) + captionSize * 0.8f);
        return out;
    };
    const auto drawCountry = [&](const std::string& code, const Country& look, float x, float middle) {
        const ImVec2 min{x, std::round(middle - flagHeight * 0.5f)}, max{x + look.width, min.y + flagHeight};
        if (look.flag) {
            draw->AddImageRounded(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(flagAtlas_)), min, max,
                                  {look.u0, look.v0}, {look.u1, look.v1}, IM_COL32_WHITE, 2.0f);
            draw->AddRect(min, max, IM_COL32(255, 255, 255, 40), 2.0f, 0, 1.0f);
            return;
        }
        draw->AddRect(min, max, IM_COL32(240, 240, 240, 150), 3.0f, 0, 1.0f);
        const std::string letters(overlay::FlagLetters(code));
        const float textWidth = measure(watchedText_, captionSize, letters);
        draw->AddText(watchedText_, captionSize,
                      {std::round(x + (look.width - textWidth) * 0.5f),
                       std::round(middle - CapitalsMiddle(watchedText_, captionSize))},
                      kNumber, letters.c_str());
    };
    // Each side's players, a line each (a team's second under the first):
    // the flags in a column at the side's end, the names beside them.
    struct Line {
        std::string name, code;
        Country look;
        bool guest = false;
    };
    const auto lines = [&](const Scorebug::Side& of) {
        std::vector<Line> out{{fit(of.name), of.country, country(of.country), false}};
        if (!of.partner.empty()) {
            const std::string code = of.partner_guest ? std::string() : of.partner_country;
            out.push_back({fit(of.partner), code, country(code), of.partner_guest});
        }
        return out;
    };
    const std::vector<Line> homeLines = lines(scorebug.home), awayLines = lines(scorebug.away);
    const auto flagColumn = [](const std::vector<Line>& of) {
        float most = 0.0f;
        for (const Line& line : of) most = std::max(most, line.look.width);
        return most;
    };
    const auto sideWidth = [&](const std::vector<Line>& of) {
        float widest = 0.0f;
        for (const Line& line : of) widest = std::max(widest, measure(scorebugName_, nameSize, line.name));
        const float column = flagColumn(of);
        return widest + (column > 0 ? column + gap : 0.0f);
    };
    // Both sides as wide as the wider: the middle stays in the picture's middle.
    const float side = std::ceil(std::max(sideWidth(homeLines), sideWidth(awayLines)));
    // A team's lines this far apart; the plate grows upwards for them.
    const std::size_t lineRows = std::max(homeLines.size(), awayLines.size());
    const float lineStep = std::round(nameSize * 1.2f);
    // The middle: each side's games won in a box, or VS for a single game.
    const std::string versus = "VS";
    const float numberBox = std::round(numberSize * 1.35f);
    const float middleWidth =
        scorebug.set ? 2 * numberBox : std::round(measure(scorebugNumber_, captionSize * 1.15f, versus) + 2 * gap);
    const float total = 2 * pad + 2 * side + 4 * gap + middleWidth;
    const float left = std::round((width - total) * 0.5f), right = left + total;
    const float plateHeight = rowHeight + float(lineRows - 1) * lineStep;
    const float bottom = std::round(height - size * 1.3f), top = bottom - plateHeight;
    const float middle = std::round((top + bottom) * 0.5f);
    scorebugArea_ = OverlayArea{left, top, right, bottom};
    // The caption's tab first: the plate's shadow falls over its foot.
    const float centre = std::round(width * 0.5f);
    if (scorebug.set && !scorebug.caption.empty()) {
        const float tabWidth = std::round(measure(watchedText_, captionSize, scorebug.caption) + 2 * pad);
        const float tabHeight = std::round(captionSize * 1.75f);
        const ImVec2 min{std::round(centre - tabWidth * 0.5f), top - tabHeight}, max{min.x + tabWidth, top + round};
        draw->AddRectFilled(min, max, IM_COL32(18, 20, 26, 225), round, ImDrawFlags_RoundCornersTop);
        draw->AddRect(min, max, IM_COL32(255, 255, 255, 34), round, ImDrawFlags_RoundCornersTop, 1.0f);
        const float textY = std::round(min.y + (tabHeight - captionSize) * 0.5f);
        draw->AddText(watchedText_, captionSize, {min.x + pad + 1, textY + 1}, kShadow, scorebug.caption.c_str());
        draw->AddText(watchedText_, captionSize, {min.x + pad, textY}, kGold, scorebug.caption.c_str());
    }
    // The plate: the menus' dark glass, gold at both ends.
    const float drop = std::max(1.0f, std::round(size * 0.12f));
    draw->AddRectFilled({left, top + drop}, {right, bottom + drop}, IM_COL32(0, 0, 0, 110), round);
    draw->AddRectFilled({left, top}, {right, bottom}, IM_COL32(18, 20, 26, 225), round);
    draw->AddRect({left, top}, {right, bottom}, IM_COL32(255, 255, 255, 34), round, 0, 1.0f);
    draw->AddRectFilled({left, top}, {left + edge, bottom}, kGold, round, ImDrawFlags_RoundCornersLeft);
    draw->AddRectFilled({right - edge, top}, {right, bottom}, kGold, round, ImDrawFlags_RoundCornersRight);
    // The middle, darker.
    const float middleLeft = std::round(centre - middleWidth * 0.5f), middleRight = middleLeft + middleWidth;
    draw->AddRectFilled({middleLeft, top}, {middleRight, bottom}, IM_COL32(6, 7, 10, 235));
    if (scorebug.set) {
        draw->AddLine({centre, top + std::round(rowHeight * 0.22f)}, {centre, bottom - std::round(rowHeight * 0.22f)},
                      IM_COL32(255, 255, 255, 60), 1.0f);
        const auto wins = [&](int count, int other, float boxLeft) {
            const std::string text = std::to_string(count);
            const float x = std::round(boxLeft + (numberBox - measure(scorebugNumber_, numberSize, text)) * 0.5f);
            const float y = std::round(middle - CapitalsMiddle(scorebugNumber_, numberSize));
            draw->AddText(scorebugNumber_, numberSize, {x + shadow, y + shadow}, kShadow, text.c_str());
            // The side ahead in the set in gold.
            draw->AddText(scorebugNumber_, numberSize, {x, y}, count > other ? kGold : kNumber, text.c_str());
        };
        wins(scorebug.home.wins, scorebug.away.wins, middleLeft);
        wins(scorebug.away.wins, scorebug.home.wins, centre);
    } else {
        const float vsSize = std::round(captionSize * 1.15f);
        draw->AddText(scorebugNumber_, vsSize,
                      {std::round(centre - measure(scorebugNumber_, vsSize, versus) * 0.5f),
                       std::round(middle - CapitalsMiddle(scorebugNumber_, vsSize))},
                      kGold, versus.c_str());
    }
    // Each side in the middle of its half, between its gold end and the
    // middle (a short name beside a long one sits in its half's middle, not
    // at one end of it): home's flags then names, away's names then flags,
    // a team's lines around the plate's middle.
    const auto name = [&](float x, float lineMiddle, const Line& line) {
        const float y = std::round(lineMiddle - CapitalsMiddle(scorebugName_, nameSize));
        draw->AddText(scorebugName_, nameSize, {x + shadow, y + shadow}, kShadow, line.name.c_str());
        draw->AddText(scorebugName_, nameSize, {x, y}, line.guest ? kLabel : kNumber, line.name.c_str());
    };
    const auto lineMiddle = [&](const std::vector<Line>& of, std::size_t n) {
        return std::round(middle + (float(n) - float(of.size() - 1) * 0.5f) * lineStep);
    };
    float x = std::round((left + edge + middleLeft - sideWidth(homeLines)) * 0.5f);
    float column = flagColumn(homeLines);
    for (std::size_t n = 0; n < homeLines.size(); ++n) {
        const Line& line = homeLines[n];
        if (line.look.width > 0) drawCountry(line.code, line.look, x, lineMiddle(homeLines, n));
        name(column > 0 ? x + column + gap : x, lineMiddle(homeLines, n), line);
    }
    const float end = std::round((middleRight + right - edge - sideWidth(awayLines)) * 0.5f) + sideWidth(awayLines);
    column = flagColumn(awayLines);
    for (std::size_t n = 0; n < awayLines.size(); ++n) {
        const Line& line = awayLines[n];
        const float nameEnd = column > 0 ? end - column - gap : end;
        name(nameEnd - measure(scorebugName_, nameSize, line.name), lineMiddle(awayLines, n), line);
        if (line.look.width > 0) drawCountry(line.code, line.look, end - line.look.width, lineMiddle(awayLines, n));
    }
}

namespace {
// A country of the results screen: its flag from the atlas (overlay/flags.h),
// else its letters in an outlined box; its width at flag height `height`
// (0 for none).
struct CountryMark {
    float width = 0.0f;
    bool flag = false;
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
};

CountryMark MeasureCountry(void* atlas, ImFont* font, float fontSize, const std::string& code, float height)
{
    CountryMark mark;
    if (code.empty()) return mark;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    if (const int cell = overlay::FlagCell(code); atlas && cell >= 0) {
        const auto uv = overlay::FlagCellUv(cell);
        return {std::round(height * 4.0f / 3.0f), true, uv.u0, uv.v0, uv.u1, uv.v1};
    }
#else
    (void)atlas;
#endif
    const std::string letters(overlay::FlagLetters(code));
    mark.width = std::round(font->CalcTextSizeA(fontSize, FLT_MAX, 0, letters.c_str()).x + fontSize * 0.8f);
    return mark;
}

void DrawCountryMark(ImDrawList* draw, void* atlas, ImFont* font, float fontSize, const std::string& code,
                     const CountryMark& mark, float x, float middle, float height, ImU32 tint)
{
    if (mark.width <= 0) return;
    const ImVec2 min{std::round(x), std::round(middle - height * 0.5f)}, max{min.x + mark.width, min.y + height};
    const ImU32 alpha = tint & IM_COL32_A_MASK;
    if (mark.flag) {
        draw->AddImageRounded(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(atlas)), min, max,
                              {mark.u0, mark.v0}, {mark.u1, mark.v1}, IM_COL32(255, 255, 255, 0) | alpha, 2.0f);
        draw->AddRect(min, max, IM_COL32(255, 255, 255, 40 * (alpha >> IM_COL32_A_SHIFT) / 255), 2.0f, 0, 1.0f);
        return;
    }
    draw->AddRect(min, max, IM_COL32(240, 240, 240, 150 * (alpha >> IM_COL32_A_SHIFT) / 255), 3.0f, 0, 1.0f);
    const std::string letters(overlay::FlagLetters(code));
    const float textWidth = font->CalcTextSizeA(fontSize, FLT_MAX, 0, letters.c_str()).x;
    draw->AddText(font, fontSize,
                  {std::round(x + (mark.width - textWidth) * 0.5f), std::round(middle - CapitalsMiddle(font, fontSize))},
                  tint, letters.c_str());
}

// A colour at `amount` (0..1) of its own opacity.
ImU32 Faded(ImU32 colour, float amount)
{
    const auto alpha = float((colour >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(amount, 0.0f, 1.0f);
    return (colour & ~IM_COL32_A_MASK) | (ImU32(std::lround(alpha)) << IM_COL32_A_SHIFT);
}

// How far a part has come in (0..1), `t` the share of its way, easing out.
float EaseOut(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return float(1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t));
}
} // namespace

void HostOverlay::DrawScorebugFlags(const Scorebug& scorebug, std::uint32_t surface_width,
                                    std::uint32_t surface_height, float size)
{
    const float flagHeight = std::round(size * 1.1f), captionSize = std::round(size * 0.85f);
    const float pad = std::round(size * 0.75f), gap = std::round(size * 0.6f), between = std::round(size * 0.35f);
    // Each side's flags, a team's two beside each other.
    struct Flags {
        std::vector<std::pair<std::string, CountryMark>> marks;
        float width = 0.0f;
    };
    const auto flags = [&](const Scorebug::Side& of) {
        Flags out;
        for (const std::string& code : {of.country, of.partner_guest ? std::string() : of.partner_country}) {
            const CountryMark mark = MeasureCountry(flagAtlas_, watchedText_, captionSize, code, flagHeight);
            if (mark.width <= 0) continue;
            out.width += mark.width + (out.marks.empty() ? 0.0f : between);
            out.marks.push_back({code, mark});
        }
        return out;
    };
    const Flags home = flags(scorebug.home), away = flags(scorebug.away);
    const float side = std::max(home.width, away.width);
    if (side <= 0 && !scorebug.set) return; // nothing the scoreboard does not say
    const std::string caption = scorebug.set ? scorebug.caption : "VS";
    const float captionWidth = watchedText_->CalcTextSizeA(captionSize, FLT_MAX, 0, caption.c_str()).x;
    const float middleHalf = std::round(captionWidth * 0.5f + pad);
    const float half = middleHalf + (side > 0 ? 2 * gap + side + std::round(size * 0.2f) : 0.0f);
    const float round = std::round(size * 0.35f), edge = std::max(2.0f, std::round(size * 0.16f));
    const float shadow = std::max(1.0f, std::round(size / 12.0f));
    const float centre = std::round(float(surface_width) * 0.5f);
    const float bottom = std::round(float(surface_height) - size * 1.3f), top = bottom - std::round(size * 1.9f);
    const float middle = std::round((top + bottom) * 0.5f), left = centre - half, right = centre + half;
    scorebugArea_ = OverlayArea{left, top, right, bottom};
    // The plate as the whole bar's: dark glass, gold at both ends, darker in the middle.
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled({left, top + shadow}, {right, bottom + shadow}, IM_COL32(0, 0, 0, 110), round);
    draw->AddRectFilled({left, top}, {right, bottom}, IM_COL32(18, 20, 26, 225), round);
    if (side > 0) draw->AddRectFilled({centre - middleHalf, top}, {centre + middleHalf, bottom}, IM_COL32(6, 7, 10, 235));
    draw->AddRect({left, top}, {right, bottom}, IM_COL32(255, 255, 255, 34), round, 0, 1.0f);
    draw->AddRectFilled({left, top}, {left + edge, bottom}, kGold, round, ImDrawFlags_RoundCornersLeft);
    draw->AddRectFilled({right - edge, top}, {right, bottom}, kGold, round, ImDrawFlags_RoundCornersRight);
    const ImVec2 at{std::round(centre - captionWidth * 0.5f),
                    std::round(middle - CapitalsMiddle(watchedText_, captionSize))};
    draw->AddText(watchedText_, captionSize, {at.x + shadow, at.y + shadow}, kShadow, caption.c_str());
    draw->AddText(watchedText_, captionSize, at, kGold, caption.c_str());
    // Each side's flags in the middle of its part.
    const auto place = [&](const Flags& of, float from, float to) {
        float x = std::round((from + to - of.width) * 0.5f);
        for (const auto& [code, mark] : of.marks) {
            DrawCountryMark(draw, flagAtlas_, watchedText_, captionSize, code, mark, x, middle, flagHeight, kNumber);
            x += mark.width + between;
        }
    };
    place(home, left + edge, centre - middleHalf);
    place(away, centre + middleHalf, right - edge);
}

void HostOverlay::DrawWatchBar(const WatchBar& bar, std::uint32_t surface_width, std::uint32_t surface_height,
                               float size, const FpsOverlayLayout* bottomRightPerformance)
{
    const int opacity = int(std::lround(bar.level * float(kOpacitySteps)));
    const float gap = std::round(size * 0.45f), icon = std::round(size * 0.9f);
    const auto measure = [&](const std::string& text) {
        return messageFont_->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x;
    };
    const float key = bar.key.empty() ? 0.0f : KeyGlyphWidth(messageFont_, size, bar.key) + gap;
    const std::array<std::string, kWatchButtonCount> words{"", "1\xC3\x97", "2\xC3\x97", "4\xC3\x97", bar.options};
    std::array<float, kWatchButtonCount> widths{};
    if (bar.playback) {
        widths[kWatchPause] = icon;
        for (const int speed : {kWatchNormal, kWatchDouble, kWatchQuadruple})
            widths[std::size_t(speed)] = measure(words[std::size_t(speed)]);
    }
    widths[kWatchOptions] = key + measure(bar.options);
    const WatchBarLayout layout = LayoutWatchBar(surface_width, surface_height, size, widths, bottomRightPerformance,
                                                 scorebugArea_ ? &*scorebugArea_ : nullptr);
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const float round = std::round(size * 0.35f), drop = std::max(1.0f, std::round(size * 0.12f));
    const auto plate = [&](const OverlayArea& area) {
        draw->AddRectFilled({area.left, area.top + drop}, {area.right, area.bottom + drop},
                            WithAlpha(IM_COL32(0, 0, 0, 110), opacity), round);
        draw->AddRectFilled({area.left, area.top}, {area.right, area.bottom},
                            WithAlpha(IM_COL32(18, 20, 26, 225), opacity), round);
    };
    const auto frame = [&](const OverlayArea& area) {
        draw->AddRect({area.left, area.top}, {area.right, area.bottom},
                      WithAlpha(IM_COL32(255, 255, 255, 34), opacity), round, 0, 1.0f);
    };
    if (layout.playback) plate(*layout.playback);
    plate(layout.options);
    const float line = CapitalsMiddle(messageFont_, size);
    for (int n = 0; n < kWatchButtonCount; ++n) {
        const auto& area = layout.buttons[std::size_t(n)];
        watchAreas_[std::size_t(n)].reset();
        if (!area) continue;
        watchAreas_[std::size_t(n)] = std::array<float, 4>{area->left, area->top, area->right, area->bottom};
        const ImVec2 min{area->left, area->top}, max{area->right, area->bottom};
        const float middle = std::round((min.y + max.y) * 0.5f);
        // Filled gold: the speed it plays at, or the pause it is in; the one
        // under the mouse a little lighter.
        const bool on = n == kWatchPause ? bar.paused : n != kWatchOptions && !bar.paused && n == bar.speed;
        const ImDrawFlags corners = n == kWatchOptions ? ImDrawFlags_RoundCornersAll
            : n == kWatchPause ? ImDrawFlags_RoundCornersLeft
            : n == kWatchQuadruple ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone;
        if (on) draw->AddRectFilled(min, max, WithAlpha(kGold, opacity), round, corners);
        if (n == bar.hover)
            draw->AddRectFilled(min, max, WithAlpha(IM_COL32(255, 255, 255, on ? 60 : 38), opacity), round, corners);
        const ImU32 ink = WithAlpha(on ? IM_COL32(18, 20, 26, 255) : kNumber, opacity);
        if (n == kWatchPause) {
            // Pause's two bars, or while paused the triangle that plays on.
            const float left = std::round((min.x + max.x - icon) * 0.5f), top = std::round(middle - icon * 0.5f);
            if (bar.paused)
                draw->AddTriangleFilled({left + icon * 0.12f, top}, {left + icon * 0.12f, top + icon},
                                        {left + icon * 0.98f, top + icon * 0.5f}, ink);
            else
                for (const float x : {0.12f, 0.6f})
                    draw->AddRectFilled({std::round(left + icon * x), top},
                                        {std::round(left + icon * (x + 0.28f)), top + icon}, ink, 1.0f);
            continue;
        }
        const float text = widths[std::size_t(n)];
        float x = std::round((min.x + max.x - text) * 0.5f);
        if (n == kWatchOptions && key > 0.0f) {
            KeyGlyph(draw, messageFont_, size, x, middle, bar.key, opacity);
            x += key;
        }
        draw->AddText(messageFont_, size, {x, std::round(middle - line)}, ink, words[std::size_t(n)].c_str());
    }
    if (layout.playback) frame(*layout.playback);
    frame(layout.options);
    if (const auto& area = layout.buttons[std::size_t(std::max(bar.hover, 0))]; bar.chosen && bar.hover >= 0 && area) {
        const float edge = std::max(2.0f, std::round(size * 0.14f));
        draw->AddRect({area->left - edge, area->top - edge}, {area->right + edge, area->bottom + edge},
                      WithAlpha(IM_COL32(255, 255, 255, 235), opacity), round, 0, edge);
    }
}

void HostOverlay::DrawResults(const Results& results, std::uint32_t surface_width, std::uint32_t surface_height,
                              float size, Clock::time_point now)
{
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float width = float(surface_width), height = float(surface_height), centre = std::round(width * 0.5f);
    const bool motion = results.motion;
    const double elapsed = std::max(0.0, std::chrono::duration<double>(now - results.since).count());
    const int pages = 1 + (results.stats.empty() ? 0 : 1) + (results.games.empty() ? 0 : 1);
    const int pageIndex = int(elapsed / kResultsPage) % pages;
    // The page shown: the score, the stats, then the set (those it has).
    const int page = pageIndex == 0 ? 0 : pageIndex == 1 && !results.stats.empty() ? 1 : 2;
    const double into = std::fmod(elapsed, kResultsPage);
    // The screen comes up over a moment; each page's parts after one another.
    const float screen = motion ? EaseOut(elapsed / 0.5) : 1.0f;
    const float head = motion ? EaseOut((elapsed - 0.1) / kResultsEnter) : 1.0f;
    const float leaving = motion && pages > 1 && into > kResultsPage - kResultsLeave
        ? float((kResultsPage - into) / kResultsLeave) : 1.0f;
    const auto part = [&](int n) {
        return (motion ? EaseOut((into - 0.15 - n * kResultsStagger) / kResultsEnter) : 1.0f) * leaving;
    };
    const float nameSize = std::round(size * kResultsNameScale), rowSize = std::round(size * kResultsRowScale);
    const float numberSize = std::round(size * kResultsNumberScale), scoreSize = std::round(size * kResultsScoreScale);
    const float titleSize = std::round(size * 1.1f), shadow = std::max(1.0f, std::round(size / 12.0f));
    const float gap = std::round(size * 0.6f), slide = size * 5.0f;
    const auto measure = [](ImFont* font, float pixels, const std::string& value) {
        return font->CalcTextSizeA(pixels, FLT_MAX, 0, value.c_str()).x;
    };
    const auto text = [&](ImFont* font, float pixels, float x, float y, ImU32 colour, const std::string& value,
                          float amount) {
        if (value.empty() || amount <= 0.0f) return;
        draw->AddText(font, pixels, {std::round(x) + shadow, std::round(y) + shadow}, Faded(kShadow, amount),
                      value.c_str());
        draw->AddText(font, pixels, {std::round(x), std::round(y)}, Faded(colour, amount), value.c_str());
    };
    const auto centred = [&](ImFont* font, float pixels, float x, float y, ImU32 colour, const std::string& value,
                             float amount) { text(font, pixels, x - measure(font, pixels, value) * 0.5f, y, colour, value, amount); };
    // A name no wider than `most`: longer ones cut, whole characters, with an ellipsis.
    const auto fit = [&](const std::string& name, float most) {
        if (measure(resultsName_, nameSize, name) <= most) return name;
        std::string cut = name;
        while (!cut.empty() && measure(resultsName_, nameSize, cut + "\xE2\x80\xA6") > most) {
            while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
            if (!cut.empty()) cut.pop_back();
        }
        return cut + "\xE2\x80\xA6";
    };

    // The background: the menus' dark colours, a faint gold line under the players.
    const ImU32 top = Faded(IM_COL32(22, 27, 40, 255), screen), bottom = Faded(IM_COL32(7, 8, 12, 255), screen);
    draw->AddRectFilledMultiColor({0, 0}, {width, height}, top, top, bottom, bottom);

    // The title.
    centred(watchedText_, titleSize, centre, std::round(height * 0.07f) - (1.0f - head) * size, kGold, results.title,
            head);

    // The players: a plate across, each side's flag and name in the middle
    // of its half, between them the games each won (a set) or VS.
    const float flagHeight = std::round(nameSize * 0.8f);
    const float captionSize = std::round(size * 0.85f);
    // Each side's players, a line each (a team's second under the first),
    // the flags in a column at the side's end, as the scorebug's.
    struct Line {
        std::string name, code;
        CountryMark mark;
        bool guest = false;
    };
    const auto lines = [&](const Results::Side& of) {
        std::vector<Line> out{{fit(of.name, width * 0.3f), of.country,
                               MeasureCountry(flagAtlas_, watchedText_, captionSize, of.country, flagHeight), false}};
        if (!of.partner.empty()) {
            const std::string code = of.partner_guest ? std::string() : of.partner_country;
            out.push_back({fit(of.partner, width * 0.3f), code,
                           MeasureCountry(flagAtlas_, watchedText_, captionSize, code, flagHeight), of.partner_guest});
        }
        return out;
    };
    const std::vector<Line> homeLines = lines(results.home), awayLines = lines(results.away);
    const auto flagColumn = [](const std::vector<Line>& of) {
        float most = 0.0f;
        for (const Line& line : of) most = std::max(most, line.mark.width);
        return most;
    };
    const auto sideWidth = [&](const std::vector<Line>& of) {
        float widest = 0.0f;
        for (const Line& line : of) widest = std::max(widest, measure(resultsName_, nameSize, line.name));
        const float column = flagColumn(of);
        return widest + (column > 0 ? column + gap : 0.0f);
    };
    const float side = std::ceil(std::max(sideWidth(homeLines), sideWidth(awayLines)));
    const std::size_t lineRows = std::max(homeLines.size(), awayLines.size());
    const float lineStep = std::round(nameSize * 1.2f);
    const float numberBox = std::round(numberSize * 1.5f);
    const std::string versus = "VS";
    const float middleWidth = results.set ? 2 * numberBox : std::round(measure(resultsNumber_, numberSize, versus) + 3 * gap);
    const float pad = std::round(size * 1.2f), rowHeight = std::round(nameSize * 2.0f);
    const float plateHalf = std::round(middleWidth * 0.5f + 3 * gap + side + pad);
    const float plateMiddle = std::round(height * 0.2f);
    const float plateHeight = rowHeight + float(lineRows - 1) * lineStep;
    const float plateTop = plateMiddle - std::round(plateHeight * 0.5f), plateBottom = plateTop + plateHeight;
    const float round = std::round(size * 0.4f), edge = std::max(2.0f, std::round(size * 0.18f));
    {
        const float grow = (1.0f - head) * size * 3.0f; // the plate opens out from the middle
        const float left = centre - plateHalf + grow, right = centre + plateHalf - grow;
        draw->AddRectFilled({left, plateTop + shadow * 2}, {right, plateBottom + shadow * 2}, Faded(IM_COL32(0, 0, 0, 110), head), round);
        draw->AddRectFilled({left, plateTop}, {right, plateBottom}, Faded(IM_COL32(18, 20, 26, 235), head), round);
        draw->AddRect({left, plateTop}, {right, plateBottom}, Faded(IM_COL32(255, 255, 255, 34), head), round, 0, 1.0f);
        draw->AddRectFilled({left, plateTop}, {left + edge, plateBottom}, Faded(kGold, head), round, ImDrawFlags_RoundCornersLeft);
        draw->AddRectFilled({right - edge, plateTop}, {right, plateBottom}, Faded(kGold, head), round, ImDrawFlags_RoundCornersRight);
        const float middleLeft = std::round(centre - middleWidth * 0.5f);
        draw->AddRectFilled({middleLeft, plateTop}, {middleLeft + middleWidth, plateBottom}, Faded(IM_COL32(6, 7, 10, 240), head));
        if (results.set) {
            draw->AddLine({centre, plateTop + rowHeight * 0.22f}, {centre, plateBottom - rowHeight * 0.22f},
                          Faded(IM_COL32(255, 255, 255, 60), head), 1.0f);
            const auto wins = [&](int count, int other, float boxLeft) {
                const std::string value = std::to_string(count);
                text(resultsNumber_, numberSize, boxLeft + (numberBox - measure(resultsNumber_, numberSize, value)) * 0.5f,
                     plateMiddle - CapitalsMiddle(resultsNumber_, numberSize), count > other ? kGold : kNumber, value,
                     head);
            };
            wins(results.home.wins, results.away.wins, middleLeft);
            wins(results.away.wins, results.home.wins, centre);
        } else
            centred(resultsNumber_, numberSize * 0.7f, centre,
                    plateMiddle - CapitalsMiddle(resultsNumber_, numberSize * 0.7f), kGold, versus, head);
        // Each side in the middle of its half (between its gold end and the
        // middle, as the plate stands once open), sliding in from its end.
        // A team's lines around the plate's middle.
        const auto lineMiddle = [&](const std::vector<Line>& of, std::size_t n) {
            return std::round(plateMiddle + (float(n) - float(of.size() - 1) * 0.5f) * lineStep);
        };
        const float away = (1.0f - head) * slide;
        const float plateLeft = centre - plateHalf, plateRight = centre + plateHalf;
        const float x = std::round((plateLeft + edge + middleLeft - sideWidth(homeLines)) * 0.5f) - away;
        float column = flagColumn(homeLines);
        for (std::size_t n = 0; n < homeLines.size(); ++n) {
            const Line& line = homeLines[n];
            const float middle = lineMiddle(homeLines, n);
            if (line.mark.width > 0)
                DrawCountryMark(draw, flagAtlas_, watchedText_, captionSize, line.code, line.mark, x, middle, flagHeight,
                                Faded(kNumber, head));
            text(resultsName_, nameSize, column > 0 ? x + column + gap : x,
                 middle - CapitalsMiddle(resultsName_, nameSize), line.guest ? kLabel : kNumber, line.name, head);
        }
        const float end =
            std::round((middleLeft + middleWidth + plateRight - edge - sideWidth(awayLines)) * 0.5f) + away
            + sideWidth(awayLines);
        column = flagColumn(awayLines);
        for (std::size_t n = 0; n < awayLines.size(); ++n) {
            const Line& line = awayLines[n];
            const float middle = lineMiddle(awayLines, n);
            const float nameEnd = column > 0 ? end - column - gap : end;
            text(resultsName_, nameSize, nameEnd - measure(resultsName_, nameSize, line.name),
                 middle - CapitalsMiddle(resultsName_, nameSize), line.guest ? kLabel : kNumber, line.name, head);
            if (line.mark.width > 0)
                DrawCountryMark(draw, flagAtlas_, watchedText_, captionSize, line.code, line.mark,
                                end - line.mark.width, middle, flagHeight, Faded(kNumber, head));
        }
    }
    // The set's winner under them.
    centred(resultsRow_, rowSize, centre, plateBottom + rowSize * 0.9f, kGold, results.headline, head);

    // The buttons at the bottom; what stands above them moves up for them.
    const bool action = !results.actions.empty();
    const float buttonSize = std::round(size * 0.95f), buttonHeight = std::round(buttonSize * 2.1f);
    const float buttonBottom = std::round(height * 0.965f), buttonTop = buttonBottom - buttonHeight;
    const float statusTop = action ? std::round(buttonTop - size * 1.9f) : std::round(height * 0.92f);
    const float dotsMiddle = action ? std::round(statusTop - size * 1.4f) : std::round(height * 0.885f);

    // The page: its title, then its parts, above the page dots.
    const float pageTop = std::round(height * 0.38f), pageBottom = std::round(dotsMiddle - size * 1.2f);
    const std::string& pageTitle = page == 0 ? results.score_title : page == 1 ? results.stats_title : results.set_title;
    centred(watchedText_, titleSize, centre, pageTop, kLabel, pageTitle, part(0));
    if (page == 0 && !results.score) {
        // Before a set's first game: the game to come, large.
        const float upcomingSize = std::round(scoreSize * 0.6f);
        const float middle = std::round(height * 0.58f), in = (1.0f - part(1)) * slide;
        centred(resultsScore_, upcomingSize, centre + in, middle - upcomingSize * 0.58f, kGold, results.upcoming,
                part(1));
    } else if (page == 0) {
        // The last game's score, large, each side's captain under its goals.
        const float middle = std::round(height * 0.58f);
        const std::string home = std::to_string(results.home.goals), away = std::to_string(results.away.goals);
        const float dashWidth = std::round(scoreSize * 0.3f), dashHeight = std::max(3.0f, std::round(scoreSize * 0.07f));
        const float spread = std::round(scoreSize * 0.3f) + dashWidth * 0.5f;
        const float homeWidth = measure(resultsScore_, scoreSize, home), awayWidth = measure(resultsScore_, scoreSize, away);
        const float digits = part(1), captains = part(2);
        const float scoreY = middle - scoreSize * 0.58f, in = (1.0f - digits) * slide;
        const float homeX = centre - spread - homeWidth - in, awayX = centre + spread + in;
        text(resultsScore_, scoreSize, homeX, scoreY, results.home.goals > results.away.goals ? kGold : kNumber, home,
             digits);
        text(resultsScore_, scoreSize, awayX, scoreY, results.away.goals > results.home.goals ? kGold : kNumber, away,
             digits);
        draw->AddRectFilled({centre - dashWidth * 0.5f, middle - dashHeight * 0.5f},
                            {centre + dashWidth * 0.5f, middle + dashHeight * 0.5f}, Faded(kLabel, digits), dashHeight * 0.5f);
        const float captainY = middle + scoreSize * 0.55f + gap - (1.0f - captains) * size;
        centred(resultsRow_, rowSize, homeX + in + homeWidth * 0.5f, captainY, kLabel, results.home.captain, captains);
        centred(resultsRow_, rowSize, awayX - in + awayWidth * 0.5f, captainY, kLabel, results.away.captain, captains);
    } else if (page == 1) {
        // The stats side by side: each side's number at its end, the label
        // between them, a bar from the middle for each side's share; the
        // side ahead in gold. The rows come in from alternate sides.
        const std::size_t rows = std::min<std::size_t>(results.stats.size(), 9);
        const float first = pageTop + titleSize * 1.9f;
        // As much room as the rows have, at most their own height each.
        const float lineHeight = std::floor(std::min(rowSize * 2.3f, (pageBottom - first) / float(std::max<std::size_t>(rows, 1))));
        const float half = std::round(std::min(width * 0.36f, size * 21.0f));
        const float barHeight = std::max(3.0f, std::round(size * 0.22f));
        for (std::size_t n = 0; n < rows; ++n) {
            const auto& row = results.stats[n];
            const float amount = part(1 + int(n)), dx = (1.0f - amount) * slide * (n % 2 ? 1.0f : -1.0f);
            const float y = first + float(n) * lineHeight;
            const std::string home = std::to_string(row.home) + (row.percent ? "%" : "");
            const std::string away = std::to_string(row.away) + (row.percent ? "%" : "");
            const float valueSize = std::round(numberSize * 0.62f);
            text(resultsNumber_, valueSize, centre - half + dx, y - valueSize * 0.1f, row.home > row.away ? kGold : kNumber, home, amount);
            text(resultsNumber_, valueSize, centre + half - measure(resultsNumber_, valueSize, away) + dx, y - valueSize * 0.1f,
                 row.away > row.home ? kGold : kNumber, away, amount);
            centred(resultsRow_, rowSize, centre + dx, y, kLabel, row.label, amount);
            const float barY = y + std::min(rowSize * 1.3f, lineHeight - barHeight - 2.0f), reach = half - gap;
            const int total = row.home + row.away;
            const float homeShare = total > 0 ? float(row.home) / float(total) : 0.0f;
            const float awayShare = total > 0 ? float(row.away) / float(total) : 0.0f;
            draw->AddRectFilled({centre - reach + dx, barY}, {centre + reach + dx, barY + barHeight},
                                Faded(IM_COL32(255, 255, 255, 26), amount), barHeight * 0.5f);
            const float grow = amount; // the bars grow out from the middle as the row comes in
            if (homeShare > 0)
                draw->AddRectFilled({centre - 1 - reach * homeShare * grow + dx, barY}, {centre - 1 + dx, barY + barHeight},
                                    Faded(row.home > row.away ? kGold : IM_COL32(235, 238, 244, 200), amount), barHeight * 0.5f);
            if (awayShare > 0)
                draw->AddRectFilled({centre + 1 + dx, barY}, {centre + 1 + reach * awayShare * grow + dx, barY + barHeight},
                                    Faded(row.away > row.home ? kGold : IM_COL32(235, 238, 244, 200), amount), barHeight * 0.5f);
        }
    } else {
        // The set's games: which game, each side's goals at its side, the
        // winner's in gold.
        const std::size_t games = std::min<std::size_t>(results.games.size(), 9);
        const float first = pageTop + titleSize * 2.2f;
        const float lineHeight = std::floor(std::min(numberSize * 1.35f,
                                                     (pageBottom - first) / float(std::max<std::size_t>(games, 1))));
        const float half = std::round(std::min(width * 0.2f, size * 11.0f));
        for (std::size_t n = 0; n < games; ++n) {
            const auto& game = results.games[n];
            const float amount = part(1 + int(n)), dy = (1.0f - amount) * size * 1.5f;
            const float y = first + float(n) * lineHeight + dy;
            centred(resultsRow_, rowSize, centre, y + (numberSize - rowSize) * 0.35f, kLabel, game.label, amount);
            const std::string home = std::to_string(game.home), away = std::to_string(game.away);
            text(resultsNumber_, numberSize, centre - half - measure(resultsNumber_, numberSize, home), y,
                 game.home > game.away ? kGold : kNumber, home, amount);
            text(resultsNumber_, numberSize, centre + half, y, game.away > game.home ? kGold : kNumber, away, amount);
        }
    }

    // Which page shows (dots), and what comes next.
    if (pages > 1) {
        const float radius = std::max(2.0f, std::round(size * 0.22f)), step = radius * 4.0f;
        for (int n = 0; n < pages; ++n) {
            const float x = centre + (float(n) - float(pages - 1) * 0.5f) * step;
            draw->AddCircleFilled({x, dotsMiddle}, radius, Faded(n == pageIndex ? kGold : IM_COL32(255, 255, 255, 70), screen), 16);
        }
    }
    centred(watchedText_, size, centre, statusTop, kLabel, results.status, screen);
    if (action) {
        // All as wide as the widest, in a row around the middle.
        float widest = 0.0f;
        for (const std::string& label : results.actions) widest = std::max(widest, measure(watchedText_, buttonSize, label));
        const float buttonWidth = std::round(widest + buttonSize * 3.2f), between = std::round(buttonSize * 1.2f);
        const float count = float(results.actions.size());
        float left = std::round(centre - (count * buttonWidth + (count - 1.0f) * between) * 0.5f);
        resultsActions_.clear();
        for (std::size_t n = 0; n < results.actions.size(); ++n) {
            Button(draw, watchedText_, buttonSize, {left, buttonTop}, {left + buttonWidth, buttonBottom},
                   results.actions[n], int(n) == results.selected, int(std::lround(screen * float(kOpacitySteps))));
            resultsActions_.push_back({left, buttonTop, left + buttonWidth, buttonBottom});
            left += buttonWidth + between;
        }
    }
}

void HostOverlay::Update(std::uint32_t surface_width, std::uint32_t surface_height, Clock::time_point now)
{
    if (surface_width == 0 || surface_height == 0) return;
    std::array<std::optional<int>, kMaxPerformanceMetrics> values{};
    // FPS, GPU and CPU; LAT in a network session; DLY and RB with rollback.
    std::size_t count = 0;
    if (usage_) {
        const auto usage = usage_->Latest();
        values = {value_, OverlayNumber(usage.gpu_percent, 100), OverlayNumber(usage.cpu_percent, 100),
                  OverlayNumber(network_.latency_ms, 999), OverlayNumber(network_.delay_ms, 999),
                  OverlayNumber(network_.rollback_frames, 99)};
        count = network_.session ? (network_.rollback ? 6 : 4) : 3;
    }
    // The message's opacity in steps: full, then fading out, then gone.
    int opacity = 0;
    if (!message_.empty()) {
        const auto age = now - messageShown_;
        if (age < messageTime_ - kMessageFade) opacity = kOpacitySteps;
        else if (age < messageTime_) {
            const double left = std::chrono::duration<double, std::milli>(messageTime_ - age).count();
            opacity = std::min(kOpacitySteps, int(std::ceil(left * kOpacitySteps / double(kMessageFade.count()))));
        }
        if (opacity == 0) message_.clear();
    }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    const bool menus = menus_ && menus_->IsShown();
    // (A watched match's options leave everything of the match around them.)
    const bool over = menus && !menus_->Watching();
#else
    const bool menus = false, over = false;
#endif
    // The results and catch-up screens cover the corners' hint and status
    // (the results the catch-up screen too).
    const std::optional<Results> results = over ? std::nullopt : results_;
    const std::optional<CatchUp> catchUp = results ? std::nullopt : catchUp_;
    std::optional<Hint> hint = over || catchUp || results ? std::nullopt : hint_;
    // A hint with an end: full until then, then fading out in steps, then gone.
    int hintOpacity = kOpacitySteps;
    if (hint && hint->until) {
        if (now >= *hint->until + kHintFade) hint.reset();
        else if (now > *hint->until) {
            const double left = std::chrono::duration<double, std::milli>(*hint->until + kHintFade - now).count();
            hintOpacity = std::clamp(int(std::ceil(left * kOpacitySteps / double(kHintFade.count()))), 1, kOpacitySteps);
        }
    }
    // The status cards (their clocks wait while they are hidden).
    const bool cardsShown = !over && !catchUp && !results;
    UpdateCards(now, cardsShown,
                StatusCardFontSize(MessageFontSize(FpsOverlayFontSize(surface_width, surface_height))));
    std::vector<DrawnCard> cards;
    if (cardsShown)
        for (const auto& card : cards_)
            if (card.opacity > 0)
                cards.push_back({card.status, card.opacity, card.raise,
                                 !card.status.action.empty() && statusHover_ == card.status.key});
    std::optional<Scorebug> scorebug = over || catchUp || results ? std::nullopt : scorebug_;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    const std::optional<SideButtons> side = menus || catchUp || results ? std::nullopt : sideButtons_;
    // The HUD with its fonts (the menus'), under the menus.
    const std::optional<ui::HudModel> hud = catchUp || results || !(menus_ || hudAlone_) ? std::nullopt : hud_;
#else
    const std::optional<SideButtons> side;
    const bool hud = false;
#endif
    if (scorebug && !hud && !scorebug->whole) scorebug.reset();
    const std::optional<WatchBar>& watchBar = watchBar_;
    // The side buttons' fade-in, in steps, how far each has reached out, and
    // the game's picture they stand in.
    int sideOpacity = 0;
    bool sideMoving = false; // drawn every frame
    if (side) {
        const auto age = now - sideSince_;
        sideOpacity = age >= kSideFade ? kOpacitySteps
            : std::max(1, int(std::ceil(std::chrono::duration<double>(age).count() * kOpacitySteps
                                        / std::chrono::duration<double>(kSideFade).count())));
        const float step = std::clamp(std::chrono::duration<float>(now - sideDrawn_).count(), 0.0f, 0.05f) / kSideReach;
        for (int n = 0; n < kSideButtonCount; ++n) {
            const float to = n == sideHover_ ? 1.0f : 0.0f, before = sideLit_[n];
            sideLit_[n] = to > before ? std::min(to, before + step) : std::max(to, before - step);
            sideMoving |= sideLit_[n] != before || before != to;
        }
        // (Its icon sends out waves.)
        sideMoving |= side->live > 0 && !side->watch.empty();
    } else sideLit_ = {};
    sideDrawn_ = now;
    // The tip now (one in its turn) and its fade, in steps; none while it is
    // away or the menus, a catch-up or results show.
    std::string tip;
    int tipOpacity = 0;
    if (!tips_.empty() && !menus && !catchUp && !results) {
        const auto elapsed = std::max(Clock::duration::zero(), now - tipsSince_);
        const auto cycle = kTipShown + kTipAway;
        const auto turn = elapsed / cycle;
        const auto into = elapsed - turn * cycle;
        if (into < kTipShown) {
            const auto seconds = [](Clock::duration part) { return std::chrono::duration<double>(part).count(); };
            const double fade = std::min({1.0, seconds(into) / seconds(kTipFade),
                                          seconds(kTipShown - into) / seconds(kTipFade)});
            tipOpacity = std::clamp(int(std::ceil(fade * kOpacitySteps)), 1, kOpacitySteps);
            tip = tips_[std::size_t(turn) % tips_.size()];
        }
    }
    std::array<float, 4> picture{0, 0, float(surface_width), float(surface_height)};
    AuroraVIPresentedGeometry geometry{};
    if ((side || tipOpacity > 0 || hud) && aurora_get_presented_video_geometry(&geometry) && geometry.viewport_width > 0
        && geometry.viewport_height > 0 && geometry.surface_width == surface_width
        && geometry.surface_height == surface_height)
        picture = {geometry.viewport_x, geometry.viewport_y, geometry.viewport_width, geometry.viewport_height};
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    // The game's hands, which it left to the host (over the side buttons): every
    // frame, on top of everything.
    const bool cursors = menus_ && menus_->GameCursorsToDraw();
#else
    const bool cursors = false;
#endif
    const bool showing = performance_ || opacity > 0 || menus || hint || !cards.empty() || catchUp || scorebug
                      || results || side || cursors || tipOpacity > 0 || hud || watchBar;
    // The results' page now, and whether its parts move (then every frame).
    int resultsPage = -1;
    bool resultsMoving = false;
    if (results) {
        const int pages = 1 + (results->stats.empty() ? 0 : 1) + (results->games.empty() ? 0 : 1);
        const double elapsed = std::max(0.0, std::chrono::duration<double>(now - results->since).count());
        resultsPage = int(elapsed / kResultsPage) % pages;
        const double into = std::fmod(elapsed, kResultsPage);
        resultsMoving = results->motion
            && (into < kResultsEnter + 12 * kResultsStagger || (pages > 1 && into > kResultsPage - kResultsLeave));
    }
    // (Each button is where it was drawn last, until it is drawn no more.)
    if (cards.empty()) statusButtons_.clear();
    if (!results || results->actions.empty()) resultsActions_.clear();
    if (!side) sideAreas_ = {};
    if (!watchBar) watchAreas_ = {};
    if (!showing) {
        if (drawn_) aurora_imgui_clear_overlay();
        drawn_ = false;
        return;
    }
    // The menus are live: every frame while they show.
    // (So are the game's hands, and the frame after the last one takes it away:
    // the game draws its own again, issue #271.)
    if (drawn_ && !menus && !shownMenus_ && !cursors && !shownCursors_ && values == shownValues_ && count == shownCount_ && message_ == shownMessage_
        && opacity == shownOpacity_ && hint == shownHint_ && hintOpacity == shownHintOpacity_
        && cards == shownCards_ && catchUp == shownCatchUp_
        && scorebug == shownScorebug_ && flagAtlas_ == shownFlagAtlas_ && watchBar == shownWatchBar_
        && side == shownSideButtons_ && !sideMoving && sideOpacity == shownSideOpacity_
        && tip == shownTip_ && tipOpacity == shownTipOpacity_
        && ((!side && tipOpacity == 0 && !hud) || picture == shownPicture_)
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        && hud == shownHud_
#endif
        && surface_width == shownWidth_
        && surface_height == shownHeight_ && results == shownResults_ && resultsPage == shownResultsPage_ && !resultsMoving)
        return;
    const auto size = FpsOverlayFontSize(surface_width, surface_height);
    // Rebuilt for another size, or for characters of names they lack.
    // Recharged's menus' fonts: design pixels to the picture's (0: no menus).
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    float menuScale = menus_ || hudAlone_ ? float(surface_height) / ui::kDesignHeight : 0.0f;
    // The scoreboard's fonts follow a window that is being resized once it
    // stays as it is (its text is drawn at the right size meanwhile).
    if ((!menus_ || menus_->Watching()) && builtMenuScale_ > 0.0f && menuScale != builtMenuScale_) {
        if (surface_height != settlingHeight_) {
            settlingHeight_ = surface_height;
            settlesAt_ = now + std::chrono::milliseconds(300);
        }
        if (now < settlesAt_) menuScale = builtMenuScale_;
    }
#else
    const float menuScale = 0.0f;
#endif
    if (size != builtSize_ || menuScale != builtMenuScale_
        || platform::NameGlyphsVersion() != launcher::NameGlyphsBuilt())
        BuildFonts(size, menuScale);
    aurora_imgui_begin_overlay(surface_width, surface_height);
    // The results or catch-up screen under everything else.
    if (results) DrawResults(*results, surface_width, surface_height, MessageFontSize(size), now);
    if (catchUp) DrawCatchUp(*catchUp, surface_width, surface_height, MessageFontSize(size));
    // The menus first: the performance numbers and messages stay on top.
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    // The HUD under them, on the game's picture.
    if (hud)
        ui::DrawHud(ImGui::GetBackgroundDrawList(), {menuFonts_.title, menuFonts_.title, menuFonts_.small},
                    {picture[0], picture[1]}, {picture[0] + picture[2], picture[1] + picture[3]}, *hud);
    if (menus && over) menus_->Draw(float(surface_width), float(surface_height), menuFonts_);
#endif
    // A watched match's players under the corners' numbers and messages.
    // While the scoreboard is on the screen, which names them, only what it
    // does not say.
    scorebugArea_.reset();
    if (scorebug && hud) DrawScorebugFlags(*scorebug, surface_width, surface_height, MessageFontSize(size));
    else if (scorebug) DrawScorebug(*scorebug, surface_width, surface_height, MessageFontSize(size));
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    if (menus && !over) menus_->Draw(float(surface_width), float(surface_height), menuFonts_);
#endif
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const float shadow = std::max(1.0f, std::round(size / 15.0f));
    std::optional<FpsOverlayLayout> performanceLayout;
    if (performance_) {
        std::array<std::array<char, 8>, kMaxPerformanceMetrics> strings{};
        std::array<FpsOverlayText, kMaxPerformanceMetrics> text{};
        for (std::size_t n = 0; n < count; ++n) {
            const bool percent = n == 1 || n == 2;
            if (values[n]) std::snprintf(strings[n].data(), strings[n].size(), percent ? "%d%%" : "%d", *values[n]);
            else std::snprintf(strings[n].data(), strings[n].size(), "N/A");
            const auto measure = [&](const char* value) { return number_->CalcTextSizeA(size, FLT_MAX, 0, value).x; };
            text[n] = {label_->CalcTextSizeA(size, FLT_MAX, 0, kPerformanceLabels[n]).x, measure(strings[n].data()),
                       std::max(measure(percent ? "100%" : n == 5 ? "99" : "999"), measure("N/A"))};
        }
        // Clear of the HUD's bar, which reaches into both top corners.
        std::optional<OverlayArea> taken;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
        if (hud) {
            const ImVec4 bar = ui::HudArea({picture[0], picture[1]},
                                           {picture[0] + picture[2], picture[1] + picture[3]}, *hud);
            taken = OverlayArea{bar.x, bar.y, bar.z, bar.w};
        }
#endif
        const auto layout = LayoutFpsOverlay(surface_width, surface_height, *performance_, size, text.data(), count,
                                             taken ? &*taken : nullptr);
        const auto drawText = [&](ImFont* font, float x, ImU32 color, const char* value) {
            draw->AddText(font, size, {x + shadow, layout.text_y + shadow}, kShadow, value);
            draw->AddText(font, size, {x, layout.text_y}, color, value);
        };
        for (std::size_t n = 0; n < layout.count; ++n) {
            drawText(label_, layout.label_x[n], kLabel, kPerformanceLabels[layout.metric[n]]);
            drawText(number_, layout.value_x[n], kNumber, strings[layout.metric[n]].data());
        }
        for (std::size_t n = 0; n + 1 < layout.count; ++n) {
            const float x = layout.separator_x[n];
            draw->AddLine({x + shadow, layout.top + shadow}, {x + shadow, layout.bottom + shadow}, kShadow, shadow);
            draw->AddLine({x, layout.top}, {x, layout.bottom}, kDivider, shadow);
        }
        performanceLayout = layout;
    }
    const float messageSize = MessageFontSize(size);
    const bool belowPerformance = performance_ && *performance_ == OverlayCorner::TopLeft;
    // The hint: its keys as glyphs (a key of the keyboard, the Wii Remote's
    // HOME), then its text, on a plate in the menus' look.
    float below = 0; // how far a message moves down for it
    const float edge = std::max(2.0f, std::round(messageSize * 0.16f)); // the plates' gold edge
    if (hint) {
        const float gap = std::round(messageSize * 0.45f);
        const auto measure = [&](const std::string& text) {
            return messageFont_->CalcTextSizeA(messageSize, FLT_MAX, 0, text.c_str()).x;
        };
        float width = measure(hint->text) + edge;
        for (const auto& key : hint->keys) width += KeyGlyphWidth(messageFont_, messageSize, key) + gap;
        const auto layout = LayoutOverlayMessage(surface_width, surface_height, messageSize, width,
                                                 belowPerformance ? &*performanceLayout : nullptr);
        const float grow = std::round(messageSize * 0.45f);
        const float top = layout.top, bottom = layout.bottom + 2 * grow, text_y = layout.text_y + grow;
        Plate(draw, {layout.left, top}, {layout.right, bottom}, messageSize, hintOpacity);
        float x = layout.text_x + edge;
        const float middle = (top + bottom) * 0.5f;
        for (const auto& key : hint->keys) {
            KeyGlyph(draw, messageFont_, messageSize, x, middle, key, hintOpacity);
            x += KeyGlyphWidth(messageFont_, messageSize, key) + gap;
        }
        draw->AddText(messageFont_, messageSize, {x, text_y}, WithAlpha(kNumber, hintOpacity), hint->text.c_str());
        below = bottom - top + std::round(messageSize * 0.4f);
    }
    if (opacity > 0) {
        const float width = messageFont_->CalcTextSizeA(messageSize, FLT_MAX, 0, message_.c_str()).x + edge;
        auto layout = LayoutOverlayMessage(surface_width, surface_height, messageSize, width,
                                           belowPerformance ? &*performanceLayout : nullptr);
        layout.top += below;
        layout.bottom += below;
        layout.text_y += below;
        Plate(draw, {layout.left, layout.top}, {layout.right, layout.bottom}, messageSize, opacity);
        draw->AddText(messageFont_, messageSize, {layout.text_x + edge, layout.text_y}, WithAlpha(kNumber, opacity),
                      message_.c_str());
    }
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    // The main menu's buttons at the picture's left edge.
    if (side) {
        if (!sideSurface_)
            sideSurface_ = reinterpret_cast<void*>(aurora_imgui_add_texture(
                ui::kSideButtonWidth, ui::kSideButtonHeight, ui::SideButtonTexels().data()));
        ImFont* font = menuFonts_.row ? menuFonts_.row : messageFont_;
        const float text = ui::SideButtonTextSize(picture[3]);
        const std::string* const labels[kSideButtonCount] = {&side->watch, &side->replays, &side->community};
        // All as long as the longest name needs.
        float width = 0.0f;
        for (const std::string* label : labels)
            if (!label->empty()) width = std::max(width, ui::SideButtonTextWidth(font, text, label->c_str()));
        for (int n = 0; n < kSideButtonCount; ++n) {
            const std::string& label = *labels[n];
            sideAreas_[n].reset();
            if (label.empty()) continue;
            const float lit = 1.0f - (1.0f - sideLit_[n]) * (1.0f - sideLit_[n]);
            const auto layout = LayoutSideButton(n, picture[0], picture[1], picture[2], picture[3], width, lit);
            ui::SideButtonLook look;
            look.icon = n == kWatchLive ? ui::SideButtonIcon::Live
                : n == kReplays ? ui::SideButtonIcon::Replays : ui::SideButtonIcon::Discord;
            look.label = label.c_str();
            look.font = font;
            look.surface = ImTextureID(sideSurface_);
            look.lit = lit;
            look.live = n == kWatchLive ? side->live : 0;
            look.seconds = std::chrono::duration<double>(now - sideSince_).count();
            look.opacity = float(sideOpacity) / float(kOpacitySteps);
            ui::DrawSideButton(draw, layout, look);
            sideAreas_[n] = std::array<float, 4>{layout.left, layout.top, layout.right, layout.bottom};
        }
    }
#endif
    // The status cards, bottom right, the first at the corner: each its gold
    // title above its text, its button (a gold outline, filled under the
    // mouse) and the hint beside it under them.
    statusButtons_.clear();
    const bool bottomRight = performance_ && *performance_ == OverlayCorner::BottomRight;
    const auto measure = [&](float pixels, const std::string& text) {
        return messageFont_->CalcTextSizeA(pixels, FLT_MAX, 0, text.c_str()).x;
    };
    // The cards' words (larger than the messages') and their gold edge; the
    // tip's row (BACK's, in the game's picture) and how far left the cards in
    // it reach.
    const float cardSize = StatusCardFontSize(messageSize);
    const float cardEdge = std::max(2.0f, std::round(cardSize * 0.16f));
    const float tipSize = std::round(messageSize * kTipScale), tipRow = picture[1] + 411.0f * picture[3] / 448.0f;
    float cardsLeft = float(surface_width);
    for (const auto& card : cards_) {
        if (!cardsShown || card.opacity <= 0) continue;
        const auto& status = card.status;
        const int fade = card.opacity;
        const float titleSize = std::round(cardSize * 0.78f);
        const bool action = !status.action.empty();
        const float actionSize = titleSize;
        const float buttonPadding = std::round(actionSize * 0.9f), hintGap = std::round(cardSize * 0.6f);
        const float buttonWidth = action ? std::ceil(measure(actionSize, status.action)) + 2 * buttonPadding : 0.0f;
        const float buttonHeight = action ? StatusButtonHeight(actionSize) : 0.0f;
        const float actionRow = action ? buttonWidth + (status.hint.empty() ? 0.0f
                                                        : hintGap + measure(titleSize, status.hint))
                                       : 0.0f;
        const float width = std::max({measure(titleSize, status.title), measure(cardSize, status.text), actionRow})
                          + cardEdge;
        const auto layout = LayoutOverlayStatus(surface_width, surface_height, cardSize, titleSize, width,
                                                bottomRight ? &*performanceLayout : nullptr, buttonHeight, card.raise);
        if (layout.bottom > tipRow - tipSize && layout.top < tipRow + tipSize) cardsLeft = std::min(cardsLeft, layout.left);
        Plate(draw, {layout.left, layout.top}, {layout.right, layout.bottom}, cardSize, fade);
        draw->AddText(messageFont_, titleSize, {layout.text_x + cardEdge, layout.title_y}, WithAlpha(kGold, fade),
                      status.title.c_str());
        draw->AddText(messageFont_, cardSize, {layout.text_x + cardEdge, layout.text_y}, WithAlpha(kNumber, fade),
                      status.text.c_str());
        if (action) {
            const ImVec2 min{layout.text_x + cardEdge, layout.action_y};
            const ImVec2 max{min.x + buttonWidth, min.y + buttonHeight};
            Button(draw, messageFont_, actionSize, min, max, status.action, statusHover_ == status.key, fade);
            if (!status.hint.empty())
                draw->AddText(messageFont_, titleSize,
                              {max.x + hintGap, std::round(min.y + (buttonHeight - actionSize) * 0.5f)},
                              WithAlpha(kLabel, fade), status.hint.c_str());
            // A little round the button takes its clicks too: the game's
            // pointer is large.
            const float reach = std::round(buttonHeight * 0.25f);
            statusButtons_.push_back(
                {status.key, {min.x - reach, min.y - reach, max.x + reach, max.y + reach}, card.ready});
        }
    }
    // The tip: on the picture's background in BACK's row, its gold label and
    // its words, each over a soft outline and shadow, on a faint dark band
    // that fades out all round (the main menu's light beam is behind it).
    if (tipOpacity > 0) {
        const float labelScale = 0.8f, gapScale = 0.6f;
        const float labelWidth = tipLabel_.empty() ? 0.0f
            : measure(std::round(tipSize * labelScale), tipLabel_) + std::round(tipSize * gapScale);
        const auto layout = LayoutOverlayTip(picture[0], picture[1], picture[2], picture[3], tipSize,
                                             labelWidth + measure(tipSize, tip), cardsLeft,
                                             std::max(10.0f, std::round(messageSize * 0.8f)));
        const float size = layout.size, labelSize = std::round(size * labelScale);
        const float line = std::max(1.0f, std::round(size * 0.07f));
        {
            // Three layers, each shorter and fading out sideways: together
            // darkest behind the words. Never past BACK nor under the cards.
            const float fade = std::round(size * 2.5f), middle = layout.top + size * 0.55f;
            const float from = layout.left, to = layout.left + layout.width;
            const float outerLeft = std::max(from - fade, std::round(picture[0] + 120.0f * picture[3] / 448.0f));
            const float outerRight = std::min(to + fade, cardsLeft);
            const ImU32 dark = WithAlpha(IM_COL32(0, 0, 0, 52), tipOpacity), clear = dark & ~IM_COL32_A_MASK;
            for (const float half : {0.55f, 0.75f, 0.95f}) {
                const float top = std::round(middle - size * half), bottom = std::round(middle + size * half);
                if (outerLeft < from)
                    draw->AddRectFilledMultiColor({outerLeft, top}, {from, bottom}, clear, dark, dark, clear);
                draw->AddRectFilled({from, top}, {to, bottom}, dark);
                if (to < outerRight)
                    draw->AddRectFilledMultiColor({to, top}, {outerRight, bottom}, dark, clear, clear, dark);
            }
        }
        const auto shadowed = [&](float pixels, float left, float top, ImU32 color, const std::string& text) {
            draw->AddText(messageFont_, pixels, {left + 2 * line, top + 2 * line}, WithAlpha(kShadow, tipOpacity),
                          text.c_str());
            for (const auto [dx, dy] : {std::pair{-line, 0.0f}, {line, 0.0f}, {0.0f, -line}, {0.0f, line}})
                draw->AddText(messageFont_, pixels, {left + dx, top + dy},
                              WithAlpha(IM_COL32(0, 0, 0, 150), tipOpacity), text.c_str());
            draw->AddText(messageFont_, pixels, {left, top}, WithAlpha(color, tipOpacity), text.c_str());
        };
        float x = layout.left;
        if (!tipLabel_.empty()) {
            const float labelTop = std::round(layout.top + CapitalsMiddle(messageFont_, size)
                                              - CapitalsMiddle(messageFont_, labelSize));
            shadowed(labelSize, x, labelTop, kGold, tipLabel_);
            x += measure(labelSize, tipLabel_) + std::round(size * gapScale);
        }
        shadowed(size, x, layout.top, kNumber, tip);
    }
    if (watchBar)
        DrawWatchBar(*watchBar, surface_width, surface_height, messageSize,
                     bottomRight ? &*performanceLayout : nullptr);
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    if (cursors) menus_->DrawGameCursors(float(surface_width), float(surface_height));
#endif
    aurora_imgui_end_overlay();
    drawn_ = true;
    shownValues_ = values;
    shownCount_ = count;
    shownMessage_ = message_;
    shownHint_ = hint;
    shownHintOpacity_ = hintOpacity;
    shownCards_ = std::move(cards);
    shownSideButtons_ = side;
    shownSideOpacity_ = sideOpacity;
    shownTip_ = tip;
    shownTipOpacity_ = tipOpacity;
    shownPicture_ = picture;
    shownCatchUp_ = catchUp;
    shownScorebug_ = scorebug;
    shownWatchBar_ = watchBar;
    shownResults_ = results;
#if defined(MSCHARGED_HAS_GAME_OVERLAY)
    shownHud_ = hud;
#endif
    shownResultsPage_ = resultsPage;
    shownFlagAtlas_ = flagAtlas_;
    shownMenus_ = menus;
    shownCursors_ = cursors;
    shownOpacity_ = opacity;
    shownWidth_ = surface_width;
    shownHeight_ = surface_height;
}

} // namespace mscharged::runtime
