#pragma once

#include "bootstrap/texts.h"
#include "platform/match_replay_file.h"

#include <string>

// Who played a replay's sides, the same on the launcher's Replays page and the
// game's REPLAYS.
namespace mscharged::launcher
{
// A side's players by name, a party's two as "Leader & Partner" (a local
// player 2 a guest), "?" for none.
inline std::string TeamNames(const std::string& name, int name_kind, const std::string& partner, int partner_kind)
{
    std::string names = name_kind == replay::kNameCpu ? std::string(texts::T("settings.replays.stats.cpu"))
                      : name.empty()                  ? std::string("?")
                                                      : name;
    if (partner_kind == replay::kNameGuest) names += std::string(" & ") + texts::T("settings.replays.stats.guest");
    else if (!partner.empty()) names += " & " + partner;
    return names;
}

inline std::string ReplaySideNames(const replay::FileInfo& info, int side)
{
    return TeamNames(info.names[side], info.name_kinds[side], info.partners[side], info.partner_kinds[side]);
}
} // namespace mscharged::launcher
