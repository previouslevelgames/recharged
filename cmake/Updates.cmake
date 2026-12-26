# The launcher's update check and in-place updates (#50). HTTPS goes through
# what the system provides (WinHTTP, or the system's libcurl loaded at run
# time); unpacking uses the pinned zlib-ng. No other third-party code.
include_guard(GLOBAL)
include(cmake/Zlib.cmake)
include("${CMAKE_CURRENT_LIST_DIR}/Http.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/Sha256.cmake")
find_package(Threads REQUIRED)
# The JSON reader, shared with the image library's cache (#65). Without the
# launcher (the Switch) another part may have made it first.
if(NOT TARGET charged_json)
    add_library(charged_json STATIC src/platform/json.cpp)
    target_include_directories(charged_json PUBLIC src)
    target_compile_features(charged_json PUBLIC cxx_std_17)
endif()
add_library(charged_updates STATIC
    src/launcher/release_notes.cpp
    src/launcher/update_check.cpp
    src/launcher/update_install.cpp
    src/launcher/update_service.cpp
    src/launcher/online_gate.cpp
)
target_include_directories(charged_updates PUBLIC src)
target_compile_features(charged_updates PUBLIC cxx_std_17)
# Its messages on screen come from Recharged's texts (cmake/Texts.cmake).
target_link_libraries(charged_updates PRIVATE ZLIB::ZLIB charged_texts PUBLIC Threads::Threads charged_json
    charged_sha256 charged_http)
if(BUILD_TESTING)
    add_executable(launcher_update_tests tests/launcher_updates.cpp)
    target_link_libraries(launcher_update_tests PRIVATE charged_updates)
    # Packages made the way tools/package_build.py makes them (Python's
    # tarfile and zipfile), then the C++ checks against them.
    add_test(NAME launcher_updates
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/launcher_update_fixture.py"
                "$<TARGET_FILE:launcher_update_tests>" "${CMAKE_CURRENT_BINARY_DIR}/launcher-update-tests")
endif()
