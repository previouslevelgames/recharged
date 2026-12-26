#pragma once

#include "imgui.h"
#include "ui/text_glow.h"

#include <functional>
#include <initializer_list>
#include <vector>
#include <string>

// Visual building blocks of the launcher: palette, fonts, theme and custom
// widgets. All sizes are design units (dp) converted with Dp().
namespace mscharged::launcher
{
// The launcher's look is the game's own menus': straight, leaning boxes with
// hard black shadows, outlined slanted capitals, and one colour, the game's
// orange, on blue-black surfaces. Green is only for what is live or well,
// sky blue for information. `logo` is the Recharged logo's sky blue, for the
// light around the flare on its ball.
namespace color
{
inline constexpr ImVec4 window{0.043f, 0.055f, 0.094f, 1.0f};      // #0B0E18
inline constexpr ImVec4 sidebar{0.082f, 0.114f, 0.180f, 1.0f};     // #151D2E
inline constexpr ImVec4 bar{0.078f, 0.110f, 0.173f, 1.0f};         // #141C2C, the bottom bar
inline constexpr ImVec4 card{0.071f, 0.098f, 0.161f, 1.0f};        // #121929
inline constexpr ImVec4 card_head{0.094f, 0.129f, 0.208f, 1.0f};   // #182135, a card's title band
inline constexpr ImVec4 card_hover{0.110f, 0.149f, 0.239f, 1.0f};  // #1C263D
inline constexpr ImVec4 field{0.055f, 0.078f, 0.129f, 1.0f};       // #0E1421, what is chosen or typed in
inline constexpr ImVec4 raised{0.133f, 0.173f, 0.251f, 1.0f};      // #222C40, a button that is off or not chosen
inline constexpr ImVec4 line{0.141f, 0.188f, 0.282f, 1.0f};        // #243048, between the window's parts
inline constexpr ImVec4 border{0.173f, 0.220f, 0.322f, 1.0f};      // #2C3852
inline constexpr ImVec4 text{1.000f, 1.000f, 1.000f, 1.0f};        // #FFFFFF
inline constexpr ImVec4 soft{0.663f, 0.706f, 0.780f, 1.0f};        // #A9B4C7, a title's description
inline constexpr ImVec4 muted{0.478f, 0.529f, 0.620f, 1.0f};       // #7A879E
inline constexpr ImVec4 dim{0.392f, 0.443f, 0.541f, 1.0f};         // #64718A
inline constexpr ImVec4 accent{0.941f, 0.612f, 0.000f, 1.0f};      // #F09C00, the game's orange
inline constexpr ImVec4 accent_hi{1.000f, 0.718f, 0.200f, 1.0f};   // #FFB733
inline constexpr ImVec4 accent_dark{0.251f, 0.169f, 0.020f, 1.0f}; // #402B05
inline constexpr ImVec4 ink{0.000f, 0.000f, 0.000f, 1.0f};         // #000000, outlines and shadows
inline constexpr ImVec4 success{0.298f, 0.851f, 0.482f, 1.0f};     // #4CD97B
inline constexpr ImVec4 info{0.227f, 0.690f, 1.000f, 1.0f};        // #3AB0FF
inline constexpr ImVec4 logo{0.302f, 0.741f, 1.000f, 1.0f};        // #4DBDFF
inline constexpr ImVec4 warning{1.000f, 0.722f, 0.302f, 1.0f};     // #FFB84D
inline constexpr ImVec4 danger{1.000f, 0.353f, 0.416f, 1.0f};      // #FF5A6A
inline constexpr ImVec4 discord{0.345f, 0.396f, 0.949f, 1.0f};     // #5865F2, Discord's blurple
} // namespace color

ImU32 Col(const ImVec4& color, float alpha = 1.0f);
ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t);

// Current design-unit scale, set once per frame by the launcher.
void SetUiScale(float ui);
float UiScale();
inline float Dp(float value) { return value * UiScale(); }
inline ImVec2 Dp(float x, float y) { return {x * UiScale(), y * UiScale()}; }

