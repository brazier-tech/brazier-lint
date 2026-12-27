set_target_properties(brazier-lint PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
install(FILES "${CLANG_LIBRARY}" "${CLANG_LIBRARY}.23.1" "${LLVM_PREFIX}/lib/${clang_file}" DESTINATION lib)
set(CPACK_GENERATOR TGZ)
set(CPACK_PACKAGE_FILE_NAME "brazier-lint-linux-x64")
