if(NINTENDO_SWITCH)
    # devkitPro has SDL2 only (switch-sdl2): sdl3on2 offers the SDL3 API on it,
    # as in new-coke's Strikers port.
    mscharged_prepare_dependency(sdl3on2 MSCHARGED_SDL3ON2_PREPARED)
    function(mscharged_add_sdl)
        set(NX ON)
        set(portlibs "$ENV{DEVKITPRO}/portlibs/switch/lib")
        if(MSCHARGED_SWITCH_DEKO3D)
            # Stub out libSDL2's unused EGL video driver so switch-mesa (libEGL,
            # libGLESv2, libglapi) is never linked alongside vendored uam.
            add_library(charged_switch_egl_stub STATIC "${CMAKE_SOURCE_DIR}/src/platform/switch/egl_stub.c")
            set(SDL2_LIBRARIES "${portlibs}/libSDL2.a" charged_switch_egl_stub nx stdc++ m)
        else()
            # SDL2's own link order.
            set(SDL2_LIBRARIES "${portlibs}/libSDL2.a" "${portlibs}/libEGL.a" "${portlibs}/libglapi.a"
                "${portlibs}/libdrm_nouveau.a" "${portlibs}/libGLESv2.a" nx stdc++ m)
        endif()
        add_subdirectory("${MSCHARGED_SDL3ON2_PREPARED}" "${CMAKE_CURRENT_BINARY_DIR}/extern/sdl3on2" EXCLUDE_FROM_ALL)
    endfunction()
    mscharged_add_sdl()
    add_dependencies(sdl3on2 verify_prepared)
    add_library(SDL3::SDL3-static ALIAS sdl3on2)
    add_library(SDL3::SDL3 ALIAS sdl3on2)
    return()
endif()

mscharged_prepare_dependency(sdl MSCHARGED_SDL_PREPARED)
# libusb for GameCube adapters in Wii U mode: MSCHARGED_SDL_LIBUSB.
include(cmake/LibUSB.cmake)

function(mscharged_add_sdl)
    # This SDL pin deliberately adds extra escapes for legacy macro evaluation.
    # Keep that behavior scoped to SDL when CMake 4.4+ adds CMP0219.
    if(POLICY CMP0219)
        set(CMAKE_POLICY_DEFAULT_CMP0219 OLD)
    endif()
    set(SDL_SHARED OFF)
    set(SDL_STATIC ON)
    set(SDL_TEST_LIBRARY OFF)
    set(SDL_TESTS OFF)
    set(SDL_EXAMPLES OFF)
    set(SDL_INSTALL OFF)
    # Loaded at run time (SDL_HIDAPI_LIBUSB_SHARED), never linked.
    set(SDL_HIDAPI_LIBUSB ${MSCHARGED_SDL_LIBUSB})
    add_subdirectory("${MSCHARGED_SDL_PREPARED}" "${CMAKE_CURRENT_BINARY_DIR}/extern/sdl" EXCLUDE_FROM_ALL)
endfunction()
mscharged_add_sdl()
add_dependencies(SDL3-static verify_prepared)
# The libusb SDL loads ("libusb-1.0.so.0", "libusb-1.0.dll"), empty without:
# the adapter status (src/platform/gamecube_adapter.cpp) names it.
get_directory_property(MSCHARGED_LIBUSB_LIBRARY DIRECTORY "${MSCHARGED_SDL_PREPARED}" DEFINITION SDL_LIBUSB_DYNAMIC)
string(REPLACE "\"" "" MSCHARGED_LIBUSB_LIBRARY "${MSCHARGED_LIBUSB_LIBRARY}")
if(TARGET mscharged_libusb)
    add_dependencies(SDL3-static mscharged_libusb)
endif()
if(MSCHARGED_LIBUSB_LIBRARY)
    message(STATUS "GameCube adapters in Wii U mode: SDL loads ${MSCHARGED_LIBUSB_LIBRARY}")
elseif(MSCHARGED_SDL_LIBUSB)
    message(WARNING "No libusb development files found: this build cannot use GameCube controller "
                    "adapters in Wii U mode. Install them (libusb-1.0-0-dev, libusb1-devel or libusb) "
                    "and configure again.")
endif()
