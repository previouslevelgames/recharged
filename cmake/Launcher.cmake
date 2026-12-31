if(TARGET imgui)
    # A single ImGui implementation serves Aurora/WGPU and the SDL launcher.
    add_library(charged_launcher_ui INTERFACE)
    target_link_libraries(charged_launcher_ui INTERFACE imgui SDL3::SDL3)
    target_include_directories(charged_launcher_ui INTERFACE
        "${MSCHARGED_IMGUI_PREPARED}/backends" "${MSCHARGED_IMGUI_PREPARED}/misc/cpp")
else()
    mscharged_prepare_dependency(imgui MSCHARGED_IMGUI_PREPARED)

    add_library(charged_launcher_ui STATIC
        "${MSCHARGED_IMGUI_PREPARED}/imgui.cpp"
        "${MSCHARGED_IMGUI_PREPARED}/imgui_draw.cpp"
        "${MSCHARGED_IMGUI_PREPARED}/imgui_tables.cpp"
        "${MSCHARGED_IMGUI_PREPARED}/imgui_widgets.cpp"
        "${MSCHARGED_IMGUI_PREPARED}/misc/cpp/imgui_stdlib.cpp"
        "${MSCHARGED_IMGUI_PREPARED}/backends/imgui_impl_sdl3.cpp"
        "${MSCHARGED_IMGUI_PREPARED}/backends/imgui_impl_sdlrenderer3.cpp"
    )
    add_dependencies(charged_launcher_ui verify_prepared)
    target_include_directories(charged_launcher_ui PUBLIC
        "${MSCHARGED_IMGUI_PREPARED}" "${MSCHARGED_IMGUI_PREPARED}/backends"
        "${MSCHARGED_IMGUI_PREPARED}/misc/cpp")
    target_compile_definitions(charged_launcher_ui PUBLIC IMGUI_USE_WCHAR32)
    target_link_libraries(charged_launcher_ui PUBLIC SDL3::SDL3)

endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/WiimoteScan.cmake")
# The run's log file and crash report (logs/recharged.log), its log window,
# reopening the launcher when the game closes (it ends the log), and matches
# watched in a window of their own or in the game's place.
add_library(charged_session_log STATIC src/platform/session_log.cpp src/platform/log_window.cpp
    src/platform/launcher_reopen.cpp src/platform/watch_window.cpp src/platform/game_return.cpp)
target_include_directories(charged_session_log PUBLIC src)
target_compile_features(charged_session_log PRIVATE cxx_std_20)
target_link_libraries(charged_session_log PUBLIC SDL3::SDL3 PRIVATE charged_json)
if(NOT WIN32 AND NOT APPLE)
    # dladdr names the module of each crash stack frame.
    target_link_libraries(charged_session_log PRIVATE ${CMAKE_DL_LIBS})
endif()
if(NOT WIN32)
    add_executable(session_log_tests tests/session_log_tests.cpp)
    target_compile_features(session_log_tests PRIVATE cxx_std_20)
    target_link_libraries(session_log_tests PRIVATE charged_session_log)
    add_test(NAME session_log COMMAND session_log_tests)
    add_executable(launcher_reopen_tests tests/launcher_reopen.cpp)
    target_compile_features(launcher_reopen_tests PRIVATE cxx_std_20)
    target_link_libraries(launcher_reopen_tests PRIVATE charged_session_log)
    add_test(NAME launcher_reopen COMMAND launcher_reopen_tests)
endif()
# The graphics cards the launcher offers (Advanced -> Graphics card): DXGI on
# Windows, the Vulkan loader on Linux (its headers come with Dawn), none on macOS.
add_library(charged_graphics_cards STATIC src/platform/graphics_cards.cpp)
target_include_directories(charged_graphics_cards PUBLIC src)
target_compile_features(charged_graphics_cards PRIVATE cxx_std_17)
if(WIN32)
    target_link_libraries(charged_graphics_cards PRIVATE dxgi)
elseif(NOT APPLE AND DEFINED MSCHARGED_DAWN_PREPARED)
    target_compile_definitions(charged_graphics_cards PRIVATE MSCHARGED_GRAPHICS_CARDS_VULKAN=1)
    target_include_directories(charged_graphics_cards PRIVATE
        "${MSCHARGED_DAWN_PREPARED}/third_party/vulkan-headers/src/include")
    target_link_libraries(charged_graphics_cards PRIVATE ${CMAKE_DL_LIBS})
