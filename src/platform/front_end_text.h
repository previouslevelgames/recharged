#pragma once

// The front end's texts for the game module's own drawing: the font of a text
// instance, what it has and how wide it draws.
#include "Game/FE/feFontResource.h"
#include "Game/FE/feText.h"
#include "Game/FE/tlTextInstance.h"
#include "NL/nlFont.h"

#include <iterator>

namespace mscharged::platform {
// Null while the text's font isn't loaded.
inline const nlFont* FontOf(const TLTextInstance* text)
{
    const auto* component = static_cast<const FEText*>(text->m_component);
    if (!component || !component->m_pFeFontResource || !component->m_pFeFontResource->IsValid()) return nullptr;
    return component->m_pFeFontResource->GetFontReference();
}

inline bool FontHas(const nlFont* font, unsigned short c)
{
    if (c < 0x20 || c == 0x7F) return false;
    if (c < 0x7F) return font->m_GlyphLookup[c - 0x20].IsValid();
    return font->GetExtendedFontChar(c) != '?';
}

// The width of `text` in one row, in the font's units (as the text box
// measures it); 0 for a text longer than 63 units.
inline unsigned TextWidth(const nlFont* font, const unsigned short* text)
{
    unsigned short chars[64];
    for (unsigned n = 0; text[n]; ++n)
        if (n + 1 >= std::size(chars)) return 0;
    const FontCharString string(text, font, chars);
    return font->GetStringWidth(string, true, 0, false);
}
} // namespace mscharged::platform
