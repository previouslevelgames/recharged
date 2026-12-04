#include "platform/ranked_ticket.h"

#include "third_party/monocypher/monocypher-ed25519.h"

#include <cstring>

namespace mscharged::platform
{
namespace
{
constexpr unsigned kFieldBytes = 12;
constexpr unsigned char kDomain[4] = {'R', 'R', 'T', '1'};

std::uint32_t Read32(const unsigned char* bytes)
{
    return std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8 | std::uint32_t(bytes[2]) << 16
        | std::uint32_t(bytes[3]) << 24;
}
} // namespace

std::optional<RankedTicket> CheckRankedTicket(const unsigned char* ticket, const unsigned char* key)
{
    if (!ticket || !key) return std::nullopt;
    unsigned char signed_bytes[sizeof kDomain + kFieldBytes];
    std::memcpy(signed_bytes, kDomain, sizeof kDomain);
    std::memcpy(signed_bytes + sizeof kDomain, ticket, kFieldBytes);
    if (crypto_ed25519_check(ticket + kFieldBytes, key, signed_bytes, sizeof signed_bytes) != 0)
        return std::nullopt;
    RankedTicket fields;
    fields.profile = Read32(ticket);
    fields.elo = std::int32_t(Read32(ticket + 4));
    fields.signed_at = Read32(ticket + 8);
    return fields;
}

bool RankedTicketsTogether(const RankedTicket& first, const RankedTicket& second)
{
    const std::uint32_t apart =
        first.signed_at > second.signed_at ? first.signed_at - second.signed_at : second.signed_at - first.signed_at;
    return apart <= kRankedTicketsApart;
}

DraftTickets CheckDraftTickets(const DraftTicketEntry (&entries)[2], int own_machine, const unsigned char* key)
{
    DraftTickets result;
    if (!key)
    {
        result.refusal = "this game has no ticket, nor the server's key";
        return result;
    }
    if (entries[0].machine == entries[1].machine)
    {
        result.refusal = "both entries name the same machine";
        return result;
    }
    std::optional<RankedTicket> tickets[2];
    for (int n = 0; n < 2; ++n)
    {
        const bool own = entries[n].machine == own_machine;
        tickets[n] = CheckRankedTicket(entries[n].ticket, key);
        if (!tickets[n])
            result.refusal = own ? "this game's ticket does not check" : "the opponent's ticket does not check";
        else if (!entries[n].profile || tickets[n]->profile != entries[n].profile)
            result.refusal =
                own ? "this game's ticket is not its WFC profile's" : "the opponent's ticket is another WFC profile's";
        if (result.refusal) return result;
    }
    if (!RankedTicketsTogether(*tickets[0], *tickets[1]))
    {
        result.refusal = "the two tickets were signed more than two minutes apart";
        return result;
    }
    for (int n = 0; n < 2; ++n)
        result.elo[n] = tickets[n]->elo;
    return result;
}
} // namespace mscharged::platform
