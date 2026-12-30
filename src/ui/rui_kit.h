#pragma once

#include "imgui.h"
#include "ui/rui_bracket.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The Recharged UI kit: Recharged's menus in the look of the game's own (its
// pause menu's TV set, the header bar, the plates, its pages' dark title bars
// with orange values, green bars and gold arrow buttons, its big BACK and
// ACCEPT, the hand, its sounds and its MENU IN / MENU OUT timing), with a few
// modern touches (a living grain and interference bar, smooth easing, a TV
// that widens for the pages with more in them, sharp at any size). Pure ImGui
// drawing in the caller's frame; the art is the kit's own, the game's pictures
// (its header bar, its hand) come in as textures the host made from the game.
//
// Everything is laid out in design pixels: those of a 1080-row picture, from
// the TV's middle, y down. A Painter maps them to the screen.
namespace mscharged::ui
{
inline constexpr float kDesignHeight = 1080.0f;
// Design pixels per front end unit (the game's 448-row front end in 1080
// rows, as its own layout scales it).
inline constexpr float kDesignPerUnit = 2.25f;
// The text sizes, in design pixels (a font's whole line: its em is 1 / 1.117
// of it): the title, a plate's label (a lit one kLitPlateScale larger: the
// host makes that font too), a player's name, a row's label and value, the
// small lines (paths, help).
inline constexpr float kTitleSize = 66.0f, kPlateSize = 51.0f, kNameSize = 42.75f, kRowSize = 36.0f,
                       kSmallSize = 26.0f;
inline constexpr float kLitPlateScale = 1.08f;
// The texts' black outline, in text sizes: a tenth of the em.
inline constexpr float kOutlinePerSize = 0.0895f;
// The screen's grain picture: kNoiseSize x kNoiseSize texels (NoiseTexels).
inline constexpr int kNoiseSize = 512;

// The TV set's parts, in design pixels from its middle (the game's
// pausemenu_v3 layout): the frame (its half width: the pause menu's, or a
// wide one for pages with more in them), the screen inside it, the header bar
// on the screen's top, the footer on the frame's lower lip.
inline constexpr float kFrameTop = -468.0f, kFrameBottom = 454.0f;
inline constexpr float kStandardHalfWidth = 468.0f, kWideHalfWidth = 706.0f;
inline constexpr float kBezel = 12.0f; // frame edge to screen, each side (and above it)
inline constexpr float kScreenTop = -456.0f, kScreenBottom = 359.0f;
inline constexpr float kHeaderBottom = -362.0f;
inline constexpr float kTitleY = -410.0f;
inline constexpr float kFooterY = 407.0f;
// The help line's box at the bottom of a list's rows (without a help area).
inline constexpr float kHelpHeight = 96.0f;

// Letters in capitals (Latin, Greek and Cyrillic too: texts::Upper), as the
// game's own labels.
std::string Upper(const char* text);
// `value` a step closer to `target` this frame (the kit's easing: fast at
// first, snapping on in the last half pixel).
void Ease(float& value, float target);

struct Fonts
{
    ImFont* title = nullptr;
    ImFont* plate = nullptr;
    ImFont* name = nullptr;
    ImFont* row = nullptr;
    ImFont* small = nullptr;
};

// The menus' sounds: the game's own, which the host has the game play.
enum class Sound
{
    Hover,  // the lit item changes
    Select, // a plate is pressed
    Back,   // a page goes
    Step,   // a value steps (a bar)
    Switch, // a switch or a choice changes
};

// A part of the screen, in design pixels.
struct Area
{
    float x0, x1, top, bottom;
};

class TextGlows;

// Design pixels on the screen: `s` screen pixels each, from `c` (the TV's
// middle), y down; colours faded by `fade` (0..1); texts' glows as
// mariostrikers.gg's titles' through `glows` (the host's), none without it.
struct Painter
{
    ImDrawList* draw = nullptr;
    float s = 1.0f;
    ImVec2 c{0, 0};
    float fade = 1.0f;
    TextGlows* glows = nullptr;
    float outline = kOutlinePerSize; // the texts' black outline

