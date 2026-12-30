# Files only this user can read, for the sign-ins the program keeps.
include_guard(GLOBAL)
add_library(charged_private_file STATIC src/platform/private_file.cpp)
target_include_directories(charged_private_file PUBLIC src)
target_compile_features(charged_private_file PUBLIC cxx_std_17)
