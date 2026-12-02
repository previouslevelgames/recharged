#pragma once

#include "imgui.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <vector>

// A text's glow as mariostrikers.gg draws a player title's (player-popup.css,
// `text-shadow: 0 0 6px` at 15 px): one soft Gaussian blur of the letters,
// σ = 0.2 × the font's size, in the glow's colour at 95 %, under the text,
// drawn once with normal alpha blending. The letters are laid out as ImGui
// draws them (ImDrawList::AddText, wrapping included), drawn from the font
// atlas's pixels and blurred on the CPU; the blur is a texture, made once for
// each text and size.
namespace mscharged::ui
{
// σ for each pixel of the font's size, and the glow's strength.
inline constexpr float kGlowSigmaPerPixel = 0.2f;
inline constexpr float kGlowStrength = 0.95f;

// An alpha picture (0..255, rows top to bottom) placed at (x, y) pixels from
// where the text is drawn.
struct GlowMask
{
    int x = 0, y = 0, width = 0, height = 0;
    std::vector<std::uint8_t> alpha;
};

// Blurs `plane` (`width` x `height` values, rows top to bottom) with a
// Gaussian of `sigma` pixels, horizontally then vertically; the edges are 0
// beyond the plane. Nothing for sigma <= 0.
void GaussianBlur(std::vector<float>& plane, int width, int height, float sigma);

// The glow of `text` as AddText(font, pixels, pos, ..., wrap) draws it from a
// whole pixel `pos`: its letters' coverage, blurred by σ = 0.2 × `pixels`,
// with room for the blur around it. False without the font atlas's pixels
// (ImFontAtlas::TexPixelsAlpha8 or TexPixelsRGBA32) or without anything drawn.
// Needs the current ImGui context (its draw list data).
bool MakeGlowMask(ImFont* font, float pixels, float wrap, const char* text, GlowMask& mask);

// The glows drawn: one texture each (text, font, size, wrap), made by the
// host's `upload` (RGBA, white with the glow's alpha). The host can't always
// free a texture, so at most `limit` are made; past that (or without the
// atlas's pixels) a glow is the text drawn about itself in two rings.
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
        ImTextureID texture = 0; // 0: failed, drawn as rings
        int x = 0, y = 0, width = 0, height = 0;
    };
    using Key = std::tuple<const ImFont*, float, float, std::string>;

    const Glow& Find(ImFont* font, float pixels, float wrap, const char* text);

    Upload upload_;
    std::size_t limit_;
    std::size_t made_ = 0;
    std::map<Key, Glow> glows_;
};

// The glow without a texture (TextGlows past its limit, or a host without
// one): the text drawn about itself in two rings, the outer one fainter, as
// far out as the blur reaches most.
void DrawRingGlow(ImDrawList* draw, ImFont* font, float pixels, ImVec2 at, float wrap, const char* text,
                  ImU32 colour);
} // namespace mscharged::ui
