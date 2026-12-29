# Validate the source lists at configure time. Compile the listed C files directly.
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${generated}")
set(generator "${CMAKE_CURRENT_SOURCE_DIR}/player/build.py")
set(inputs player/rust.txt player/engine.txt player/includes.txt player/sources.py player/build.py
    player/startup.py rust/src/sound_bank/layout.rs)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${inputs})
execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${generator}" plan "${generated}"
    OUTPUT_FILE "${generated}/sources.cmake" COMMAND_ERROR_IS_FATAL ANY)
include("${generated}/sources.cmake")

# Refresh on a Git checkout or edit. When the title stays the same, its
# timestamp stays the same and Ninja skips all compilation and linking.
add_custom_target(openfc_title
    COMMAND "${Python3_EXECUTABLE}" -B "${generator}" title "${generated}"
    BYPRODUCTS "${generated}/build_title.h" VERBATIM)