// The menus' font (MenuFont: Arial Bold), which comes in one weight: upright
// for what is read, slanted for what is in capitals (titles and buttons).
struct Fonts
{
    ImFont* caption = nullptr; // 12 px letters
    ImFont* body = nullptr;    // 13 px
    ImFont* label = nullptr;   // 15 px
    ImFont* heading = nullptr; // 17 px
    ImFont* title = nullptr;   // 26 px
    ImFont* display = nullptr; // 64 px, digits only (the set's countdown)
    // Slanted: a group's pages and small buttons, buttons, a card's title, a
    // page's title, Play and the program's name.
    ImFont* small_caps = nullptr; // 12 px
    ImFont* caps = nullptr;       // 14 px
    ImFont* section = nullptr;    // 17 px
    ImFont* page = nullptr;       // 36 px
    ImFont* play = nullptr;       // 32 px
    ImFont* brand = nullptr;      // 30 px
    ImFont* tag = nullptr;        // 10 px, upright
};
// Rasterizes `ttf` at the exact framebuffer pixel size for `font_raster`
// pixels per dp; io.FontGlobalScale maps the glyphs back to window units.
Fonts LoadFonts(const std::string& ttf, float font_raster, float density);
const Fonts& CurrentFonts();
float FontSize(ImFont* font); // in window units, including FontGlobalScale

// Theme for the current scale (call on a fresh style when the scale changes).
void ApplyTheme(float ui);

enum class Icon
{
    None, Play, Disc, Display, Audio, Keyboard, Sliders, Info, Folder, Check, Warning, Error, Refresh, Mouse,
    Gamepad, Copy, Link, Target, Back, GitHub, Download, Flask, Tag, Trophy, Gear, Close, Up, Down, Archive, More,
    Heart, Bug, Layers, Bulb, Code, Person, Pitch, Clipboard, Medal, Chat, Bracket, Podium, Dice, Paint, Lock,
    Stats, Live, Eye, Globe, Nut, Film, Undo, Pin, Discord, Bell, BellOff
};
void DrawIcon(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color);

// How text and icons stand off what is under them, in dp: a black outline
// and a hard black shadow down to the right.
struct Edge
{
    float outline = 0.0f;
    float shadow = 0.0f;
};
inline constexpr Edge kOnAccent{1.0f, 2.0f}; // on an accent box
inline constexpr Edge kShadowed{0.0f, 2.0f}; // on a dark surface
// Letter-spaced text in a slanted font (`size` 0: the font's own).
void DrawCaps(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking,
              Edge edge = {}, float size = 0.0f);
void DrawIconEdged(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color, Edge edge);

// The menus' box: its sides lean to the right, a quarter of its height (the
// top edge ends at max.x, the bottom edge begins at min.x), `lean` when given.
float Lean(float height);
void FillLeaning(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float lean = -1.0f);
void OutlineLeaning(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float thickness, float lean = -1.0f);
// The box with its black shadow, `shadow` dp down to the right.
void LeaningBox(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float shadow, float lean = -1.0f);
// A straight box whose top right corner is cut off (a card's).
void FillCut(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float cut);

// A small leaning bar that tells a state in its colour (what is connected, on
// the air, chosen): 9 x 12 dp. Not `filled`, its outline alone.
void DrawStatus(ImDrawList* draw, ImVec2 center, const ImVec4& color, bool filled = true);
// An icon on its leaning tile (a card's, a dialog's), `size` around `center`.
void DrawIconTile(ImDrawList* draw, ImVec2 center, ImVec2 size, Icon icon, float icon_size, const ImVec4& fill,
                  float alpha = 1.0f);
// A small card at the cursor that leads somewhere: its icon's tile, its title,
// up to two lines about it and a chevron; true when clicked.
bool LinkCard(const char* id, Icon icon, const char* title, const char* text, ImVec2 size);

// Animated 0..1 value bound to an ImGui ID (hover/selection transitions).
float Animate(ImGuiID id, bool target, float speed = 10.0f);

void TextColored(ImFont* font, const ImVec4& color, const char* text);
void TextWrappedColored(ImFont* font, const ImVec4& color, const char* text);
// The glows DrawLabelGlowing draws with (the launcher's, with its renderer),
// or nullptr; they must outlive their use.
void SetTextGlows(ui::TextGlows* glows);
// DrawLabel glowing in `glow` about it (as a mariostrikers.gg title): a
// Gaussian blur through the glows SetTextGlows gave, none without them. The
// glow reaches TextGlowRoom past the text: a clip rectangle about it needs
// that much more.
float TextGlowRoom(ImFont* font);
void DrawLabelGlowing(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, ImU32 glow, const char* text);
void DrawLabel(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text);
void DrawLabelShadowed(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text,
                      float shadow = 2.0f);
ImVec2 TextSize(ImFont* font, const char* text);

