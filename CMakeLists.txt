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
    src/assets/team_palette.cpp
    src/gameplay/loot_tables.cpp
    src/render/map_water.cpp
    src/render/static_shadows.cpp
    src/render/tall_grass.cpp
    src/render/water_contacts.cpp
    src/render/water_pipeline.cpp
    src/ui/raygui_impl.cpp
)
add_library(rune_map STATIC ${MAP_SOURCES})
target_include_directories(rune_map PUBLIC src external/raygui/src external/json/single_include)
target_link_libraries(rune_map PUBLIC raylib)

file(GLOB_RECURSE RUNE_ARENA_SOURCES RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS src/*.cpp)
list(REMOVE_ITEM RUNE_ARENA_SOURCES src/main.cpp ${MAP_SOURCES})
include(cmake/BuildId.cmake)
add_library(rune_arena_core STATIC ${RUNE_ARENA_SOURCES})
target_include_directories(rune_arena_core PUBLIC external/enet/include)
target_link_libraries(rune_arena_core PUBLIC rune_map enet platform_folders)

option(OGAN_WITH_GNS "Enable Valve's standalone GameNetworkingSockets for local preview tests" OFF)
if(OGAN_WITH_GNS)
    find_package(GameNetworkingSockets CONFIG REQUIRED)
    target_compile_definitions(rune_arena_core PRIVATE OGAN_WITH_GNS=1)
    if(TARGET GameNetworkingSockets::shared)
        target_link_libraries(rune_arena_core PRIVATE GameNetworkingSockets::shared)
    else()
        target_link_libraries(rune_arena_core PRIVATE GameNetworkingSockets::static)
    endif()
endif()

if(WIN32)
    target_link_libraries(rune_arena_core PUBLIC ws2_32)
    target_compile_definitions(rune_map PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_executable(rune_arena src/main.cpp)
target_link_libraries(rune_arena PRIVATE rune_arena_core)
option(OGAN_WITH_STEAMWORKS "Build against a local Steamworks partner SDK" OFF)
if(OGAN_WITH_STEAMWORKS)
    include(cmake/Steamworks.cmake)
endif()
if(WIN32)
    enable_language(RC)
    target_sources(rune_arena PRIVATE cmake/ogan.rc)
    set_property(SOURCE cmake/ogan.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ogan.ico")
    target_include_directories(rune_arena PRIVATE cmake)
    # Steam launches directly into the game window. CLI output can still be redirected.
    set_target_properties(rune_arena PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_link_options(rune_arena PRIVATE /ENTRY:mainCRTStartup)
    endif()
endif()
if(MINGW)
    # A clean Windows machine has no MinGW runtimes installed.
    target_link_options(rune_arena PRIVATE -static -static-libgcc -static-libstdc++)
endif()
add_custom_command(TARGET rune_arena POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/ogan-build.txt"
            "$<TARGET_FILE_DIR:rune_arena>/ogan-linked.txt"
    VERBATIM
)

add_executable(playtest_art EXCLUDE_FROM_ALL tools/playtest_art.cpp src/ui/menu_logo.cpp)
target_include_directories(playtest_art PRIVATE src)
target_link_libraries(playtest_art PRIVATE raylib)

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

    add_executable(playtest_tests tests/playtest_tests.cpp)
    target_link_libraries(playtest_tests PRIVATE rune_arena_core)
    add_test(NAME playtest_files COMMAND playtest_tests)
    find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME playtest_packaging COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/playtest_packaging.py")
        add_test(NAME playtest_pair COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/playtest_pair_test.py")
    endif()

    add_executable(network_tests tests/network_tests.cpp)
    target_link_libraries(network_tests PRIVATE rune_arena_core)
    add_test(NAME network_sessions COMMAND network_tests)
    if(OGAN_WITH_GNS)
        add_test(NAME network_valve COMMAND network_tests --valve)
    endif()

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Developer tool. Uses the real loopback transport with an isolated window
        # and a reproducible time source. No network changes or privileges needed.
        add_executable(network_lab EXCLUDE_FROM_ALL tests/network_lab.cpp)
        target_link_libraries(network_lab PRIVATE rune_arena_core)
        foreach(symbol enet_time_get GetTime GetMousePosition IsWindowFocused IsKeyDown IsMouseButtonDown)
            target_link_options(network_lab PRIVATE "-Wl,--wrap=${symbol}")
        endforeach()
    endif()

    add_executable(bot_tests tests/bot_tests.cpp)
    target_link_libraries(bot_tests PRIVATE rune_arena_core)
    add_test(NAME bot_rules COMMAND bot_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(tide_hook_tests tests/tide_hook_tests.cpp)
    target_link_libraries(tide_hook_tests PRIVATE rune_arena_core)
    add_test(NAME tide_hook COMMAND tide_hook_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(mana_crystal_tests tests/mana_crystal_tests.cpp)
    target_link_libraries(mana_crystal_tests PRIVATE rune_arena_core)
    add_test(NAME mana_crystal COMMAND mana_crystal_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(breach_tests tests/breach_tests.cpp)
    target_link_libraries(breach_tests PRIVATE rune_arena_core)
    add_test(NAME breach COMMAND breach_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(rolling_band_tests tests/rolling_band_tests.cpp)
    target_link_libraries(rolling_band_tests PRIVATE rune_arena_core)
    add_test(NAME rolling_band COMMAND rolling_band_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(staff_wave_tests tests/staff_wave_tests.cpp)
    target_link_libraries(staff_wave_tests PRIVATE rune_arena_core)
    add_test(NAME staff_wave COMMAND staff_wave_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(castle_skill_tests tests/castle_skill_tests.cpp)
    target_link_libraries(castle_skill_tests PRIVATE rune_arena_core)
    add_test(NAME castle_skills COMMAND castle_skill_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(tall_grass_tests tests/tall_grass_tests.cpp)
    target_link_libraries(tall_grass_tests PRIVATE rune_arena_core)
    add_test(NAME tall_grass COMMAND tall_grass_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME bot_simulation
                 COMMAND "${Python3_EXECUTABLE}" tests/bot_simulation.py "$<TARGET_FILE:rune_arena>"
                 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
endif()
