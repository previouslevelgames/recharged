// The part of SDL3's SDL_time.h the menus use, for the Switch: sdl3on2 does
// not have it.
#pragma once

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#ifndef SDL_SECONDS_TO_NS
#define SDL_SECONDS_TO_NS(S) (((Sint64)(S)) * 1000000000LL)
#endif

#ifdef __cplusplus
extern "C" {
#endif
typedef struct SDL_DateTime
{
    int year, month, day, hour, minute, second, nanosecond, day_of_week, utc_offset;
} SDL_DateTime;
// `ticks` (nanoseconds since 1970) as a date, in the console's time zone with
// `localTime` (src/platform/switch/sdl3_extra.cpp).
bool SDL_TimeToDateTime(Sint64 ticks, SDL_DateTime* dt, bool localTime);
#ifdef __cplusplus
}
#endif
