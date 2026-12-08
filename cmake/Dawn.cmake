# Pinned native GPU providers: Vulkan on Linux, Vulkan/D3D12 on Windows, and
# Metal on macOS. Browser, toolchain, fuzzing, and upstream tests remain omitted.
set(MSCHARGED_DAWN_NESTED
    third_party/abseil-cpp
    third_party/jinja2
    third_party/markupsafe
    third_party/spirv-headers/src
    # The shared patch series also patches this generator on Metal builds.
    # Its source must be exported even when the SPIR-V backend is disabled.
    third_party/spirv-tools/src)
if(NOT APPLE AND NOT (NINTENDO_SWITCH AND MSCHARGED_SWITCH_DEKO3D))
    list(APPEND MSCHARGED_DAWN_NESTED
        third_party/vulkan-headers/src
        third_party/vulkan-utility-libraries/src)
endif()
mscharged_prepare_dependency(dawn MSCHARGED_DAWN_PREPARED ${MSCHARGED_DAWN_NESTED})
if(NINTENDO_SWITCH AND MSCHARGED_SWITCH_DEKO3D)
    mscharged_prepare_dependency(spirv-cross MSCHARGED_SPIRV_CROSS_PREPARED)
    mscharged_prepare_dependency(uam MSCHARGED_UAM_PREPARED)
endif()
# Use Dawn's own Abseil pin for both Dawn and Aurora in this build. The separate
# host-only presets keep their existing direct Abseil provider.
set(MSCHARGED_ABSEIL_PREPARED "${MSCHARGED_DAWN_PREPARED}/third_party/abseil-cpp")

if(APPLE)
    # Dawn configures its Objective-C++ Metal sources before Aurora.
    enable_language(OBJC OBJCXX)
endif()