endif()
if(BUILD_TESTING)
    add_executable(graphics_cards_tests tests/graphics_cards.cpp)
    target_link_libraries(graphics_cards_tests PRIVATE charged_graphics_cards)
    add_test(NAME graphics_cards COMMAND graphics_cards_tests)
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Updates.cmake")
# Finding and checking disc images: the first-start search and the image library (#65).
add_library(charged_image_library STATIC src/launcher/disc_search.cpp src/launcher/image_library.cpp
    src/launcher/release_banner.cpp)
target_include_directories(charged_image_library PUBLIC src)
target_compile_features(charged_image_library PUBLIC cxx_std_17)
target_link_libraries(charged_image_library PUBLIC charged_host charged_json)
# Match presets: named match settings in files, written into the game save (the Matches page).
# How many players are online on the WFC server, and the server's message,
# for the Play page.
add_library(charged_players_online STATIC src/launcher/players_online.cpp src/launcher/server_message.cpp
    src/launcher/live_games.cpp)
target_include_directories(charged_players_online PUBLIC src)
target_compile_features(charged_players_online PUBLIC cxx_std_17)
target_link_libraries(charged_players_online PUBLIC charged_http PRIVATE charged_json charged_name_glyphs)
# The Extras page's texture packs: the folder read, dropped packs added and the
# HD pack the WFC server offers downloaded, all in the background.
add_library(charged_launcher_texture_packs STATIC src/launcher/texture_pack_library.cpp
    src/launcher/texture_pack_download.cpp)
target_include_directories(charged_launcher_texture_packs PUBLIC src)
target_compile_features(charged_launcher_texture_packs PUBLIC cxx_std_17)
target_link_libraries(charged_launcher_texture_packs PUBLIC charged_texture_packs charged_http
    PRIVATE charged_json charged_sha256 charged_texts)
# The Replays page's match stats: what a replay's stats show and the game's
# pictures of the captains and sidekicks from the player's disc. XXH64 names
# them in HD texture packs: the pinned xxHash, unless Aurora's build
# (cmake/AuroraHost.cmake) added it already.
if(NOT TARGET xxHash::xxhash)
    mscharged_prepare_dependency(xxhash MSCHARGED_XXHASH_PREPARED)
    function(mscharged_add_xxhash)
        set(BUILD_SHARED_LIBS OFF)
        set(XXHASH_BUILD_XXHSUM OFF)
        add_subdirectory("${MSCHARGED_XXHASH_PREPARED}/cmake_unofficial" "${CMAKE_CURRENT_BINARY_DIR}/extern/xxhash"
            EXCLUDE_FROM_ALL)
        add_dependencies(xxhash verify_prepared)
    endfunction()
    mscharged_add_xxhash()
endif()
add_library(charged_match_report STATIC src/launcher/match_report.cpp src/launcher/replay_match.cpp
    src/launcher/game_pictures.cpp)
target_include_directories(charged_match_report PUBLIC src)
target_compile_features(charged_match_report PUBLIC cxx_std_17)
target_link_libraries(charged_match_report PUBLIC charged_match_replays charged_texts
    PRIVATE charged_name_glyphs xxHash::xxhash)
if(BUILD_TESTING)
    add_executable(match_report_tests tests/match_report.cpp)
    target_link_libraries(match_report_tests PRIVATE charged_match_report charged_name_glyphs)
    add_test(NAME match_report COMMAND match_report_tests)
