#pragma once

// The floating-point control register of the calling thread: MXCSR on
// x86-64, FPCR on arm64. The simulation must run with the same rounding and
// denormals on every machine of a match, whatever a library or a driver set
// on the thread before.

#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace mscharged::platform
{
#if defined(__aarch64__)
// RMode (bits 23:22) not round to nearest, FZ (24) and FIZ (0) flushing
// denormals to zero, AH (1) the alternate handling of FEAT_AFP.
inline constexpr std::uint64_t kFpNonStandard = (3ull << 22) | (1ull << 24) | (1ull << 1) | 1ull;

inline std::uint64_t FpControl()
{
    std::uint64_t value;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(value));
    return value;
}

inline void SetFpControl(std::uint64_t value)
{
    __asm__ __volatile__("msr fpcr, %0" : : "r"(value));
}
#elif defined(__x86_64__) || defined(_M_X64)
// RC (bits 14:13) not round to nearest, FTZ (15) and DAZ (6) flushing
// denormals to zero.
inline constexpr std::uint64_t kFpNonStandard = 0x6000u | 0x8000u | 0x40u;

inline std::uint64_t FpControl()
{
    return _mm_getcsr();
}

inline void SetFpControl(std::uint64_t value)
{
    _mm_setcsr(static_cast<unsigned int>(value));
}
#else
inline constexpr std::uint64_t kFpNonStandard = 0;

inline std::uint64_t FpControl()
{
    return 0;
}

inline void SetFpControl(std::uint64_t) {}
#endif

// Round to nearest without flushing denormals, as IEEE 754 and the Wii's
// game code expect. Returns the register as it was.
inline std::uint64_t StandardFpEnvironment()
{
    const std::uint64_t was = FpControl();
    if (was & kFpNonStandard) SetFpControl(was & ~kFpNonStandard);
    return was;
}
} // namespace mscharged::platform
