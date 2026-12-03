#include "launcher/discord_symbol.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace mscharged::launcher {
namespace {
// The symbol's outline as Discord publishes it (discord.com/branding, its
// Symbol.svg in white: https://cdn.prod.website-files.com/6257adef93867e50d84d30e2/66e3d7f4ef6498ac018f2c55_Symbol.svg),
// unchanged: the body, then its two eyes, which wind the other way round and
// so are holes under the SVG's nonzero rule. Discord's logo, used as its
// brand guidelines allow, for a link to a Discord server.
constexpr char kSymbolPath[] =
    "M40.575 0C39.9562 1.09866 39.4006 2.2352 38.8954 3.397C34.0967 2.67719 29.2096 2.67719 24.3982 3.397C23.9057 "
    "2.2352 23.3374 1.09866 22.7186 0C18.2104 0.770324 13.8157 2.12155 9.64839 4.02841C1.38951 16.2652 -0.845688 "
    "28.1863 0.265599 39.9432C5.10222 43.517 10.5197 46.2447 16.2909 47.9874C17.5916 46.2447 18.7407 44.3883 19.7257 "
    "42.4562C17.8568 41.7616 16.0509 40.8903 14.3208 39.88C14.7755 39.5517 15.2175 39.2107 15.6468 38.8824C25.7873 "
    "43.6559 37.5316 43.6559 47.6847 38.8824C48.1141 39.236 48.5561 39.577 49.0107 39.88C47.2806 40.9029 45.4748 "
    "41.7616 43.5931 42.4688C44.5781 44.4009 45.7273 46.2573 47.028 48C52.7991 46.2573 58.2167 43.5422 63.0533 "
    "39.9684C64.3666 26.3299 60.8055 14.5099 53.6452 4.04104C49.4905 2.13418 45.0959 0.782952 40.5876 0.0252565L40.575 "
    "0ZM21.1401 32.7072C18.0209 32.7072 15.4321 29.8785 15.4321 26.3804C15.4321 22.8824 17.9199 20.041 21.1275 "
    "20.041C24.3351 20.041 26.886 22.895 26.8354 26.3804C26.7849 29.8658 24.3224 32.7072 21.1401 32.7072ZM42.1788 "
    "32.7072C39.047 32.7072 36.4834 29.8785 36.4834 26.3804C36.4834 22.8824 38.9712 20.041 42.1788 20.041C45.3864 "
    "20.041 47.9246 22.895 47.8741 26.3804C47.8236 29.8658 45.3611 32.7072 42.1788 32.7072Z";
// Its frame (the SVG's viewBox).
constexpr float kFrameWidth = 64.0f;
constexpr float kFrameHeight = 48.0f;
// Each curve as this many straight pieces; each pixel row sampled this often.
constexpr int kCurvePieces = 32;
constexpr int kSubRows = 16;

struct Edge {
    float x0, y0, x1, y1;
};

// The path's outlines as straight edges, scaled by `scale`. The path uses
// absolute M, L, C and Z only, numbers in plain decimals (read here without
// the C library, whose decimal point follows the locale).
std::vector<Edge> Flatten(float scale)
{
    std::vector<Edge> edges;
    const char* at = kSymbolPath;
    const auto skip = [&] {
        while (*at == ' ' || *at == ',') ++at;
    };
    const auto number = [&] {
        skip();
        const bool negative = *at == '-';
        if (negative) ++at;
        float value = 0.0f, place = 0.0f;
        for (; (*at >= '0' && *at <= '9') || *at == '.'; ++at) {
            if (*at == '.') place = 1.0f;
            else if (place > 0.0f) value += float(*at - '0') * (place *= 0.1f);
            else value = value * 10.0f + float(*at - '0');
        }
        return (negative ? -value : value) * scale;
    };
    float startX = 0, startY = 0, x = 0, y = 0;
    const auto line = [&](float toX, float toY) {
        if (toX != x || toY != y) edges.push_back({x, y, toX, toY});
        x = toX, y = toY;
    };
    for (skip(); *at; skip()) {
        const char command = *at++;
        if (command == 'M') {
            line(startX, startY); // an open outline closes
            x = startX = number();
            y = startY = number();
        } else if (command == 'L') {
            const float toX = number();
            line(toX, number());
        } else if (command == 'C') {
            const float x1 = number(), y1 = number(), x2 = number(), y2 = number(), x3 = number(), y3 = number();
            const float x0 = x, y0 = y;
            for (int piece = 1; piece <= kCurvePieces; ++piece) {
                const float t = float(piece) / float(kCurvePieces), u = 1.0f - t;
                const float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
                line(a * x0 + b * x1 + c * x2 + d * x3, a * y0 + b * y1 + c * y2 + d * y3);
            }
        } else if (command == 'Z') {
            line(startX, startY);
        } else {
            return {}; // not this path's: nothing rather than a wrong picture
        }
    }
    line(startX, startY);
    return edges;
}
} // namespace

DiscordSymbolRaster RasterizeDiscordSymbol(int width)
{
    DiscordSymbolRaster raster;
    raster.width = std::max(width, 1);
    const float scale = float(raster.width) / kFrameWidth;
    raster.height = int(std::ceil(kFrameHeight * scale - 0.001f));
    raster.alpha.assign(std::size_t(raster.width) * std::size_t(raster.height), 0);
    const std::vector<Edge> edges = Flatten(scale);
    // Each row's coverage from kSubRows lines across it: where each line
    // crosses the outline, the outline's winding between two crossings (not
    // zero: inside), and each inside stretch's exact share of the pixels it
    // spans.
    struct Crossing {
        float x;
        int winding;
    };
    std::vector<Crossing> crossings;
    std::vector<float> coverage(std::size_t(raster.width) + 1);
    for (int row = 0; row < raster.height; ++row) {
        std::fill(coverage.begin(), coverage.end(), 0.0f);
        for (int sub = 0; sub < kSubRows; ++sub) {
            const float y = float(row) + (float(sub) + 0.5f) / float(kSubRows);
            crossings.clear();
            for (const Edge& edge : edges)
                if ((edge.y0 <= y) != (edge.y1 <= y))
                    crossings.push_back({edge.x0 + (y - edge.y0) * (edge.x1 - edge.x0) / (edge.y1 - edge.y0),
                                         edge.y1 > edge.y0 ? 1 : -1});
            std::sort(crossings.begin(), crossings.end(),
                      [](const Crossing& a, const Crossing& b) { return a.x < b.x; });
            int winding = 0;
            for (std::size_t n = 0; n + 1 < crossings.size(); ++n) {
                winding += crossings[n].winding;
                if (winding == 0) continue;
                const float from = std::clamp(crossings[n].x, 0.0f, float(raster.width));
                const float to = std::clamp(crossings[n + 1].x, 0.0f, float(raster.width));
                for (int pixel = int(from); pixel < raster.width && float(pixel) < to; ++pixel)
                    coverage[std::size_t(pixel)] +=
                        (std::min(to, float(pixel + 1)) - std::max(from, float(pixel))) / float(kSubRows);
            }
        }
        for (int pixel = 0; pixel < raster.width; ++pixel)
            raster.alpha[std::size_t(row) * std::size_t(raster.width) + std::size_t(pixel)] =
                std::uint8_t(std::lround(std::clamp(coverage[std::size_t(pixel)], 0.0f, 1.0f) * 255.0f));
    }
    return raster;
}

} // namespace mscharged::launcher
