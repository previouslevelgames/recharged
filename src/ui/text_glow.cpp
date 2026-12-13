#include "ui/text_glow.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <utility>

namespace mscharged::ui
{
namespace
{
// The coverage of the atlas's texel (x, y): 0 outside it.
float Texel(const ImFontAtlas& atlas, int x, int y)
{
    if (x < 0 || y < 0 || x >= atlas.TexWidth || y >= atlas.TexHeight) return 0.0f;
    const int at = y * atlas.TexWidth + x;
    if (atlas.TexPixelsAlpha8) return float(atlas.TexPixelsAlpha8[at]) / 255.0f;
    return float(atlas.TexPixelsRGBA32[at] >> IM_COL32_A_SHIFT & 0xFF) / 255.0f;
}

// The atlas's coverage at (u, v), between its four nearest texels.
float Sample(const ImFontAtlas& atlas, float u, float v)
{
    const float x = u * float(atlas.TexWidth) - 0.5f, y = v * float(atlas.TexHeight) - 0.5f;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float fx = x - float(x0), fy = y - float(y0);
    const float top = Texel(atlas, x0, y0) * (1.0f - fx) + Texel(atlas, x0 + 1, y0) * fx;
    const float bottom = Texel(atlas, x0, y0 + 1) * (1.0f - fx) + Texel(atlas, x0 + 1, y0 + 1) * fx;
    return top * (1.0f - fy) + bottom * fy;
}

// As ImFont::RenderText places the text: from its position cut to a whole pixel.
float Whole(float value) { return float(int(value)); }

// `text` with a line's end where ImFont::RenderText wraps it at `wrap`: the
// blanks there are skipped.
std::string Lines(ImFont* font, float pixels, float wrap, const char* text)
{
    if (wrap <= 0.0f) return text;
    std::string lines;
    const char* const end = text + std::strlen(text);
    for (const char* at = text; at < end;)
    {
        const char* stop = font->CalcWordWrapPositionA(pixels / font->FontSize, at, end, wrap);
        lines.append(at, stop);
        if (stop >= end) break;
        for (at = stop; at < end && (*at == ' ' || *at == '\t');) ++at;
        if (at < end && *at == '\n') ++at;
        lines += '\n';
    }
    return lines;
}

float Width(ImFont* font, float pixels, const std::string& lines)
{
    return font->CalcTextSizeA(pixels, FLT_MAX, 0.0f, lines.c_str()).x;
}
} // namespace

bool CoverLetters(const ImDrawList& letters, const ImFontAtlas& atlas, int x, int y, int width, int height,
                  std::vector<float>& plane)
{
    if (atlas.TexWidth <= 0 || atlas.TexHeight <= 0 || (!atlas.TexPixelsAlpha8 && !atlas.TexPixelsRGBA32)) return false;
    const ImVector<ImDrawVert>& vertices = letters.VtxBuffer;
    for (int quad = 0; quad + 3 < vertices.Size; quad += 4)
    {
        const ImDrawVert &first = vertices[quad], &last = vertices[quad + 2], &below = vertices[quad + 3];
        const float across = last.pos.x - below.pos.x, down = last.pos.y - first.pos.y;
        if (across <= 0.0f || down <= 0.0f) continue;
        for (int py = std::max(y, int(std::floor(first.pos.y))); py < std::min(y + height, int(std::ceil(last.pos.y))); ++py)
        {
            const float part = (float(py) + 0.5f - first.pos.y) / down;
            if (part < 0.0f || part > 1.0f) continue;
            const float left = first.pos.x + (below.pos.x - first.pos.x) * part, right = left + across;
            const float v = first.uv.y + part * (last.uv.y - first.uv.y);
            for (int px = std::max(x, int(std::floor(left))); px < std::min(x + width, int(std::ceil(right))); ++px)
            {
                const float cx = float(px) + 0.5f;
                if (cx < left || cx > right) continue;
                const float u = first.uv.x + (cx - left) / across * (last.uv.x - first.uv.x);
                float& covered = plane[std::size_t(py - y) * std::size_t(width) + std::size_t(px - x)];
                covered += Sample(atlas, u, v) * (1.0f - covered);
            }
        }
    }
    return true;
}

bool MakeGlowMask(ImFont* font, float pixels, float wrap, const char* text, GlowMask& mask)
{
    mask = {};
    if (!font || !text || !*text || pixels <= 0.0f) return false;
    const ImFontAtlas* atlas = font->ContainerAtlas;
    if (!atlas || atlas->TexWidth <= 0 || atlas->TexHeight <= 0 || (!atlas->TexPixelsAlpha8 && !atlas->TexPixelsRGBA32))
        return false;

    // The letters as ImGui lays them out: a quad of the atlas each.
    ImDrawList letters(ImGui::GetDrawListSharedData());
    letters._ResetForNewFrame();
    letters.PushTextureID(atlas->TexID);
    letters.PushClipRect({-1.0e6f, -1.0e6f}, {1.0e6f, 1.0e6f});
    letters.AddText(font, pixels, {0.0f, 0.0f}, IM_COL32_WHITE, text, nullptr, wrap);
    const ImVector<ImDrawVert>& vertices = letters.VtxBuffer;
    if (vertices.Size < 4) return false;
    float left = vertices[0].pos.x, top = vertices[0].pos.y, right = left, bottom = top;
    for (const ImDrawVert& vertex : vertices)
    {
        left = std::min(left, vertex.pos.x);
        top = std::min(top, vertex.pos.y);
        right = std::max(right, vertex.pos.x);
        bottom = std::max(bottom, vertex.pos.y);
    }

    const float sigma = kGlowSigmaPerPixel * pixels;
    const int room = int(std::ceil(3.0f * sigma));
    mask.x = int(std::floor(left)) - room;
    mask.y = int(std::floor(top)) - room;
    mask.width = int(std::ceil(right)) - int(std::floor(left)) + 2 * room;
    mask.height = int(std::ceil(bottom)) - int(std::floor(top)) + 2 * room;

    std::vector<float> plane(std::size_t(mask.width) * std::size_t(mask.height), 0.0f);
    CoverLetters(letters, *atlas, mask.x, mask.y, mask.width, mask.height, plane);
    GaussianBlur(plane, mask.width, mask.height, sigma);
    mask.alpha.resize(plane.size());
    for (std::size_t n = 0; n < plane.size(); ++n)
        mask.alpha[n] = std::uint8_t(std::clamp(plane[n], 0.0f, 1.0f) * 255.0f + 0.5f);
    return true;
}

TextGlows::TextGlows(Upload upload, std::size_t limit) : upload_(std::move(upload)), limit_(limit) {}

const TextGlows::Glow& TextGlows::Find(ImFont* font, float pixels, const std::string& lines)
{
    static const Glow kNone;
    if (const auto found = glows_.find(lines); found != glows_.end()) return found->second;
    if (made_ >= limit_ || !upload_) return kNone;

    Glow glow;
    GlowMask mask;
    if (MakeGlowMask(font, pixels, 0.0f, lines.c_str(), mask))
    {
        std::vector<std::uint8_t> rgba(mask.alpha.size() * 4, 0xFF);
        for (std::size_t n = 0; n < mask.alpha.size(); ++n) rgba[n * 4 + 3] = mask.alpha[n];
        glow.texture = upload_(mask.width, mask.height, rgba.data());
        if (glow.texture) ++made_;
        glow.x = mask.x;
        glow.y = mask.y;
        glow.width = mask.width;
        glow.height = mask.height;
        glow.pixels = pixels;
        glow.text_width = Width(font, pixels, lines);
    }
    // A failure is kept too: it is not made again each frame.
    return glows_.emplace(lines, glow).first->second;
}

void TextGlows::Draw(ImDrawList* draw, ImFont* font, float pixels, ImVec2 at, float wrap, const char* text,
                     ImU32 colour)
{
    if (!draw || !font || !text || !*text || pixels <= 0.0f || !(colour & IM_COL32_A_MASK)) return;
    const std::string lines = Lines(font, pixels, wrap, text);
    const Glow& glow = Find(font, pixels, lines);
    if (!glow.texture) return;
    // Pixel for pixel at the size it was made at; at another, scaled with the
    // text (its width doesn't follow the size exactly).
    const float y = pixels / glow.pixels;
    const float x = glow.text_width > 0.0f ? Width(font, pixels, lines) / glow.text_width : y;
    const ImU32 alpha = ImU32(float(colour >> IM_COL32_A_SHIFT) * kGlowStrength + 0.5f);
    const ImVec2 min{Whole(at.x) + float(glow.x) * x, Whole(at.y) + float(glow.y) * y};
    draw->AddImage(glow.texture, min, {min.x + float(glow.width) * x, min.y + float(glow.height) * y}, {0.0f, 0.0f},
                   {1.0f, 1.0f}, (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT);
}
} // namespace mscharged::ui
