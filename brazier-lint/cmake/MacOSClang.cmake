find_program(HOMEBREW brew REQUIRED)
execute_process(COMMAND "${HOMEBREW}" --prefix llvm
    OUTPUT_VARIABLE LLVM_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)

set(CLANG_INCLUDE_DIR "${LLVM_PREFIX}/include")
set(CLANG_LIBRARY "${LLVM_PREFIX}/lib/libclang.dylib")
set(CLANG_RESOURCES "${LLVM_PREFIX}/lib/clang")
if(NOT EXISTS "${CLANG_LIBRARY}" OR NOT EXISTS "${CLANG_INCLUDE_DIR}/clang-c/Index.h")
    message(FATAL_ERROR "Homebrew libclang not found at ${LLVM_PREFIX}. Run brew install llvm.")
endif()
file(GLOB builtin_headers "${CLANG_RESOURCES}/*/include/stddef.h")
if(NOT builtin_headers)
    message(FATAL_ERROR "Missing Clang builtin headers in ${CLANG_RESOURCES}")
endif()
