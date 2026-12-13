# libusb for SDL's GameCube adapter driver (cmake/SDL.cmake).
#
# The Wii U GameCube Controller Adapter (057E:0337, and third-party adapters
# switched to their "Wii U" mode) is no plain HID gamepad: it sends nothing
# until it gets its start command, and SDL reaches it only through libusb
# (SDL_libusb_required in SDL's hidapi). SDL loads libusb when its HID support
# starts and goes without it when it does not load, so the program never needs
# it to start. SDL then shows every controller in the adapter as a gamepad of
# its own (the GameCube family: src/platform/gamepad_bindings.cpp).
#
# - Linux: the system's libusb-1.0.so.0, found here through its development
#   files (libusb-1.0-0-dev, libusb1-devel, libusb). Without them the build
#   has no Wii U mode adapters; CI checks that it has.
# - Windows: libusb-1.0.dll, built from the pinned extern/libusb and put beside
#   the program. SDL's configure check reads the DLL's name from an import
#   library made here from libusb's export list, before the DLL is built.
# - macOS: off. macOS's own HID driver keeps the adapter, and libusb can take
#   it over only as root (Dolphin there relies on a separate driver).
#
# MSCHARGED_SDL_LIBUSB: whether SDL looks for libusb (SDL_HIDAPI_LIBUSB).
if(APPLE)
    set(MSCHARGED_SDL_LIBUSB OFF)
    return()
endif()
set(MSCHARGED_SDL_LIBUSB ON)
if(NOT WIN32)
    return()
endif()

mscharged_prepare_dependency(libusb MSCHARGED_LIBUSB_PREPARED)
set(_libusb "${MSCHARGED_LIBUSB_PREPARED}/libusb")
set(_libusb_generated "${CMAKE_CURRENT_BINARY_DIR}/generated/libusb")

# The devices SDL reaches through libusb (SDL_libusb_required), as Windows'
# device IDs name them. Our libusb lists no other device and asks none
# (patches/libusb 0001): one that never answers kept the program from starting.
set(_sdl "${CMAKE_CURRENT_SOURCE_DIR}/extern/sdl/src")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_sdl}/hidapi/SDL_hidapi.c" "${_sdl}/joystick/usb_ids.h")
file(READ "${_sdl}/hidapi/SDL_hidapi.c" _sdl_hidapi)
file(READ "${_sdl}/joystick/usb_ids.h" _sdl_usb_ids)
string(REGEX MATCH "SDL_libusb_required\\[\\] = {[^;]*" _sdl_hidapi "${_sdl_hidapi}")
string(REGEX MATCHALL "USB_VENDOR_[A-Z0-9_]+, USB_PRODUCT_[A-Z0-9_]+" _sdl_devices "${_sdl_hidapi}")
set(_libusb_devices "")
foreach(_device IN LISTS _sdl_devices)
    foreach(_name IN ITEMS VENDOR PRODUCT)
        string(REGEX MATCH "USB_${_name}_[A-Z0-9_]+" _macro "${_device}")
        if(NOT _sdl_usb_ids MATCHES "#define ${_macro} +0x([0-9a-fA-F]+)")
            message(FATAL_ERROR "SDL's usb_ids.h has no ${_macro}")
        endif()
        set(_${_name} "${CMAKE_MATCH_1}")
    endforeach()
    list(APPEND _libusb_devices "\"VID_${_VENDOR}&PID_${_PRODUCT}\"")
endforeach()
if(NOT _libusb_devices)
    message(FATAL_ERROR "SDL's list of libusb devices (SDL_libusb_required) was not found")
endif()
list(JOIN _libusb_devices ", " _libusb_devices)

# What libusb's configure script writes for a *-mingw* host (Windows backend,
# logging available but off unless LIBUSB_DEBUG asks for it, no hotplug
# thread: SDL finds new devices itself).
file(CONFIGURE OUTPUT "${_libusb_generated}/config.h" CONTENT [=[
/* libusb's config.h for the LLVM-MinGW build (cmake/LibUSB.cmake). */
#define DEFAULT_VISIBILITY /**/
#define ENABLE_LOGGING 1
#define PLATFORM_WINDOWS 1
#define PRINTF_FORMAT(a, b) __attribute__((__format__(__printf__, a, b)))
#define HAVE_STRUCT_TIMESPEC 1
#define HAVE_SYS_TIME_H 1
#define _WIN32_WINNT 0x0600
#define LIBUSB_WANTED_DEVICES @_libusb_devices@
]=] @ONLY)

enable_language(RC)
add_library(mscharged_libusb SHARED
    "${_libusb}/core.c"
    "${_libusb}/descriptor.c"
    "${_libusb}/hotplug.c"
    "${_libusb}/io.c"
    "${_libusb}/strerror.c"
    "${_libusb}/sync.c"
    "${_libusb}/os/events_windows.c"
    "${_libusb}/os/threads_windows.c"
    "${_libusb}/os/windows_common.c"
    "${_libusb}/os/windows_usbdk.c"
    "${_libusb}/os/windows_winusb.c"
    "${_libusb}/libusb-1.0.def"
    "${_libusb}/libusb-1.0.rc")
target_include_directories(mscharged_libusb PRIVATE "${_libusb_generated}" "${_libusb}")
# libusb's own MinGW flag; its packed structures include the SDK's
# pshpack1.h/poppack.h, which Clang reports as a pack change in a header.
target_compile_options(mscharged_libusb PRIVATE -fno-omit-frame-pointer -Wno-pragma-pack)
set_target_properties(mscharged_libusb PROPERTIES
    C_STANDARD 11
    C_EXTENSIONS ON
    OUTPUT_NAME libusb-1.0
    PREFIX ""
    # Beside recharged.exe, where SDL_LoadObject finds it; the import library
    # stays out of the way (nothing links it).
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/libusb")
add_dependencies(mscharged_libusb verify_prepared)

# SDL's FindLibUSB wants a library and SDL reads the DLL's name from its
# import library (dlltool --identify) while configuring; the DLL itself is
# only loaded at run time.
set(_libusb_import "${CMAKE_CURRENT_BINARY_DIR}/libusb/configure/libusb-1.0.dll.a")
if(NOT EXISTS "${_libusb_import}" OR "${_libusb}/libusb-1.0.def" IS_NEWER_THAN "${_libusb_import}")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/libusb/configure")
    execute_process(
        COMMAND "${CMAKE_DLLTOOL}" -m i386:x86-64 -d "${_libusb}/libusb-1.0.def" -l "${_libusb_import}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
set(LibUSB_INCLUDE_PATH "${_libusb}" CACHE PATH "libusb.h of the pinned libusb (cmake/LibUSB.cmake)" FORCE)
set(LibUSB_LIBRARY "${_libusb_import}" CACHE FILEPATH "Import library of the pinned libusb (cmake/LibUSB.cmake)" FORCE)
