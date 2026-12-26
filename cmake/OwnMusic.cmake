# Own music (issue #186): the players' own songs in place of the game's music,
# picked in the game (OPTIONS > SETTINGS > SOUND > OWN MUSIC). The one switch
# for the builds that have it: MSCHARGED_OWN_MUSIC, on for Windows and Linux.
# The others have no player, no page and no hotkey, and the game modules' part
# (src/platform/music_tracks.cpp) stays unused. So it does on a Steam Deck,
# which runs the Linux build (OwnMusicSupported, src/platform/steam_deck.h).
include_guard(GLOBAL)
if(APPLE OR NINTENDO_SWITCH)
    set(MSCHARGED_OWN_MUSIC OFF)
    return()
endif()
set(MSCHARGED_OWN_MUSIC ON)

mscharged_prepare_dependency(miniaudio MSCHARGED_MINIAUDIO_PREPARED)
# Its decoders alone: SDL plays the songs.
add_library(charged_song_decoder STATIC src/platform/song_decoder.cpp src/platform/miniaudio_decoders.c)
target_include_directories(charged_song_decoder PUBLIC src)
target_include_directories(charged_song_decoder SYSTEM PRIVATE "${MSCHARGED_MINIAUDIO_PREPARED}")
target_compile_definitions(charged_song_decoder PRIVATE MA_NO_DEVICE_IO MA_NO_ENCODING MA_NO_GENERATION
    MA_NO_RESOURCE_MANAGER MA_NO_NODE_GRAPH MA_NO_ENGINE)
target_compile_features(charged_song_decoder PUBLIC cxx_std_20)
set_source_files_properties(src/platform/miniaudio_decoders.c PROPERTIES COMPILE_OPTIONS "-w")
add_dependencies(charged_song_decoder verify_miniaudio)
find_package(Threads REQUIRED)
target_link_libraries(charged_song_decoder PRIVATE Threads::Threads)
if(UNIX)
    target_link_libraries(charged_song_decoder PRIVATE m ${CMAKE_DL_LIBS})
endif()

add_library(charged_own_music STATIC src/platform/own_music.cpp src/platform/music_player.cpp)
target_include_directories(charged_own_music PUBLIC src)
target_compile_features(charged_own_music PUBLIC cxx_std_20)
target_link_libraries(charged_own_music PUBLIC SDL3::SDL3 Threads::Threads PRIVATE charged_song_decoder)

if(BUILD_TESTING)
    add_executable(own_music_tests tests/own_music.cpp)
    target_link_libraries(own_music_tests PRIVATE charged_own_music charged_song_decoder)
    target_compile_definitions(own_music_tests PRIVATE
        MSCHARGED_TEST_SONGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/songs")
    add_test(NAME own_music COMMAND own_music_tests)
    # SDL's disk driver: what the player plays lands in a file the test reads.
    set_tests_properties(own_music PROPERTIES TIMEOUT 60 ENVIRONMENT
        "SDL_AUDIO_DRIVER=disk;SDL_AUDIO_DISK_OUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/own_music_tests.raw")
endif()
