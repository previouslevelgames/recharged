include_guard(GLOBAL)

# Nintendo Switch homebrew, built like new-coke's Strikers port: devkitPro's
# devkitA64 and libnx (cmake/toolchains/NintendoSwitch.cmake), the SDL3 API
# through sdl3on2 on devkitPro's SDL2 (cmake/SDL.cmake), the native deko3d
# backend in Dawn's place (src/platform/switch/deko3d), and the game modules
# as static images (cmake/StaticGameImages.cmake). The program starts the game
# directly, without the launcher (cmake/SwitchProgram.cmake).
if(NOT MSCHARGED_BUILD_ORIGINAL_FRONTEND_DIAGNOSTIC OR MSCHARGED_BUILD_LAUNCHER OR BUILD_TESTING
        OR MSCHARGED_BUILD_GAME_STARTUP OR MSCHARGED_BUILD_SCENE_PREVIEW)
    message(FATAL_ERROR "The Switch build is the game alone: use the switch preset")
endif()
# Horizon has no dynamic loading: the game modules are always static images.
set(MSCHARGED_STATIC_GAME ON CACHE BOOL
    "Link the game modules into the program instead of loading them (no dynamic loading)" FORCE)
# GNU ld links whole archives as on Linux; devkitPro's platform does not say so.
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE "LINKER:--push-state,--whole-archive" "<LINK_ITEM>"
    "LINKER:--pop-state")
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)
# As CMake's own rule: once per link, though Aurora's archives need each other.
set(CMAKE_LINK_LIBRARY_WHOLE_ARCHIVE_ATTRIBUTES LIBRARY_TYPE=STATIC DEDUPLICATION=YES OVERRIDE=DEFAULT)
# No dynamic loading, so no libdl (CMake's generic platform names it).
set(CMAKE_DL_LIBS "")
# devkitPro's platform makes every module an archive, as it has no shared
# libraries; the game modules must stay linked targets to become images.
set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS TRUE)

set(_dk_libnx "$ENV{DEVKITPRO}/libnx")
if(NOT EXISTS "${_dk_libnx}/lib/libdeko3d.a")
    message(FATAL_ERROR "No libdeko3d.a in ${_dk_libnx}/lib")
endif()
add_library(charged_switch_deko3d STATIC IMPORTED GLOBAL)
set_target_properties(charged_switch_deko3d PROPERTIES
    IMPORTED_LOCATION "${_dk_libnx}/lib/libdeko3d.a"
    INTERFACE_INCLUDE_DIRECTORIES "${_dk_libnx}/include")

# The Wii disc reader in place of nod, whose Rust has no standard library here.
include(cmake/WiiDisc.cmake)
add_library(nod::nod ALIAS charged_wii_disc)
