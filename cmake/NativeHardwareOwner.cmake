if(TARGET charged_native_hardware_owner)
    return()
endif()

include(cmake/NativeWpad.cmake)
include(cmake/NativeSTM.cmake)
include(cmake/NativeAlarms.cmake)
include(cmake/NativeRTC.cmake)
include(cmake/NativeThreadQueues.cmake)
add_library(charged_native_hardware_owner STATIC
    src/platform/hardware_owner.cpp src/platform/desktop_wpad.cpp
    src/platform/desktop_dpd_projection.cpp
    src/platform/hotkey_filter.cpp)
target_compile_features(charged_native_hardware_owner PUBLIC cxx_std_20)
target_include_directories(charged_native_hardware_owner PUBLIC src
    PRIVATE "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
target_compile_definitions(charged_native_hardware_owner PRIVATE
    MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
if(MSCHARGED_CONSOLE_MENUS)
    target_compile_definitions(charged_native_hardware_owner PRIVATE MSCHARGED_CONSOLE_MENUS=1)
endif()
target_link_libraries(charged_native_hardware_owner PUBLIC
    charged_native_wpad charged_native_stm charged_native_alarms charged_native_thread_queues
    aurora::os aurora::core)
add_dependencies(charged_native_hardware_owner verify_prepared)

# The successful-Present getter belongs to the real GX output provider only.
# Core-only input tests use raw observations/generated geometry explicitly.
if(MSCHARGED_BUILD_GX_CHECK)
    target_sources(charged_native_hardware_owner PRIVATE src/platform/desktop_presented_dpd.cpp)
    # Host screenshots (P) copy the presented frame through the same GX output.
    target_sources(charged_native_hardware_owner PRIVATE
        src/platform/screenshot_hotkey.cpp src/platform/screenshot_path.cpp)
    target_compile_definitions(charged_native_hardware_owner PRIVATE MSCHARGED_HOST_SCREENSHOTS=1)
endif()

# Native SDK ownership/desktop raw transport, without a game input manager.
# The explicit desktop profile composes with the existing movie AI owner.
if(BUILD_TESTING)
    include(cmake/MovieHardware.cmake)
    add_executable(desktop_wpad_tests tests/desktop_wpad_tests.cpp)
    target_compile_features(desktop_wpad_tests PRIVATE cxx_std_20)
    target_compile_definitions(desktop_wpad_tests PRIVATE
        MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
    target_include_directories(desktop_wpad_tests PRIVATE
        "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
    target_link_libraries(desktop_wpad_tests PRIVATE
        charged_native_hardware_owner charged_movie_hardware)
    add_test(NAME desktop_wpad COMMAND desktop_wpad_tests)
    # Real Wii Remotes, a DolphinBar or other gamepads attached to the host must
    # not join the generated fixtures' WPAD channels: only the fixtures' own
    # virtual devices count as gamepads.
    set(MSCHARGED_NO_REAL_REMOTES "SDL_HIDAPI_IGNORE_DEVICES=0x057e/0x0306,0x057e/0x0330;SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x1234/0x4321,0x057e/0x0306,0x057e/0x0330")
    set_tests_properties(desktop_wpad PROPERTIES TIMEOUT 15
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software;${MSCHARGED_NO_REAL_REMOTES}")

    add_executable(native_hardware_window_close_tests tests/native_hardware_window_close.cpp)
    target_compile_features(native_hardware_window_close_tests PRIVATE cxx_std_20)
    target_compile_definitions(native_hardware_window_close_tests PRIVATE
        MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
    target_include_directories(native_hardware_window_close_tests PRIVATE
        "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
    target_link_libraries(native_hardware_window_close_tests PRIVATE
        charged_native_hardware_owner charged_movie_hardware)
    add_test(NAME native_hardware_window_close COMMAND native_hardware_window_close_tests)
    set_tests_properties(native_hardware_window_close PROPERTIES TIMEOUT 15
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software")

    add_executable(screenshot_path_tests tests/screenshot_path_tests.cpp src/platform/screenshot_path.cpp)
    target_compile_features(screenshot_path_tests PRIVATE cxx_std_20)
    target_include_directories(screenshot_path_tests PRIVATE src)
    add_test(NAME screenshot_path COMMAND screenshot_path_tests)
    set_tests_properties(screenshot_path PROPERTIES TIMEOUT 15 ENVIRONMENT "TZ=UTC")

    add_executable(desktop_wpad_profile_tests tests/desktop_wpad_profile_tests.cpp)
    target_compile_features(desktop_wpad_profile_tests PRIVATE cxx_std_20)
    target_compile_definitions(desktop_wpad_profile_tests PRIVATE
        MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
    target_include_directories(desktop_wpad_profile_tests PRIVATE
        "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
    target_link_libraries(desktop_wpad_profile_tests PRIVATE charged_native_hardware_owner)
    add_test(NAME desktop_wpad_profile COMMAND desktop_wpad_profile_tests)
    set_tests_properties(desktop_wpad_profile PROPERTIES TIMEOUT 15
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software;${MSCHARGED_NO_REAL_REMOTES}")

    # Physical Wii Remote + Nunchuk through SDL's Wii HID driver identity,
    # emulated with an SDL virtual device of the same name/shape.
    add_executable(wpad_physical_nunchuk_tests tests/wpad_physical_nunchuk_tests.cpp)
    target_compile_features(wpad_physical_nunchuk_tests PRIVATE cxx_std_20)
    target_compile_definitions(wpad_physical_nunchuk_tests PRIVATE
        MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
    target_include_directories(wpad_physical_nunchuk_tests PRIVATE
        "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
    target_link_libraries(wpad_physical_nunchuk_tests PRIVATE charged_native_hardware_owner)
    add_test(NAME wpad_physical_nunchuk COMMAND wpad_physical_nunchuk_tests)
    set_tests_properties(wpad_physical_nunchuk PROPERTIES TIMEOUT 15
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software;${MSCHARGED_NO_REAL_REMOTES}")

    # A fake Wii Remote with slow HID calls that comes and goes while the input
    # service runs. GNU ld, lld and mold hand the driver's SDL_hid calls to it.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(wiimote_search_tests tests/wiimote_search_tests.cpp)
        target_compile_features(wiimote_search_tests PRIVATE cxx_std_20)
        target_compile_definitions(wiimote_search_tests PRIVATE
            MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
        target_include_directories(wiimote_search_tests PRIVATE
            "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
        target_link_libraries(wiimote_search_tests PRIVATE charged_native_hardware_owner)
        foreach(_call IN ITEMS device_change_count enumerate free_enumeration open_path close set_nonblocking
                read_timeout write)
            target_link_options(wiimote_search_tests PRIVATE "LINKER:--wrap=SDL_hid_${_call}")
        endforeach()
        add_test(NAME wiimote_search COMMAND wiimote_search_tests)
        add_test(NAME wiimote_search_beside_sdl COMMAND wiimote_search_tests --sdl-search)
        set_tests_properties(wiimote_search wiimote_search_beside_sdl PROPERTIES TIMEOUT 90
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_JOYSTICK_HIDAPI=0")
    endif()

    add_executable(desktop_dpd_projection_tests tests/desktop_dpd_projection_tests.cpp)
    target_compile_features(desktop_dpd_projection_tests PRIVATE cxx_std_20)
    target_link_libraries(desktop_dpd_projection_tests PRIVATE charged_native_hardware_owner)
    add_test(NAME desktop_dpd_projection COMMAND desktop_dpd_projection_tests)

    # Whole original KPAD + DPDData arithmetic, not a host pointer manager:
    # the USA build's KPAD, the European build's (desktop_dpd_eu), which
    # does not calibrate the pointer for the sensor bar, and the Korean
    # build's newer one (desktop_dpd_kr).
    include(cmake/GameVersion.cmake)
    foreach(_variant IN ITEMS desktop_dpd:R4QE01 desktop_dpd_eu:R4QP01_REV2 desktop_dpd_kr:R4QK01)
        string(REPLACE ":" ";" _variant "${_variant}")
        list(GET _variant 0 _name)
        list(GET _variant 1 _version)
        add_executable(${_name}_tests tests/desktop_dpd_tests.cpp
            "${MSCHARGED_PREPARED}/src/RVL_SDK/kpad/KPAD.c"
            "${MSCHARGED_PREPARED}/src/NL/plat/DPDData.cpp"
            "${MSCHARGED_PREPARED}/src/NL/nlMath.cpp"
            src/platform/os.cpp)
        add_dependencies(${_name}_tests verify_prepared)
        set_target_properties(${_name}_tests PROPERTIES MSCHARGED_GAME_VERSION ${_version})
        target_compile_features(${_name}_tests PRIVATE cxx_std_20 c_std_99)
        target_compile_definitions(${_name}_tests PRIVATE
            MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
        target_include_directories(${_name}_tests PRIVATE
            "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
        target_compile_options(${_name}_tests PRIVATE -ffp-contract=off -fno-strict-aliasing)
        target_link_libraries(${_name}_tests PRIVATE charged_native_hardware_owner aurora::mtx)
        mscharged_use_version_sources(${_name}_tests ${_version})
        add_test(NAME ${_name} COMMAND ${_name}_tests)
        set_tests_properties(${_name} PROPERTIES TIMEOUT 15
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software;${MSCHARGED_NO_REAL_REMOTES}")
    endforeach()

    # The Nunchuk's stick as the pointer (#279), from a fake Wii Remote's
    # reports through the driver to each KPAD.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        foreach(_variant IN ITEMS wiimote_nunchuk_pointer:R4QE01 wiimote_nunchuk_pointer_eu:R4QP01_REV2
                wiimote_nunchuk_pointer_kr:R4QK01)
            string(REPLACE ":" ";" _variant "${_variant}")
            list(GET _variant 0 _name)
            list(GET _variant 1 _version)
            add_executable(${_name}_tests tests/wiimote_nunchuk_pointer_tests.cpp
                "${MSCHARGED_PREPARED}/src/RVL_SDK/kpad/KPAD.c"
                "${MSCHARGED_PREPARED}/src/NL/nlMath.cpp"
                src/platform/os.cpp)
            add_dependencies(${_name}_tests verify_prepared)
            set_target_properties(${_name}_tests PROPERTIES MSCHARGED_GAME_VERSION ${_version})
            target_compile_features(${_name}_tests PRIVATE cxx_std_20 c_std_99)
            target_compile_definitions(${_name}_tests PRIVATE
                MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
            target_include_directories(${_name}_tests PRIVATE
                "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
            target_compile_options(${_name}_tests PRIVATE -ffp-contract=off -fno-strict-aliasing)
            target_link_libraries(${_name}_tests PRIVATE charged_native_hardware_owner aurora::mtx)
            foreach(_call IN ITEMS device_change_count enumerate free_enumeration open_path close set_nonblocking
                    read_timeout write)
                target_link_options(${_name}_tests PRIVATE "LINKER:--wrap=SDL_hid_${_call}")
            endforeach()
            mscharged_use_version_sources(${_name}_tests ${_version})
            add_test(NAME ${_name} COMMAND ${_name}_tests)
            set_tests_properties(${_name} PROPERTIES TIMEOUT 60
                ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_JOYSTICK_HIDAPI=0")
        endforeach()
    endif()

    # Focus, leave/enter, repeat, shared-mapping and reattach lifecycle through
    # the same whole original KPAD consumer, one latest sample per update: the
    # USA build's KPAD, the European build's (desktop_input_lifecycle_eu) and
    # the Korean build's (desktop_input_lifecycle_kr).
    foreach(_variant IN ITEMS desktop_input_lifecycle:R4QE01 desktop_input_lifecycle_eu:R4QP01_REV2
            desktop_input_lifecycle_kr:R4QK01)
        string(REPLACE ":" ";" _variant "${_variant}")
        list(GET _variant 0 _name)
        list(GET _variant 1 _version)
        add_executable(${_name}_tests tests/desktop_input_lifecycle_tests.cpp
            "${MSCHARGED_PREPARED}/src/RVL_SDK/kpad/KPAD.c"
            "${MSCHARGED_PREPARED}/src/NL/nlMath.cpp"
            src/platform/os.cpp)
        add_dependencies(${_name}_tests verify_prepared)
        set_target_properties(${_name}_tests PROPERTIES MSCHARGED_GAME_VERSION ${_version})
        target_compile_features(${_name}_tests PRIVATE cxx_std_20 c_std_99)
        target_compile_definitions(${_name}_tests PRIVATE
            MSCHARGED_NATIVE=1 TARGET_PC=1 AURORA_WII_CLOCK=1)
        target_include_directories(${_name}_tests PRIVATE
            "${MSCHARGED_PREPARED}/include" "${MSCHARGED_PREPARED}/libs/RVL_SDK/include")
        target_compile_options(${_name}_tests PRIVATE -ffp-contract=off -fno-strict-aliasing)
        target_link_libraries(${_name}_tests PRIVATE charged_native_hardware_owner aurora::mtx)
        mscharged_use_version_sources(${_name}_tests ${_version})
        add_test(NAME ${_name} COMMAND ${_name}_tests)
        set_tests_properties(${_name} PROPERTIES TIMEOUT 30
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software;${MSCHARGED_NO_REAL_REMOTES}")
    endforeach()
endif()
