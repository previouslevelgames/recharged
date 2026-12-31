#include "launcher/fallback_fonts.h"

#include "platform/name_glyphs.h"

#include <imgui.h>

#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace mscharged::launcher
{
namespace
{
struct SystemFont
{
    std::vector<char> data;
    int index = 0; // the face in a collection (.ttc)
};

// What a candidate file is read for: Japanese (kana and kanji), Korean
// (Hangul), both, or symbols.
enum Covers : unsigned
{
    kJapanese = 1,
    kKorean = 2,
    kSymbols = 4,
};

// The candidates, best first.
std::vector<std::pair<std::filesystem::path, unsigned>> Candidates()
{
    std::vector<std::pair<std::filesystem::path, unsigned>> files;
#if defined(_WIN32)
    const char* windows = std::getenv("WINDIR");
    const std::filesystem::path fonts = std::filesystem::path(windows ? windows : "C:\\Windows") / "Fonts";
    for (const char* name : {"YuGothM.ttc", "YuGothR.ttc", "meiryo.ttc", "msgothic.ttc"})
        files.emplace_back(fonts / name, kJapanese);
    files.emplace_back(fonts / "malgun.ttf", kKorean);
    files.emplace_back(fonts / "seguisym.ttf", kSymbols);
#elif defined(__APPLE__)
    for (const char* name : {"/System/Library/Fonts/ヒラギノ角ゴシック W4.ttc",
                             "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc"})
        files.emplace_back(name, kJapanese);
    files.emplace_back("/System/Library/Fonts/AppleSDGothicNeo.ttc", kKorean);
    files.emplace_back("/System/Library/Fonts/Apple Symbols.ttf", kSymbols);
    files.emplace_back("/System/Library/Fonts/Supplemental/Arial Unicode.ttf", kJapanese | kKorean | kSymbols);
#else
    for (const char* dir : {"/usr/share/fonts/noto-cjk", "/usr/share/fonts/opentype/noto",
                            "/usr/share/fonts/google-noto-cjk", "/usr/share/fonts/noto", "/usr/share/fonts/OTF"})
        for (const char* name : {"NotoSansCJK-Medium.ttc", "NotoSansCJK-Regular.ttc"})
            files.emplace_back(std::filesystem::path(dir) / name, kJapanese | kKorean);
    files.emplace_back("/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf", kJapanese | kKorean);
    files.emplace_back("/usr/share/fonts/wenquanyi/wqy-microhei/wqy-microhei.ttc", kJapanese | kKorean);
    for (const char* name : {"/usr/share/fonts/noto/NotoSansSymbols2-Regular.ttf",
                             "/usr/share/fonts/truetype/noto/NotoSansSymbols2-Regular.ttf",
                             "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
        files.emplace_back(name, kSymbols);
#endif
    return files;
}

// The first Japanese and the first Korean font found (a CJK font is tens of
// megabytes: one each is enough), and every symbol font.
const std::vector<SystemFont>& SystemFonts()
{
    static const std::vector<SystemFont> fonts = [] {
        std::vector<SystemFont> found;
        unsigned covered = 0;
        for (const auto& [path, covers] : Candidates())
        {
            if (covers != kSymbols && (covers & ~covered & (kJapanese | kKorean)) == 0) continue;
            std::error_code error;
            if (!std::filesystem::is_regular_file(path, error)) continue;
            std::ifstream file(path, std::ios::binary);
            std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            if (data.empty()) continue;
            found.push_back({std::move(data), 0});
            covered |= covers;
        }
        return found;
    }();
    return fonts;
}

ImVector<ImWchar> gRanges;
std::uint64_t gBuilt = 0;

void Merge(ImFontAtlas& atlas, float pixels, const ImVector<ImWchar>& ranges)
{
    // A character no font has: ImGui draws U+FFFD for it where a font has
    // that one, before "?". Here it is a clear pixel without a width.
    atlas.AddCustomRectFontGlyph(atlas.Fonts.back(), ImWchar(0xFFFD), 1, 1, 0.0f);
    if (ranges.empty()) return;
    // The font itself first: these are its letters' shapes.
    ImFontConfig own = atlas.Sources.back();
    own.MergeMode = true;
    own.DstFont = nullptr;
    own.GlyphRanges = ranges.Data;
    own.FontDataOwnedByAtlas = false; // (the atlas copies it)
    atlas.AddFont(&own);
    for (const auto& font : SystemFonts())
    {
        ImFontConfig config;
        config.MergeMode = true;
        config.FontDataOwnedByAtlas = false;
        config.FontNo = font.index;
        config.OversampleH = 2;
        config.OversampleV = 1;
        config.PixelSnapH = false;
        atlas.AddFontFromMemoryTTF(const_cast<char*>(font.data.data()), static_cast<int>(font.data.size()), pixels,
                                   &config, ranges.Data);
    }
}
} // namespace

void PrepareNameGlyphs()
{
    gBuilt = platform::NameGlyphsVersion();
    gRanges.clear();
    const auto glyphs = platform::NameGlyphs();
    if (glyphs.empty()) return;
    ImFontGlyphRangesBuilder builder;
    for (const auto c : glyphs)
        if (c <= 0xFFFF) builder.AddChar(static_cast<ImWchar>(c));
    builder.BuildRanges(&gRanges);
}

void MergeNameGlyphs(ImFontAtlas& atlas, float pixels) { Merge(atlas, pixels, gRanges); }

void MergeGlyphsOf(ImFontAtlas& atlas, float pixels, std::string_view utf8)
{
    ImFontGlyphRangesBuilder wanted;
    wanted.AddText(utf8.data(), utf8.data() + utf8.size());
    ImFontGlyphRangesBuilder builder;
    bool any = false;
    for (int c = 0x80; c <= 0xFFFF; ++c)
        if (wanted.GetBit(std::size_t(c)) && !platform::EveryFontHas(std::uint32_t(c)))
        {
            builder.AddChar(ImWchar(c));
            any = true;
        }
    if (!any)
    {
        Merge(atlas, pixels, {});
        return;
    }
    // (The atlas reads the ranges when it builds: kept with the texts' fonts.)
    static std::deque<ImVector<ImWchar>> kept;
    if (kept.size() >= 64) kept.pop_front();
    builder.BuildRanges(&kept.emplace_back());
    Merge(atlas, pixels, kept.back());
}

std::filesystem::path MenuFont(const std::filesystem::path& folder)
{
    std::vector<std::filesystem::path> files;
#if defined(_WIN32)
    const char* windows = std::getenv("WINDIR");
    files.push_back(std::filesystem::path(windows ? windows : "C:\\Windows") / "Fonts" / "arialbd.ttf");
#elif defined(__APPLE__)
    files.push_back("/System/Library/Fonts/Supplemental/Arial Bold.ttf");
    files.push_back("/Library/Fonts/Arial Bold.ttf");
#elif !defined(__SWITCH__)
    files.push_back("/usr/share/fonts/truetype/msttcorefonts/Arial_Bold.ttf");
    files.push_back("/usr/share/fonts/msttcorefonts/arialbd.ttf");
    files.push_back("/usr/share/fonts/TTF/arialbd.ttf");
#endif
    for (const auto& file : files)
    {
        std::error_code error;
        if (std::filesystem::is_regular_file(file, error)) return file;
    }
    return folder / "LiberationSans-Bold.ttf";
}

std::uint64_t NameGlyphsBuilt() { return gBuilt; }
} // namespace mscharged::launcher
