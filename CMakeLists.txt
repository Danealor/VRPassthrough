cmake_minimum_required(VERSION 3.20)
project(VRPassthroughStandalone VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

# Platform detection
if(WIN32)
    add_definitions(-DPLATFORM_WINDOWS)
    add_definitions(-D_CRT_SECURE_NO_WARNINGS)  # Disable MSVC security warnings
    add_definitions(-DNOMINMAX)  # Prevent Windows.h from defining min/max macros
elseif(APPLE)
    message(WARNING "macOS support is experimental and largely untested. "
                    "VR headset drivers and OpenXR runtime support on macOS is limited.")
    add_definitions(-DPLATFORM_MACOS)
else()
    message(FATAL_ERROR "Unsupported platform. Only Windows is fully supported.")
endif()

# ============================================================================
# External Dependencies
# ============================================================================

# OpenVR SDK (SteamVR native API)
set(OPENVR_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/openvr)
set(OPENVR_INCLUDE_DIR ${OPENVR_DIR}/headers)
set(OPENVR_LIB_DIR ${OPENVR_DIR}/lib/win64)

# Note: OpenXR dependency removed - using OpenVR native API instead
# OpenVR provides direct SteamVR integration without runtime abstraction layer

# Dear ImGui
set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/imgui)
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
)

# INI parser
set(INI_SOURCES
    external/ini.c
)

# ============================================================================
# Source Files
# ============================================================================

set(SOURCES
    src/main.cpp
    src/logger.cpp
    src/config.cpp
    src/camera_manager.cpp
    src/openvr_session.cpp
    src/frame_processor.cpp
    src/debug_ui.cpp
)

set(HEADERS
    src/logger.h
    src/config.h
    src/camera_manager.h
    src/openvr_session.h
    src/frame_processor.h
    src/debug_ui.h
)

# ============================================================================
# Shader Files
# ============================================================================

set(SHADER_SOURCES
    shaders/yuv_to_rgba.hlsl
    shaders/rotate_texture.hlsl
)

# ============================================================================
# Main Executable
# ============================================================================

add_executable(VRPassthrough
    ${SOURCES}
    ${HEADERS}
    ${IMGUI_SOURCES}
    ${INI_SOURCES}
)

# ============================================================================
# Include Directories
# ============================================================================

target_include_directories(VRPassthrough PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/external
    ${OPENVR_INCLUDE_DIR}
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)

# ============================================================================
# Link Libraries
# ============================================================================

if(WIN32)
    target_link_libraries(VRPassthrough PRIVATE
        ${OPENVR_LIB_DIR}/openvr_api.lib
        d3d11
        dxgi
        d3dcompiler
        strmiids      # DirectShow
        ole32         # COM
        oleaut32      # COM automation
        uuid          # COM GUIDs
        windowscodecs # Windows Imaging Component (WIC) for MJPEG decoding
    )
endif()

# ============================================================================
# Compiler Options
# ============================================================================

if(MSVC)
    # Enable multi-processor compilation
    target_compile_options(VRPassthrough PRIVATE /MP)

    # Warning level 4, but disable some noisy warnings
    target_compile_options(VRPassthrough PRIVATE /W4 /wd4100 /wd4201 /wd4505)

    # Set subsystem to Windows (GUI app, not console)
    # Comment this out if you want a console window for debugging
    # set_target_properties(VRPassthrough PROPERTIES LINK_FLAGS "/SUBSYSTEM:WINDOWS")
endif()

# ============================================================================
# Shader Compilation (Windows only)
# ============================================================================

