#include "ui/draw_raster.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace mscharged::ui
{
namespace
{
// A colour whose red, green and blue are multiplied by its alpha (0..1).
struct Colour
{
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
};

Colour Texel(const Picture& picture, int x, int y)
{
    x = std::clamp(x, 0, picture.width - 1);
    y = std::clamp(y, 0, picture.height - 1);
    const std::uint8_t* at = &picture.rgba[(std::size_t(y) * std::size_t(picture.width) + std::size_t(x)) * 4];
    const float a = float(at[3]) / 255.0f, scale = a / 255.0f;
    return {float(at[0]) * scale, float(at[1]) * scale, float(at[2]) * scale, a};
}

Colour Mix(const Colour& from, const Colour& to, float part)
{
    return {from.r + (to.r - from.r) * part, from.g + (to.g - from.g) * part, from.b + (to.b - from.b) * part,
            from.a + (to.a - from.a) * part};
}

// The picture at (x, y), in pixels, between the four nearest.
Colour Sample(const Picture& picture, float x, float y)
{
    const float left = std::floor(x - 0.5f), top = std::floor(y - 0.5f);
    const float across = x - 0.5f - left, down = y - 0.5f - top;
    const int x0 = int(left), y0 = int(top);
    if (across < 1.0e-3f && down < 1.0e-3f) return Texel(picture, x0, y0);
    return Mix(Mix(Texel(picture, x0, y0), Texel(picture, x0 + 1, y0), across),
               Mix(Texel(picture, x0, y0 + 1), Texel(picture, x0 + 1, y0 + 1), across), down);
}

std::uint8_t Byte(float value) { return std::uint8_t(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); }

Picture Finished(const std::vector<Colour>& canvas, int width, int height)
{
    Picture picture{width, height, std::vector<std::uint8_t>(canvas.size() * 4)};
    for (std::size_t n = 0; n < canvas.size(); ++n)
    {
        const Colour& c = canvas[n];
        if (c.a <= 0.0f) continue;
        std::uint8_t* to = &picture.rgba[n * 4];
        to[0] = Byte(c.r / c.a);
        to[1] = Byte(c.g / c.a);
        to[2] = Byte(c.b / c.a);
        to[3] = Byte(c.a);
    }
    return picture;
}

struct Clip
{
    int x0, y0, x1, y1;
};

// Twice the area of (a, b, p): positive when p is to the right of the way
// from a to b (y down).
double Side(const ImVec2& a, const ImVec2& b, double x, double y)
{
    return (double(b.x) - a.x) * (y - a.y) - (double(b.y) - a.y) * (x - a.x);
}

// Whether a pixel centre right on the edge from a to b (clockwise on the
// screen) is the triangle's: on its top and left edges, as GPUs do, so that
// two triangles sharing an edge draw each pixel once.
bool OwnsEdge(const ImVec2& a, const ImVec2& b) { return (a.y == b.y && b.x > a.x) || b.y < a.y; }

void Triangle(std::vector<Colour>& canvas, int width, const Clip& clip, const Picture& texture, const ImDrawVert& a,
              ImDrawVert b, ImDrawVert c)
{
    double area = Side(a.pos, b.pos, c.pos.x, c.pos.y);
    if (area == 0.0) return;
    if (area < 0.0)
    {
        std::swap(b, c);
        area = -area;
    }
    const auto low = [](float p, float q, float r) { return int(std::floor(std::min({p, q, r}))); };
    const auto high = [](float p, float q, float r) { return int(std::ceil(std::max({p, q, r}))); };
    const int x0 = std::max(clip.x0, low(a.pos.x, b.pos.x, c.pos.x));
    const int x1 = std::min(clip.x1, high(a.pos.x, b.pos.x, c.pos.x));
    const int y0 = std::max(clip.y0, low(a.pos.y, b.pos.y, c.pos.y));
    const int y1 = std::min(clip.y1, high(a.pos.y, b.pos.y, c.pos.y));
    const bool ownsA = OwnsEdge(b.pos, c.pos), ownsB = OwnsEdge(c.pos, a.pos), ownsC = OwnsEdge(a.pos, b.pos);
    // (A filled shape points at the font atlas's white pixel.)
    const bool plain = a.uv.x == b.uv.x && a.uv.x == c.uv.x && a.uv.y == b.uv.y && a.uv.y == c.uv.y;
    const Colour one = plain
        ? Sample(texture, a.uv.x * float(texture.width), a.uv.y * float(texture.height))
        : Colour{};
    const auto channel = [](ImU32 colour, int shift) { return float(colour >> shift & 0xFF) / 255.0f; };
    const Colour ca{channel(a.col, IM_COL32_R_SHIFT), channel(a.col, IM_COL32_G_SHIFT),
                    channel(a.col, IM_COL32_B_SHIFT), channel(a.col, IM_COL32_A_SHIFT)};
    const Colour cb{channel(b.col, IM_COL32_R_SHIFT), channel(b.col, IM_COL32_G_SHIFT),
                    channel(b.col, IM_COL32_B_SHIFT), channel(b.col, IM_COL32_A_SHIFT)};
    const Colour cc{channel(c.col, IM_COL32_R_SHIFT), channel(c.col, IM_COL32_G_SHIFT),
                    channel(c.col, IM_COL32_B_SHIFT), channel(c.col, IM_COL32_A_SHIFT)};
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            const double px = double(x) + 0.5, py = double(y) + 0.5;
            const double wa = Side(b.pos, c.pos, px, py);
            const double wb = Side(c.pos, a.pos, px, py);
            const double wc = Side(a.pos, b.pos, px, py);
            if (wa < 0.0 || wb < 0.0 || wc < 0.0 || (wa == 0.0 && !ownsA) || (wb == 0.0 && !ownsB)
                || (wc == 0.0 && !ownsC))
                continue;
            const float fa = float(wa / area), fb = float(wb / area), fc = float(wc / area);
            const Colour texel = plain ? one
                                       : Sample(texture, (a.uv.x * fa + b.uv.x * fb + c.uv.x * fc) * float(texture.width),
                                                (a.uv.y * fa + b.uv.y * fb + c.uv.y * fc) * float(texture.height));
            const float alpha = ca.a * fa + cb.a * fb + cc.a * fc;
            const float covered = texel.a * alpha;
            if (covered <= 0.0f) continue;
            Colour& to = canvas[std::size_t(y) * std::size_t(width) + std::size_t(x)];
            const float rest = 1.0f - covered;
            to.r = texel.r * alpha * (ca.r * fa + cb.r * fb + cc.r * fc) + to.r * rest;
            to.g = texel.g * alpha * (ca.g * fa + cb.g * fb + cc.g * fc) + to.g * rest;
            to.b = texel.b * alpha * (ca.b * fa + cb.b * fb + cc.b * fc) + to.b * rest;
            to.a = covered + to.a * rest;
        }
}
} // namespace