// The invisible button under a widget drawn by hand. Unlike ImGui's own
// InvisibleButton (left out of navigation since ImGui 1.91.4) the keyboard
// and gamepads reach it, and ImGui rings it while it has their focus (#147).
// Areas that only show a tooltip keep InvisibleButton.
bool ClickArea(const char* id, ImVec2 size, ImGuiButtonFlags flags = 0);

// An item the keyboard and gamepad focus can be put on: its ID (0 for none)
// and place on the screen.
struct NavTarget
{
    ImGuiID id = 0;
    ImVec2 min, max;
};
// The item drawn last, as a NavTarget.
NavTarget LastNavTarget();

// A page's button in the sidebar, from the window's left edge (`width`
// without its shadow), `height` tall. `pulse`: its icon sends out waves
// (something goes on there).
bool NavItem(const char* label, Icon icon, float width, float height, bool pulse = false);
struct NavPage
{
    const char* label;
    Icon icon;
    bool selected;
};
// A group of pages in the sidebar: its button and, while one of them is
// shown (`open`), their rows under it. Returns 0 for a click on the button, 1
// and up for one on a page, -1 for none. Without pages the button stands
// alone (no chevron); `status`, when given, is the colour of the button's right
// end. `rows`, when given (1 + pages entries), receives the group's
// button, then each page's row (none for pages not drawn while folded).
int NavGroup(const char* label, Icon icon, bool open, const std::vector<NavPage>& pages, float width, float height,
             const ImVec4* status = nullptr, NavTarget* rows = nullptr);
// The height an open NavGroup adds under its button for that many pages.
float NavGroupPagesHeight(std::size_t pages);

// The buttons' labels are drawn in capitals (the menus' slanted ones) and
// shrink to fit `size`.
// The main one: an accent box. `fill`, when given, is another colour for it.
bool PrimaryButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon = Icon::None,
                   const ImVec4* fill = nullptr);
// The other choice: a white frame.
bool SecondaryButton(const char* id, const char* label, ImVec2 size, bool enabled = true,
                     Icon icon = Icon::None);
// A quiet one: the label alone until hovered, for actions next to a primary button.
bool GhostButton(const char* id, const char* label, ImVec2 size, bool enabled = true, Icon icon = Icon::None);
// The three at least `size` big: wider when the label needs it.
struct MinSize
{
    ImVec2 size;
};
bool PrimaryButton(const char* id, const char* label, MinSize size, bool enabled, Icon icon = Icon::None);
bool SecondaryButton(const char* id, const char* label, MinSize size, bool enabled = true, Icon icon = Icon::None);
bool GhostButton(const char* id, const char* label, MinSize size, bool enabled = true, Icon icon = Icon::None);
// A setting that a click changes, in a drop-down's box: its value at the left,
// drawn by `value` (between its two corners), and at the right the action's
// name in a cell of `tint` (none: the accent). As wide as `width`.
bool ValueButton(const char* id, const char* action, float width, bool enabled,
                 const std::function<void(ImDrawList*, ImVec2, ImVec2)>& value, const ImVec4* tint = nullptr);
// The Play page's: the play sign and PLAY in one big box.
bool PlayButton(const char* id, const char* label, ImVec2 size, bool enabled);
// The width a button `height` tall needs for its label and icon.
float ButtonWidth(const char* label, Icon icon, float height);
// Dropdown menu rows (inside a popup), each `width` wide: an action with a
// chevron, and a divider.
bool MenuAction(const char* id, const char* label, float width);
void MenuSeparator(float width);
// A box with a tick in it while `value` is on, kCheckbox dp big. `label`, when
// given, stands after it in `font` (none: the body font) and is clicked with
// it. CheckboxWidth: how wide the two are.
inline constexpr float kCheckbox = 24.0f;
bool Checkbox(const char* id, bool* value, const char* label = nullptr, ImFont* font = nullptr);
float CheckboxWidth(const char* label = nullptr, ImFont* font = nullptr);
bool Segmented(const char* id, int* selected, std::initializer_list<const char*> items, float width);
bool Segmented(const char* id, int* selected, const std::vector<const char*>& items, float width);
// Segments with an icon each; the selected one is filled with its item's tint.
struct SegmentItem
{
    const char* label;
    Icon icon;
    ImVec4 tint;
    bool menu = false; // a small down chevron after the label: the segment opens a menu
};
// Returns true when the selection changed; `pressed` (optional) receives the
// segment clicked this frame, also the selected one, else -1.
bool SegmentedIcons(const char* id, int* selected, const std::vector<SegmentItem>& items, ImVec2 size,
                    int* pressed = nullptr);
