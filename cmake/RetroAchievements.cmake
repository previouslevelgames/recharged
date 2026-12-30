# RetroAchievements (https://retroachievements.org): the site's achievements for
# the game, for players who sign in there. The one switch for where it exists:
# MSCHARGED_RETROACHIEVEMENTS, on where the program has HTTPS (not on the
# Switch). Elsewhere there is no page and no sign-in, and the game modules'
# part (src/platform/achievement_values.cpp) stays unused.
include_guard(GLOBAL)
if(NINTENDO_SWITCH)
    set(MSCHARGED_RETROACHIEVEMENTS OFF)
    return()
endif()
set(MSCHARGED_RETROACHIEVEMENTS ON)
include("${CMAKE_CURRENT_LIST_DIR}/Http.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/PrivateFile.cmake")

# The site's own library: it judges the conditions and makes the requests,
# which our HTTP client sends. Of its disc hashes only the plain discs' part.
mscharged_prepare_dependency(rcheevos MSCHARGED_RCHEEVOS_PREPARED)
set(rcheevos_sources rc_client.c rc_compat.c rc_util.c rc_version.c
    rapi/rc_api_common.c rapi/rc_api_info.c rapi/rc_api_runtime.c rapi/rc_api_user.c
    rcheevos/alloc.c rcheevos/condition.c rcheevos/condset.c rcheevos/consoleinfo.c rcheevos/format.c
    rcheevos/lboard.c rcheevos/memref.c rcheevos/operand.c rcheevos/rc_validate.c rcheevos/richpresence.c
    rcheevos/runtime.c rcheevos/runtime_progress.c rcheevos/trigger.c rcheevos/value.c
    rhash/cdreader.c rhash/hash.c rhash/hash_disc.c rhash/md5.c)
list(TRANSFORM rcheevos_sources PREPEND "${MSCHARGED_RCHEEVOS_PREPARED}/src/")
add_library(charged_rcheevos STATIC ${rcheevos_sources})
target_include_directories(charged_rcheevos SYSTEM PUBLIC "${MSCHARGED_RCHEEVOS_PREPARED}/include")
target_include_directories(charged_rcheevos PRIVATE "${MSCHARGED_RCHEEVOS_PREPARED}/src")
target_compile_definitions(charged_rcheevos PUBLIC RC_STATIC
    PRIVATE RC_HASH_NO_ROM RC_HASH_NO_ENCRYPTED RC_HASH_NO_ZIP)
set_target_properties(charged_rcheevos PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
target_compile_options(charged_rcheevos PRIVATE -w)
add_dependencies(charged_rcheevos verify_rcheevos)
find_package(Threads REQUIRED)
target_link_libraries(charged_rcheevos PRIVATE Threads::Threads)

add_library(charged_retroachievements STATIC src/platform/achievement_memory.cpp src/platform/retro_account.cpp
    src/platform/retro_client.cpp)
target_include_directories(charged_retroachievements PUBLIC src)
target_compile_features(charged_retroachievements PUBLIC cxx_std_20)
target_link_libraries(charged_retroachievements PUBLIC charged_http charged_json
    PRIVATE charged_rcheevos charged_private_file charged_host)

if(BUILD_TESTING)
    add_executable(retro_achievements_tests tests/retro_achievements.cpp)
    target_link_libraries(retro_achievements_tests PRIVATE charged_retroachievements)
    # With MSCHARGED_TEST_DISC, that disc's hash is checked too.
    add_test(NAME retro_achievements COMMAND retro_achievements_tests ${MSCHARGED_TEST_DISC})
    set_tests_properties(retro_achievements PROPERTIES TIMEOUT 60)
endif()
