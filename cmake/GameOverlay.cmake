# The data of Recharged's menus (src/overlay): the online pages' model from
# the profile service's lists (charged_overlay_model), players' pictures
# (charged_overlay_images), the challenge setup and the gameplay options'
# groups (charged_overlay); the menus themselves are the UI kit's (src/ui,
# charged_recharged_ui).
include_guard(GLOBAL)
add_library(charged_overlay_model STATIC src/overlay/online_panel_model.cpp src/overlay/flags.cpp
    src/overlay/ranks.cpp)
target_include_directories(charged_overlay_model PUBLIC src)
target_compile_features(charged_overlay_model PUBLIC cxx_std_17)
target_link_libraries(charged_overlay_model PUBLIC charged_competitive charged_texts)
if(BUILD_TESTING)
    add_executable(online_panel_tests tests/online_panel.cpp)
    target_link_libraries(online_panel_tests PRIVATE charged_overlay_model)
    add_test(NAME online_panel COMMAND online_panel_tests)
endif()

# The launcher's palette and widgets (pure ImGui), and the fallback fonts the game's menus share.
add_library(charged_ui_kit STATIC src/launcher/ui_kit.cpp src/launcher/fallback_fonts.cpp
    src/launcher/discord_symbol.cpp src/launcher/smooth_shape.cpp src/ui/draw_raster.cpp)
target_include_directories(charged_ui_kit PUBLIC src)
target_compile_features(charged_ui_kit PUBLIC cxx_std_17)
target_link_libraries(charged_ui_kit PUBLIC charged_launcher_ui charged_name_glyphs charged_text_glow charged_texts)

# A text's glow as mariostrikers.gg draws a title's: a Gaussian blur of the
# letters (pure ImGui and the CPU), for the game's menus and the launcher.
add_library(charged_text_glow STATIC src/ui/text_glow.cpp)
target_include_directories(charged_text_glow PUBLIC src)
target_compile_features(charged_text_glow PUBLIC cxx_std_17)
target_link_libraries(charged_text_glow PUBLIC charged_launcher_ui)
if(BUILD_TESTING)
    add_executable(text_glow_tests tests/text_glow.cpp)
    target_link_libraries(text_glow_tests PRIVATE charged_text_glow)
    add_test(NAME text_glow COMMAND text_glow_tests)
    # Discord's logo from its official outline (the badges link to Discord).
    add_executable(discord_symbol_tests tests/discord_symbol.cpp src/launcher/discord_symbol.cpp)
    target_include_directories(discord_symbol_tests PRIVATE src)
    target_compile_features(discord_symbol_tests PRIVATE cxx_std_17)
    add_test(NAME discord_symbol COMMAND discord_symbol_tests)
    # The outlined shapes of the launcher's icons and labels.
    add_executable(smooth_shape_tests tests/smooth_shape.cpp src/launcher/smooth_shape.cpp)
    target_include_directories(smooth_shape_tests PRIVATE src)
    target_compile_features(smooth_shape_tests PRIVATE cxx_std_17)
    add_test(NAME smooth_shape COMMAND smooth_shape_tests)
    # The characters names add to the fonts, and those no font has.
    add_executable(name_fonts_tests tests/name_fonts.cpp)
    target_link_libraries(name_fonts_tests PRIVATE charged_ui_kit)
    target_compile_definitions(name_fonts_tests PRIVATE MSCHARGED_TEST_ASSETS="${PROJECT_SOURCE_DIR}/assets")
    add_test(NAME name_fonts COMMAND name_fonts_tests)
endif()

# Players' pictures (their avatars): downloaded (charged_http) and decoded
# (SDL's PNG) on a thread of its own, made textures by the host when drawn.
include("${CMAKE_CURRENT_LIST_DIR}/Http.cmake")
add_library(charged_overlay_images STATIC src/overlay/overlay_images.cpp)
target_include_directories(charged_overlay_images PUBLIC src)
target_compile_features(charged_overlay_images PUBLIC cxx_std_17)
target_link_libraries(charged_overlay_images PUBLIC charged_launcher_ui charged_http Threads::Threads)
if(BUILD_TESTING)
    add_executable(overlay_images_tests tests/overlay_images.cpp)
    target_link_libraries(overlay_images_tests PRIVATE charged_overlay_images)
    add_test(NAME overlay_images COMMAND overlay_images_tests)
endif()

add_library(charged_overlay STATIC src/overlay/online_panel.cpp src/overlay/game_options.cpp)
if(MSCHARGED_CONSOLE_MENUS)
    target_sources(charged_overlay PRIVATE src/overlay/qr_code.cpp) # the phone's way to sign in
endif()
target_link_libraries(charged_overlay PUBLIC charged_overlay_model charged_overlay_images)
if(BUILD_TESTING)
    add_executable(qr_code_tests tests/qr_code.cpp src/overlay/qr_code.cpp)
    target_include_directories(qr_code_tests PRIVATE src)
    target_compile_features(qr_code_tests PRIVATE cxx_std_17)
    add_test(NAME qr_code COMMAND qr_code_tests)
endif()

# Recharged's menus in the look of the game's own (src/ui, the UI kit): the
# TV set, its plates and rows, and the pages (OPTIONS, GAMEPLAY, GRAPHICS,
# SOUND, the Recharged menu), drawn with ImGui in the game; the pages' models
# are the overlay's.
add_library(charged_recharged_ui STATIC src/ui/rui_kit.cpp src/ui/rui_pages.cpp src/ui/rui_account.cpp
    src/ui/rui_bracket.cpp src/ui/draft_card.cpp src/ui/side_buttons.cpp src/ui/replay_stats.cpp
    src/ui/stadium_tiles.cpp src/ui/rui_hud.cpp)
if(BUILD_TESTING)
    add_executable(rui_bracket_tests tests/rui_bracket.cpp src/ui/rui_bracket.cpp)
    target_include_directories(rui_bracket_tests PRIVATE src)
    target_compile_features(rui_bracket_tests PRIVATE cxx_std_17)
    add_test(NAME rui_bracket COMMAND rui_bracket_tests)
endif()
# (draft_card.cpp: the draft screen's cards, with the menus' fallback fonts.)
target_link_libraries(charged_recharged_ui PUBLIC charged_overlay charged_texts charged_text_glow charged_ui_kit
    charged_match_report)
if(BUILD_TESTING)
    add_executable(draft_card_tests tests/draft_card.cpp)
    target_link_libraries(draft_card_tests PRIVATE charged_recharged_ui)
    target_compile_definitions(draft_card_tests PRIVATE
        MSCHARGED_TEST_ASSETS="${PROJECT_SOURCE_DIR}/assets")
    add_test(NAME draft_card COMMAND draft_card_tests)
    add_executable(rui_pages_tests tests/rui_pages.cpp)
    target_link_libraries(rui_pages_tests PRIVATE charged_recharged_ui)
    target_compile_definitions(rui_pages_tests PRIVATE
        MSCHARGED_TEST_ASSETS="${PROJECT_SOURCE_DIR}/assets")
    add_test(NAME rui_pages COMMAND rui_pages_tests)
endif()
