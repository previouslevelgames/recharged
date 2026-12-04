// RANKED tickets (platform/ranked_ticket): the server's signature checks, and
// a ticket that was changed or signed by another key does not; a RANKED
// draft goes on with the two players' own tickets only.
#include "platform/ranked_ticket.h"

#include "third_party/monocypher/monocypher-ed25519.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace mscharged::platform;

namespace
{
int failures = 0;
void Check(bool ok, const char* what)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

std::vector<unsigned char> Bytes(const char* hex)
{
    std::vector<unsigned char> bytes;
    for (std::size_t n = 0; hex[n] && hex[n + 1]; n += 2)
        bytes.push_back((unsigned char)std::stoul(std::string(hex + n, 2), nullptr, 16));
    return bytes;
}

// The server's test ticket (recharged-wfc-srv, src/profiles/ranked_ticket.rs):
// key from seed 2a…2a, WFC profile 1000000001, ELO 1234, signed at 1764800000.
constexpr const char* kKey = "197f6b23e16c8532c6abc838facd5ea789be0c76b2920334039bfa8b3d368d61";
constexpr const char* kTicket = "01ca9a3bd204000000b630691a9716a5514c7bc8bc3156b1abc98c7427c9a817"
                                "69a35cd84597d415c59d2db741671977d0a64c3229d9dc6be2f5cf2604eda27d"
                                "5c530f6366fddc3a872e400c";

// A key as the server's (TicketKey::from_seed): its secret and public halves.
struct Signer
{
    unsigned char secret[64];
    unsigned char key[kRankedTicketKeyBytes];
    explicit Signer(unsigned char seed_byte)
    {
        unsigned char seed[32];
        std::memset(seed, seed_byte, sizeof seed);
        crypto_ed25519_key_pair(secret, key, seed);
    }
    // TicketKey::sign: profile, ELO and time little-endian, then the
    // signature of "RRT1" and those.
    std::vector<unsigned char> Sign(std::uint32_t profile, std::int32_t elo, std::uint32_t at) const
    {
        std::vector<unsigned char> ticket(kRankedTicketBytes);
        const std::uint32_t fields[3] = {profile, std::uint32_t(elo), at};
        for (int field = 0; field < 3; ++field)
            for (int byte = 0; byte < 4; ++byte)
                ticket[field * 4 + byte] = (unsigned char)(fields[field] >> (8 * byte));
        unsigned char signed_bytes[16] = {'R', 'R', 'T', '1'};
        std::memcpy(signed_bytes + 4, ticket.data(), 12);
        crypto_ed25519_sign(ticket.data() + 12, secret, signed_bytes, sizeof signed_bytes);
        return ticket;
    }
};

// Whether the draft was refused for `reason` (a part of its words).
bool RefusedFor(const DraftTickets& checked, const char* reason)
{
    return checked.refusal && std::strstr(checked.refusal, reason);
}

// A RANKED draft as seen by this game, machine 0, logged in as profile
// kOwn, against machine 1, which DWC connected as profile kOpponent.
constexpr std::uint32_t kOwn = 1000000000u, kOpponent = 1000000002u, kFriend = 1000000005u;
constexpr std::uint32_t kAt = 1764800000u;

void CheckDrafts()
{
    const Signer server(0x2a);
    Check(std::memcmp(server.key, Bytes(kKey).data(), kRankedTicketKeyBytes) == 0,
          "the test key is the server's test key");
    Check(server.Sign(1000000001u, 1234, 1764800000u) == Bytes(kTicket), "the test signer signs as the server");

    const auto own = server.Sign(kOwn, 1200, kAt);
    const auto opponent = server.Sign(kOpponent, 800, kAt + 30);
    auto draft = [&](const std::vector<unsigned char>& mine, const std::vector<unsigned char>& theirs,
                     const unsigned char* key = nullptr, int their_machine = 1, std::uint32_t their_profile = kOpponent)
    {
        const DraftTicketEntry entries[2] = {{0, mine.data(), kOwn}, {their_machine, theirs.data(), their_profile}};
        return CheckDraftTickets(entries, 0, key ? key : server.key);
    };

    // Two honest players: each ELO, as signed.
    DraftTickets checked = draft(own, opponent);
    Check(!checked.refusal, "two players' own tickets go on");
    Check(checked.elo[0] == 1200 && checked.elo[1] == 800, "their ELOs");
    // Either entry first: the host orders them.
    {
        const DraftTicketEntry entries[2] = {{1, opponent.data(), kOpponent}, {0, own.data(), kOwn}};
        checked = CheckDraftTickets(entries, 0, server.key);
        Check(!checked.refusal && checked.elo[0] == 800 && checked.elo[1] == 1200, "the other entry first");
    }
    checked = draft(own, server.Sign(kOpponent, -1, kAt));
    Check(!checked.refusal && checked.elo[1] == -1, "a ticket without an ELO goes on, without one");

    // This game has no ticket, so no key to check with.
    const DraftTicketEntry entries[2] = {{0, own.data(), kOwn}, {1, opponent.data(), kOpponent}};
    Check(RefusedFor(CheckDraftTickets(entries, 0, nullptr), "no ticket"), "no key of its own: refused");

    // A host that names one machine twice.
    Check(RefusedFor(draft(own, opponent, nullptr, 0), "same machine"), "one machine twice: refused");

    // The opponent sends a friend's ticket (a higher ELO, the server's
    // signature): it is not the profile DWC connected.
    Check(RefusedFor(draft(own, server.Sign(kFriend, 1800, kAt)), "another WFC profile"),
          "the opponent's ticket of another profile: refused");
    // DWC knows no profile for the opponent.
    Check(RefusedFor(draft(own, opponent, nullptr, 1, 0), "another WFC profile"),
          "an opponent without a profile: refused");
    // This game's own ticket is another profile's (another login's).
    Check(RefusedFor(draft(server.Sign(kFriend, 1200, kAt), opponent), "not its WFC profile"),
          "this game's ticket of another profile: refused");

    // The opponent signs a ticket of their own, or changes the server's.
    const Signer cheat(0x17);
    Check(RefusedFor(draft(own, cheat.Sign(kOpponent, 1800, kAt)), "opponent's ticket does not check"),
          "a ticket of another key: refused");
    auto changed = opponent;
    changed[4] ^= 0x04;
    Check(RefusedFor(draft(own, changed), "opponent's ticket does not check"), "a changed ELO: refused");
    // ...or sends none: a zeroed entry.
    Check(RefusedFor(draft(own, std::vector<unsigned char>(kRankedTicketBytes, 0)), "opponent's ticket does not check"),
          "no ticket: refused");
    // This game checks with the key of its own ticket, so another server's
    // tickets do not go together with its own.
    Check(RefusedFor(draft(own, opponent, cheat.key), "this game's ticket does not check"),
          "another key than the tickets': refused");

    // An old ticket of the opponent's, from a draft before.
    Check(!draft(own, server.Sign(kOpponent, 800, kAt - kRankedTicketsApart)).refusal, "two minutes apart go on");
    Check(RefusedFor(draft(own, server.Sign(kOpponent, 800, kAt - kRankedTicketsApart - 1)), "two minutes"),
          "an older ticket: refused");
}
} // namespace

