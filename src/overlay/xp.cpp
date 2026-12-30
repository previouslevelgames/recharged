#include "overlay/xp.h"

#include "bootstrap/texts.h"

#include <algorithm>
#include <cmath>

namespace mscharged::overlay
{
std::string XpCount(const platform::MarioStrikersXp& xp)
{
    if (!xp.for_level) return texts::T("menus.xp.max");
    return texts::T("menus.xp.count",
                    {{"xp", std::to_string(xp.in_level)}, {"required", std::to_string(*xp.for_level)}});
}

float XpFill(const platform::MarioStrikersXp& xp)
{
    if (!xp.for_level || *xp.for_level <= 0) return 1.0f;
    return std::clamp(float(double(xp.in_level) / double(*xp.for_level)), 0.0f, 1.0f);
}

std::string XpHint(const platform::MarioStrikersXp& xp)
{
    if (xp.daily_bonus)
        return xp.boosted_left > 0 ? texts::T("menus.xp.daily_and_double") : texts::T("menus.xp.daily");
    return xp.boosted_left > 0 ? texts::Count("menus.xp.double_matches", xp.boosted_left) : std::string();
}

std::string XpOfMatch(const platform::MarioStrikersMatchXp& match)
{
    if (match.Pending()) return texts::T("menus.xp.to_come");
    if (match.status == "none")
        return match.reason == "forfeit"     ? texts::T("menus.xp.forfeit")
               : match.reason == "too_short" ? texts::T("menus.xp.too_short")
                                             : "";
    std::string parts;
    const auto add = [&](const std::string& part) { parts += (parts.empty() ? "" : "  \xC2\xB7  ") + part; };
    const auto part = [&](const char* id, std::int64_t xp) {
        if (xp != 0) add(texts::T(id, {{"xp", std::to_string(xp)}}));
    };
    part("menus.xp.match", match.match);
    part("menus.xp.goals", match.goals);
    part("menus.xp.win", match.win);
    part("menus.xp.double", match.boost);
    if (match.reduction != 0)
    {
        // Why it was halved, once or twice.
        std::string why;
        for (const std::string& rule : match.reduced_by)
        {
            const char* text = rule == "same_opponent" ? texts::T("menus.xp.same_opponent")
                             : rule == "quick_match"   ? texts::T("menus.xp.quick_match")
                                                       : nullptr;
            if (text) why += (why.empty() ? "" : ", ") + std::string(text);
        }
        add((why.empty() ? std::string() : why + " ") + std::to_string(match.reduction));
    }
    part("menus.xp.daily_bonus", match.daily_bonus);
    return parts;
}

platform::MarioStrikersXp XpBetween(const platform::MarioStrikersXp& before, const platform::MarioStrikersXp& after,
                                    float part)
{
    const double from = double(before.level) + XpFill(before), to = double(after.level) + XpFill(after);
    if (part >= 1.0f || from >= to) return after;
    const double at = from + (to - from) * std::max(part, 0.0f);
    platform::MarioStrikersXp shown = after;
    shown.level = std::min(std::int64_t(at), after.level);
    if (shown.level < after.level) shown.for_level = before.for_level;
    if (shown.for_level) shown.in_level = std::int64_t((at - double(shown.level)) * double(*shown.for_level));
    return shown;
}
} // namespace mscharged::overlay
