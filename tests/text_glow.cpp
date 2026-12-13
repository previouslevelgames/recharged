// A text's glow as mariostrikers.gg draws a title's (src/ui/text_glow): the
// Gaussian blur (its weights, its width), the letters' mask from ImGui's own
// font and layout (σ = 0.2 × the size, room for the blur, a soft peak), and
// the cache (one texture for each text at every size and width of its menu,
// the limit, then no glow).

#include "ui/text_glow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

using namespace mscharged::ui;

namespace
{
int failures = 0;

void Check(bool ok, const char* what, int line)
{
    if (ok) return;
    std::fprintf(stderr, "text_glow.cpp:%d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

bool Near(float a, float b, float within) { return std::fabs(a - b) <= within; }

void TestBlur()
{
    // One point in the middle becomes the Gaussian itself: its whole kept,
    // its peak 1 / (2πσ²), the same either way, e^-½ of the peak at σ.
    const int size = 41, middle = 20;
    const float sigma = 3.0f;
    std::vector<float> plane(size * size, 0.0f);
    plane[middle * size + middle] = 1.0f;
    GaussianBlur(plane, size, size, sigma);
    CHECK(Near(std::accumulate(plane.begin(), plane.end(), 0.0f), 1.0f, 1e-3f));
    const float peak = plane[middle * size + middle];
    CHECK(Near(peak, 1.0f / (2.0f * 3.14159265f * sigma * sigma), 1e-3f));
    CHECK(Near(plane[middle * size + middle + 3], plane[(middle - 3) * size + middle], 1e-6f));
    CHECK(Near(plane[middle * size + middle + 3] / peak, std::exp(-0.5f), 1e-2f));
    CHECK(plane[middle * size + middle + 10] == 0.0f); // beyond 3σ

    // No blur without a σ.
    std::vector<float> kept{0.0f, 1.0f, 0.0f};
    GaussianBlur(kept, 3, 1, 0.0f);
    CHECK(kept[1] == 1.0f);
}

void TestMask(ImFont* font)
{
    GlowMask mask;
    CHECK(!MakeGlowMask(font, 13.0f, 0.0f, "", mask));
    CHECK(!MakeGlowMask(nullptr, 13.0f, 0.0f, "TITLE", mask));

    CHECK(MakeGlowMask(font, 15.0f, 0.0f, "TITLE", mask));
    const int room = int(std::ceil(3.0f * 0.2f * 15.0f)); // 9 pixels
    CHECK(mask.width > 2 * room && mask.height > 2 * room);
    // The blur's room left of the first letter (which starts at 0 or
    // after it) and above the capitals (below the line's top).
    CHECK(mask.x <= -room && mask.y < 0 && mask.y > -2 * room);
    CHECK(int(mask.alpha.size()) == mask.width * mask.height);
    // Soft: something everywhere near the letters, nothing full, nothing in
    // the corners.
    const int peak = *std::max_element(mask.alpha.begin(), mask.alpha.end());
    CHECK(peak > 40 && peak < 255);
    CHECK(mask.alpha.front() == 0 && mask.alpha.back() == 0);

    // Twice the size, twice the blur's room; a wrapped text is taller.
    GlowMask larger, wrapped;
    CHECK(MakeGlowMask(font, 30.0f, 0.0f, "TITLE", larger));
    CHECK(larger.x <= -2 * room + 1 && larger.height > mask.height);
    CHECK(MakeGlowMask(font, 15.0f, 40.0f, "TWO WORDS", wrapped));
    CHECK(wrapped.height > mask.height);
}

void TestCache(ImFont* font)
{
    int uploads = 0;
    TextGlows glows(
        [&](int width, int height, const void* rgba) {
            const auto* bytes = static_cast<const unsigned char*>(rgba);
            CHECK(width > 0 && height > 0 && bytes[0] == 0xFF && bytes[1] == 0xFF && bytes[2] == 0xFF);
            return ImTextureID(++uploads);
        },
        2);
    ImDrawList draw(ImGui::GetDrawListSharedData());
    draw._ResetForNewFrame();
    draw.PushTextureID(font->ContainerAtlas->TexID);
    draw.PushClipRect({-1000.0f, -1000.0f}, {1000.0f, 1000.0f});

    // One texture for a text and size, drawn as an image in the glow's
    // colour at 95 %.
    glows.Draw(&draw, font, 15.0f, {10.0f, 20.0f}, 0.0f, "TITLE", IM_COL32(255, 0, 0, 255));
    glows.Draw(&draw, font, 15.0f, {50.0f, 60.0f}, 0.0f, "TITLE", IM_COL32(255, 0, 0, 255));
    CHECK(uploads == 1);
    CHECK(draw.VtxBuffer.Size == 8);
    CHECK(draw.VtxBuffer[0].col == IM_COL32(255, 0, 0, 242));
    GlowMask mask;
    MakeGlowMask(font, 15.0f, 0.0f, "TITLE", mask);
    CHECK(draw.VtxBuffer[0].pos.x == 10.0f + float(mask.x) && draw.VtxBuffer[0].pos.y == 20.0f + float(mask.y));

    // A menu that gets wider as it opens lays the same lines out at another
    // width each frame, a resized window at another size: the same texture,
    // scaled (σ goes with the size). At 30 pixels all is twice as large.
    for (float wrap = 100.0f; wrap < 500.0f; wrap += 1.5f)
        glows.Draw(&draw, font, 15.0f, {0.0f, 0.0f}, wrap, "TITLE", IM_COL32(255, 0, 0, 255));
    CHECK(uploads == 1);
    int first = draw.VtxBuffer.Size;
    glows.Draw(&draw, font, 30.0f, {100.0f, 100.0f}, 0.0f, "TITLE", IM_COL32(255, 0, 0, 255));
    CHECK(uploads == 1 && draw.VtxBuffer.Size == first + 4);
    CHECK(Near(draw.VtxBuffer[first].pos.x, 100.0f + 2.0f * float(mask.x), 0.1f));
    CHECK(Near(draw.VtxBuffer[first].pos.y, 100.0f + 2.0f * float(mask.y), 0.1f));
    CHECK(Near(draw.VtxBuffer[first + 2].pos.x - draw.VtxBuffer[first].pos.x, 2.0f * float(mask.width), 0.1f));
    CHECK(Near(draw.VtxBuffer[first + 2].pos.y - draw.VtxBuffer[first].pos.y, 2.0f * float(mask.height), 0.1f));

    // Wrapped, the glow is that of the lines as ImGui lays them out.
    glows.Draw(&draw, font, 15.0f, {0.0f, 0.0f}, 60.0f, "TWO WORDS", IM_COL32(255, 0, 0, 255));
    CHECK(uploads == 2);
    GlowMask wrapped;
    CHECK(MakeGlowMask(font, 15.0f, 60.0f, "TWO WORDS", wrapped) && wrapped.height > mask.height);
    const ImVec2 min = draw.VtxBuffer[draw.VtxBuffer.Size - 4].pos, max = draw.VtxBuffer[draw.VtxBuffer.Size - 2].pos;
    CHECK(Near(max.x - min.x, float(wrapped.width), 0.1f) && Near(max.y - min.y, float(wrapped.height), 0.1f));

    // Past the limit a text has no glow: never an outline in its place. The
    // glows made stay.
    first = draw.VtxBuffer.Size;
    glows.Draw(&draw, font, 15.0f, {0.0f, 0.0f}, 0.0f, "OTHER", IM_COL32(255, 0, 0, 255));
    CHECK(uploads == 2 && draw.VtxBuffer.Size == first);
    glows.Draw(&draw, font, 15.0f, {0.0f, 0.0f}, 0.0f, "TITLE", IM_COL32(255, 0, 0, 255));
    CHECK(uploads == 2 && draw.VtxBuffer.Size == first + 4);
}
} // namespace

int main()
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    ImFont* font = io.Fonts->AddFontDefault();
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsAlpha8(&pixels, &width, &height);

    TestBlur();
    TestMask(font);
    TestCache(font);

    ImGui::DestroyContext();
    if (failures)
    {
        std::fprintf(stderr, "%d text glow checks failed\n", failures);
        return 1;
    }
    std::printf("Text glow checks passed\n");
    return 0;
}
