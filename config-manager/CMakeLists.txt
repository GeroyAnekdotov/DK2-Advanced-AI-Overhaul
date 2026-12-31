# Created and maintained by GeroyAnekdotov.
# Copyright (c) 2026 GeroyAnekdotov.
# Advanced AI Overhaul - Dungeon Keeper II Configuration & Launcher (Advanced_AI_Overhaul.exe): the standalone Windows
# editor of the AAO behaviour configuration (AAO_Behavior_Normal.toml) and launcher of the game.
#
# It is compiled with the same schema and reader as the game (../src/behavior_config.h, ../src/aao_profiles.h), so it
# can never offer a parameter the gameplay module does not support, and its validation is the game's own. The user
# interface is Dear ImGui on Win32 and Direct3D 9 (both part of every Windows installation), linked statically: the
# result is one executable without dependencies. Third-party code is used from the Flame tree (Flame/libs):
#   Dear ImGui 1.92.3 (MIT, Omar Cornut), LodePNG 20221108 (zlib, Lode Vandevenne).
#
# Build: tools\Build-ConfigManager.ps1 (x86, the portable MSVC of tools\local\msvc, CMake and Ninja).
cmake_minimum_required(VERSION 3.25)
project(aao_config_manager LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(AAO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "The AAO project root")
set(FLAME_LIBS "${AAO_ROOT}/Flame/libs" CACHE PATH "Flame's third-party libraries")
set(IMGUI_DIR "${FLAME_LIBS}/imgui-1.92.3")
set(LODEPNG_DIR "${FLAME_LIBS}/lodepng-20221108")
foreach(required "${AAO_ROOT}/VERSION" "${AAO_ROOT}/src/behavior_config.h" "${AAO_ROOT}/src/aao_profiles.h"
        "${AAO_ROOT}/src/cheats.h" "${IMGUI_DIR}/imgui.cpp" "${LODEPNG_DIR}/lodepng.cpp")
    if(NOT EXISTS "${required}")
        message(FATAL_ERROR "Required file missing: ${required}")
    endif()
endforeach()

# The schema version: the AAO version whose behaviour configuration this build edits.
file(READ "${AAO_ROOT}/VERSION" AAO_SCHEMA_VERSION)
string(STRIP "${AAO_SCHEMA_VERSION}" AAO_SCHEMA_VERSION)
# The numeric file version of the resources: the first four numbers of the version, padded with zeros (0.9.0 -> 0,9,0,0).
string(REGEX MATCHALL "[0-9]+" AAO_VERSION_PARTS "${AAO_SCHEMA_VERSION}")
list(APPEND AAO_VERSION_PARTS 0 0 0 0)
list(SUBLIST AAO_VERSION_PARTS 0 4 AAO_VERSION_PARTS)
list(JOIN AAO_VERSION_PARTS "," AAO_VERSION_NUMBERS)
configure_file(src/app_version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/app_version.h" @ONLY)

add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
add_compile_options(/utf-8 /W3 /EHsc /permissive-)

# LodePNG, for the model's pictures (src/local_art.cpp) and the application's textures.
add_library(aaocm_lodepng STATIC "${LODEPNG_DIR}/lodepng.cpp")
target_include_directories(aaocm_lodepng PUBLIC "${LODEPNG_DIR}")
target_compile_options(aaocm_lodepng PRIVATE /W0)

# The model: no user interface, no Direct3D. The tests link it alone.
add_library(aaocm_core STATIC
        src/config_document.cpp
        src/value_codec.cpp
        src/install.cpp
        src/launcher.cpp
        src/game_start.cpp
        src/import.cpp
        src/search.cpp
        src/wad.cpp
        src/catalog.cpp
        src/consistency.cpp
        src/requirements.cpp
        src/names.cpp
        src/local_art.cpp
        src/lang.cpp
        src/resources.cpp
)
target_include_directories(aaocm_core PUBLIC src "${AAO_ROOT}/src" "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(aaocm_core PUBLIC aaocm_lodepng shell32 user32)

option(AAOCM_BUILD_APP "Build the application (off: the model and its tests only)" ON)

if(AAOCM_BUILD_APP)
add_library(aaocm_thirdparty STATIC
        "${IMGUI_DIR}/imgui.cpp"
        "${IMGUI_DIR}/imgui_draw.cpp"
        "${IMGUI_DIR}/imgui_tables.cpp"
        "${IMGUI_DIR}/imgui_widgets.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_dx9.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
)
target_include_directories(aaocm_thirdparty PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
target_compile_options(aaocm_thirdparty PRIVATE /W0)

add_executable(AAO_ConfigManager WIN32
        src/main.cpp
        src/ui.cpp
        src/widgets.cpp
        src/theme.cpp
        src/textures.cpp
        src/app.rc
)
target_link_libraries(AAO_ConfigManager PRIVATE aaocm_core aaocm_thirdparty d3d9 dwmapi shell32 ole32 uuid shcore)
# The program file is Advanced_AI_Overhaul.exe; the target keeps the name AAO_ConfigManager.
set_target_properties(AAO_ConfigManager PROPERTIES LINK_FLAGS "/MANIFEST:NO" OUTPUT_NAME "Advanced_AI_Overhaul")
endif()

add_executable(aaocm_tests tests/test_config_manager.cpp)
target_link_libraries(aaocm_tests PRIVATE aaocm_core advapi32)
# The logical checks between settings: targeted cases, the supplied profiles and configuration fuzzing.
add_executable(aaocm_consistency_tests tests/test_consistency.cpp)
target_link_libraries(aaocm_consistency_tests PRIVATE aaocm_core)
# Stand-ins for the game, as itself and as a program that needs administrator rights (error 740).
add_executable(aaocm_game_stub WIN32 tests/stub/game_stub.cpp)
add_executable(aaocm_game_stub_admin WIN32 tests/stub/game_stub.cpp tests/stub/game_stub_admin.rc)
set_target_properties(aaocm_game_stub_admin PROPERTIES LINK_FLAGS "/MANIFEST:NO")
add_dependencies(aaocm_tests aaocm_game_stub aaocm_game_stub_admin)