endif()
add_library(charged_match_presets STATIC src/launcher/match_presets.cpp)
target_include_directories(charged_match_presets PUBLIC src)
target_compile_features(charged_match_presets PUBLIC cxx_std_17)
target_link_libraries(charged_match_presets PUBLIC charged_host charged_competitive)
# New Miis for players without any (the Miis page).
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/MiiMaker.cmake")
# The Discord friends (docs/COMPETITIVE.md), with the Discord Social SDK when
# MSCHARGED_DISCORD_SOCIAL_SDK names it.
add_library(charged_discord_friends STATIC src/launcher/discord_friends.cpp)
target_include_directories(charged_discord_friends PUBLIC src)
target_compile_features(charged_discord_friends PUBLIC cxx_std_17)
target_link_libraries(charged_discord_friends PUBLIC charged_competitive charged_session_log)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/DiscordSocialSdk.cmake")
mscharged_discord_social_sdk(charged_discord_friends)
if(BUILD_TESTING)
    add_executable(discord_friends_tests tests/discord_friends.cpp)
    target_link_libraries(discord_friends_tests PRIVATE charged_discord_friends)
    mscharged_discord_social_sdk_beside(discord_friends_tests)
    add_test(NAME discord_friends COMMAND discord_friends_tests)
    set_tests_properties(discord_friends PROPERTIES TIMEOUT 60)
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Texts.cmake")
# The replay of a game the WFC server kept comes from it (platform/live_watch.h).
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/OnlineReports.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameOverlay.cmake")
if(BUILD_TESTING)
    add_executable(watch_links_tests tests/watch_links.cpp src/platform/watch_link_handler.cpp)
    target_include_directories(watch_links_tests PRIVATE src)
    target_compile_features(watch_links_tests PRIVATE cxx_std_17)
    add_test(NAME watch_links COMMAND watch_links_tests)
endif()
add_executable(mscharged src/launcher/main.cpp src/launcher/release_notes_view.cpp
    src/launcher/competitive_service.cpp src/platform/watch_link_handler.cpp)
# The program players start: recharged (recharged.exe). The target keeps its old name.
# On Windows it is a Windows (GUI) program, so no console opens with it (#61).
set_target_properties(mscharged PROPERTIES OUTPUT_NAME recharged WIN32_EXECUTABLE TRUE)
target_link_libraries(mscharged PRIVATE charged_host charged_launcher_ui charged_app_icon mscharged_build_info
    charged_wiimote_scan charged_session_log charged_updates charged_image_library charged_graphics_cards
    charged_texture_packs charged_launcher_texture_packs charged_mii_maker charged_match_presets charged_match_report
    charged_competitive
    charged_discord_friends
    charged_alert_sound charged_discord charged_ui_kit charged_overlay charged_recharged_ui charged_mii_faces charged_players_online
    charged_texts charged_online_reports)
target_compile_definitions(mscharged PRIVATE
    MSCHARGED_TEXTURE_PACK_DOWNLOAD=$<BOOL:${MSCHARGED_TEXTURE_PACK_DOWNLOAD}>)
mscharged_discord_social_sdk_beside(mscharged)
mscharged_stage_texts(mscharged)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PipelineCatalog.cmake")
mscharged_stage_pipeline_catalog(mscharged)
if(APPLE)
    target_sources(mscharged PRIVATE src/platform/macos_app.cpp)
    target_link_libraries(mscharged PRIVATE "-framework CoreFoundation")
    # Recharged.app beside the program, so Finder starts it without Terminal
    # (#61). It holds only a copy of the program, Info.plist and the icon;
    # SDL_FILESYSTEM_BASE_DIR_TYPE=parent keeps everything else beside it.
    if(CMAKE_OSX_DEPLOYMENT_TARGET)
        set(MSCHARGED_APP_MINIMUM_SYSTEM
            "\n    <key>LSMinimumSystemVersion</key>\n    <string>${CMAKE_OSX_DEPLOYMENT_TARGET}</string>")
    endif()
    configure_file(cmake/Info.plist.in generated/mscharged/Info.plist @ONLY)
    find_program(MSCHARGED_CODESIGN codesign REQUIRED)
    set(app_bundle "$<TARGET_FILE_DIR:mscharged>/Recharged.app")
    add_custom_command(TARGET mscharged POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${app_bundle}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${app_bundle}/Contents/MacOS" "${app_bundle}/Contents/Resources"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:mscharged>" "${app_bundle}/Contents/MacOS/recharged"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_BINARY_DIR}/generated/mscharged/Info.plist"
                "${app_bundle}/Contents/Info.plist"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/icon.icns"
                "${app_bundle}/Contents/Resources/recharged.icns"
        # Signed (ad hoc) as a whole, so the signature also covers Info.plist.
        COMMAND "${MSCHARGED_CODESIGN}" --force --sign - "${app_bundle}"
        VERBATIM)
    set_property(TARGET mscharged APPEND PROPERTY LINK_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/icon.icns" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in")
