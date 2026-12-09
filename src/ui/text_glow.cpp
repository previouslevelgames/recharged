#include "ui/text_glow.h"

#include <algorithm>
#include <cmath>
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
} // namespace

void GaussianBlur(std::vector<float>& plane, int width, int height, float sigma)
{
    if (sigma <= 0.0f || width <= 0 || height <= 0) return;
    const int radius = int(std::ceil(3.0f * sigma));
    std::vector<float> kernel(std::size_t(2 * radius + 1));
    float sum = 0.0f;
    for (int n = -radius; n <= radius; ++n)
        sum += kernel[std::size_t(n + radius)] = std::exp(-float(n * n) / (2.0f * sigma * sigma));
    for (float& weight : kernel) weight /= sum;

    std::vector<float> pass(plane.size(), 0.0f);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            float value = 0.0f;
            for (int n = std::max(-radius, -x); n <= std::min(radius, width - 1 - x); ++n)
                value += plane[std::size_t(y * width + x + n)] * kernel[std::size_t(n + radius)];
            pass[std::size_t(y * width + x)] = value;
        }
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            float value = 0.0f;
            for (int n = std::max(-radius, -y); n <= std::min(radius, height - 1 - y); ++n)
                value += pass[std::size_t((y + n) * width + x)] * kernel[std::size_t(n + radius)];
            plane[std::size_t(y * width + x)] = value;
        }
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

    // Each letter's coverage at the mask's pixel centres, one over another.
    std::vector<float> plane(std::size_t(mask.width) * std::size_t(mask.height), 0.0f);
    for (int quad = 0; quad + 3 < vertices.Size; quad += 4)
    {
        const ImDrawVert& first = vertices[quad];
        const ImDrawVert& last = vertices[quad + 2];
        const float width = last.pos.x - first.pos.x, height = last.pos.y - first.pos.y;
        if (width <= 0.0f || height <= 0.0f) continue;
        for (int py = int(std::floor(first.pos.y)); py < int(std::ceil(last.pos.y)); ++py)
            for (int px = int(std::floor(first.pos.x)); px < int(std::ceil(last.pos.x)); ++px)
            {
                const float cx = float(px) + 0.5f, cy = float(py) + 0.5f;
                if (cx < first.pos.x || cx > last.pos.x || cy < first.pos.y || cy > last.pos.y) continue;
                const float u = first.uv.x + (cx - first.pos.x) / width * (last.uv.x - first.uv.x);
                const float v = first.uv.y + (cy - first.pos.y) / height * (last.uv.y - first.uv.y);
                float& covered = plane[std::size_t((py - mask.y) * mask.width + px - mask.x)];
                covered += Sample(*atlas, u, v) * (1.0f - covered);
            }
    }

    GaussianBlur(plane, mask.width, mask.height, sigma);
    mask.alpha.resize(plane.size());
    for (std::size_t n = 0; n < plane.size(); ++n)
        mask.alpha[n] = std::uint8_t(std::clamp(plane[n], 0.0f, 1.0f) * 255.0f + 0.5f);
    return true;
}

void DrawRingGlow(ImDrawList* draw, ImFont* font, float pixels, ImVec2 at, float wrap, const char* text, ImU32 colour)
{
    const float sigma = kGlowSigmaPerPixel * pixels;
    const ImU32 rgb = colour & ~IM_COL32_A_MASK;
    const float alpha = float(colour >> IM_COL32_A_SHIFT);
    for (const auto& [radius, part] : {std::pair{0.4f, 0.55f}, std::pair{0.9f, 0.22f}})
        for (int n = 0; n < 8; ++n)
        {
            const float angle = float(n) * 0.7853982f, o = radius * sigma;
            draw->AddText(font, pixels, {at.x + std::cos(angle) * o, at.y + std::sin(angle) * o},
                          rgb | (ImU32(alpha * part) << IM_COL32_A_SHIFT), text, nullptr, wrap);
        }
}

TextGlows::TextGlows(Upload upload, std::size_t limit) : upload_(std::move(upload)), limit_(limit) {}

const TextGlows::Glow& TextGlows::Find(ImFont* font, float pixels, float wrap, const char* text)
{
    static const Glow kNone;
    Key key{font, pixels, wrap, text};
    if (const auto found = glows_.find(key); found != glows_.end()) return found->second;
    if (made_ >= limit_ || !upload_) return kNone;

    Glow glow;
    GlowMask mask;
    if (MakeGlowMask(font, pixels, wrap, text, mask))
    {
        std::vector<std::uint8_t> rgba(mask.alpha.size() * 4, 0xFF);
        for (std::size_t n = 0; n < mask.alpha.size(); ++n) rgba[n * 4 + 3] = mask.alpha[n];
        glow.texture = upload_(mask.width, mask.height, rgba.data());
        if (glow.texture) ++made_;
        glow.x = mask.x;
        glow.y = mask.y;
        glow.width = mask.width;
        glow.height = mask.height;
    }
    // A failure is kept too: it is not made again each frame.
    return glows_.emplace(std::move(key), glow).first->second;
}

void TextGlows::Draw(ImDrawList* draw, ImFont* font, float pixels, ImVec2 at, float wrap, const char* text,
                     ImU32 colour)
{
    if (!draw || !font || !text || !*text || !(colour & IM_COL32_A_MASK)) return;
    const Glow& glow = Find(font, pixels, wrap, text);
    if (!glow.texture)
    {
        DrawRingGlow(draw, font, pixels, at, wrap, text, colour);
        return;
    }
    const ImU32 alpha = ImU32(float(colour >> IM_COL32_A_SHIFT) * kGlowStrength + 0.5f);
    const ImVec2 min{Whole(at.x) + float(glow.x), Whole(at.y) + float(glow.y)};
    draw->AddImage(glow.texture, min, {min.x + float(glow.width), min.y + float(glow.height)}, {0.0f, 0.0f},
                   {1.0f, 1.0f}, (colour & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT);
}
} // namespace mscharged::ui
