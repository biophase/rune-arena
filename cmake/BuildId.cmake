# The two platform builds must agree on code and game rules. A timestamp,
# compiler ID or absolute path would reject otherwise identical clients.
if(NOT CMAKE_SCRIPT_MODE_FILE)
    set(ogan_watch CONFIGURE_DEPENDS)
endif()
file(GLOB_RECURSE OGAN_GAME_FILES ${ogan_watch} RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "src/*.cpp" "src/*.h" "assets/*.json")
list(FILTER OGAN_GAME_FILES EXCLUDE REGEX "^assets/(maps/|.*/(archive|temp|backup)/)")
set(ogan_fingerprint "")
foreach(file IN LISTS OGAN_GAME_FILES)
    if(NOT CMAKE_SCRIPT_MODE_FILE)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    endif()
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${file}" contents)
    string(REPLACE "\r\n" "\n" contents "${contents}")
    string(SHA256 digest "${contents}")
    string(APPEND ogan_fingerprint "${file} ${digest}\n")
endforeach()
string(SHA256 ogan_hash "${ogan_fingerprint}")
string(SUBSTRING "${ogan_hash}" 0 12 OGAN_BUILD_ID)
if(CMAKE_SCRIPT_MODE_FILE)
    # The packaging command runs cmake -P from the checkout root so --no-build
    # cannot mix a stale executable with the working copy's newer rules.
    message("${OGAN_BUILD_ID}")
    return()
endif()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ogan-build.txt" CONTENT "${OGAN_BUILD_ID}\n")
# Changing a per-source definition in flags.make recompiles the entire core.
# Only the small translation unit that reads this header needs recompiling.
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/ogan_build_id.h"
    CONTENT "#pragma once\n#define OGAN_BUILD_ID \"${OGAN_BUILD_ID}\"\n")
set_source_files_properties(src/net/build_id.cpp PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/generated")
message(STATUS "OGAN build ${OGAN_BUILD_ID}")