function(mscharged_add_dawn)
    set(CMAKE_CXX_STANDARD 20)
    set(BUILD_SHARED_LIBS OFF)
    set(DAWN_FETCH_DEPENDENCIES OFF)
    set(DAWN_ENABLE_INSTALL OFF)
    set(DAWN_BUILD_SAMPLES OFF)
    set(DAWN_BUILD_TESTS OFF)
    set(DAWN_BUILD_BENCHMARKS OFF)
    set(DAWN_BUILD_NODE_BINDINGS OFF)
    set(DAWN_BUILD_PROTOBUF OFF)
    set(DAWN_BUILD_FUZZERS OFF)
    set(DAWN_USE_GLFW OFF)
    set(DAWN_ENABLE_D3D12 OFF)
    if(NINTENDO_SWITCH AND MSCHARGED_SWITCH_DEKO3D)
        # Native Deko3D backend: build Tint (WGSL->SPIR-V) + dawncpp_headers from Dawn
        # (with DAWN_ENABLE_NULL ON so generator and src/dawn are configured, and
        # DAWN_BUILD_MONOLITHIC_LIBRARY OFF), SPIRV-Cross (SPIR-V->GLSL 460) and
        # localized vendored uam (GLSL->DKSH).
        set(DAWN_PLATFORM_SWITCH ON)
        set(DAWN_USE_WAYLAND OFF)
        set(DAWN_USE_X11 OFF)
        set(DAWN_ENABLE_VULKAN OFF)
        set(DAWN_ENABLE_METAL OFF)
        set(DAWN_ENABLE_NULL ON)
        set(DAWN_ENABLE_SPIRV_VALIDATION OFF)
        set(DAWN_BUILD_MONOLITHIC_LIBRARY OFF)
    elseif(NINTENDO_SWITCH)
        # Vulkan through NVK, linked in (tools/switch/build-nvk.sh), rendering
        # to the console's window (patches/dawn 0007).
        set(DAWN_PLATFORM_SWITCH ON)
        set(DAWN_USE_WAYLAND OFF)
        set(DAWN_USE_X11 OFF)
        set(DAWN_ENABLE_VULKAN ON)
        set(DAWN_ENABLE_METAL OFF)
        set(DAWN_ENABLE_NULL OFF)
        set(DAWN_BUILD_MONOLITHIC_LIBRARY STATIC)
    elseif(APPLE)
        set(CMAKE_OBJCXX_STANDARD 20)
        set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
        set(DAWN_USE_WAYLAND OFF)
        set(DAWN_USE_X11 OFF)
        set(DAWN_ENABLE_VULKAN OFF)
        set(DAWN_ENABLE_METAL ON)
        set(DAWN_ENABLE_SPIRV_VALIDATION OFF)
        set(DAWN_ENABLE_NULL OFF)
        set(DAWN_BUILD_MONOLITHIC_LIBRARY STATIC)
    elseif(WIN32)
        # Desktop HWND surfaces only: UWP CoreWindow/XAML need WinRT headers
        # that MinGW ships broken.
        set(DAWN_USE_WINDOWS_UI OFF)
        set(DAWN_USE_WAYLAND OFF)
        set(DAWN_USE_X11 OFF)
        set(DAWN_ENABLE_VULKAN ON)
        set(DAWN_ENABLE_D3D12 ON)
        set(DAWN_ENABLE_METAL OFF)
        set(DAWN_ENABLE_NULL OFF)
        set(DAWN_BUILD_MONOLITHIC_LIBRARY STATIC)
        include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/WindowsGraphics.cmake")
    else()
        set(DAWN_USE_WAYLAND ON)
        set(DAWN_USE_X11 ON)
        set(DAWN_ENABLE_VULKAN ON)
        set(DAWN_ENABLE_METAL OFF)
        set(DAWN_ENABLE_NULL OFF)
        set(DAWN_BUILD_MONOLITHIC_LIBRARY STATIC)
    endif()
    set(DAWN_ENABLE_D3D11 OFF)
    set(DAWN_ENABLE_DESKTOP_GL OFF)
    set(DAWN_ENABLE_OPENGLES OFF)
    set(DAWN_ENABLE_WEBGPU_ON_WEBGPU OFF)
    set(DAWN_ENABLE_SWIFTSHADER OFF)
    set(DAWN_VERSION_FILE "${CMAKE_CURRENT_SOURCE_DIR}/patches/dawn/base")
    set(TINT_BUILD_CMD_TOOLS OFF)
    set(TINT_BUILD_TESTS OFF)
    set(TINT_BUILD_BENCHMARKS OFF)
    set(TINT_BUILD_FUZZERS OFF)
    set(TINT_BUILD_IR_BINARY OFF)
    set(TINT_BUILD_GLSL_WRITER OFF)
    set(TINT_BUILD_GLSL_VALIDATOR OFF)
    set(TINT_BUILD_HLSL_WRITER ${DAWN_ENABLE_D3D12})
    set(TINT_BUILD_MSL_WRITER ${DAWN_ENABLE_METAL})
    set(TINT_BUILD_SPV_READER OFF)
    if(NINTENDO_SWITCH AND MSCHARGED_SWITCH_DEKO3D)
        set(TINT_BUILD_SPV_WRITER ON)
        set(TINT_BUILD_WGSL_WRITER OFF)
    else()
        set(TINT_BUILD_SPV_WRITER ${DAWN_ENABLE_VULKAN})
        set(TINT_BUILD_WGSL_WRITER ON)
    endif()
    set(TINT_BUILD_WGSL_READER ON)
    set(TINT_BUILD_TINTD OFF)
    set(TINT_BUILD_MESA OFF)
    add_subdirectory("${MSCHARGED_DAWN_PREPARED}" "${CMAKE_CURRENT_BINARY_DIR}/extern/dawn" EXCLUDE_FROM_ALL)
    if(WIN32)
        # Aurora links the monolithic target, which bypasses dawn_native's
        # runtime-copy dependency. Normal game builds need the same DLLs.
        add_dependencies(webgpu_dawn copy_d3dcompiler_dll)
    endif()
    if(NINTENDO_SWITCH AND MSCHARGED_SWITCH_DEKO3D)
        set(SPIRV_CROSS_CLI OFF)
        set(SPIRV_CROSS_ENABLE_TESTS OFF)
        set(SPIRV_CROSS_ENABLE_HLSL OFF)
        set(SPIRV_CROSS_ENABLE_MSL OFF)
        set(SPIRV_CROSS_ENABLE_CPP OFF)
        set(SPIRV_CROSS_ENABLE_REFLECT OFF)
        set(SPIRV_CROSS_ENABLE_C_API OFF)
        set(SPIRV_CROSS_ENABLE_UTIL OFF)
        set(SPIRV_CROSS_SKIP_INSTALL ON)
        add_subdirectory("${MSCHARGED_SPIRV_CROSS_PREPARED}" "${CMAKE_CURRENT_BINARY_DIR}/extern/spirv-cross" EXCLUDE_FROM_ALL)
        add_dependencies(spirv-cross-core verify_spirv-cross)
        add_dependencies(spirv-cross-glsl verify_spirv-cross)

        add_subdirectory("${MSCHARGED_UAM_PREPARED}" "${CMAKE_CURRENT_BINARY_DIR}/extern/uam" EXCLUDE_FROM_ALL)
        add_dependencies(uamlib verify_uam)
        set(_dk_bin "$ENV{DEVKITPRO}/devkitA64/bin")
        set(_uam_local_obj "${CMAKE_CURRENT_BINARY_DIR}/uam_local.o")
        add_custom_command(
            OUTPUT "${_uam_local_obj}"
            COMMAND "${CMAKE_COMMAND}"
                "-DLD=${_dk_bin}/aarch64-none-elf-ld"
                "-DNM=${_dk_bin}/aarch64-none-elf-nm"
                "-DOBJCOPY=${_dk_bin}/aarch64-none-elf-objcopy"
                "-DARCHIVE=$<TARGET_FILE:uamlib>"
                "-DOUT=${_uam_local_obj}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SwitchUamLocalize.cmake"
            DEPENDS uamlib "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SwitchUamLocalize.cmake"
            COMMENT "Localizing vendored uam symbols"
            VERBATIM
        )
        set_source_files_properties("${_uam_local_obj}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)

        add_library(webgpu_dawn STATIC
            "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch/deko3d/dk_core.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch/deko3d/dk_shader.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch/deko3d/dk_wgpu_objects.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch/deko3d/dk_wgpu_commands.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch/deko3d/dk_wgpu_c_api.cpp"
            "${_uam_local_obj}")
        add_library(dawn::webgpu_dawn ALIAS webgpu_dawn)
        target_compile_features(webgpu_dawn PRIVATE cxx_std_20)
        target_compile_options(webgpu_dawn PRIVATE -O3 -fomit-frame-pointer)
        target_include_directories(webgpu_dawn PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/switch/deko3d"
            "${MSCHARGED_UAM_PREPARED}"
            "${MSCHARGED_DAWN_PREPARED}"
            "${MSCHARGED_SPIRV_CROSS_PREPARED}")
        target_link_libraries(webgpu_dawn PUBLIC dawn::dawncpp_headers charged_switch_deko3d)
        target_link_libraries(webgpu_dawn PRIVATE
            tint_api tint_api_helpers tint_lang_wgsl_reader tint_lang_spirv_writer spirv-cross-glsl)

        # Expose Vulkan-like WebGPU backend enabled to Aurora without Dawn's Vulkan driver.
        set(DAWN_ENABLE_VULKAN ON)
        set(DAWN_ENABLE_NULL OFF)
    elseif(NINTENDO_SWITCH)
        # Dawn calls the driver's entry point directly: the driver follows it.
        target_link_libraries(webgpu_dawn PUBLIC charged_switch_vulkan)
    endif()
    if(WIN32 AND MINGW)
        # SharedFence uses CompareObjectHandles, available on our Windows 10+
        # minimum. MinGW otherwise hides its declaration behind a Windows 7 default.
        target_compile_definitions(dawn_native_objects PRIVATE _WIN32_WINNT=0x0A00)
        # MSVC-isms in Windows-only sources: std::getenv without <cstdlib>,
        # and abseil's tz reader opening files with O_NONBLOCK.
        if(TARGET tint_utils_system)
            target_compile_options(tint_utils_system PRIVATE -include cstdlib)
        endif()
        if(TARGET absl_time_zone)
            target_compile_definitions(absl_time_zone PRIVATE O_NONBLOCK=0)
        endif()
    endif()
    # Aurora's core compiles its backend selection using the same flags.
    foreach(backend IN ITEMS VULKAN NULL D3D11 D3D12 METAL DESKTOP_GL OPENGLES WEBGPU_ON_WEBGPU)
        set(DAWN_ENABLE_${backend} "${DAWN_ENABLE_${backend}}" PARENT_SCOPE)
    endforeach()
endfunction()
