// The connection quality before an online match (issue #226, tweak patch
// 0124). The game rates the slowest connection's round trip with one to four
// stars, by limits far above what Recharged's rollback plays well (four stars
// up to 160 ms). Its screen now rates it by how the rollback plays it
// (connection_ping.h) and shows the round trip beside the stars, in ms and in
// the rating's colour, in the font of the screen's timer text: FERender draws
// the stars moved over to make room, and the number after them. Before the
// transport has measured a round trip the stars show none and no number
// shows. Without a connection the stars stay the game's.
#if !defined(MSCHARGED_NATIVE) || !defined(MSCHARGED_GAME_MODULE) || !defined(MSCHARGED_TWEAKS)
#error The connection quality round trip belongs to the isolated original game module with tweaks
#endif

#include "platform/connection_ping.h"

#include "Game/FE/feFontResource.h"
#include "Game/FE/feRender.h"
#include "Game/FE/feText.h"
#include "Game/FE/tlComponent.h"
#include "Game/FE/tlComponentInstance.h"
#include "Game/FE/tlSlide.h"
#include "Game/FE/tlTextInstance.h"
#include "NL/nlColour.h"
#include "NL/nlFont.h"
#include "NL/nlTextBox.h"
#include "NL/platvmath.h"
#include "mscharged_competitive.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace {

namespace ping = mscharged::connection_ping;

// The screen's stars and timer text while it is up (cleared as it goes), the
// round trip it shows, and whether the transport measured one yet.
const void* sStars;
const TLTextInstance* sTimer;
unsigned sRoundTrip;
bool sMeasured;
bool sShown;
bool sLogged;

const nlFont* FontOf(const TLTextInstance* text)
{
    const auto* component = static_cast<const FEText*>(text->m_component);
    if (!component || !component->m_pFeFontResource || !component->m_pFeFontResource->IsValid()) return nullptr;
    return component->m_pFeFontResource->GetFontReference();
}

bool FontHas(const nlFont* font, unsigned short c)
{
    if (c < 0x20 || c == 0x7F) return false;
    if (c < 0x7F) return font->m_GlyphLookup[c - 0x20].IsValid();
    return font->GetExtendedFontChar(c) != '?';
}

// Where the pictures of the instances from `last`'s successor round to `last`
// (a slide's or an instance's children) are drawn, in the frame of `parent`,
// as FERender places them (its quads span -50 to 50 before their transform).
struct Extent
{
    float left = 0, right = 0, bottom = 0, top = 0;
    bool any = false;
};

void Measure(TLInstance* last, float time, const nlMatrix4& parent, Extent& extent)
{
    if (!last) return;
    for (TLInstance* instance = last->m_next;; instance = instance->m_next)
    {
        if (instance->IsValidAtTime(time) && instance->IsVisible() && instance->m_component->m_attributes.bVisible)
        {
            nlMatrix4 matrix;
            FERender::PushTransformMatrix(instance, parent, matrix);
            if (instance->GetType() == TLAT_IMAGE)
                for (const float x : {-50.0f, 50.0f})
                    for (const float y : {-50.0f, 50.0f})
                    {
                        const float px = x * matrix.m11 + y * matrix.m21 + matrix.m41;
                        const float py = x * matrix.m12 + y * matrix.m22 + matrix.m42;
                        if (!extent.any) extent = Extent{px, px, py, py, true};
                        extent.left = std::min(extent.left, px);
                        extent.right = std::max(extent.right, px);
                        extent.bottom = std::min(extent.bottom, py);
                        extent.top = std::max(extent.top, py);
                    }
            Measure(instance->pChildren, time, matrix, extent);
        }
        if (instance == last) break;
    }
}

} // namespace

extern "C" const char* mscharged_competitive_connection_stars(void* stars, void* timer, unsigned int round_trip_ms,
                                                              int connections)
{
    if (stars != sStars)
    {
        sStars = stars;
        sMeasured = sLogged = false;
    }
    sTimer = static_cast<const TLTextInstance*>(timer);
    sShown = false;
    if (connections <= 0) return nullptr;
    // A connection reports a made-up round trip until its ping is answered.
    if (round_trip_ms != ping::kUnmeasuredMs) sMeasured = true;
    if (!sMeasured) return "0";
    sRoundTrip = round_trip_ms;
    sShown = true;
    const ping::Band band = ping::BandOf(round_trip_ms);
    if (!sLogged)
    {
        sLogged = true;
        std::fprintf(stderr, "Connection quality: %u ms round trip, %d stars\n", round_trip_ms, band.stars);
    }
    static const char* const kSlides[] = {"0", "1", "2", "3", "4"};
    return kSlides[band.stars];
}

