#pragma once

#include "platform/json.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace mscharged::platform
{
// A player's flag as the Recharged WFC server tells it: `country`, a
// country's two capital letters, and `region` for a home nation of the
// United Kingdom (ENG, NIR, SCT, WLS; servers from 1.3.48). Both in one code,
// the flags' (overlay/flags.h): "CH", "GB-ENG"; empty for no flag.
inline std::string CountryCode(const JsonValue& country, const JsonValue& region)
{
    const auto capitals = [](std::string_view text) {
        return std::all_of(text.begin(), text.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
    };
    if (!country.IsString() || country.Text().size() != 2 || !capitals(country.Text())) return {};
    if (!region.IsString() || region.Text().size() != 3 || !capitals(region.Text())) return country.Text();
    return country.Text() + "-" + region.Text();
}
} // namespace mscharged::platform
