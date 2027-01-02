// What the menus use of SDL3 and sdl3on2 does not have.
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_time.h>

#include <switch.h>

#include <ctime>

bool SDL_OpenURL(const char*) { return SDL_SetError("The Switch opens no links"); }

bool SDL_TimeToDateTime(Sint64 ticks, SDL_DateTime* dt, bool localTime)
{
    if (!dt) return SDL_SetError("No date to fill");
    const Sint64 seconds = ticks / 1000000000 - (ticks % 1000000000 < 0 ? 1 : 0);
    TimeCalendarTime time{};
    TimeCalendarAdditionalInfo info{};
    // The console's own time zone; without it, UTC.
    if (localTime && seconds >= 0 && R_SUCCEEDED(timeToCalendarTimeWithMyRule(u64(seconds), &time, &info)))
    {
        *dt = {time.year, time.month, time.day, time.hour, time.minute, time.second,
               int(ticks - seconds * 1000000000), int(info.wday), int(info.offset)};
        return true;
    }
    const std::time_t at = std::time_t(seconds);
    std::tm utc{};
    if (!gmtime_r(&at, &utc)) return SDL_SetError("Not a date");
    *dt = {utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec,
           int(ticks - seconds * 1000000000), utc.tm_wday, 0};
    return true;
}
