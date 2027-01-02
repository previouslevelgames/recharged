#pragma once

namespace mscharged::platform
{
// This program runs on a console (the Nintendo Switch): no launcher, window,
// keyboard, mouse or browser. A PC build gets the same menus with the CMake
// option MSCHARGED_CONSOLE_MENUS, to look at and test them (never shipped).
#if defined(__SWITCH__) || defined(MSCHARGED_CONSOLE_MENUS)
inline constexpr bool kConsole = true;
#else
inline constexpr bool kConsole = false;
#endif
} // namespace mscharged::platform
