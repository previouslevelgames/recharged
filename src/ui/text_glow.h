#pragma once

#include "imgui.h"
#include "overlay/title_glow.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

// A text's glow as mariostrikers.gg draws a player title's
// (overlay/title_glow.h), under the text, drawn once with normal alpha
// blending. The letters are laid out as ImGui draws them (ImDrawList::AddText,
// wrapping included), drawn from the font atlas's pixels and blurred on the
// CPU; the blur is a texture, made once for each text: σ goes with the font's
// size, so it fits every size scaled.
namespace mscharged::ui
{
using overlay::GaussianBlur;
using overlay::kGlowSigmaPerPixel;
using overlay::kGlowStrength;

// An alpha picture (0..255, rows top to bottom) placed at (x, y) pixels from
// where the text is drawn.
struct GlowMask
{
    int x = 0, y = 0, width = 0, height = 0;
    std::vector<std::uint8_t> alpha;
};

// Adds the letters of a list that holds nothing else (a quad of the atlas
// each, its sides upright or leaning) to `plane`: their coverage at the pixel
// centres of `width` x `height` pixels from (x, y) on, one over another. False
// without the atlas's pixels (ImFontAtlas::TexPixelsAlpha8 or TexPixelsRGBA32).
bool CoverLetters(const ImDrawList& letters, const ImFontAtlas& atlas, int x, int y, int width, int height,
                  std::vector<float>& plane);

// The glow of `text` as AddText(font, pixels, pos, ..., wrap) draws it from a
// whole pixel `pos`: its letters' coverage, blurred by σ = 0.2 × `pixels`,
// with room for the blur around it. False without the font atlas's pixels
// (ImFontAtlas::TexPixelsAlpha8 or TexPixelsRGBA32) or without anything drawn.
// Needs the current ImGui context (its draw list data).
bool MakeGlowMask(ImFont* font, float pixels, float wrap, const char* text, GlowMask& mask);

// The glows drawn: one texture for each text in the lines it is laid out in,
// made by the host's `upload` (RGBA, white with the glow's alpha) and scaled
// to the sizes it is shown in (the fonts here are one face). The host can't
// always free a texture: a menu that changes its width as it opens, or a
// resized window, must not make new ones. At most `limit` are made; past that
// (or without the atlas's pixels) the text has no glow.
class TextGlows
{
public:
    using Upload = std::function<ImTextureID(int width, int height, const void* rgba)>;

    explicit TextGlows(Upload upload, std::size_t limit = 64);

    // Draws `text`'s glow in `colour` (its alpha times kGlowStrength) under
    // where draw->AddText(font, pixels, at, ..., text, nullptr, wrap) puts it.
    void Draw(ImDrawList* draw, ImFont* font, float pixels, ImVec2 at, float wrap, const char* text, ImU32 colour);

private:
    struct Glow
    {
        ImTextureID texture = 0; // 0: failed, not drawn
        int x = 0, y = 0, width = 0, height = 0;
        float pixels = 0.0f, text_width = 0.0f; // the size it was made at, and the text's width then
    };

    const Glow& Find(ImFont* font, float pixels, const std::string& lines);

    Upload upload_;
    std::size_t limit_;
    std::size_t made_ = 0;
    std::map<std::string, Glow> glows_; // by the text, its lines apart
};
} // namespace mscharged::ui
