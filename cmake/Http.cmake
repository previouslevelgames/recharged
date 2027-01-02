# HTTPS through what the system provides (WinHTTP, or the system's libcurl
# loaded at run time; on the Switch devkitPro's libcurl over the console's own
# TLS): the launcher's updates and competitive play.
include_guard(GLOBAL)
find_package(Threads REQUIRED)
add_library(charged_http STATIC src/platform/http_client.cpp)
target_include_directories(charged_http PUBLIC src)
target_compile_features(charged_http PUBLIC cxx_std_17)
target_link_libraries(charged_http PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(charged_http PRIVATE winhttp)
elseif(NINTENDO_SWITCH)
    # Linked in: there is no system libcurl to load.
    set(_portlibs "$ENV{DEVKITPRO}/portlibs/switch")
    target_include_directories(charged_http SYSTEM PRIVATE "${_portlibs}/include")
    target_link_libraries(charged_http PRIVATE "${_portlibs}/lib/libcurl.a" ZLIB::ZLIB nx)
else()
    target_link_libraries(charged_http PRIVATE ${CMAKE_DL_LIBS})
endif()
