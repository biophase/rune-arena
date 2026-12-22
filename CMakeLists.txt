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

# The editor shares the game's map formats, data and drawing libraries. Building
# it alone does not compile combat, bots, networking, or the game window.
set(MAP_SOURCES
    src/assets/map_catalog.cpp
    src/assets/map_loader.cpp
    src/assets/modular_character_asset.cpp
    src/assets/objects_database.cpp
    src/assets/sprite_metadata.cpp
    src/gameplay/loot_tables.cpp
    src/render/map_water.cpp
    src/render/static_shadows.cpp
    src/render/water_contacts.cpp
    src/render/water_pipeline.cpp
    src/ui/raygui_impl.cpp
)
add_library(rune_map STATIC ${MAP_SOURCES})
target_include_directories(rune_map PUBLIC src external/raygui/src external/json/single_include)
target_link_libraries(rune_map PUBLIC raylib)

file(GLOB_RECURSE RUNE_ARENA_SOURCES RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS src/*.cpp)
list(REMOVE_ITEM RUNE_ARENA_SOURCES src/main.cpp ${MAP_SOURCES})
add_library(rune_arena_core STATIC ${RUNE_ARENA_SOURCES})
target_include_directories(rune_arena_core PUBLIC external/enet/include)
target_link_libraries(rune_arena_core PUBLIC rune_map enet platform_folders)

if(WIN32)
    target_link_libraries(rune_arena_core PUBLIC ws2_32)
    target_compile_definitions(rune_map PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_executable(rune_arena src/main.cpp)
target_link_libraries(rune_arena PRIVATE rune_arena_core)

add_library(editor_model STATIC editor/document.cpp editor/map_save.cpp)
target_include_directories(editor_model PUBLIC editor)
target_link_libraries(editor_model PUBLIC rune_map)

add_executable(editor editor/main.cpp editor/window.cpp editor/canvas.cpp editor/loot_dialog.cpp)
target_link_libraries(editor PRIVATE editor_model)
target_include_directories(editor PRIVATE external/raygui/styles)

# Standalone shader study. Read GLSL directly from the checkout for live edits.
add_executable(water_demo EXCLUDE_FROM_ALL water_demo/main.cpp water_demo/map_preview.cpp water_demo/plant_preview.cpp)
target_link_libraries(water_demo PRIVATE rune_arena_core)
target_compile_definitions(water_demo PRIVATE
    WATER_SHADERS="${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/water")

add_custom_target(rune_assets
    COMMAND ${CMAKE_COMMAND} "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/assets"
            "-DDEST=$<TARGET_FILE_DIR:rune_arena>/assets"
            "-DSTAMPS=${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/map_stamps/$<CONFIG>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StageAssets.cmake"
    VERBATIM
)
add_dependencies(rune_arena rune_assets)
add_dependencies(editor rune_assets)
add_dependencies(water_demo rune_assets)

include(CTest)
if(BUILD_TESTING)
    add_executable(editor_tests tests/editor_tests.cpp)
    target_link_libraries(editor_tests PRIVATE editor_model)
    add_test(NAME map_editor COMMAND editor_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME map_staging COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/stage_editor_maps.cmake")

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
