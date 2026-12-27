include("${CMAKE_CURRENT_LIST_DIR}/DownloadClang.cmake")
download_clang("clang+llvm-${BRAZIER_LLVM_VERSION}-x86_64-pc-windows-msvc"
    "3e54d03209f260e806a303304766ce1c8451b931f846fbfb94938416c632eac0"
    bin/libclang.dll lib/libclang.lib)
set(CLANG_LIBRARY "${LLVM_PREFIX}/lib/libclang.lib")
set(CLANG_DLL "${LLVM_PREFIX}/bin/libclang.dll")