    ImVec2 At(float x, float y) const;
    ImU32 Col(int r, int g, int b, int a = 255) const;
    void Rect(float x0, float y0, float x1, float y1, ImU32 col, float round = 0.0f) const;
    void Frame(float x0, float y0, float x1, float y1, ImU32 col, float round, float thickness) const;
    void Gradient(float x0, float y0, float x1, float y1, ImU32 top, ImU32 bottom) const;
    // A gradient inside rounded corners (the fill stays within them).
    void RoundGradient(float x0, float y0, float x1, float y1, ImU32 top, ImU32 bottom, float round) const;
    // Text in its black outline (`outline`; `outlined` off: without),
    // its anchor at (x, y): `align` 0 left, 0.5 centred, 1 right; vertically
    // centred.
    void Text(ImFont* font, float size, float x, float y, const char* text, ImU32 fill, float align = 0.5f,
              bool outlined = true) const;
    float TextWidth(ImFont* font, float size, const char* text) const; // in design pixels
    // Text wrapped at `width` design pixels from (x, y) down, outlined; its
    // height.
    float Wrapped(ImFont* font, float size, float x, float y, float width, const char* text, ImU32 fill) const;
    // A player's title there as mariostrikers.gg shows it: in its colour
    // (0xRRGGBB) over its glow (a Gaussian blur), no outline and no shadow.
    void Title(ImFont* font, float size, float x, float y, float width, const char* text, std::uint32_t colour,
               std::optional<std::uint32_t> glow) const;
    // The height Wrapped gives that text (`none` without a font).
    float WrappedHeight(ImFont* font, float size, float width, const char* text, float none = 0.0f) const;
    Painter Faded(float alpha) const { return {draw, s, c, fade * alpha, glows, outline}; }
    // The point of the screen `screen` in design pixels.
    ImVec2 ToDesign(ImVec2 screen) const { return {(screen.x - c.x) / s, (screen.y - c.y) / s}; }
};
// `text` as it fits `width` design pixels at `size`: whole, or its start
// (whole UTF-8 characters) and "...".
std::string FitWidth(const Painter& p, ImFont* font, float size, const char* text, float width);

// How the TV is drawn this frame.
struct TvLook
{
    float half_width = kStandardHalfWidth; // the frame's (it widens for the pages with more in them)
    float elapsed = 0.0f;                  // seconds since it opened: the grain, the bar, the title's shake
    ImTextureID noise = 0;                 // NoiseTexels' picture, or 0 for none
    // The screen's and the frame's bottom edges: the full TV's (the frame's
    // lip under the screen for the footer), or a shorter one (a question).
    float screen_bottom = kScreenBottom;
    float frame_bottom = kFrameBottom;
};

// The frame with its bezel and the screen (an old TV: its colours, grain,
// darker corners, scanlines and the interference bar). `content` fades what
// sits on the screen (scanlines and bar with it).
void DrawTv(const Painter& set, const Painter& content, const TvLook& look);
// The screen's rounded corners, the bezel drawn over them: after what sits
// on the screen.
void DrawScreenMask(const Painter& set, float half_width, float screen_bottom);
// The screen's grain: kNoiseSize x kNoiseSize RGBA texels, made once.
std::vector<unsigned char> NoiseTexels();
// The header bar on the screen's top: the game's picture (`header`, its four
// corners on the screen: top left, top right, bottom right, bottom left), its
// edges drawn on to the sides of a wider screen; without it one drawn alike.
void DrawHeader(const Painter& content, float half_width, ImTextureID header, const ImVec2* corners);
// The title as the game layers it: the text, a larger ghost and a smaller
// one, each shaking by a front end unit in the game's 0.574 s loop.
void DrawTitle(const Painter& content, ImFont* font, const char* title, float elapsed);
// The players' input for a page this frame (the host reads ImGui's).
struct Input
{
    ImVec2 pointer{-1000.0f, -1000.0f}; // the mouse, in screen pixels
    bool pointer_shown = false;          // it moved since the page opened: the hand shows, items light under it
    bool pointer_moved = false;          // this frame
    bool click = false;                  // its button pressed this frame
    bool held = false;                   // its button down
    float wheel = 0.0f;                  // its wheel, in notches (up positive)
    bool up = false, down = false, left = false, right = false; // the D-pad, the stick, the arrows (repeating)
    bool accept = false; // A, Return, Space
    bool back = false;   // B, Escape, Backspace, the right button
    bool resume = false; // the game's pause button (1, the keyboard's Z)
    bool previous = false, next = false; // -, +, Q, E: the category beside
    bool repeat = false; // left or right held long enough to repeat (a slider's change is live)
    // While a page takes text (PageTakesText): what the keyboard typed this
    // frame (UTF-8), and Backspace (repeating), which then erases instead of
    // going back. Space, Q, E, Tab and - type there too.
    std::string typed;
    bool erase = false;
};

// What a page shows starts under the header, at kContentTop.
inline constexpr float kContentTop = kHeaderBottom + 16.0f;
// A plate as the pause menu's buttons (the game's list_back plate): its
// label centred at `mid`, `half` design pixels to each side; lit, it grows and
// turns solid with a light edge, as the game's "over".
void DrawPlate(const Painter& content, ImFont* font, float half, float mid, const char* label, bool lit);

// The footer on the frame's lower lip, as the game's pages have it: big
// words with their arrows, "< BACK" at the left and the page's way on
// ("RESUME >", "CLOSE >") at the right.
struct FooterButton
{
    const char* label = ""; // "BACK", "RESUME", "CLOSE"
    bool right = false;     // at the right, its arrow after it; else at the left, its arrow before it
};
// Draws `count` of them; the one under the hand (`pointer`, if shown) is lit
// and its index returned (-1 for none), for a click to press it.
int DrawFooter(const Painter& set, const Fonts& fonts, float half_width, const FooterButton* buttons, int count,
               ImVec2 pointer, bool pointer_shown,
               float* right_x0 = nullptr);
// A plate at the footer's right end, in the way on's place (a page's own
// button, List::FooterPlate); greyed when it does nothing.
struct FooterPlate
{
    std::string label;
    bool lit = false, enabled = true;
};
void DrawFooterPlate(const Painter& set, const Fonts& fonts, float half_width, const FooterPlate& plate);

// A page's categories in a column at its left (retail plates): `selected` is
// the one shown, with a gold edge; the hand lights the one it is over (- and
// + switch them too). The category clicked, or -1; the column's height in
// `height`.
int DrawCategories(const Painter& content, const Fonts& fonts, const Input& input, Area area,
                   const std::vector<std::string>& names, int selected, const std::function<void(Sound)>& sound,
                   float* height = nullptr);

// A line's colour by what it says (the overlay's tones).
// What a controller is drawn as (List::DeviceRow).
enum class DeviceIcon
{
    Keyboard, // keyboard & mouse
    Remote,   // a Wii Remote
    Nunchuk,  // a Wii Remote with its Nunchuk
    Gamepad,
    None,     // nobody plays (OFF)
};
enum class Tone
{
    Neutral, // light grey
    Good,    // green: free to play, won, ready
    Busy,    // the game's orange: in a set, waiting
    Away,    // dim: offline
    Bad,     // red: lost, failed
    Solo,    // yellow-orange: playing offline
    Ranked,  // bright red: in a ranked match
    Private, // strong orange: in a private match
    Party,   // blue: in a party
};
// A person's picture: their image (a circle), else their initials on a
// colour picked by `tint`; the dot of their presence; their country.
// One of List::Gauges: a stick (round, a real Nunchuk's octagonal gate, or as
// its controller reports it) or a trigger.
struct Gauge
{
    bool trigger = false;
    bool octagon = false;
    float x = 0.0f, y = 0.0f;         // a stick's dot: -1..1, y down
    float inner = 0.0f, outer = 1.0f; // a round stick's dead zones, fractions of its travel
    float dead = 0.0f;                // an octagon's dead band along each axis, a fraction of the gate
    float pushed = 0.0f;              // a stick: how far it counts (0..1); a trigger: its travel
    float press = 0.5f;               // a trigger: where it presses (0..1)
    bool on = false;                  // a trigger: pressed
    // A stick as its controller reports it (STICK CALIBRATION), in the square
    // of its two axes: where it rests, and from there its edge in evenly
    // spread directions, the first to the right, then clockwise (0: not known).
    bool raw = false;
    float rest_x = 0.0f, rest_y = 0.0f;
    std::vector<float> edge;
    std::string name, state;          // the two lines under it
};

struct Person
{
    ImTextureID image = 0;
    std::string initials;
    std::int64_t tint = 0;
    int presence = -1;   // -1 none, 0 free, 1 busy, 2 offline
    std::string country; // its code (CH, DE, GB-ENG; overlay/flags.h), empty for none
    // The country's flag: the flags' atlas and its cell there (none: the
    // letters alone).
    ImTextureID flag = 0;
    ImVec2 flag_uv0{}, flag_uv1{};
};
// The picture in a circle of `radius` design pixels around (cx, cy).
void DrawPerson(const Painter& content, ImFont* initials_font, float cx, float cy, float radius, const Person& person);
// A person's country: its flag, else its two letters in a small outlined
// box, `height` design pixels tall, its left edge at x, centred on y; its
// width (0 without one).
float DrawCountry(const Painter& content, ImFont* font, float x, float y, float height, const Person& person);
// The party bar (2v2) in the footer, its right edge at `right`: each member's
// picture (the leader's with a crown), then a free place with `free_text`
// ("HOLD + TO JOIN") when there is one; `hold` (0-1) fills a ring around the
// place being joined (or the member `hold_member` leaving). The member under
// the pointer (an index of `members`), -1 for none.
struct PartyBarMember
{
    Person person;
    bool leader = false;
};
int DrawPartyBar(const Painter& set, const Fonts& fonts, float right, const std::vector<PartyBarMember>& members,
                 const char* free_text, float hold, int hold_member, ImVec2 pointer, bool pointer_shown);

// A rank's icon (a cell of overlay/ranks' atlas; -1 draws nothing), `height`
// design pixels tall whatever its shape, its tier's glow past that: its
// anchor at x (`align` 0 its left end, 0.5 its middle, 1 its right end),
// centred on y.
void DrawRankIcon(const Painter& content, ImTextureID atlas, int cell, float x, float y, float height,
                  float align = 0.5f);
// The picture before an ELO: three bars, a star in the middle one, in the
// mode's colour; its left end at x, `height` design pixels tall on `bottom`.
// `ground`: what is behind it (the star).
void DrawStatsIcon(const Painter& content, float x, float bottom, float height, ImU32 ground);
// A party leader's crown, gold in a dark line: three points on a band, its
// band's middle at (x, base), `half` to each side, `height` tall.
void DrawCrown(const Painter& content, float x, float base, float half, float height);

// A leaderboard's row: the place (the first three in gold, silver and
// bronze; 0: none), the player's name (with `person`, their flag), the rank's
// icon (overlay::RankCell in the ranks' atlas `ranks`) or, without one, the
// `record` as a small line, and the points.
struct BoardEntry
{
    int place = 0;
    std::string name, record, points;
    bool you = false; // the player's own
    ImTextureID ranks = 0;
    int rank_cell = -1;
    std::optional<Person> person;
};
// The player's own row on the frame's lower lip, its columns where the
// list's rows have them, from x0 (or the BACK button's end) to x1.
void DrawBoardFooter(const Painter& set, const Fonts& fonts, float half_width, float x0, float x1,
                     const BoardEntry& entry, const char* back);

// What a list remembers between frames (the page keeps it).
struct ListState
{
    int lit = 0;              // the lit item (of those that can be lit)
    float scroll = 0.0f;      // design pixels scrolled
    float target = 0.0f;      // where scrolling goes
    int count = 0;            // items last frame
    // Above List::KeepLitBelow last frame: the items (-1: no frame yet) and
    // the content's height.
    int above = -1;
    float above_height = 0.0f;
    float height = 0.0f;      // content height last frame
    // The lit item is to come into view (the D-pad moved it, the page
    // opened), and its place this frame (content pixels).
    bool reveal = true;
    float lit_top = 0.0f, lit_bottom = 0.0f;
    bool help = false;    // last frame had help lines
    bool entered = false; // the page has run a frame (no sound for its first lit item)
    // The scroll rail: an arrow held (-1 up, 1 down) since `since` (seconds,
    // ImGui's clock), the thumb dragged from `drag` (its grip, design pixels).
    int hold = 0;
    double since = 0.0;
    bool dragging = false;
    float drag = 0.0f;
    // A bracket's sideways scroll (design pixels), where it goes, and its
    // drag by the hand (from `drag_x`, the bracket's point under it).
    float scroll_x = 0.0f, target_x = 0.0f;
    bool dragging_x = false;
    float drag_x = 0.0f;
    // This frame's own row for the footer (List::OwnBoardRow), and where the
    // list's rows are.
    std::optional<BoardEntry> own;
    float own_x0 = 0.0f, own_x1 = 0.0f;
    // A grid's tiles last frame (List::Grid; 0 columns: none) and the one lit
    // last: the footer's plate goes back up to it.
    int columns = 0, tiles = 0, tile = 0;
    // This frame's own plate for the footer (List::FooterPlate).
    std::optional<FooterPlate> plate;
};

struct DraftCardPaint; // ui/draft_card.h
struct DraftTeam;      // ui/draft_card.h

// A page's items on the TV's screen, immediate mode, top to bottom: section
// captions, plates and rows with a value (bars with their arrow buttons, a
// switch, a choice). One item is lit (the D-pad moves it; the hand lights
// what it is over); A, a click or Return presses it; left and right (or the
// arrow buttons) change its value. The lit item's help shows in `help` (else
// at the bottom of the rows' area, kept free while any item has help). It
// scrolls to keep the lit item in view, with the wheel and with its rail (for
// the hand).
class List
{
public:
    List(const Painter& content, const Fonts& fonts, const Input& input, ListState& state,
         std::function<void(Sound)> sound, Area rows, std::optional<Area> help = std::nullopt);
    ~List();
    List(const List&) = delete;
    List& operator=(const List&) = delete;