extern "C" void mscharged_competitive_connection_gone(void)
{
    sStars = nullptr;
    sTimer = nullptr;
    sMeasured = sShown = sLogged = false;
}

extern "C" void mscharged_competitive_connection_ping(void* instance, void* matrix, const void* view_matrix,
                                                      const void* colour, void* view)
{
    if (!sShown || instance != sStars || !sTimer) return;
    const nlFont* font = FontOf(sTimer);
    auto* component = static_cast<TLComponent*>(static_cast<TLComponentInstance*>(instance)->GetLibRefObject());
    TLSlide* slide = component ? component->GetActiveSlide() : nullptr;
    if (!font || !slide) return;
    nlMatrix4 identity;
    identity.SetIdentity();
    Extent stars;
    Measure(slide->pChildren, slide->GetCurrentTime(), identity, stars);
    const float height = stars.top - stars.bottom;
    if (!stars.any || height <= 0.0f) return;

    // The number, with its unit when the font has its letters.
    const bool unit = FontHas(font, ' ') && FontHas(font, 'm') && FontHas(font, 's');
    unsigned short text[16];
    ping::Format(sRoundTrip, unit, text);
    unsigned short chars[std::size(text)];
    const FontCharString string(text, font, chars);
    const int caps = int(font->m_Metrics.Ascent) - int(font->m_Metrics.InternalLeading);
    const float scale = ping::kCapsPerStarHeight * height / float(caps > 0 ? caps : font->m_Metrics.Ascent);
    const float width = float(font->GetStringWidth(string, true, 0, false)) * scale;

    // The stars and the number together where the stars were.
    const float gap = ping::kGapPerStarHeight * height;
    const float total = (stars.right - stars.left) + gap + width;
    const float move = (stars.left + stars.right - total) / 2.0f - stars.left;
    nlMatrix4& placed = *static_cast<nlMatrix4*>(matrix);
    const nlMatrix4 original = placed;
    nlMatrix4 shift;
    nlMakeTranslationMatrix(shift, move, 0.0f, 0.0f);
    nlMultMatrices(placed, shift, original);

    nlMatrix4 size, at, local, number, textMatrix;
    nlMakeScaleMatrix(size, scale, scale, 1.0f);
    nlMakeTranslationMatrix(at, stars.right + move + gap,
                            (stars.top + stars.bottom) / 2.0f - ping::kNumberDropPerStarHeight * height, 0.0f);
    nlMultMatrices(local, size, at);
    nlMultMatrices(number, local, original);
    nlMultMatrices(textMatrix, number, *static_cast<const nlMatrix4*>(view_matrix));

    // As a text instance draws, left aligned and centred on its line.
    nlTextBox::StringDrawInfo info{};
    info.String = string.m_pString;
    nlVector2 box;
    box.x = 4096.0f;
    box.y = float(font->m_Metrics.Height);
    nlTextBox::ProcessString(&string, font, box,
                             nlTextBox::AlignLeft | nlTextBox::VAlignCenter | nlTextBox::DontWrapOnSpaces
                                 | nlTextBox::FlipY,
                             &textMatrix, info);
    nlVector2 drawAt;
    drawAt.x = 0.0f;
    drawAt.y = box.y / 2.0f;
    nlColour tint;
    ConvertColour(tint, *static_cast<const nlFloatColour*>(colour));
    const unsigned rgb = ping::BandOf(sRoundTrip).rgb;
    tint.c[0] = static_cast<unsigned char>(rgb >> 16);
    tint.c[1] = static_cast<unsigned char>(rgb >> 8);
    tint.c[2] = static_cast<unsigned char>(rgb);
    nlTextBox::DrawString(info, drawAt, tint, static_cast<GLView*>(view));
}
