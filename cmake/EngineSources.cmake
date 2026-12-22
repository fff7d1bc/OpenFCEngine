# The existing callback registry and input lists are the source of truth.
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${generated}")
set(generator "${CMAKE_CURRENT_SOURCE_DIR}/player/build.py")
set(registry player/entries.txt player/runtime.txt player/engine.txt player/includes.txt
    player/sources.py player/build.py tools/entry_points.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${registry})
execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${generator}" plan "${generated}"
    OUTPUT_FILE "${generated}/sources.cmake" COMMAND_ERROR_IS_FATAL ANY)
include("${generated}/sources.cmake")

add_custom_command(OUTPUT ${adapters} "${generated}/boot_data.h" "${generated}/recomp_funcs.h"
    COMMAND "${Python3_EXECUTABLE}" -B "${generator}" generate "${generated}"
    DEPENDS ${registry} player/startup.py player/services.txt tools/pause_resource.py
    COMMENT "Generating callback adapters and installed-data definitions" VERBATIM)
# Refresh on a Git checkout or edit. When the title stays the same, its
# timestamp stays the same and Ninja skips all compilation and linking.
add_custom_target(openfc_title
    COMMAND "${Python3_EXECUTABLE}" -B "${generator}" title "${generated}"
    BYPRODUCTS "${generated}/build_title.h" VERBATIM)