    void Caption(const char* text);
    // After items and notes that come and go: while an item below them is
    // lit, it stays lit and where it is on the screen.
    void KeepLitBelow();
    // A line of text (wrapped), not lit.
    void Note(const char* text);
    // The next item sits at the bottom of the list's part of the screen while
    // the items above it leave room (else it follows them): a page's
    // secondary setting under its buttons.
    void ToBottom() { bottom_ = true; }
    // A plate: true when pressed. `about`: its help line; `value`: a short
    // fact at its right end ("3 online", the rules it plays by), `ticked`
    // with the official rules' badge after it.
    bool Plate(const char* label, const char* about = nullptr, bool enabled = true, const char* value = nullptr,
               bool ticked = false);
    // A row whose value is text, pressed as a plate (a page beside).
    bool Row(const char* label, const char* value, const char* about = nullptr);
    // One of a list to pick from (a song): its name as it is, cut when too
    // long, a tick at its right end when it is the `chosen` one. True when
    // pressed.
    bool Pick(const char* label, bool chosen, const char* about = nullptr);
    // A line the keyboard types into: its label at the left, `text` in a box
    // at the right (`placeholder` greyed while it is empty), the caret while
    // lit. What is typed (Input::typed, erase) goes in wherever the lit item
    // is, and lights it; at most `max` characters. True when Return is
    // pressed on it.
    bool TextField(const char* label, std::string& text, const char* placeholder, std::size_t max);
    // A value in `bars` bars from `min` to `max` in `step`s, shown as `text`;
    // the new value when changed.
    std::optional<int> Bars(const char* label, int value, int min, int max, int step, int bars, const char* text,
                            const char* about = nullptr);
    // `off_text` and `on_text`: its two choices (none: OFF and ON).
    std::optional<bool> Switch(const char* label, bool on, const char* about = nullptr, const char* off_text = nullptr,
                               const char* on_text = nullptr);
    std::optional<int> Choice(const char* label, const std::vector<std::string>& choices, int index,
                              const char* about = nullptr);
    // A value stepped through with the arrow buttons (or left and right; A
    // steps on): -1 or +1 when stepped. `ticked`: with the official rules'
    // badge after it.
    std::optional<int> Cycle(const char* label, const char* value, const char* about = nullptr,
                             bool ticked = false);
    // A player in a list: their picture, name and flag, a status line in its
    // tone, a tag at the right ("EU"); true when pressed (their page).
    bool PlayerRow(const Person& person, const char* name, const char* status, Tone tone, const char* tag = nullptr,
                   const char* about = nullptr);
    // A game that can be watched (WATCH LIVE, REPLAYS).
    struct LiveSide
    {
        Person person;            // its flag
        std::string name;
        ImTextureID captain = 0;  // heads from the player's disc; 0: none
        std::vector<ImTextureID> sidekicks;
    };
    struct LiveGame
    {
        std::string kind;         // RANKED or the tournament, and the series; a replay's date
        bool tournament = false;
        std::string watching;     // how many watch it; Training for a replay
        bool full = false;        // no seat is free: dim, not pressed
        LiveSide home, away;
        std::string score, under; // the score, and the line under it
    };
    // Its row: what it is and how many watch above, the sides around the
    // score. True when pressed.
    bool LiveRow(const LiveGame& game, const char* about = nullptr);
    // The same at the top of a game's own page, `facts` along its bottom
    // (where, by which rules; empty: none). Not lit.
    void LiveHead(const LiveGame& game, const std::string& facts);
    // A dark panel across the list for a page's own drawing (a replay's match
    // stats), `height` tall: lit as a row, so the D-pad scrolls to it, but
    // nothing to press. Not `shown` while it is out of view.
    struct Panel
    {
        const Painter& p;
        const Fonts& fonts;
        float x0, x1, top, bottom;
        bool shown;
    };
    Panel Block(float height);
    // The same without the panel, for a page's own line: never lit.
    Panel Strip(float height);
    // A page's tiles for its own drawing, `count` of them in `columns` across
    // the list, each `height` tall: the D-pad goes between them, and past
    // the last row to the footer's plate. `pressed`: by A or a click.
    struct Cell
    {
        float x0, x1, top, bottom;
        bool lit, pressed;
    };
    std::vector<Cell> Grid(int count, int columns, float height);
    // The page's button in the footer, in the way on's place (the wide TV's;
    // DrawFooterPlate): true when pressed.
    bool FooterPlate(const char* label, bool enabled);
    // A controller (PLAYERS): its picture (dim when `tone` is Away), `title`
    // and a status line under it in its tone, its battery at the right
    // (percent; -1: none); `chosen`: a picker's current one (a tick); `opens`:
    // a page beside (a chevron). True when pressed.
    bool DeviceRow(DeviceIcon icon, const char* title, const char* status, Tone tone, int battery, bool chosen,
                   bool opens, const char* about = nullptr);
    // A gamepad's sticks and triggers as they are now, side by side (the
    // GAMEPAD page's test). Not lit.
    void Gauges(const std::vector<Gauge>& gauges);
    // A line of a card in its own colour (0xRRGGBB) and with a glow about it
    // (none: none) instead of the card's colours.
    struct LineLook
    {
        std::size_t line = 0;
        std::uint32_t colour = 0;
        std::optional<std::uint32_t> glow;
    };
    // The player's rank of the season on mariostrikers.gg: a box at the
    // card's right (1V1 and the rank's icon, its name, the ELO).
    struct CardRank
    {
        std::string rank; // in capitals
        std::string elo;  // the number; empty for none
        // The ranks' atlas (0: none), and the rank's cell there
        // (overlay::RankCell; -1: no icon).
        ImTextureID icon = 0;
        int cell = -1;
        std::string one_v_one;
    };
    // A strip along a card's bottom, for the player's own: a level's icon,
    // name and count, its label at the right. The season reward level
    // ("DIAMOND" in its tier's colour, "5/5 WINS" or "0/5 MATCHES PLAYED")
    // and the XP level under it ("14", "150/350 XP").
    struct CardStrip
    {
        std::string label, name, count;
        std::uint32_t colour = 0xFFFFFF; // the name's (0xRRGGBB)
        // Its icon's cell in the ranks' atlas, or the XP level's own icon.
        ImTextureID icon = 0;
        int cell = -1;
        bool xp = false;
        float fill = 0.0f; // the XP level's: how far it is, along the strip's bottom
    };
    // A card at the top of a page: a big picture, a small orange line, the
    // title, and lines under it (`look` one of them); with `won`/`lost` of
    // `games` (best of) the series as pips; with `rank` the player's rank;
    // `strips` along its bottom. Not lit.
    void Card(const Person* person, const char* kicker, const char* title, const std::vector<std::string>& lines,
              Tone tone = Tone::Neutral, int games = 0, int won = 0, int lost = 0,
              const std::optional<LineLook>& look = std::nullopt, const CardRank* rank = nullptr,
              const std::vector<CardStrip>& strips = {});
    // The player's XP level as a panel across the list: the level, how far
    // it is as a bar, and what their last RANKED match gave. Not lit.
    struct XpLevel
    {
        std::string label, level, count; // "XP LEVEL", "14", "150/350 XP"
        // The bar's filled part (0 to 1), and where in it the last match's
        // begins.
        float fill = 0.0f, from = 0.0f;
        std::string gained;   // "+460 XP"; empty: none
        std::string level_up; // "LEVEL UP!"; empty: none
        // The title it unlocked, in its look; empty: none.
        std::string title_label, title;
        std::uint32_t title_colour = 0;
        std::optional<std::uint32_t> title_glow;
        std::vector<std::string> lines; // small, under the bar
    };
    void XpPanel(const XpLevel& xp);
    // A plate whose label is a title in its look on mariostrikers.gg (its
    // colour 0xRRGGBB, its glow), `value` at its right end: true when pressed.
    bool TitlePlate(const char* label, std::uint32_t colour, std::optional<std::uint32_t> glow, bool enabled,
                    const char* value);
    // The season in a plate's place, without one: its `logo` at the left (its
    // name as one without a picture), at the right `ends` and the time left,
    // each number (first) with its unit (second). An empty name keeps the
    // place free. `small`: less tall, for a page with a Ranked Rush's too.
    void SeasonLine(const std::string& name, ImTextureID logo, const char* ends,
                    const std::vector<std::pair<std::string, std::string>>& left, bool small = false);
    // A Ranked Rush as the season, a little taller: its `logo` at the left
    // (kRushLogoAspect; its name as one without a picture), at the right
    // `label` and the time `left` (as SeasonLine's), and under them `detail`
    // (the player's place in it; empty: none). `small`: less tall, for a page
    // with the season's too.
    void RushLine(const std::string& name, ImTextureID logo, const char* label,
                  const std::vector<std::pair<std::string, std::string>>& left, const std::string& detail,
                  bool small = false);
    // A bracket (LayOutBracket): the winners' section under `winners`, the
    // losers' under `losers`, wider than the screen scrolled sideways by left
    // and right, its arrow buttons or the hand's drag; the player's set
    // comes into view when the page opens. Not lit.
    // `picked`: the id of the set whose games are listed (its card framed).
    // The set whose card the hand pressed (one with games), by its index.
    std::optional<std::size_t> Bracket(const std::vector<BracketSet>& sets, const std::string& picked,
                                       const char* winners, const char* losers);
    // A leaderboard's row, ten of them on the screen; the player's own with
    // a gold edge.
    void BoardRow(const BoardEntry& entry);
    // A player's card of DOMINATION DRAFT (ui/draft_card.h: PaintDraftCard)
    // across the list, as tall as the game's rows are for their width. Not
    // lit.
    void DraftCard(const DraftCardPaint& card);
    // A team's header over its cards (DOMINATION DRAFT of two parties): its
    // name on a plate of its kit's colour, its side at the right.
    void TeamHeader(const DraftTeam& team);
    // A row of DOMINATION DRAFT's search still to come, in a card's place:
    // its empty picture and `text` ("Searching…"), dim, breathing. Not lit.
    void DraftSlot(const char* text, bool compact = false);
    // The player's own row in the footer, beside BACK (DrawBoardFooter).
    void OwnBoardRow(BoardEntry entry);
    // A ready check's head: `kicker` (the kind of set), `title` and `line`
    // beside the person's picture; at the right the time left (`clock`,
    // `clock_label` above it, none once it ended) and along its bottom a bar
    // of the part of its time left (`left`, 0-1). Not lit.
    void ReadyHead(const Person* person, const char* kicker, const char* title, const char* line,
                   const char* clock_label, const char* clock, float left);
    // A computer's player in a ready check: picture (none: none), name, a
    // small `note` after it, at the right a slanted tag in `tone` ("READY");
    // `you` framed; `top`: the starter's side (a blue edge at its left, the
    // other side's red). Not lit.
    void ReadyRow(const Person* person, const char* name, const char* note, const char* tag, Tone tone, bool you,
                  bool top);
    // The VS between two sides. Not lit.
    void Versus(const char* text);
    // Two plates side by side (no `second`: one, as Plate): 1 or 2 when
    // pressed, else 0. Left and right go between them.
    int PlatePair(const char* first, const char* second);
    // A slanted banner across the list in `tone` (how something ended). Not lit.
    void Banner(const char* text, Tone tone);
    // Whether the hand is over an item that can be pressed (for its A).
    bool PointerOverItem() const { return pointerOver_; }

private:
    struct Slot
    {
        float top, bottom; // on the screen, design pixels
        bool lit, hovered;
        int index;
    };
    // `spaced`: as the page's first item, a gap under the title strip above it.
    Slot Place(float height, bool litable, bool spaced = true);
    // A caption's text and rule on the line at `y` (Caption, the bracket's sections).
    void CaptionAt(float y, const char* text);
    // The D-pad on a page with a grid (ListState::columns).
    void MoveInGrid();
    // The hand over the slot lights it (`slot.lit` follows).
    void LightUnderPointer(Slot& slot);
    // A row with a value: placed, lit under the hand, its bar and label
    // drawn, its help kept; its slot.
    Slot ValueRow(const char* label, const char* about);
    void RowBar(const Slot& slot, const char* label);
    // A game's bar and what is on it (LiveRow, LiveHead).
    void LiveFacts(const Slot& slot, const LiveGame& game);
    void Help(const char* about, bool lit);
    // Pressed: A on the lit item (`right` too: a page beside), or a click on it.
    bool Pressed(const Slot& slot, bool right);
    // The "›" at a row's right, white while lit.
    void Chevron(float mid, bool lit);
    void Tick(float mid);
    void Play(Sound sound) const
    {
        if (sound_) sound_(sound);
    }
    // The scroll rail at the right while the items are more than the screen
    // shows: arrow buttons (held, they keep going), a track that pages, a
    // thumb to drag.
    void Rail(float view);
    // A choice's button (a switch's, a choice's), its text centred; true when
    // the hand clicks it.
    bool Pill(const Slot& slot, float x0, float x1, const char* text, bool chosen);
    // An arrow button (the game's gold one; silver when it does nothing);
    // true when the hand clicks it.
    bool Arrow(const Slot& slot, float x, bool right, bool enabled);

    Painter p_;
    const Fonts& fonts_;
    const Input& in_;
    ListState& state_;
    std::function<void(Sound)> sound_;
    Area rows_;
    std::optional<Area> help_area_;
    float listBottom_;
    float y_ = 0.0f; // content pixels
    int index_ = 0;
    // Content pixels: where the last item that can be lit ends; around the
    // lit item (while it comes into view), where what is above it begins and
    // where the next item begins (-1: none, the end).
    float litableEnd_ = 0.0f;
    float litAbove_ = 0.0f;
    float litBelow_ = -1.0f;
    bool litPlaced_ = false;
    std::string help_; // the lit item's (a copy: the page's texts may be its own)
    bool bottom_ = false; // ToBottom: the next item placed goes to the bottom
    bool rail_ = false;
    float railX0_ = 0.0f;
    bool anyHelp_ = false;
    bool pointerOver_ = false;
    bool clipped_ = false;
};
} // namespace mscharged::ui
