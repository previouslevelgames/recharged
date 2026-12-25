include_guard(GLOBAL)
# STADIUM PREFERENCES' pictures: a frame of each stadium's preview movie on the
# player's own disc (the game's menus; the launcher where the game is built in).
include("${CMAKE_CURRENT_LIST_DIR}/NativeThpDecoder.cmake")
add_library(charged_stadium_pictures STATIC src/resources/stadium_pictures.cpp)
target_include_directories(charged_stadium_pictures PUBLIC src)
target_compile_features(charged_stadium_pictures PUBLIC cxx_std_20)
target_link_libraries(charged_stadium_pictures PRIVATE charged_competitive charged_host charged_thp_decoder)
if(BUILD_TESTING)
    # With MSCHARGED_TEST_DISC (a Charged image), its pictures too.
    add_executable(stadium_pictures_tests tests/stadium_pictures.cpp)
    target_link_libraries(stadium_pictures_tests PRIVATE charged_stadium_pictures charged_competitive)
    add_test(NAME stadium_pictures COMMAND stadium_pictures_tests ${MSCHARGED_TEST_DISC})
endif()
