# SPDX-License-Identifier: LGPL-3.0-or-later
cmake_minimum_required(VERSION 3.21)

if(CMAKE_HOST_WIN32 AND DEFINED ENV{TEMP})
    string(SHA256 build_id "${CMAKE_BINARY_DIR}")
    string(SUBSTRING "${build_id}" 0 12 build_id)
    file(TO_CMAKE_PATH "$ENV{TEMP}" temp_dir)
    list(FILTER VCPKG_INSTALL_OPTIONS EXCLUDE REGEX "^--x-(buildtrees|packages)-root=")
    list(APPEND VCPKG_INSTALL_OPTIONS
        "--x-buildtrees-root=${temp_dir}/bl-${build_id}/b"
        "--x-packages-root=${temp_dir}/bl-${build_id}/p")
endif()

project(brazier-lint VERSION 0.1.1 LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32)
    add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

if(MSVC)
    add_compile_options(/utf-8 /bigobj /W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

include(cmake/CheckClang.cmake)

if(WIN32)
    set(BRAZIER_PLATFORM_DIR "Windows")
elseif(APPLE)
    set(BRAZIER_PLATFORM_DIR "MacOS")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(BRAZIER_PLATFORM_DIR "Linux")
else()
    message(FATAL_ERROR "Unsupported platform: ${CMAKE_SYSTEM_NAME}")
endif()

file(GLOB_RECURSE PROJECT_SOURCES CONFIGURE_DEPENDS "src/*.cpp")
list(FILTER PROJECT_SOURCES EXCLUDE REGEX "/src/platform/")
file(GLOB_RECURSE BRAZIER_PLATFORM_SOURCES CONFIGURE_DEPENDS "src/platform/${BRAZIER_PLATFORM_DIR}/*.cpp")
list(APPEND PROJECT_SOURCES ${BRAZIER_PLATFORM_SOURCES})

add_library(brazier_lint_core STATIC ${PROJECT_SOURCES})

target_link_libraries(brazier_lint_core PUBLIC Clang::C)
if(WIN32)
    add_dependencies(brazier_lint_core clang_runtime)
endif()

target_include_directories(brazier_lint_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_definitions(brazier_lint_core PRIVATE
    BRAZIER_LINT_VERSION="${PROJECT_VERSION}"
)

option(BUILD_APP "Build the BrazierLint command-line application" ON)

if(BUILD_APP)
    add_executable(brazier-lint app/Main.cpp)

    target_link_libraries(brazier-lint PRIVATE
        brazier_lint_core
    )

    if(WIN32)
        install(FILES "${CLANG_DLL}" DESTINATION bin)
    endif()

    if(CLANG_RESOURCES)
        install(DIRECTORY "${CLANG_RESOURCES}" DESTINATION lib)
    endif()

    install(TARGETS brazier-lint
        RUNTIME DESTINATION bin
    )
endif()

option(BUILD_TESTS "Build tests" ON)

if(BUILD_TESTS)
    find_package(GTest CONFIG REQUIRED)

    file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS
        "tests/*.cpp"
    )

    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/tests/License.txt" TEST_LICENSE)
    string(STRIP "${TEST_LICENSE}" TEST_LICENSE)
    string(APPEND TEST_LICENSE "\n\n")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/test-inputs/External.hpp"
        "${TEST_LICENSE}#pragma once\n\nnamespace net::ip { struct tcp {}; }\n")
    string(REPEAT "x" 146 LONG_LINE)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/test-inputs/warning.cpp" "${TEST_LICENSE}int ${LONG_LINE};\n")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/test-inputs/error.hpp" "${TEST_LICENSE}int value;\n")

    set(SAMPLE "${CMAKE_CURRENT_BINARY_DIR}/test-inputs/project")
    file(WRITE "${SAMPLE}/build/ignored.cpp" "#error generated\n")
    file(WRITE "${SAMPLE}/vendor/ignored.hpp" "#error dependency\n")
    file(WRITE "${SAMPLE}/vendor/include dir/marker.h" "#define MARKER 1\n")
    set(PROBE "#include <marker.h>\n#if !MARKER || VALUE != 42\n#error wrong command\n#endif\n")
    file(WRITE "${SAMPLE}/Unit.cpp" "${TEST_LICENSE}#include \"Unit.hpp\"\n\n${PROBE}")
    file(WRITE "${SAMPLE}/Unit.hpp" "${TEST_LICENSE}#pragma once\n\n${PROBE}")
    file(WRITE "${SAMPLE}/Other.cpp" "${TEST_LICENSE}#if VALUE != 7\n#error wrong command\n#endif\n")
    file(WRITE "${SAMPLE}/build/compile_commands.json" "[
        {\"directory\":\"${SAMPLE}/build\",\"file\":\"../Unit.cpp\",
         \"arguments\":[\"cl.exe\",\"/I../vendor/include dir\",\"/DVALUE=42\",\"/std:c++20\",\"/c\",\"../Unit.cpp\"]},
        {\"directory\":\"${SAMPLE}\",\"file\":\"Other.cpp\",\"command\":\"clang++ -DVALUE=7 -c Other.cpp\"}
    ]")

    set(INCLUDE_SAMPLE "${CMAKE_CURRENT_BINARY_DIR}/test-inputs/includes")
    file(WRITE "${INCLUDE_SAMPLE}/src/BadHeader.hpp" "struct Repeated {};\n")
    file(WRITE "${INCLUDE_SAMPLE}/CMakeLists.txt" "")
    file(WRITE "${INCLUDE_SAMPLE}/include/HttpServer.hpp" "#pragma once\nstruct HttpServer { void run(); };\n")
    file(WRITE "${INCLUDE_SAMPLE}/include/Logger.hpp" "#pragma once\nstruct Logger {};\n")
    file(WRITE "${INCLUDE_SAMPLE}/include/Types.hpp" "#pragma once\nstruct Type {};\n")
    file(WRITE "${INCLUDE_SAMPLE}/include/Alias.hpp" "#pragma once\n#include \"Types.hpp\"\n")
    file(WRITE "${INCLUDE_SAMPLE}/include/Unused.hpp" "#pragma once\nstruct Unused {};\n")
    file(WRITE "${INCLUDE_SAMPLE}/vendor/boost/asio.hpp" "#pragma once\nstruct Io {};\n")
    file(WRITE "${INCLUDE_SAMPLE}/vendor/algorithm" "#pragma once\nstruct Algorithm {};\n")
    file(WRITE "${INCLUDE_SAMPLE}/vendor/vector" "#pragma once\nstruct Vector {};\n")
    file(WRITE "${INCLUDE_SAMPLE}/vendor/Feature.hpp" "#pragma once\n#define FEATURE 42\n")

    add_executable(brazier_lint_tests ${TEST_SOURCES})

    target_compile_definitions(brazier_lint_tests PRIVATE
        TEST_INPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/test-inputs"
        EXPECTED_VERSION="${PROJECT_VERSION}"
    )

    target_link_libraries(brazier_lint_tests PRIVATE
        brazier_lint_core
        GTest::gtest_main
    )

    add_custom_target(check
        COMMAND $<TARGET_FILE:brazier_lint_tests>
        DEPENDS brazier_lint_tests
        COMMENT "Running tests..."
        USES_TERMINAL
        VERBATIM
    )

    message(STATUS "Tests configured. Run 'cmake --build . --target check' to run tests")
endif()

if(BUILD_APP AND CLANG_RESOURCES)
    if(WIN32)
        include(cmake/WindowsPackage.cmake)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        include(cmake/LinuxPackage.cmake)
    elseif(APPLE)
        include(cmake/MacOSPackage.cmake)
    endif()

    install(FILES "${PROJECT_SOURCE_DIR}/../LICENSE" "${PROJECT_SOURCE_DIR}/../COPYING" DESTINATION .)
    install(FILES cmake/LLVM-LICENSE.txt DESTINATION licenses RENAME LLVM.txt)
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
    include(CPack)
endif()
