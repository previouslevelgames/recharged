#pragma once
#include <cmath>
#include <cstdint>

namespace mscharged
{
// Host seed for the original Newton refinements used by the graphics preview.
// This computes a real reciprocal square root. It does not reproduce the Wii
// frsqrte estimate's bit pattern; console floating-point parity remains pending.
inline double NativeReciprocalSqrtEstimate(double value)
{
    return 1.0 / std::sqrt(value);
}

// The Wii's float-to-int conversion (fctiwz with exceptions off): truncate toward
// zero; NaN and values below -2^31 give 0x80000000, values from 2^31 up give
// 0x7FFFFFFF. A host cast of those values is undefined, so they are spelled out.
inline std::int32_t WiiFloatToS32(float value)
{
    if (std::isnan(value) || value < -2147483648.0f)
        return INT32_MIN;
    if (value >= 2147483648.0f)
        return INT32_MAX;
    return static_cast<std::int32_t>(value);
}

// The original (short)(10430.378f * radians) and (u16)(s32)(...) conversions:
// the low 16 bits of the Wii conversion. A NaN angle becomes 0, as on the console,
// instead of stopping the game.
inline std::uint16_t NativeFixedAngle16(float radians)
{
    const float scaled = 10430.378f * radians;
    return static_cast<std::uint16_t>(static_cast<std::uint32_t>(WiiFloatToS32(scaled)));
}
}
