# Provision the compiler and target libraries separately.
function(openfc_rust_library consumer root)
    cmake_parse_arguments(RUST "FIXTURES" "" "" ${ARGN})
    set(features)
    set(archive ${consumer}_rust)
    if(RUST_FIXTURES)
        if(CMAKE_CROSSCOMPILING OR consumer STREQUAL "OpenFCEngine")
            message(FATAL_ERROR "Rust fixtures are for native test executables only")
        endif()
        set(features --features module-tests)
        set(archive desktop_test_rust)
    endif()
    find_program(OPENFC_CARGO cargo NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    find_program(OPENFC_RUSTC rustc NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    # Resolve rustup once. Both the build and the checks run with an
    # empty Cargo home and use only already installed tools.
    set(tool_lookup "${root}/player/rust_tools.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tool_lookup}")
    execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${tool_lookup}"
        "${OPENFC_CARGO}" "${OPENFC_RUSTC}"
        OUTPUT_VARIABLE paths RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        unset(OPENFC_CARGO CACHE)
        unset(OPENFC_RUSTC CACHE)
        message(FATAL_ERROR "Could not locate an installed Rust toolchain")
    endif()
    string(JSON cargo GET "${paths}" 0)
    string(JSON rustc GET "${paths}" 1)
    set(OPENFC_CARGO "${cargo}" CACHE FILEPATH "Installed Cargo" FORCE)
    set(OPENFC_RUSTC "${rustc}" CACHE FILEPATH "Installed Rust compiler" FORCE)
    if(WIN32)
        set(triple x86_64-pc-windows-gnu)
        # A compiler can report a target directory even when the target
        # is absent. Check the two player libraries without Cargo or a linker.
        execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "#![no_std] extern crate alloc;"
            COMMAND "${OPENFC_RUSTC}" --target "${triple}" --crate-type lib --emit=metadata=- -
            # Even with stdout as the destination, rustc stages metadata
            # in a temporary directory. Source exports can be read-only.
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
            OUTPUT_QUIET RESULT_VARIABLE result)
        if(NOT result STREQUAL "0")
            unset(OPENFC_CARGO CACHE)
            unset(OPENFC_RUSTC CACHE)
            message(FATAL_ERROR
                "Rust target check failed for ${triple} with ${rustc}. "
                "If core or alloc is missing, install that target for this toolchain.")
        endif()
    else()
        execute_process(COMMAND "${OPENFC_RUSTC}" -vV OUTPUT_VARIABLE version
                        COMMAND_ERROR_IS_FATAL ANY)
        string(REGEX MATCH "host: ([^ \r\n]+)" host "${version}")
        set(triple "${CMAKE_MATCH_1}")
        if(NOT triple OR CMAKE_CROSSCOMPILING)
            message(FATAL_ERROR "The Rust player supports native and Windows x64 targets")
        endif()
        # On macOS an explicit -arch list can still count as a native
        # CMake build. The Cargo object only contains the Rust host slice.
        if(APPLE AND CMAKE_OSX_ARCHITECTURES)
            set(arch "${CMAKE_OSX_ARCHITECTURES}")
            if(arch STREQUAL "arm64")
                set(arch aarch64)
            endif()
            if(NOT triple STREQUAL "${arch}-apple-darwin")
                message(FATAL_ERROR
                    "Rust host ${triple} does not match CMAKE_OSX_ARCHITECTURES='${CMAKE_OSX_ARCHITECTURES}'. "
                    "Select one matching native macOS architecture (arm64 or x86_64).")
            endif()
        endif()
    endif()

    set(out "${CMAKE_CURRENT_BINARY_DIR}/cargo-${consumer}")
    set(object "${out}/player.o")
    set(inputs ${rust_sources})
    list(TRANSFORM inputs PREPEND "${root}/")
    # Cargo's full staticlib also contains compiler_builtins. The C linker
    # can select those for unrelated C math and stack probes. Archive just
    # the single LTO object and let the C toolchain supply its own runtime.
    # Cargo does not track an explicit --emit path. Use a fresh target dir
    # when Ninja requests a rebuild, even if only player.o was removed.
    # A removed module disappears from the input list. Depend on the list
    # itself so that dropping a module also invalidates the previous object.
    add_custom_command(OUTPUT "${object}" DEPENDS ${inputs} "${root}/player/sources.py"
        "${root}/player/rust.txt"
        "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" "${OPENFC_CARGO}" "${OPENFC_RUSTC}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${out}/target"
        COMMAND "${CMAKE_COMMAND}" -E env --unset=RUSTC_WRAPPER --unset=RUSTC_WORKSPACE_WRAPPER
            "CARGO_HOME=${out}/home" CARGO_NET_OFFLINE=true
            "RUSTC=${OPENFC_RUSTC}" "CARGO_ENCODED_RUSTFLAGS=--remap-path-prefix=${root}=/source"
            "${OPENFC_CARGO}" rustc --manifest-path "${root}/rust/Cargo.toml"
            --target "${triple}" --target-dir "${out}/target" --locked --offline --release ${features}
            -- "--emit=obj=${object}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        COMMENT "Building ${consumer} player rules for ${triple}" VERBATIM)
    set_source_files_properties("${object}" PROPERTIES EXTERNAL_OBJECT TRUE)
    add_library(${archive} STATIC "${object}")
    set_target_properties(${archive} PROPERTIES LINKER_LANGUAGE C)
    target_link_libraries(${consumer} PRIVATE ${archive})
endfunction()
