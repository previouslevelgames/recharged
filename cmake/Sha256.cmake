include_guard(GLOBAL)

# SHA-256, for the updates' packages and for telling controllers apart.
add_library(charged_sha256 STATIC src/platform/sha256.cpp)
target_include_directories(charged_sha256 PUBLIC src)
target_compile_features(charged_sha256 PRIVATE cxx_std_17)
