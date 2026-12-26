// The game module's simulation profile (src/platform/sim_profile.cpp), built
// as the module of every release: outside network matches each simulates by
// its own release's rules; a friend match of one release keeps them, one of
// several takes the European revision 2's, as RANKED always does; and a
// module never takes rules it cannot simulate.
#include "mscharged_online_releases.h"
#include "mscharged_sim_profile.h"
#include "platform/game_release.h"

#include <cstdio>
#include <stdexcept>

// The launcher and the host decide by these which images play a replay.
static_assert(mscharged::kSimUsa == MSCHARGED_SIM_R4QE01 && mscharged::kSimEuropeRev1 == MSCHARGED_SIM_R4QP01_REV1
                  && mscharged::kSimEuropeRev2 == MSCHARGED_SIM_R4QP01_REV2
                  && mscharged::kSimJapan == MSCHARGED_SIM_R4QJ01 && mscharged::kSimKorea == MSCHARGED_SIM_R4QK01
                  && mscharged::kSimEuropeRev2 == MSCHARGED_SIM_CANONICAL,
              "The host's simulation profiles are not the game's");
// The launcher and the host tell the server by it how the game searches RANKED.
static_assert(mscharged::kOnlineVersionWord == MSCHARGED_ONLINE_VERSION_WORD,
              "The host's online version word is not the game's");
#if defined(VERSION_R4QP01_REV2)
constexpr auto kCode = mscharged::GameCode::Europe;
#elif defined(VERSION_R4QJ01)
constexpr auto kCode = mscharged::GameCode::Japan;
#elif defined(VERSION_R4QK01)
constexpr auto kCode = mscharged::GameCode::Korea;
#else
constexpr auto kCode = mscharged::GameCode::Usa;
#endif
static_assert(mscharged::OwnSimProfile(kCode) == MSCHARGED_SIM_NATIVE
                  && mscharged::SimProfiles(kCode) == MSCHARGED_SIM_SUPPORTED,
              "The host thinks this module simulates other rules than it does");

namespace
{
unsigned checks;
void Check(bool value, const char* message)
{
    ++checks;
    if (!value) throw std::runtime_error(message);
}

unsigned Resolve(unsigned a, unsigned b, bool ranked = false)
{
    const unsigned char natives[2] = {static_cast<unsigned char>(a), static_cast<unsigned char>(b)};
    return mscharged_sim_resolve(natives, 2, ranked ? 1 : 0);
}
} // namespace

int main()
{
    try
    {
        Check(mscharged_sim_profile() == MSCHARGED_SIM_NATIVE, "A module starts by another release's rules");

        Check(Resolve(MSCHARGED_SIM_R4QE01, MSCHARGED_SIM_R4QE01) == MSCHARGED_SIM_R4QE01,
              "Two USA machines leave the USA rules");
        Check(Resolve(MSCHARGED_SIM_R4QP01_REV2, MSCHARGED_SIM_R4QP01_REV2) == MSCHARGED_SIM_R4QP01_REV2,
              "Two European machines leave the European rules");
        Check(Resolve(MSCHARGED_SIM_R4QE01, MSCHARGED_SIM_R4QP01_REV2) == MSCHARGED_SIM_CANONICAL
                  && Resolve(MSCHARGED_SIM_R4QP01_REV2, MSCHARGED_SIM_R4QE01) == MSCHARGED_SIM_CANONICAL,
              "A USA and a European machine do not fall back to the European revision 2");
        Check(Resolve(MSCHARGED_SIM_R4QJ01, MSCHARGED_SIM_R4QK01) == MSCHARGED_SIM_CANONICAL,
              "Japan and Korea do not fall back to the European revision 2");
        Check(Resolve(0, MSCHARGED_SIM_R4QE01) == MSCHARGED_SIM_R4QE01, "A machine that does not say decides");
        Check(Resolve(0, 0) == MSCHARGED_SIM_NATIVE, "A LAN draft leaves the module's own rules");
        Check(Resolve(MSCHARGED_SIM_R4QE01, MSCHARGED_SIM_R4QE01, true) == MSCHARGED_SIM_CANONICAL
                  && Resolve(MSCHARGED_SIM_R4QK01, MSCHARGED_SIM_R4QK01, true) == MSCHARGED_SIM_CANONICAL,
              "RANKED between machines of one release leaves the European revision 2");
        Check(Resolve(MSCHARGED_SIM_R4QE01, MSCHARGED_SIM_R4QJ01, true) == MSCHARGED_SIM_CANONICAL,
              "RANKED between releases leaves the European revision 2");

        mscharged_sim_set_profile(MSCHARGED_SIM_CANONICAL);
        Check(mscharged_sim_profile() == MSCHARGED_SIM_CANONICAL, "A module refuses the canonical rules");
        Check(MSCHARGED_SIM_IS(MSCHARGED_SIM_EUROPE) && !MSCHARGED_SIM_IS(MSCHARGED_SIM_USA_JAPAN_KOREA),
              "The canonical rules are not the European ones");
        Check(!MSCHARGED_SIM_IS(MSCHARGED_SIM_R4QK01), "The canonical rules test the cone as Korea does");
        // Japan's rules in the Korean module, Korea's in every other.
        const unsigned foreign =
            (MSCHARGED_SIM_SUPPORTED & MSCHARGED_SIM_R4QK01) != 0 ? MSCHARGED_SIM_R4QJ01 : MSCHARGED_SIM_R4QK01;
        mscharged_sim_set_profile(foreign);
        Check(mscharged_sim_profile() == MSCHARGED_SIM_CANONICAL, "A module takes rules it cannot simulate");
        mscharged_sim_set_profile(MSCHARGED_SIM_R4QE01 | MSCHARGED_SIM_R4QP01_REV2);
        Check(mscharged_sim_profile() == MSCHARGED_SIM_CANONICAL, "A module takes two releases' rules at once");
        mscharged_sim_reset_profile();
        Check(mscharged_sim_profile() == MSCHARGED_SIM_NATIVE, "Leaving a network match keeps its rules");
        Check(MSCHARGED_SIM_IS(MSCHARGED_SIM_R4QK01) == (MSCHARGED_SIM_NATIVE == MSCHARGED_SIM_R4QK01),
              "Only the Korean module's own rules test the cone as Korea does");
#if defined(MSCHARGED_SIM_RUNTIME)
        Check(MSCHARGED_SIM_IS(MSCHARGED_SIM_USA_JAPAN_KOREA),
              "The module's own rules are not the USA's, Japan's or Korea's");
#else
        Check(MSCHARGED_SIM_NATIVE == MSCHARGED_SIM_CANONICAL, "Only the European module has one profile");
#endif

        std::printf("Simulation profile: %u checks passed.\n", checks);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
