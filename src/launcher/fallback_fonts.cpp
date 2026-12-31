#include "launcher/fallback_fonts.h"

#include "platform/name_glyphs.h"

#include <imgui_internal.h>
#ifdef IMGUI_ENABLE_FREETYPE
#include <misc/freetype/imgui_freetype.h>
#endif

#include <algorithm>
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
// What a candidate file is read for: Japanese (kana and kanji), Korean
// (Hangul), both, or symbols.
enum Covers : unsigned
{
    kJapanese = 1,
    kKorean = 2,
    kSymbols = 4,
};

struct SystemFont
{
    std::vector<char> data;
    int index = 0; // the face in a collection (.ttc)
    unsigned covers = 0;
};

std::vector<char> Bytes(const std::filesystem::path& path)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return {};
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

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
                             "/usr/share/fonts/noto/NotoSansSymbols-Bold.ttf",
                             "/usr/share/fonts/truetype/noto/NotoSansSymbols-Bold.ttf",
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
            std::vector<char> data = Bytes(path);
            if (data.empty()) continue;
            found.push_back({std::move(data), 0, covers});
            covered |= covers;
        }
        return found;
    }();
    return fonts;
}

std::filesystem::path gEmojiFolder;

// Recharged's emoji font: Twemoji in colour layers, which FreeType draws.
// Empty without it (or without FreeType: its glyphs are blank then).
const std::vector<char>& EmojiFont()
{
#ifdef IMGUI_ENABLE_FREETYPE
    static const std::vector<char> font = Bytes(gEmojiFolder / "Twemoji.Mozilla.ttf");
#else
    static const std::vector<char> font;
#endif
    return font;
}

ImVector<ImWchar> Ranges(std::vector<std::uint32_t> characters)
{
    std::sort(characters.begin(), characters.end());
    ImVector<ImWchar> ranges;
    for (const std::uint32_t c : characters)
    {
        if (c == 0 || c > IM_UNICODE_CODEPOINT_MAX) continue;
        if (!ranges.empty() && std::uint32_t(ranges.back()) + 1 >= c) ranges.back() = ImWchar(c);
        else
        {
            ranges.push_back(ImWchar(c));
            ranges.push_back(ImWchar(c));
        }
    }
    ranges.push_back(0);
    return ranges;
}

// A font's missing characters. (The atlas reads the ranges when it builds.)
struct Merged
{
    ImVector<ImWchar> emoji, others, all;
    std::vector<std::uint32_t> invisible;

    Merged() = default;
    explicit Merged(const platform::GlyphSet& glyphs)
        : emoji(Ranges(glyphs.emoji)), others(Ranges(glyphs.letters)), invisible(glyphs.invisible)
    {
        auto both = glyphs.letters;
        both.insert(both.end(), glyphs.emoji.begin(), glyphs.emoji.end());
        all = Ranges(std::move(both));
    }
};

bool Any(const ImVector<ImWchar>& ranges) { return ranges.Size > 1; }

void MergeFont(ImFontAtlas& atlas, float pixels, const std::vector<char>& data, int index, bool coloured,
               const ImVector<ImWchar>& ranges)
{
    ImFontConfig config;
    config.MergeMode = true;
    config.FontDataOwnedByAtlas = false;
    config.FontNo = index;
    config.OversampleH = 2;
    config.OversampleV = 1;
    config.PixelSnapH = false;
#ifdef IMGUI_ENABLE_FREETYPE
    if (coloured)
        config.FontBuilderFlags = ImGuiFreeTypeBuilderFlags_LoadColor | ImGuiFreeTypeBuilderFlags_NoHinting;
#else
    (void)coloured;
#endif
    atlas.AddFontFromMemoryTTF(const_cast<char*>(data.data()), static_cast<int>(data.size()), pixels, &config,
                               ranges.Data);
}

// The first font that has a character draws it.
void Merge(ImFontAtlas& atlas, float pixels, const Merged& glyphs)
{
    const auto& emoji = EmojiFont();
    if (Any(glyphs.emoji) && !emoji.empty()) MergeFont(atlas, pixels, emoji, 0, true, glyphs.emoji);
    if (Any(glyphs.all))
    {
        // (What the emoji font lacks may be a symbol: 🗕.)
        bool symbols = false;
        for (const auto& font : SystemFonts())
        {
            MergeFont(atlas, pixels, font.data, font.index, false, glyphs.all);
            symbols |= (font.covers & kSymbols) != 0;
        }
        // No symbols on this system (the Switch): the emoji font has some (❤).
        if (!symbols && Any(glyphs.others) && !emoji.empty())
            MergeFont(atlas, pixels, emoji, 0, true, glyphs.others);
    }
    // A clear pixel without a width: none of the fonts is sure to have them,
    // and the emoji font makes them as wide as a picture.
    for (const std::uint32_t c : glyphs.invisible)
        if (c <= IM_UNICODE_CODEPOINT_MAX)
            atlas.AddCustomRectFontGlyph(atlas.Fonts.back(), ImWchar(c), 1, 1, 0.0f);
}

Merged gNoted;
std::uint64_t gBuilt = 0;
} // namespace

void UseEmojiFont(const std::filesystem::path& folder) { gEmojiFolder = folder; }

void PrepareNameGlyphs()
{
    gBuilt = platform::NameGlyphsVersion();
    gNoted = Merged(platform::NameGlyphs());
}

void MergeNameGlyphs(ImFontAtlas& atlas, float pixels) { Merge(atlas, pixels, gNoted); }

void MergeGlyphsOf(ImFontAtlas& atlas, float pixels, std::string_view utf8)
{
    const auto glyphs = platform::MissingGlyphs(utf8);
    if (glyphs.Empty()) return;
    // (Kept with the texts' fonts, until they are built.)
    static std::deque<Merged> kept;
    if (kept.size() >= 64) kept.pop_front();
    Merge(atlas, pixels, kept.emplace_back(glyphs));
}

ImVector<ImWchar> RangesOf(std::string_view utf8)
{
    std::vector<std::uint32_t> characters{' '};
    for (const char* at = utf8.data(), *const end = at + utf8.size(); at < end;)
    {
        unsigned int c = 0;
        const int length = ImTextCharFromUtf8(&c, at, end);
        if (length <= 0) break;
        at += length;
        characters.push_back(c);
    }
    return Ranges(std::move(characters));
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
