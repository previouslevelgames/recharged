#pragma once

// RANKED tickets (docs/COMPETITIVE.md, "RANKED tickets"). A RANKED draft
// outside a set sorts its two players by their mariostrikers.gg ELO, which
// each game sends the other. The Recharged WFC server signs it: a ticket says
// a WFC profile's ELO and when the server said it, under the server's Ed25519
// signature, and a game checks the other's with the key that came with its
// own ticket.
//
// A ticket is 76 bytes: the WFC profile (u32), the ELO (i32, -1 for none),
// the Unix time it was signed at (u32), little-endian, then the signature of
// "RRT1" followed by those 12 bytes.

#include <cstdint>
#include <optional>

namespace mscharged::platform
{
constexpr unsigned kRankedTicketBytes = 76;
constexpr unsigned kRankedTicketKeyBytes = 32;
// Two tickets signed further apart than this, in seconds, are no draft's
// pair: the older one comes from an earlier draft. A game asks for its own
// every 30 seconds in RANKED.
constexpr std::uint32_t kRankedTicketsApart = 120;

struct RankedTicket
{
    std::uint32_t profile = 0;
    std::int32_t elo = -1; // none
    std::uint32_t signed_at = 0;
};

// The fields of `ticket` (kRankedTicketBytes) when `key`
// (kRankedTicketKeyBytes) signed them; nothing otherwise.
std::optional<RankedTicket> CheckRankedTicket(const unsigned char* ticket, const unsigned char* key);

// Whether two tickets were signed close enough together to be one draft's.
bool RankedTicketsTogether(const RankedTicket& first, const RankedTicket& second);

// One of a RANKED draft's two entries, as the checking game sees it: the
// machine it names, the ticket it carries (kRankedTicketBytes), and the WFC
// profile the game knows that machine by, 0 for none: its own login for
// itself, the profile DWC's matchmaking connected it to for the other.
struct DraftTicketEntry
{
    int machine = -1;
    const unsigned char* ticket = nullptr;
    std::uint32_t profile = 0;
};

// What a game makes of a RANKED draft's tickets: why it leaves the draft, or
// nothing and each entry's ELO (-1 for none).
struct DraftTickets
{
    const char* refusal = nullptr;
    std::int32_t elo[2] = {-1, -1};
};

// Checks a RANKED draft's two entries on the game of machine `own_machine`
// with the server's key that came with its own ticket (`key`, null without
// one): each ticket is signed by that key and is the profile its machine is
// known by, the two name two machines, and they were signed together.
DraftTickets CheckDraftTickets(const DraftTicketEntry (&entries)[2], int own_machine, const unsigned char* key);
} // namespace mscharged::platform
