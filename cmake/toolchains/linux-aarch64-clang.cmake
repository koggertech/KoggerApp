# ── Linux aarch64 cross toolchain: Clang + lld on an x86_64 host, sysroot from KOGGER_SYSROOT ──

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

if(NOT KOGGER_SYSROOT AND DEFINED ENV{KOGGER_SYSROOT})
    set(KOGGER_SYSROOT "$ENV{KOGGER_SYSROOT}")
endif()
if(NOT KOGGER_SYSROOT)
    message(FATAL_ERROR
        "linux-aarch64-clang.cmake: no sysroot given.\n"
        "Pass -DKOGGER_SYSROOT=<path> or set the KOGGER_SYSROOT environment variable "
        "to an Ubuntu 24.04 arm64 sysroot.")
endif()
if(NOT IS_DIRECTORY "${KOGGER_SYSROOT}/usr/include/aarch64-linux-gnu")
    message(FATAL_ERROR
        "linux-aarch64-clang.cmake: '${KOGGER_SYSROOT}' is not an aarch64 sysroot "
        "(no usr/include/aarch64-linux-gnu).")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KOGGER_SYSROOT)

set(CMAKE_SYSROOT "${KOGGER_SYSROOT}")

if(NOT CMAKE_C_COMPILER)
    set(CMAKE_C_COMPILER clang-18)
endif()
if(NOT CMAKE_CXX_COMPILER)
    set(CMAKE_CXX_COMPILER clang++-18)
endif()
set(CMAKE_C_COMPILER_TARGET aarch64-linux-gnu)
set(CMAKE_CXX_COMPILER_TARGET aarch64-linux-gnu)

set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "-fuse-ld=lld")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(ENV{PKG_CONFIG_SYSROOT_DIR} "${KOGGER_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR}
    "${KOGGER_SYSROOT}/usr/lib/aarch64-linux-gnu/pkgconfig:${KOGGER_SYSROOT}/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")