int main()
{
    const auto key = Bytes(kKey);
    const auto ticket = Bytes(kTicket);
    Check(key.size() == kRankedTicketKeyBytes && ticket.size() == kRankedTicketBytes, "the test vector's sizes");

    const auto fields = CheckRankedTicket(ticket.data(), key.data());
    Check(fields.has_value(), "the server's ticket checks");
    Check(fields && fields->profile == 1000000001u, "its profile");
    Check(fields && fields->elo == 1234, "its ELO");
    Check(fields && fields->signed_at == 1764800000u, "its time");

    // Another ELO under the same signature, a changed signature, another key.
    auto changed = ticket;
    changed[4] ^= 1;
    Check(!CheckRankedTicket(changed.data(), key.data()), "a changed ELO does not check");
    changed = ticket;
    changed[40] ^= 0x80;
    Check(!CheckRankedTicket(changed.data(), key.data()), "a changed signature does not check");
    auto other = key;
    other[0] ^= 1;
    Check(!CheckRankedTicket(ticket.data(), other.data()), "another key does not check");
    Check(!CheckRankedTicket(nullptr, key.data()) && !CheckRankedTicket(ticket.data(), nullptr), "no ticket, no key");

    // Two minutes apart at most.
    RankedTicket first, second;
    first.signed_at = 1764800000u;
    second.signed_at = first.signed_at + kRankedTicketsApart;
    Check(RankedTicketsTogether(first, second) && RankedTicketsTogether(second, first), "two minutes apart go together");
    second.signed_at += 1;
    Check(!RankedTicketsTogether(first, second) && !RankedTicketsTogether(second, first), "more do not");

    CheckDrafts();

    if (failures) return EXIT_FAILURE;
    std::puts("ranked ticket: ok");
    return EXIT_SUCCESS;
}
