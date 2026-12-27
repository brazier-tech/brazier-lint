# Run only on staged copies. Never modify the Homebrew installation.
set(stage "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}")
set(exe "${stage}/bin/brazier-lint")
set(lib "${stage}/lib")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${build_exe}"
    RESOLVED_DEPENDENCIES_VAR dependencies
    PRE_EXCLUDE_REGEXES "^/usr/lib/" "^/System/Library/"
    POST_EXCLUDE_REGEXES "^/usr/lib/" "^/System/Library/")

set(images "")
foreach(source IN LISTS dependencies)
    get_filename_component(name "${source}" NAME)
    file(REAL_PATH "${source}" real_source)
    file(COPY_FILE "${real_source}" "${lib}/${name}")
    file(CHMOD "${lib}/${name}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
        GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    list(APPEND images "${lib}/${name}")
endforeach()

# Keep system libraries in place and resolve all other imports inside the archive.
foreach(image IN LISTS images ITEMS "${exe}")
    execute_process(COMMAND otool -L "${image}" OUTPUT_VARIABLE imports COMMAND_ERROR_IS_FATAL ANY)
    string(REPLACE "\n" ";" imports "${imports}")
    list(REMOVE_AT imports 0)
    set(edits "")
    if(NOT image STREQUAL exe)
        list(REMOVE_AT imports 0) # LC_ID_DYLIB
        get_filename_component(name "${image}" NAME)
        list(APPEND edits -id "@rpath/${name}")
    endif()
    foreach(line IN LISTS imports)
        string(STRIP "${line}" line)
        if(line STREQUAL "" OR line MATCHES "^(/usr/lib/|/System/Library/)")
            continue()
        endif()
        string(REGEX REPLACE " [(]compatibility version .*" "" old "${line}")
        get_filename_component(name "${old}" NAME)
        if(NOT EXISTS "${lib}/${name}")
            message(FATAL_ERROR "Unbundled dependency ${old} in ${image}")
        endif()
        if(image STREQUAL exe)
            list(APPEND edits -change "${old}" "@rpath/${name}")
        else()
            list(APPEND edits -change "${old}" "@loader_path/${name}")
        endif()
    endforeach()
    if(edits)
        execute_process(COMMAND install_name_tool ${edits} "${image}" COMMAND_ERROR_IS_FATAL ANY)
    endif()
    execute_process(COMMAND codesign --force --sign - "${image}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