endif()
if(WIN32)
    enable_language(RC)
    configure_file(cmake/app_icon.rc.in generated/mscharged/app_icon.rc @ONLY)
    target_sources(mscharged PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/mscharged/app_icon.rc")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/generated/mscharged/app_icon.rc"
        PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/icon.ico")
endif()
# Aurora's logo for the About page, from its pinned prepared source (MIT).
if(NOT MSCHARGED_AURORA_PREPARED)
    mscharged_prepare_dependency(aurora MSCHARGED_AURORA_PREPARED)
endif()
add_custom_command(TARGET mscharged POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/launcher"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/header_back.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/header_front.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/header_strokes.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/logo.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/logo_sizzle.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/icon.png"
            "${MSCHARGED_IMGUI_PREPARED}/misc/fonts/Roboto-Medium.ttf"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/LiberationSans-Bold.ttf"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/Twemoji.Mozilla.ttf"
            "${MSCHARGED_AURORA_PREPARED}/assets/aurora.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/README.md"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/welcome.md"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/Apache-2.0.txt"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher/LICENSE-APACHE"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/OFL-Liberation.txt"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher/LICENSE-LIBERATION"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/Twemoji-Mozilla.md"
            "$<TARGET_FILE_DIR:mscharged>/assets/launcher/LICENSE-TWEMOJI"
    # Gameplay data the host passes to the game module (tweak "Robot goalies").
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/gameplay"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/gameplay/robot_goalie.map"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/gameplay/README.md"
            "$<TARGET_FILE_DIR:mscharged>/assets/gameplay"
    # The flags beside players' names, in the game menu and the launcher.
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/flags"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/flags.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/flags_large.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/README.md"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/LICENSE-flag-icons"
            "$<TARGET_FILE_DIR:mscharged>/assets/flags"
    # The rank icons and the seasons' logos of mariostrikers.gg's ladder.
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/ranks"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/ranks/ranks.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/ranks/README.md"
            "$<TARGET_FILE_DIR:mscharged>/assets/ranks"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/seasons"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/rise.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/burst.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/dusk.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/chill.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/README.md"
            "$<TARGET_FILE_DIR:mscharged>/assets/seasons"
    # The Ranked Rushes' logos.
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:mscharged>/assets/rushes"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/rushes/hot_saturday.png"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/rushes/README.md"
            "$<TARGET_FILE_DIR:mscharged>/assets/rushes"
    VERBATIM)
# Resource edits must refresh the copied files even without a C++ source edit.
set_property(TARGET mscharged APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/header_back.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/header_front.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/header_strokes.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/logo.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/logo_sizzle.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/icon.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/README.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/welcome.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/Apache-2.0.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/LiberationSans-Bold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/OFL-Liberation.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/Twemoji.Mozilla.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/Twemoji-Mozilla.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/gameplay/robot_goalie.map"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/gameplay/README.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/flags.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/flags_large.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/README.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/flags/LICENSE-flag-icons"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/ranks/ranks.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/ranks/README.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/rise.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/burst.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/dusk.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/chill.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/seasons/README.md"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/rushes/hot_saturday.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/rushes/README.md"
    "${MSCHARGED_IMGUI_PREPARED}/misc/fonts/Roboto-Medium.ttf"
    "${MSCHARGED_AURORA_PREPARED}/assets/aurora.png")

if(BUILD_TESTING)
    add_test(NAME launcher_smoke
        COMMAND mscharged --smoke-test --config "${CMAKE_CURRENT_BINARY_DIR}/launcher-test-missing.ini")
    set_tests_properties(launcher_smoke PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software" TIMEOUT 30)
    # The Online player profile page with made-up states: signed out (with
    # Welcome back), Create, Import, Finish, a profile (renaming it, Switch
    # profile asked, a Discord player's with their mariostrikers.gg rank and
    # title, Discord's own profile found), the Mii editor (a Mii's
    # face, its hair, Create's new Mii's), a Discord player's.
    foreach(preview IN ITEMS preview-welcome preview-profile-create preview-profile-import preview-profile-finish
            preview-mii-profile-rename preview-mii-profile-signout preview-mii-profile-discord
            preview-mii-profile-discord-unranked preview-discord-choice preview-mii-editor
            preview-mii-editor-hair preview-mii-new-editor preview)
        add_test(NAME launcher_smoke_${preview}
            COMMAND mscharged --smoke-test --config "${CMAKE_CURRENT_BINARY_DIR}/launcher-test-missing.ini")
        set_tests_properties(launcher_smoke_${preview} PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software;RECHARGED_CAPTURE_DISCORD=${preview}"
            TIMEOUT 30)
        if(preview MATCHES "editor")
            set_tests_properties(launcher_smoke_${preview} PROPERTIES PASS_REGULAR_EXPRESSION "Mii editor was drawn")
        endif()
    endforeach()
    add_executable(launcher_ui_metrics_tests tests/launcher_ui_metrics.cpp)
    target_include_directories(launcher_ui_metrics_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME launcher_ui_metrics COMMAND launcher_ui_metrics_tests)
    add_executable(launcher_texture_packs_tests tests/launcher_texture_packs.cpp)
    target_link_libraries(launcher_texture_packs_tests PRIVATE charged_launcher_texture_packs)
    add_test(NAME launcher_texture_packs COMMAND launcher_texture_packs_tests
        "${CMAKE_CURRENT_BINARY_DIR}/launcher-texture-packs-data")
    add_executable(launcher_texture_pack_download_tests tests/launcher_texture_pack_download.cpp)
    target_link_libraries(launcher_texture_pack_download_tests PRIVATE charged_launcher_texture_packs charged_sha256)
    add_test(NAME launcher_texture_pack_download COMMAND launcher_texture_pack_download_tests
        "${CMAKE_CURRENT_BINARY_DIR}/launcher-texture-pack-download-data")
    set_tests_properties(launcher_texture_pack_download PROPERTIES TIMEOUT 60)
    add_executable(launcher_match_presets_tests tests/launcher_match_presets.cpp)
    target_link_libraries(launcher_match_presets_tests PRIVATE charged_match_presets)
    add_test(NAME launcher_match_presets COMMAND launcher_match_presets_tests
        "${CMAKE_CURRENT_BINARY_DIR}/launcher-match-presets-data")
    add_executable(launcher_player_lineup_tests tests/launcher_player_lineup.cpp)
    target_link_libraries(launcher_player_lineup_tests PRIVATE charged_texts)
    add_test(NAME launcher_player_lineup COMMAND launcher_player_lineup_tests)
    add_executable(launcher_players_online_tests tests/launcher_players_online.cpp)
    target_link_libraries(launcher_players_online_tests PRIVATE charged_players_online)
    add_test(NAME launcher_players_online COMMAND launcher_players_online_tests)
    set_tests_properties(launcher_players_online PROPERTIES TIMEOUT 60)
    add_executable(launcher_live_games_tests tests/launcher_live_games.cpp)
    target_link_libraries(launcher_live_games_tests PRIVATE charged_players_online charged_name_glyphs)
    add_test(NAME launcher_live_games COMMAND launcher_live_games_tests)
    set_tests_properties(launcher_live_games PROPERTIES TIMEOUT 60)
    add_executable(launcher_server_message_tests tests/launcher_server_message.cpp)
    target_link_libraries(launcher_server_message_tests PRIVATE charged_players_online)
    add_test(NAME launcher_server_message COMMAND launcher_server_message_tests)
    set_tests_properties(launcher_server_message PROPERTIES TIMEOUT 60)
    add_executable(launcher_disc_search_tests tests/launcher_disc_search.cpp)
    target_link_libraries(launcher_disc_search_tests PRIVATE charged_image_library)
    add_test(NAME launcher_disc_search COMMAND launcher_disc_search_tests)
    # The library's scan, cache and order, and banners and probes of synthetic discs.
    add_executable(launcher_image_library_tests tests/launcher_image_library.cpp)
    target_link_libraries(launcher_image_library_tests PRIVATE charged_image_library)
    add_test(NAME launcher_image_library
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_launcher_image_library.py"
                "$<TARGET_FILE:launcher_image_library_tests>")
    set_tests_properties(launcher_image_library PROPERTIES TIMEOUT 120)
endif()
