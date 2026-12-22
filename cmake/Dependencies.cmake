# Build these targets together. This keeps SDL_ttf and every engine module
# on the same SDL ABI even when there are other SDL versions on the host.
add_library(openfc_media INTERFACE)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    option(OPENFC_USE_SYSTEM_SDL "Use the packager's SDL3 and SDL3_ttf instead of vendor/" OFF)
endif()
if(OPENFC_USE_SYSTEM_SDL)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "The system SDL option is for Linux packagers")
    endif()
    find_package(SDL3 3.4 CONFIG REQUIRED)
    find_package(SDL3_ttf 3.2 CONFIG REQUIRED)
    target_link_libraries(openfc_media INTERFACE SDL3_ttf::SDL3_ttf SDL3::SDL3)
    return()
endif()

foreach(tree SDL3 SDL3_ttf SDL3_ttf/external/freetype SDL3_ttf/external/harfbuzz)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${tree}/CMakeLists.txt")
        message(FATAL_ERROR "Incomplete source checkout. Restore vendor/${tree} and reconfigure.")
    endif()
endforeach()

# These are build choices for the in-tree libraries only.
function(openfc_vendor)
    # Older upstream CMake projects still declare a pre-3.5 policy version.
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    foreach(key BUILD_SHARED_LIBS SDL_SHARED SDL_INSTALL SDL_TESTS SDL_TEST_LIBRARY SDL_EXAMPLES
                SDL_CCACHE SDLTTF_SAMPLES SDLTTF_INSTALL SDLTTF_PLUTOSVG)
        set(${key} OFF CACHE BOOL "Build only the player dependencies" FORCE)
    endforeach()
    foreach(key SDL_STATIC SDLTTF_VENDORED SDLTTF_HARFBUZZ SDLTTF_STRICT)
        set(${key} ON CACHE BOOL "Link the in-tree SDL libraries" FORCE)
    endforeach()
    if(WIN32)
        set(HB_HAVE_UNISCRIBE ON CACHE BOOL "Windows text shaping" FORCE)
    endif()
    add_subdirectory(vendor/SDL3 EXCLUDE_FROM_ALL)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # An enabled SDL option is only a request. Check the detected drivers
        # before accepting a desktop player with only an offscreen backend.
        foreach(name VIDEO_OPENGL VIDEO_OPENGL_GLX VIDEO_OPENGL_EGL VIDEO_DRIVER_X11
                VIDEO_DRIVER_WAYLAND AUDIO_DRIVER_ALSA AUDIO_DRIVER_PULSEAUDIO AUDIO_DRIVER_PIPEWIRE)
            get_directory_property(${name} DIRECTORY vendor/SDL3 DEFINITION SDL_${name})
        endforeach()
        if(NOT VIDEO_OPENGL OR NOT ((VIDEO_DRIVER_X11 AND VIDEO_OPENGL_GLX)
                                    OR (VIDEO_DRIVER_WAYLAND AND VIDEO_OPENGL_EGL)))
            message(FATAL_ERROR "SDL needs OpenGL and either X11/GLX or Wayland/EGL development files")
        endif()
        if(NOT (AUDIO_DRIVER_ALSA OR AUDIO_DRIVER_PULSEAUDIO OR AUDIO_DRIVER_PIPEWIRE))
            message(WARNING "No ALSA, PulseAudio or PipeWire backend detected. Check audio development files.")
        endif()
    endif()
    add_subdirectory(vendor/SDL3_ttf EXCLUDE_FROM_ALL)
endfunction()

openfc_vendor()
target_link_libraries(openfc_media INTERFACE SDL3_ttf::SDL3_ttf-static SDL3::SDL3-static)
