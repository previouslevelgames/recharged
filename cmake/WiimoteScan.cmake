include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/Sha256.cmake")

# Wii Remote / DolphinBar HID detection, camera helpers, keyboard and gamepad bindings
# and the gyro pointer, shared by the launcher and the native input drivers; needs only SDL.
add_library(charged_wiimote_scan STATIC src/platform/wiimote_scan.cpp src/platform/wiimote_ir.cpp
    src/platform/desktop_dpd.cpp src/platform/nunchuk_pointer.cpp
    src/platform/wiimote_bluetooth.cpp src/platform/key_bindings.cpp src/platform/gamepad_bindings.cpp
    src/platform/gyro_pointer.cpp src/platform/stick_calibration.cpp src/platform/gamecube_adapter.cpp
    src/platform/gamecube_ports.cpp)
target_include_directories(charged_wiimote_scan PUBLIC src)
target_compile_features(charged_wiimote_scan PRIVATE cxx_std_20)
target_link_libraries(charged_wiimote_scan PUBLIC SDL3::SDL3 PRIVATE charged_sha256)
# The libusb SDL loads for GameCube adapters in Wii U mode (cmake/SDL.cmake).
set_property(SOURCE src/platform/gamecube_adapter.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "MSCHARGED_LIBUSB_LIBRARY=\"${MSCHARGED_LIBUSB_LIBRARY}\"")
if(WIN32)
    target_link_libraries(charged_wiimote_scan PRIVATE setupapi)
endif()


if(BUILD_TESTING)
    # Calibrated sticks: the sums and the measuring (#284).
    add_executable(stick_calibration_tests tests/stick_calibration.cpp)
    target_compile_features(stick_calibration_tests PRIVATE cxx_std_20)
    target_link_libraries(stick_calibration_tests PRIVATE charged_wiimote_scan)
    add_test(NAME stick_calibration COMMAND stick_calibration_tests)

    # Pointing with the Nunchuk's stick, and the Remote held anyhow (#279).
    add_executable(nunchuk_pointer_tests tests/nunchuk_pointer.cpp)
    target_compile_features(nunchuk_pointer_tests PRIVATE cxx_std_20)
    target_link_libraries(nunchuk_pointer_tests PRIVATE charged_wiimote_scan)
    add_test(NAME nunchuk_pointer COMMAND nunchuk_pointer_tests)

    add_executable(gamecube_adapter_tests tests/gamecube_adapter.cpp)
    target_compile_features(gamecube_adapter_tests PRIVATE cxx_std_20)
    target_link_libraries(gamecube_adapter_tests PRIVATE charged_wiimote_scan)
    add_test(NAME gamecube_adapter COMMAND gamecube_adapter_tests
        "${CMAKE_CURRENT_BINARY_DIR}/gamecube-adapter-test")

    # The launcher's Wii Remote probe beside its window (#273), with a fake Wii
    # Remote as slow as over Bluetooth. GNU ld, lld and mold hand the probe's
    # SDL_hid calls to the fake.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(wiimote_probe_tests tests/wiimote_probe.cpp)
        target_compile_features(wiimote_probe_tests PRIVATE cxx_std_20)
        target_link_libraries(wiimote_probe_tests PRIVATE charged_wiimote_scan)
        foreach(_call IN ITEMS device_change_count init exit enumerate free_enumeration open_path close
                set_nonblocking read_timeout write)
            target_link_options(wiimote_probe_tests PRIVATE "LINKER:--wrap=SDL_hid_${_call}")
        endforeach()
        add_test(NAME wiimote_probe COMMAND wiimote_probe_tests)
        set_tests_properties(wiimote_probe PROPERTIES TIMEOUT 60)
    endif()
endif()