if(WIN32)
    # Find DirectX shader compiler (fxc.exe)
    find_program(FXC fxc
        HINTS
        "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64"
        "$ENV{WindowsSdkDir}/bin/x64"
        "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64"
        "C:/Program Files (x86)/Windows Kits/10/bin/10.0.19041.0/x64"
    )

    if(FXC)
        message(STATUS "Found DirectX shader compiler: ${FXC}")

        # YUY2 to RGBA compute shader
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/yuv_to_rgba.cso
            COMMAND ${FXC} /T cs_5_0 /E CSMain /Fo ${CMAKE_CURRENT_BINARY_DIR}/yuv_to_rgba.cso
                    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/yuv_to_rgba.hlsl
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/yuv_to_rgba.hlsl
            COMMENT "Compiling yuv_to_rgba.hlsl (compute shader)"
            VERBATIM
        )

        # Rotation compute shader
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/rotate_texture.cso
            COMMAND ${FXC} /T cs_5_0 /E CSMain /Fo ${CMAKE_CURRENT_BINARY_DIR}/rotate_texture.cso
                    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/rotate_texture.hlsl
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/rotate_texture.hlsl
            COMMENT "Compiling rotate_texture.hlsl (compute shader)"
            VERBATIM
        )

        # Create shader target
        add_custom_target(Shaders ALL
            DEPENDS
            ${CMAKE_CURRENT_BINARY_DIR}/yuv_to_rgba.cso
            ${CMAKE_CURRENT_BINARY_DIR}/rotate_texture.cso
        )

        # Make sure shaders are compiled before the executable
        add_dependencies(VRPassthrough Shaders)
    else()
        message(WARNING "DirectX shader compiler (fxc.exe) not found. Shaders will not be compiled.")
        message(WARNING "Install Windows SDK or run from Visual Studio Developer Command Prompt.")
    endif()
endif()

# ============================================================================
# Post-Build: Copy Config File, OpenVR DLL, and Shaders
# ============================================================================

add_custom_command(TARGET VRPassthrough POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/config.ini
        $<TARGET_FILE_DIR:VRPassthrough>/config.ini
    COMMENT "Copying config.ini to output directory"
)

# Copy OpenVR DLL to output directory (required at runtime)
if(WIN32)
    add_custom_command(TARGET VRPassthrough POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${OPENVR_DIR}/bin/win64/openvr_api.dll
            $<TARGET_FILE_DIR:VRPassthrough>/openvr_api.dll
        COMMENT "Copying openvr_api.dll to output directory"
    )
endif()

# Copy compiled shaders to output directory
if(WIN32 AND FXC)
    add_custom_command(TARGET VRPassthrough POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:VRPassthrough>/shaders
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_BINARY_DIR}/yuv_to_rgba.cso
            $<TARGET_FILE_DIR:VRPassthrough>/shaders/yuv_to_rgba.cso
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_BINARY_DIR}/rotate_texture.cso
            $<TARGET_FILE_DIR:VRPassthrough>/shaders/rotate_texture.cso
        COMMENT "Copying compiled shaders to output directory"
    )
endif()

# ============================================================================
# Installation (Optional)
# ============================================================================

install(TARGETS VRPassthrough
    RUNTIME DESTINATION bin
)

install(FILES config.ini
    DESTINATION bin
)

if(WIN32 AND FXC)
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/yuv_to_rgba.cso
        ${CMAKE_CURRENT_BINARY_DIR}/rotate_texture.cso
        DESTINATION bin
    )
endif()

# ============================================================================
# Print Configuration Summary
# ============================================================================

message(STATUS "")
message(STATUS "========== VR Passthrough Standalone Configuration ==========")
message(STATUS "Build type:           ${CMAKE_BUILD_TYPE}")
message(STATUS "C++ Compiler:         ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "C++ Standard:         ${CMAKE_CXX_STANDARD}")
message(STATUS "Platform:             ${CMAKE_SYSTEM_NAME}")
message(STATUS "OpenVR SDK:           ${OPENVR_DIR}")
message(STATUS "ImGui:                ${IMGUI_DIR}")
message(STATUS "Shader Compiler:      ${FXC}")
message(STATUS "==============================================================")
message(STATUS "")