// ImGui's combo (EndCombo as usual) with the menus' arrow cell.
bool BeginCombo(const char* id, const char* preview, ImGuiComboFlags flags = 0);
// `zero_label` replaces "0%" (for example "Off"); the value stays within
// `minimum`..`maximum`.
bool PercentSlider(const char* id, int* value, float width, const char* zero_label = nullptr, int minimum = 0,
                   int maximum = 100);
// A slider for a small whole number between a minus and a plus button, with
// `label` (the value, or a word for it) after them; `reversed` shows the
// maximum at the left, for values that grow the other way.
bool StepSlider(const char* id, int* value, int minimum, int maximum, float width, const char* label,
                bool reversed = false);
void Chip(const char* text, const ImVec4& color, Icon icon = Icon::None);
// Small battery gauge (0-100%), coloured by charge, with the percentage after it.
void BatteryIcon(int percent);
void KeyCap(const char* key);
// Clickable keycap; `waiting` shows it pulsing while it waits for a key press.
bool KeyCapButton(const char* id, const char* key, bool waiting);
void DrawChevron(ImDrawList* draw, ImVec2 center, float size, ImU32 color);
void DrawChevronDown(ImDrawList* draw, ImVec2 center, float size, ImU32 color);
// Discord's logo, its official symbol (launcher/discord_symbol.h), about
// `width` wide (three quarters as tall) around `center` in `color`; its eyes
// are holes that show what it sits on. A texture the kit makes once per size
// (sizes snap to a few steps, each drawn pixel for pixel) with the texture
// maker below; nothing without one.
void DrawDiscordMark(ImDrawList* draw, ImVec2 center, float width, ImU32 color);
// How the kit makes the textures of its own pictures (Discord's logo, icons and
// labels' edges): from `rgba`, `width` x `height` pixels in rows top to bottom;
// 0 for none. The launcher sets its renderer's, the game's overlay Aurora's,
// which cannot free one again: without a `freer` icons are drawn as plain
// shapes and nothing has an edge. Setting one (or none) forgets the textures
// the one before made (their owner frees them).
using TextureMaker = ImTextureID (*)(void* context, int width, int height, const unsigned char* rgba);
using TextureFreer = void (*)(void* context, ImTextureID texture);
void SetTextureMaker(TextureMaker maker, void* context, TextureFreer freer = nullptr);
// A button in Discord's colour with its logo, for a link to a Discord server.
// `hero`: the big call to action.
bool DiscordButton(const char* id, const char* label, ImVec2 size, bool hero = false);
// A small flag of a disc region (the disc ID's fourth letter: E USA, P Europe,
// J Japan, K Korea; grey for others), `height` tall and 1.5 times as wide.
// Always shown with the region's name: the flag alone tells nothing to some.
void DrawRegionFlag(ImDrawList* draw, ImVec2 position, float height, char region);

void BeginCard(const char* id, const char* title, const char* subtitle = nullptr, Icon icon = Icon::None,
               float width = 0.0f, const ImVec4& tile = color::accent);
void EndCard();
// Two-column setting rows inside a card: label/description, then control.
bool BeginRows(const char* id);
void Row(const char* label, const char* description = nullptr);
// Rows that belong to the row above them, such as the options its checkbox
// shows: BeginSubRows after the parent row's control, then a Row for each.
// They sit indented on an inset panel, with an accent line from the parent's
// label down beside them.
void BeginSubRows();
void EndSubRows();
void EndRows();
// A card's or a dialog's title in the menus' capitals, at most `width` wide
// (0: what is left of the line).
void SectionTitle(const char* title, const ImVec4& color = color::text, float width = 0.0f);
// A page's title after its two bars, and what the page is under it, `reserve`
// clear of the right edge (for a button there).
void PageHeader(const char* title, const char* description, float reserve = 0.0f);
// The header of an editor opened over a page: a back button in place of the
// bars, with `tooltip`. True when it was pressed.
bool EditorPageHeader(const char* id, const char* title, const char* description, const char* tooltip);
// The header of a page that is one feature, on or off: its checkbox
// with `label` at the title line's right end, `about` as its tooltip.
// True when it was switched.
bool PageHeader(const char* title, const char* description, const char* label, const char* about, const char* id,
                bool* value);
void Spinner(ImVec2 center, float radius, ImU32 color);
// Letter-spaced text (overlines and small headings); `size` 0: the font's own.
void DrawTracked(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking,
                 float size = 0.0f);
float TrackedWidth(ImFont* font, const char* text, float tracking, float size = 0.0f);
} // namespace mscharged::launcher
