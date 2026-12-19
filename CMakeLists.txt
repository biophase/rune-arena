cmake_minimum_required(VERSION 3.25)

project(RuneArena LANGUAGES C CXX)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
set(PLATFORMFOLDERS_BUILD_TESTING OFF CACHE BOOL "" FORCE)

add_subdirectory(external/raylib)
add_subdirectory(external/enet)
add_subdirectory(external/PlatformFolders)

file(GLOB_RECURSE RUNE_ARENA_SOURCES CONFIGURE_DEPENDS
    src/*.cpp
)

list(REMOVE_ITEM RUNE_ARENA_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
add_library(rune_arena_core STATIC ${RUNE_ARENA_SOURCES})

target_include_directories(rune_arena_core PUBLIC
    src
    external/raygui/src
    external/json/single_include
    external/enet/include
)

target_link_libraries(rune_arena_core PUBLIC
    raylib
    enet
    platform_folders
)

if(WIN32)
    target_link_libraries(rune_arena_core PUBLIC ws2_32)
    target_compile_definitions(rune_arena_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_executable(rune_arena src/main.cpp)
target_link_libraries(rune_arena PRIVATE rune_arena_core)

add_custom_command(TARGET rune_arena POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/assets
            $<TARGET_FILE_DIR:rune_arena>/assets
)

include(CTest)
if(BUILD_TESTING)
    add_executable(bot_tests tests/bot_tests.cpp)
    target_link_libraries(bot_tests PRIVATE rune_arena_core)
    add_test(NAME bot_rules COMMAND bot_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME bot_simulation
                 COMMAND "${Python3_EXECUTABLE}" tests/bot_simulation.py "$<TARGET_FILE:rune_arena>"
                 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
endif()
