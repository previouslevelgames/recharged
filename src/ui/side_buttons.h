#pragma once

#include "runtime/fps_overlay_layout.h"

#include <imgui.h>

#include <vector>

// The buttons at the left edge of the game's main menu (WATCH LIVE,
// REPLAYS, COMMUNITY): the launcher's sidebar buttons in the orange of the menus'
// title bar, streaked and grained like it. Drawn with ImGui in the caller's
// frame; the picture is the kit's own.
namespace mscharged::ui
{
// A button's surface: kSideButtonWidth x kSideButtonHeight RGBA texels, made
// once.
inline constexpr int kSideButtonWidth = 640, kSideButtonHeight = 104;
std::vector<unsigned char> SideButtonTexels();

enum class SideButtonIcon
{
    Live,
    Replays,
    Discord,
};

struct SideButtonLook
{
    SideButtonIcon icon = SideButtonIcon::Live;
    const char* label = "";
    ImFont* font = nullptr;
    ImTextureID surface = 0; // SideButtonTexels' picture; 0: plain orange
    float lit = 0.0f;        // 0 to 1: how far it has reached out
    int live = 0;            // games on air: its icon sends out waves, its end is red
    double seconds = 0.0;    // for the waves
    float opacity = 1.0f;
};

// The size its label is drawn at, and its width, for the layout.
float SideButtonTextSize(float picture_height);
float SideButtonTextWidth(ImFont* font, float size, const char* label);
void DrawSideButton(ImDrawList* draw, const runtime::SideButtonLayout& layout, const SideButtonLook& look);
} // namespace mscharged::ui
