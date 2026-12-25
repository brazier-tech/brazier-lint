# SPDX-License-Identifier: LGPL-3.0-or-later
cmake_minimum_required(VERSION 3.21)
project(brazier-lint VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(WIN32)
    add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

if(MSVC)
    add_compile_options(/utf-8 /bigobj /W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

set(CLANG_ROOT "" CACHE PATH "LLVM installation containing clang-c/Index.h and libclang")
file(GLOB CLANG_TOOLS "$ENV{VCPKG_ROOT}/downloads/tools/clang/clang-*")
list(SORT CLANG_TOOLS COMPARE NATURAL ORDER DESCENDING)
set(CLANG_HINTS ${CLANG_ROOT} "$ENV{LLVM_ROOT}" "C:/Program Files/LLVM" ${CLANG_TOOLS})
find_path(CLANG_INCLUDE_DIR clang-c/Index.h HINTS ${CLANG_HINTS} PATH_SUFFIXES include REQUIRED)
find_library(CLANG_LIBRARY NAMES libclang clang HINTS ${CLANG_HINTS} PATH_SUFFIXES lib REQUIRED)

add_library(Clang::C UNKNOWN IMPORTED)
set_target_properties(Clang::C PROPERTIES
    IMPORTED_LOCATION "${CLANG_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${CLANG_INCLUDE_DIR}"
)

if(WIN32)
    find_file(CLANG_DLL libclang.dll HINTS ${CLANG_HINTS} PATH_SUFFIXES bin REQUIRED)
    get_property(MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    set(CLANG_BIN "${CMAKE_CURRENT_BINARY_DIR}")
    if(MULTI_CONFIG)
        string(APPEND CLANG_BIN "/$<CONFIG>")
    endif()
    add_custom_target(clang_runtime
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CLANG_BIN}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CLANG_DLL}" "${CLANG_BIN}"
        VERBATIM
    )
endif()

file(GLOB_RECURSE PROJECT_SOURCES CONFIGURE_DEPENDS "src/*.cpp")

add_library(brazier_lint_core STATIC ${PROJECT_SOURCES})
add_library(brazier::lint ALIAS brazier_lint_core)

target_link_libraries(brazier_lint_core PRIVATE Clang::C)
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

    install(TARGETS brazier-lint
        RUNTIME DESTINATION bin
    )
endif()

option(BUILD_TESTS "Build tests" ON)

if(BUILD_TESTS)
    message(STATUS "Building tests")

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
