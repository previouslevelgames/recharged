#pragma once

#include <imgui.h>

namespace mscharged::ui
{
// A text's shadow or one side of its outline: what AddText draws, its emoji
// too in `colour` (AddText draws those in their own colours: a second picture
// beside the first).
inline void AddTextShade(ImDrawList* draw, ImFont* font, float size, ImVec2 at, ImU32 colour, const char* text,
                         float wrap = 0.0f)
{
    const int first = draw->VtxBuffer.Size;
    draw->AddText(font, size, at, colour, text, nullptr, wrap);
    for (int n = first; n < draw->VtxBuffer.Size; ++n) draw->VtxBuffer[n].col = colour;
}
} // namespace mscharged::ui
