// SDL3's SDL_misc.h for the Switch, which sdl3on2 does not have.
#pragma once

#include <SDL3/SDL_stdinc.h>

#ifdef __cplusplus
extern "C" {
#endif
// The console has no browser for homebrew to open: always false
// (src/platform/switch/sdl3_extra.cpp).
bool SDL_OpenURL(const char* url);
#ifdef __cplusplus
}
#endif
