include("${CMAKE_CURRENT_LIST_DIR}/DownloadClang.cmake")
set(clang_file "libclang.so.${BRAZIER_LLVM_VERSION}")
download_clang("LLVM-${BRAZIER_LLVM_VERSION}-Linux-X64"
    "18d3b71c62d87d2593e10fb8043b2c7484f3467fd2628c0055ff4629bfe48d78" "lib/${clang_file}")

# Preserve the ELF SONAME and the unversioned linker name as relative links.
set(CLANG_LIBRARY "${LLVM_PREFIX}/lib/libclang.so")
file(CREATE_LINK "${clang_file}" "${CLANG_LIBRARY}.23.1" SYMBOLIC)
file(CREATE_LINK "libclang.so.23.1" "${CLANG_LIBRARY}" SYMBOLIC)
