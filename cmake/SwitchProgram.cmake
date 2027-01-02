include_guard(GLOBAL)

# The Switch program: the game alone, started from the Homebrew Menu. It reads
# recharged.ini and the disc image from its folder on the SD card, as the
# desktop program does when started with a disc.
add_library(charged_session_log STATIC src/platform/session_log.cpp src/platform/game_return.cpp
    src/platform/switch/fatal_report.cpp)
target_include_directories(charged_session_log PUBLIC src)
target_compile_features(charged_session_log PRIVATE cxx_std_20)
target_compile_options(charged_session_log PRIVATE -O3 -fomit-frame-pointer)
target_link_libraries(charged_session_log PUBLIC SDL3::SDL3 PRIVATE charged_wii_disc charged_json)
# Crash reports name no modules: Horizon has no dynamic loader.
target_include_directories(charged_session_log SYSTEM BEFORE PRIVATE src/platform/switch/include)
# Recharged's menus in the game, as on PC.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/SwitchMenus.cmake")

add_executable(mscharged src/platform/switch/main.cpp src/platform/switch/nx_init.cpp
    src/platform/switch/nx_fast_alloc.cpp
    src/platform/switch/launcher_services.cpp src/platform/switch/sdl3_extra.cpp src/platform/switch/sqlite_vfs.c
    src/platform/switch/thp_fast_decode.cpp)
set_target_properties(mscharged PROPERTIES OUTPUT_NAME recharged)
target_compile_features(mscharged PRIVATE cxx_std_20)
target_compile_options(mscharged PRIVATE -O3 -fomit-frame-pointer)
target_include_directories(mscharged PRIVATE src)
target_link_libraries(mscharged PRIVATE mscharged_build_info charged_host charged_launcher_ui sqlite3
    charged_switch_deko3d)
# 8 MiB stacks for threads that ask for none, renames that replace a file as on
# PC, a working folder without the device name and SDL2's audio thread above the
# game's pipeline threads (src/platform/switch/nx_init.cpp). What the log keeps
# after an error: src/platform/switch/fatal_report.cpp.
target_link_options(mscharged PRIVATE -Wl,--wrap=pthread_create -Wl,--wrap=rename -Wl,--wrap=getcwd
    -Wl,--wrap=SDL_SYS_SetThreadPriority -Wl,--wrap=svcSetThreadCoreMask -Wl,--wrap=hidGetNpadStatesHandheld
    -Wl,--wrap=THPVideoDecode -Wl,--wrap=AuroraTHPVideoDecodeBounded
    -Wl,--wrap=_malloc_r -Wl,--wrap=_free_r -Wl,--wrap=_calloc_r
    -Wl,--wrap=_realloc_r -Wl,--wrap=_memalign_r -Wl,--wrap=_malloc_usable_size_r
    -Wl,--wrap=__cxa_throw -Wl,--wrap=DVDConvertPathToEntrynum)

# Beside the program, as on PC: the renderer configurations prepared at start
# and the overlay's fonts.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PipelineCatalog.cmake")
mscharged_stage_pipeline_catalog(mscharged)
add_custom_command(TARGET mscharged POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/launcher"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${MSCHARGED_IMGUI_PREPARED}/misc/fonts/Roboto-Medium.ttf"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/LiberationSans-Bold.ttf"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/Apache-2.0.txt"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher/LICENSE-APACHE"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/OFL-Liberation.txt"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher/LICENSE-LIBERATION"
    VERBATIM)
# The menus' languages and pictures: the flags, the ranks, the seasons' and the
# rushes' logos and the stadiums.
mscharged_stage_texts(mscharged)
set(_menu_pictures flags ranks seasons rushes stadiums)
set(_menu_picture_files "")
foreach(_folder IN LISTS _menu_pictures)
    file(GLOB _files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/${_folder}/*")
    list(APPEND _menu_picture_files ${_files})
    add_custom_command(TARGET mscharged POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/${_folder}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_files} "$<TARGET_FILE_DIR:mscharged>/assets/${_folder}"
        VERBATIM)
endforeach()
set_property(TARGET mscharged APPEND PROPERTY LINK_DEPENDS ${_menu_picture_files})

# The Homebrew Menu's entry: title, version and icon (assets/switch).
nx_generate_nacp(recharged.nacp NAME "Recharged" AUTHOR "Recharged" VERSION "${MSCHARGED_PORT_VERSION}")
nx_create_nro(mscharged NACP recharged.nacp ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/switch/icon.jpg")
