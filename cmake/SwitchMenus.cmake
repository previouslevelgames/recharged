include_guard(GLOBAL)

# Recharged's menus on the Switch: OPTIONS, the players' pages and ONLINE, as
# the game has them on PC. There the launcher's build provides the libraries
# they share with it (cmake/Launcher.cmake); here they are built on their own.
# GameOverlay.cmake then adds the menus, and OriginalGame.cmake puts them into
# the game.

# One ImGui serves Aurora and the menus.
if(NOT TARGET imgui)
    message(FATAL_ERROR "The Switch's menus need Aurora's ImGui")
endif()
add_library(charged_launcher_ui INTERFACE)
target_link_libraries(charged_launcher_ui INTERFACE imgui SDL3::SDL3)
# (Two SDL3 headers sdl3on2 does not have: src/platform/switch/sdl3_extra.cpp.)
target_include_directories(charged_launcher_ui INTERFACE "${MSCHARGED_IMGUI_PREPARED}/misc/cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch/include_sdl3")

# The disc images in the game folder, for the stats of replays and the players' pictures.
add_library(charged_image_library STATIC src/launcher/disc_search.cpp src/launcher/image_library.cpp
    src/launcher/release_banner.cpp)
target_include_directories(charged_image_library PUBLIC src)
target_compile_features(charged_image_library PUBLIC cxx_std_17)
target_link_libraries(charged_image_library PUBLIC charged_host charged_json)
# The players online, the server's message and the live games.
add_library(charged_players_online STATIC src/launcher/players_online.cpp src/launcher/server_message.cpp
    src/launcher/live_games.cpp)
target_include_directories(charged_players_online PUBLIC src)
target_compile_features(charged_players_online PUBLIC cxx_std_17)
target_link_libraries(charged_players_online PUBLIC charged_http PRIVATE charged_json charged_name_glyphs)
# A match's stats and the captains' and sidekicks' pictures from the disc.
add_library(charged_match_report STATIC src/launcher/match_report.cpp src/launcher/replay_match.cpp
    src/launcher/game_pictures.cpp)
target_include_directories(charged_match_report PUBLIC src)
target_compile_features(charged_match_report PUBLIC cxx_std_17)
target_link_libraries(charged_match_report PUBLIC charged_match_replays charged_texts
    PRIVATE charged_name_glyphs xxHash::xxhash)
# The match rules challenges offer.
add_library(charged_match_presets STATIC src/launcher/match_presets.cpp)
target_include_directories(charged_match_presets PUBLIC src)
target_compile_features(charged_match_presets PUBLIC cxx_std_17)
target_link_libraries(charged_match_presets PUBLIC charged_host charged_competitive)
# The player's first Mii.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/MiiMaker.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Texts.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameOverlay.cmake")
