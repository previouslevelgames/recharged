#pragma once

#include "imgui.h"
#include "ui/text_glow.h"

#include <initializer_list>
#include <vector>
#include <string>

// Visual building blocks of the launcher: palette, fonts, theme and custom
// widgets. All sizes are design units (dp) converted with Dp().
namespace mscharged::launcher
{
// The 1.0 releases' palette: blue-black surfaces, green controls with a lime
// highlight and dark green ink on them, sky blue for information. `logo` is
// the Recharged logo's sky blue, for the light around the flare on its ball.
namespace color
{
inline constexpr ImVec4 window{0.039f, 0.055f, 0.090f, 1.0f};      // #0A0E17
inline constexpr ImVec4 sidebar{0.051f, 0.071f, 0.118f, 1.0f};     // #0D121E
inline constexpr ImVec4 card{0.071f, 0.098f, 0.161f, 1.0f};        // #121929
inline constexpr ImVec4 card_hover{0.090f, 0.125f, 0.200f, 1.0f};  // #172033
inline constexpr ImVec4 field{0.094f, 0.129f, 0.208f, 1.0f};       // #182135
inline constexpr ImVec4 border{0.141f, 0.188f, 0.282f, 1.0f};      // #243048
inline constexpr ImVec4 text{0.918f, 0.941f, 0.980f, 1.0f};        // #EAF0FA
inline constexpr ImVec4 muted{0.545f, 0.592f, 0.690f, 1.0f};       // #8B97B0
inline constexpr ImVec4 dim{0.369f, 0.416f, 0.514f, 1.0f};         // #5E6A83
inline constexpr ImVec4 accent{0.298f, 0.941f, 0.478f, 1.0f};      // #4CF07A
inline constexpr ImVec4 accent_hi{0.714f, 1.000f, 0.169f, 1.0f};   // #B6FF2B
inline constexpr ImVec4 accent_dark{0.039f, 0.196f, 0.086f, 1.0f}; // #0A3216
inline constexpr ImVec4 accent_ink{0.024f, 0.129f, 0.059f, 1.0f};  // #06210F, text on the accent
inline constexpr ImVec4 success{0.298f, 0.941f, 0.478f, 1.0f};     // #4CF07A, the accent
inline constexpr ImVec4 info{0.227f, 0.690f, 1.000f, 1.0f};        // #3AB0FF
inline constexpr ImVec4 logo{0.302f, 0.741f, 1.000f, 1.0f};        // #4DBDFF
inline constexpr ImVec4 warning{1.000f, 0.706f, 0.263f, 1.0f};     // #FFB443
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

struct Fonts
{
    ImFont* caption = nullptr;  // 13 dp
    ImFont* body = nullptr;     // 15 dp
    ImFont* label = nullptr;    // 16.5 dp
    ImFont* heading = nullptr;  // 20 dp
    ImFont* title = nullptr;    // 30 dp
    ImFont* button = nullptr;   // 22 dp
    ImFont* overline = nullptr; // 21 dp
    ImFont* display = nullptr;  // 72 dp, digits only (the set's countdown)
};
// Rasterizes Roboto at the exact framebuffer pixel size for `font_raster`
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
    Stats, Live, Eye
};
void DrawIcon(ImDrawList* draw, Icon icon, ImVec2 center, float size, ImU32 color);

// Animated 0..1 value bound to an ImGui ID (hover/selection transitions).
float Animate(ImGuiID id, bool target, float speed = 10.0f);

void TextColored(ImFont* font, const ImVec4& color, const char* text);
void TextWrappedColored(ImFont* font, const ImVec4& color, const char* text);
// The glows DrawLabelGlowing draws with (the launcher's, with its renderer),
// or nullptr; they must outlive their use.
void SetTextGlows(ui::TextGlows* glows);
// DrawLabel glowing in `glow` about it (as a mariostrikers.gg title): a
// Gaussian blur through the glows SetTextGlows gave, or rings of the text
// without them.
void DrawLabelGlowing(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, ImU32 glow, const char* text);
void DrawLabel(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text);
void DrawLabelShadowed(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text,
                      float shadow = 2.0f);
ImVec2 TextSize(ImFont* font, const char* text);

// Rounded rectangle with a vertical or horizontal two-colour gradient.
void FillGradient(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 top_left, ImU32 bottom_right,
                  float rounding, bool horizontal);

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

// height 0: the usual row (44 dp).
bool NavItem(const char* label, Icon icon, bool selected, float width, float height = 0.0f);
struct NavPage
{
    const char* label;
    Icon icon;
    bool selected;
};
// A sidebar group of pages, open while one of them is shown: its row, and a
// raised panel with the pages under it. Returns 0 for a click on the group's
// row, 1 and up for one on a page, -1 for none. row_height 0: the usual row
// (44 dp), as NavItem. Without pages the row stands alone (no chevron);
// `status`, when given, is a dot in that colour after the label; `pulse`
// sends rings out of it, as a live connection's. `rows`, when given (1 +
// pages entries), receives the group's row, then each page's (none for pages
// not drawn while the panel is folded).
int NavGroup(const char* label, Icon icon, bool open, const std::vector<NavPage>& pages, float width,
             float row_height = 0.0f, const ImVec4* status = nullptr, bool pulse = false,
             NavTarget* rows = nullptr);
// The height an open NavGroup adds under its row for that many pages.
float NavGroupPagesHeight(std::size_t pages);
bool PrimaryButton(const char* id, const char* label, ImVec2 size, bool enabled, Icon icon = Icon::None,
                   bool glow = false);
bool SecondaryButton(const char* id, const char* label, ImVec2 size, bool enabled = true,
                     Icon icon = Icon::None);
// Primary button with an attached segment on its right (an options gear). The
// segment stays usable while the button is disabled; `open` highlights it while
// its menu is shown and `marked` puts a dot on it (an option is on).
struct SplitSegment
{
    float width;
    Icon icon;
    bool open;
    bool marked;
};
struct SplitPress
{
    bool button = false;
    bool segment = false;
    bool button_hovered = false;
    bool segment_hovered = false;
};
SplitPress SplitPrimaryButton(const char* id, const char* label, ImVec2 size, const SplitSegment& segment,
                              bool enabled, Icon icon = Icon::None, bool glow = false);
// Dropdown menu rows (inside a popup), each `width` wide: an action with a
// chevron, and a divider.
bool MenuAction(const char* id, const char* label, float width);
void MenuSeparator(float width);
// Text button without a frame until hovered, for quiet actions next to a primary button.
bool GhostButton(const char* id, const char* label, ImVec2 size, bool enabled = true, Icon icon = Icon::None);
bool Toggle(const char* id, bool* value);
bool Segmented(const char* id, int* selected, std::initializer_list<const char*> items, float width);
bool Segmented(const char* id, int* selected, const std::vector<const char*>& items, float width);
// Segments with an icon each; the selected one takes its item's tint. `glass`
// draws a translucent track for use over artwork.
struct SegmentItem
{
    const char* label;
    Icon icon;
    ImVec4 tint;
    bool menu = false; // a small down chevron after the label: the segment opens a menu
};
// Returns true when the selection changed; `pressed` (optional) receives the
// segment clicked this frame, also the selected one, else -1.
bool SegmentedIcons(const char* id, int* selected, std::initializer_list<SegmentItem> items, ImVec2 size, bool glass,
                    int* pressed = nullptr);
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
// Clickable keycaps of keys pressed together ("Ctrl + Shift + F12"), one
// button; `waiting` shows them pulsing while they wait for key presses.
bool KeyComboButton(const char* id, const std::vector<std::string>& keys, bool waiting);
void DrawChevron(ImDrawList* draw, ImVec2 center, float size, ImU32 color);
void DrawChevronDown(ImDrawList* draw, ImVec2 center, float size, ImU32 color);
// Discord's logo, its official symbol (launcher/discord_symbol.h), about
// `width` wide (three quarters as tall) around `center` in `color`; its eyes
// are holes that show what it sits on. A texture the kit makes once per size
// (sizes snap to a few steps, each drawn pixel for pixel) with the texture
// maker below; nothing without one.
void DrawDiscordMark(ImDrawList* draw, ImVec2 center, float width, ImU32 color);
// How the kit makes the textures of its own pictures (Discord's logo): from
// `rgba`, `width` x `height` pixels in rows top to bottom; 0 for none. The
// launcher sets its renderer's, the game's overlay Aurora's. Setting one (or
// none) forgets the textures the one before made (their owner frees them).
using TextureMaker = ImTextureID (*)(void* context, int width, int height, const unsigned char* rgba);
void SetTextureMaker(TextureMaker maker, void* context);
// A button in Discord's colour with its logo, for a link to a Discord server.
// `hero`: the big call to action, a pill with a bold label and a glow.
bool DiscordButton(const char* id, const char* label, ImVec2 size, bool hero = false);
// A small flag of a disc region (the disc ID's fourth letter: E USA, P Europe,
// J Japan, K Korea; grey for others), `height` tall and 1.5 times as wide.
// Always shown with the region's name: the flag alone tells nothing to some.
void DrawRegionFlag(ImDrawList* draw, ImVec2 position, float height, char region);

void BeginCard(const char* id, const char* title, const char* subtitle = nullptr, Icon icon = Icon::None,
               float width = 0.0f);
void EndCard();
// Two-column setting rows inside a card: label/description, then control.
bool BeginRows(const char* id);
void Row(const char* label, const char* description = nullptr);
// Rows that belong to the row above them, such as the options its switch
// shows: BeginSubRows after the parent row's control, then a Row for each.
// They sit indented on an inset panel, with an accent line from the parent's
// label down beside them.
void BeginSubRows();
void EndSubRows();
void EndRows();
void PageHeader(const char* title, const char* description);
// The header of a page that is one feature, on or off: its switch at the
// title line's right end with `label` beside it, `about` as their tooltip.
// True when it was switched.
bool PageHeader(const char* title, const char* description, const char* label, const char* about, const char* id,
                bool* value);
void Spinner(ImVec2 center, float radius, ImU32 color);
// Letter-spaced text (overlines and small headings).
void DrawTracked(ImDrawList* draw, ImFont* font, ImVec2 position, ImU32 color, const char* text, float tracking);
float TrackedWidth(ImFont* font, const char* text, float tracking);
} // namespace mscharged::launcher
