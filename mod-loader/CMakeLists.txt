# Created and maintained by GeroyAnekdotov.
# Copyright (c) 2026 GeroyAnekdotov.
# Advanced AI Overhaul as the module "aao" of the Flame Mod Loader: one DLL of the same sources (src) the standalone
# build compiles into Flame. tools\Build-ModLoaderPackage.ps1 starts it and passes:
#   FLAME_MODULE_SDK  flame_module_sdk.cmake of the loader's developer kit
#   AAO_STAGE         the folder with "generated" (aao_version.h, the replaced functions) and "flame" (files of Flame)
cmake_minimum_required(VERSION 3.25)
project(flame_module_aao CXX)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")  # static runtime: no runtime object is shared with Flame
include("${FLAME_MODULE_SDK}")
get_filename_component(SDK_FOLDER "${FLAME_MODULE_SDK}" DIRECTORY)
get_filename_component(AAO_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(AAO_SRC "${AAO_ROOT}/src")
set(FLAME_FILES "${AAO_STAGE}/flame/src")
foreach(PLACE "${AAO_STAGE}/generated/aao_replaced_functions.cpp" "${FLAME_FILES}")
    if(NOT EXISTS "${PLACE}")
        message(FATAL_ERROR "${PLACE} does not exist. Start the build with tools\\Build-ModLoaderPackage.ps1")
    endif()
endforeach()
# patches/logging.h and tools/flame_config.h of FLAME_FILES are declarations only: flame_services.cpp defines them.
set(AAO_INCLUDES "${AAO_SRC}" "${AAO_STAGE}/generated" "${FLAME_FILES}/dk2" "${SDK_FOLDER}/flame/src/dk2"
        "${SDK_FOLDER}/flame/src/dk2/entities" "${FLAME_FILES}")
set(AAO_COMPILE_OPTIONS /Gy /Gw /Zi)  # as the standalone build compiles these files inside Flame

# The reconstructed functions of the computer player are compiled once: the module and the equivalence test link the same
# object code, so what the test compares is what the module runs.
add_library(aao_recon OBJECT "${AAO_SRC}/native_ai_reconstruction.cpp")
target_include_directories(aao_recon PRIVATE ${AAO_INCLUDES})
target_compile_options(aao_recon PRIVATE ${AAO_COMPILE_OPTIONS})
target_link_libraries(aao_recon PRIVATE flame_module)

# Every source of AAO but the reconstruction above and the program that checks a configuration file.
file(GLOB AAO_SOURCES CONFIGURE_DEPENDS "${AAO_SRC}/*.cpp")
list(REMOVE_ITEM AAO_SOURCES "${AAO_SRC}/native_ai_reconstruction.cpp" "${AAO_SRC}/config_check.cpp")

add_library(aao SHARED
        module.cpp           # the descriptor, the claims, every call of AAO's Flame patch at its place
        flame_services.cpp   # Flame's logger and option registry, by the host table
        start_options.cpp    # AAO's start options, when its launcher has not started the game
        $<TARGET_OBJECTS:aao_recon>
        ${AAO_SOURCES}
        "${AAO_STAGE}/generated/aao_replaced_functions.cpp"
        "${FLAME_FILES}/dk2/computer_player_flags.cpp"
        "${FLAME_FILES}/dk2/entities/entities_type.cpp"  # the names of creatures, objects and things
        "${CMAKE_CURRENT_LIST_DIR}/flame/src/dk2/room_type.cpp"  # the names of rooms
)
target_include_directories(aao PRIVATE "${CMAKE_CURRENT_LIST_DIR}" ${AAO_INCLUDES})
target_compile_options(aao PRIVATE ${AAO_COMPILE_OPTIONS})
target_compile_definitions(aao PRIVATE AAO_FLAME_MODULE)  # the player's files are in flame\settings\aao (native_keeper.cpp)
target_link_libraries(aao PRIVATE flame_module ole32)

if(NOT EXISTS "${AAO_ROOT}/tests/native_ai_equivalence.cpp")
    return()
endif()
# The equivalence test on the module's own object code: the machine code of the game against the reconstruction.
# It brings its own stand-ins for the game's functions and data, so it takes everything of the kit but the import
# libraries: with them it would ask for the game itself.
add_executable(aao_recon_test EXCLUDE_FROM_ALL "${AAO_ROOT}/tests/native_ai_equivalence.cpp"
        "${AAO_SRC}/economic_stability.cpp"  # the keeper's memory, which the property goal_life runs with
        $<TARGET_OBJECTS:aao_recon>)
target_compile_features(aao_recon_test PRIVATE cxx_std_23)
target_include_directories(aao_recon_test PRIVATE ${AAO_INCLUDES} "${AAO_ROOT}/tests"
        $<TARGET_PROPERTY:flame_module,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_definitions(aao_recon_test PRIVATE $<TARGET_PROPERTY:flame_module,INTERFACE_COMPILE_DEFINITIONS>)
target_compile_options(aao_recon_test PRIVATE $<TARGET_PROPERTY:flame_module,INTERFACE_COMPILE_OPTIONS> ${AAO_COMPILE_OPTIONS})
target_link_options(aao_recon_test PRIVATE /SAFESEH:NO)