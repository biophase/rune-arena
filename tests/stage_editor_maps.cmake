cmake_minimum_required(VERSION 3.25)

# Use a private set of exports to exercise rebuilds without touching project maps.
string(RANDOM LENGTH 16 run)
set(root "${CMAKE_CURRENT_BINARY_DIR}/map-staging-${run}")
set(SOURCE "${root}/source")
set(DEST "${root}/build")
set(STAMPS "${root}/stamps")
set(layer "maps/Local Map/exports/Local Map")
file(MAKE_DIRECTORY "${SOURCE}/maps/Local Map/exports" "${SOURCE}/maps/.editing-Local Map")

function(stage)
    include("${CMAKE_CURRENT_LIST_DIR}/../cmake/StageAssets.cmake")
endfunction()

function(expect suffix value)
    file(READ "${DEST}/${layer}-${suffix}" actual)
    if(NOT actual STREQUAL value)
        message(FATAL_ERROR "Unexpected ${suffix} in staged map")
    endif()
endfunction()

file(WRITE "${SOURCE}/${layer}-terrain.png" "grass")
file(WRITE "${SOURCE}/${layer}-objects.png" "vases")
file(WRITE "${SOURCE}/${layer}-loot.json" "swords")
stage()
expect(loot.json "swords")
if(EXISTS "${DEST}/maps/.editing-Local Map")
    message(FATAL_ERROR "An in-progress save was staged")
endif()

# Restoring defaults in the project removes the generated override on rebuild.
file(REMOVE "${SOURCE}/${layer}-loot.json")
file(WRITE "${SOURCE}/${layer}-terrain.png" "water")
stage()
expect(terrain.png "water")
if(EXISTS "${DEST}/${layer}-loot.json")
    message(FATAL_ERROR "A stale override survived restore defaults")
endif()

# Once edited independently, the built map must stay together as a unit.
file(WRITE "${DEST}/${layer}-loot.json" "hammers")
file(WRITE "${SOURCE}/${layer}-objects.png" "flowers")
stage()
expect(loot.json "hammers")
expect(objects.png "vases")
file(REMOVE_RECURSE "${root}")