ImTextureID PictureTexture(const Picture& picture)
{
    return ImTextureID(reinterpret_cast<std::uintptr_t>(&picture));
}

Picture Rasterize(const ImDrawList& list, int width, int height)
{
    if (width <= 0 || height <= 0) return {};
    std::vector<Colour> canvas(std::size_t(width) * std::size_t(height));
    for (const ImDrawCmd& command : list.CmdBuffer)
    {
        if (command.UserCallback || command.ElemCount < 3 || !command.GetTexID()) continue;
        const auto& texture = *reinterpret_cast<const Picture*>(std::uintptr_t(command.GetTexID()));
        if (!texture) continue;
        // (ImGui's clips are whole pixels, and far outside for none.)
        const auto edge = [](float value, int limit) { return int(std::clamp(value, 0.0f, float(limit))); };
        const Clip clip{edge(command.ClipRect.x, width), edge(command.ClipRect.y, height),
                        edge(command.ClipRect.z, width), edge(command.ClipRect.w, height)};
        const ImDrawIdx* index = list.IdxBuffer.Data + command.IdxOffset;
        const ImDrawVert* vertex = list.VtxBuffer.Data + command.VtxOffset;
        for (unsigned n = 0; n + 2 < command.ElemCount; n += 3)
            Triangle(canvas, width, clip, texture, vertex[index[n]], vertex[index[n + 1]], vertex[index[n + 2]]);
    }
    return Finished(canvas, width, height);
}

Picture Resized(const Picture& from, float x, float y, float w, float h, int width, int height)
{
    if (!from || width <= 0 || height <= 0 || w <= 0.0f || h <= 0.0f) return {};
    std::vector<Colour> canvas(std::size_t(width) * std::size_t(height));
    const float across = w / float(width), down = h / float(height);
    for (int ty = 0; ty < height; ++ty)
        for (int tx = 0; tx < width; ++tx)
        {
            Colour& to = canvas[std::size_t(ty) * std::size_t(width) + std::size_t(tx)];
            const float left = x + float(tx) * across, top = y + float(ty) * down;
            if (across <= 1.0f && down <= 1.0f)
            {
                to = Sample(from, left + across * 0.5f, top + down * 0.5f);
                continue;
            }
            // The average of the pixels under it, by how much of each it covers.
            const float right = left + std::max(across, 1.0f), bottom = top + std::max(down, 1.0f);
            float weight = 0.0f;
            for (int sy = int(std::floor(top)); float(sy) < bottom; ++sy)
                for (int sx = int(std::floor(left)); float(sx) < right; ++sx)
                {
                    const float part = (std::min(right, float(sx + 1)) - std::max(left, float(sx)))
                        * (std::min(bottom, float(sy + 1)) - std::max(top, float(sy)));
                    if (part <= 0.0f) continue;
                    const Colour c = Texel(from, sx, sy);
                    to.r += c.r * part;
                    to.g += c.g * part;
                    to.b += c.b * part;
                    to.a += c.a * part;
                    weight += part;
                }
            if (weight > 0.0f)
                to = {to.r / weight, to.g / weight, to.b / weight, to.a / weight};
        }
    return Finished(canvas, width, height);
}
} // namespace mscharged::ui
