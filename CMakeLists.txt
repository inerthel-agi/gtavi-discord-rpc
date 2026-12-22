cmake_minimum_required(VERSION 3.24)
project(discord_rpc VERSION 1.0.0 LANGUAGES CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "This plugin needs MSVC and an x64 target (cmake -A x64).")
endif()

set(VISE_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vise-sdk" CACHE PATH
    "Folder where VISE-Developer-SDK-0.9.7-windows-x64.zip was extracted")
# The archive holds one top folder, so accept both that folder and its parent.
file(GLOB _vise_roots "${VISE_SDK_DIR}" "${VISE_SDK_DIR}/VISE-*")
find_path(VISE_INCLUDE_DIR vise_game.hpp
    PATHS ${_vise_roots} PATH_SUFFIXES include NO_DEFAULT_PATH NO_CACHE)
if(NOT VISE_INCLUDE_DIR)
    message(FATAL_ERROR "vise_game.hpp not found. Pass -DVISE_SDK_DIR=<extracted VISE SDK folder>.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /permissive- /utf-8)

# This ini is the single source of the default settings.
set(DEFAULT_INI_FILE "${CMAKE_CURRENT_SOURCE_DIR}/package/plugins/discord-rpc.ini")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DEFAULT_INI_FILE}")
file(READ "${DEFAULT_INI_FILE}" DEFAULT_INI)
file(CONFIGURE OUTPUT generated/default_ini.hpp @ONLY CONTENT
"#pragma once
inline constexpr char kDefaultIni[] = R\"ini(@DEFAULT_INI@)ini\";
")

add_library(drpc_core STATIC src/config.cpp src/discord_ipc.cpp src/game_state.cpp)
target_include_directories(drpc_core PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(drpc_core SYSTEM PUBLIC "${VISE_INCLUDE_DIR}")

add_library(discord_rpc MODULE src/plugin.cpp)
target_link_libraries(discord_rpc PRIVATE drpc_core)
set_target_properties(discord_rpc PROPERTIES PREFIX "" OUTPUT_NAME "discord-rpc" SUFFIX ".asi")
add_custom_command(TARGET discord_rpc POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${DEFAULT_INI_FILE}" "$<TARGET_FILE_DIR:discord_rpc>")

enable_testing()
add_executable(test_ipc tests/test_ipc.cpp)
target_link_libraries(test_ipc PRIVATE drpc_core)
target_include_directories(test_ipc PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_test(NAME test_ipc COMMAND test_ipc)
set_tests_properties(test_ipc PROPERTIES TIMEOUT 60)
