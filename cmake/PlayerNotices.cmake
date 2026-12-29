# The Windows player carries license texts as resources. Windres resolves
# relative names in its working directory, including when built in a copy.
if(WIN32)
    set(rc "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/notices.rc")
    file(STRINGS "${rc}" resources REGEX "^[A-Z_0-9]+ RCDATA")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${rc}")
    foreach(row IN LISTS resources)
        string(REGEX REPLACE ".*RCDATA \"([^\"]+)\".*" "\\1" rel "${row}")
        if(rel MATCHES "/(SDL3|SDL3_ttf)-LICENSE.txt$")
            set(source "vendor/${CMAKE_MATCH_1}/LICENSE.txt")
        elseif(rel MATCHES "/MINGW-W64-COPYING.txt$")
            set(source port/notices/MINGW-W64-COPYING.txt)
        else()
            set(source "${rel}")
        endif()
        configure_file("${source}" "${rel}" COPYONLY)
        list(APPEND notices "${CMAKE_CURRENT_BINARY_DIR}/${rel}")
    endforeach()
    set(obj "${generated}/notices.o")
    add_custom_command(OUTPUT "${obj}" DEPENDS "${rc}" ${notices}
        COMMAND "${CMAKE_RC_COMPILER}" -DFC_MINGW_NOTICE -i "${rc}" -O coff -o "${obj}"
        COMMENT "Embedding Windows player notices" VERBATIM)
    set_source_files_properties("${obj}" PROPERTIES EXTERNAL_OBJECT TRUE)
    target_sources(OpenFCEngine PRIVATE "${obj}")
    add_custom_command(TARGET OpenFCEngine POST_BUILD
        COMMAND "${Python3_EXECUTABLE}" -B "${generator}" windows-receipt
                "${CMAKE_CURRENT_BINARY_DIR}" --config "$<CONFIG>"
        BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/build.json" VERBATIM)
    return()
endif()

set(credits LICENSE NOTICE port/notices/PCRecomp-LICENSE.txt port/notices/SDL3-COMPONENTS.txt
    port/notices/SDL3_ttf-COMPONENTS.txt port/notices/Rust-MIT.txt)
if(NOT OPENFC_USE_SYSTEM_SDL)
    list(APPEND credits vendor/SDL3/LICENSE.txt vendor/SDL3_ttf/LICENSE.txt
        vendor/SDL3_ttf/external/freetype/LICENSE.TXT
        vendor/SDL3_ttf/external/freetype/docs/FTL.TXT
        vendor/SDL3_ttf/external/harfbuzz/COPYING)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${credits})
foreach(credit IN LISTS credits)
    file(READ "${credit}" text)
    string(APPEND licenses "${text}\n\n")
endforeach()
# SDL's Linux backends use X11 source files and generated Wayland code.
# Keep the notices with the binaries even on hosts that enable only one backend.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT OPENFC_USE_SYSTEM_SDL)
    file(GLOB protocols CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/SDL3/wayland-protocols/*.xml")
    foreach(source IN ITEMS vendor/SDL3/src/video/x11/edid-parse.c
            vendor/SDL3/src/events/imKStoUCS.c ${protocols})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
        file(READ "${source}" text)
        # This upstream XML contains no copyright element. Keep it intact
        # and recheck the file if the source package ever changes.
        if(source STREQUAL "vendor/SDL3/wayland-protocols/pointer-gestures-unstable-v1.xml")
            file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${source}" protocol_digest)
            if(NOT protocol_digest STREQUAL "657ed2fd332704fbdbd1a0818321082a7064de47eaac9912cfe23b0bf43bf594")
                message(FATAL_ERROR "Review SDL pointer gesture protocol attribution")
            endif()
            string(APPEND licenses "--- ${source} ---\n"
                "Source archive https://www.libsdl.org/release/SDL3-3.4.22.tar.gz\n"
                "The archive supplies the following file without a copyright element.\n\n"
                "${text}\n\n")
            continue()
        endif()
        if(source MATCHES "[.]xml$")
            string(REGEX MATCH "<copyright>([^<]+)</copyright>" block "${text}")
            string(REPLACE "&lt;" "<" notice "${CMAKE_MATCH_1}")
            string(REPLACE "&gt;" ">" notice "${notice}")
        else()
            string(FIND "${text}" "*/" end)
            math(EXPR length "${end} + 2")
            string(SUBSTRING "${text}" 0 "${length}" notice)
        endif()
        if(NOT notice MATCHES "Copyright")
            message(FATAL_ERROR "Missing SDL component notice in ${source}")
        endif()
        string(APPEND licenses "--- ${source} ---\n${notice}\n\n")
    endforeach()
endif()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/LICENSES.txt" CONTENT "${licenses}")
if(APPLE)
    target_link_options(OpenFCEngine PRIVATE "-Wl,-sectcreate,__TEXT,__notices,LICENSES.txt")
    set_property(TARGET OpenFCEngine APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/LICENSES.txt")
endif()
