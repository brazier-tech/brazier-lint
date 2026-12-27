set(BRAZIER_MIN_CLANG_VERSION "22.0.0")

function(check_clang_version description)
    if(NOT description MATCHES "[Cc]lang version ([0-9]+[.][0-9]+[.][0-9]+)")
        message(FATAL_ERROR "Cannot determine libclang version from '${description}'")
    endif()
    set(found "${CMAKE_MATCH_1}")
    if(found VERSION_LESS BRAZIER_MIN_CLANG_VERSION)
        message(FATAL_ERROR
            "BrazierLint requires Clang >= ${BRAZIER_MIN_CLANG_VERSION}. Found Clang ${found}.\n"
            "Library: ${runtime}\n"
            "Use a compatible LLVM SDK or the vcpkg manifest and configure with a fresh CMake cache.")
    endif()
    message(STATUS "BrazierLint: libclang ${found} (${runtime})")
endfunction()

function(check_clang_runtime)
    set(runtime "${CLANG_LIBRARY}")
    if(WIN32)
        set(runtime "${CLANG_DLL}")
        get_filename_component(bin "${runtime}" DIRECTORY)
        set(saved_path "$ENV{PATH}")
        set(ENV{PATH} "${bin};${saved_path}")
    endif()

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${runtime}" "${CLANG_LIBRARY}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CheckClang.cpp")
    unset(CLANG_PROBE_RESULT CACHE)
    unset(CLANG_PROBE_BUILT CACHE)
    try_run(CLANG_PROBE_RESULT CLANG_PROBE_BUILT
        "${CMAKE_CURRENT_BINARY_DIR}/clang-version-check"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CheckClang.cpp"
        CMAKE_FLAGS "-DINCLUDE_DIRECTORIES:STRING=${CLANG_INCLUDE_DIR}"
        LINK_LIBRARIES "${CLANG_LIBRARY}"
        COMPILE_OUTPUT_VARIABLE build_log
        RUN_OUTPUT_VARIABLE version_text)
    if(WIN32)
        set(ENV{PATH} "${saved_path}")
    endif()

    if(NOT CLANG_PROBE_BUILT)
        message(FATAL_ERROR "Cannot build the libclang version check.\n${build_log}")
    endif()
    if(NOT CLANG_PROBE_RESULT STREQUAL "0")
        message(FATAL_ERROR "Cannot run the libclang version check for ${runtime}: ${CLANG_PROBE_RESULT} ${version_text}")
    endif()
    check_clang_version("${version_text}")
endfunction()
