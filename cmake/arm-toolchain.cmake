# ARM 32-bit (arm-linux-gnueabihf) cross-compilation toolchain.
#
# The host has arm-linux-gnueabihf-gcc (C) + the ARM binutils + the ARM C
# library. The g++ front-end + the ARM C++ standard library (libstdc++-14-dev-
# armhf-cross) are extracted to $HOME/arm-toolchain (user-local, no sudo).
#
# Working g++ flags (verified against a 64-bit-atomic C++ smoke test):
#   - PATH with /usr/arm-linux-gnueabihf/bin first (bundled assembler accepts
#     -march=armv7-a+fp; the system as 2.44 rejects it)
#   - -isystem /usr/arm-linux-gnueabihf/include  (the ARM headers)
#   - -B/usr/lib/gcc-cross/arm-linux-gnueabihf/14/  (libgcc/libstdc++)
#   - -B/usr/arm-linux-gnueabihf/lib/  (ARM CRT + libc)
#   - -fno-use-linker-plugin  (the LTO plugin isn't on the extracted g++'s path)
#   NO --sysroot: the linker resolves the ARM libs by absolute path (the same
#   way the C cross-compiler does). A --sysroot breaks either the headers or
#   the linker's absolute-path resolution.
#
# BUILD-ONLY: do NOT run ctest on this build — the ARM executables can't run
# on the x86 host (Exec format error) without an emulator. The 32-bit build
# requirement is satisfied by compiling + linking.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER   /usr/bin/arm-linux-gnueabihf-gcc)
# CMake does not expand a bare $HOME (it would pass the literal text as a
# relative path); read the environment variable instead.
set(CMAKE_CXX_COMPILER "$ENV{HOME}/arm-toolchain/usr/bin/arm-linux-gnueabihf-g++-14")

set(_arm_b "-isystem /usr/arm-linux-gnueabihf/include -B/usr/lib/gcc-cross/arm-linux-gnueabihf/14/ -B/usr/arm-linux-gnueabihf/lib/")
set(CMAKE_C_FLAGS_INIT   "${_arm_b}")
set(CMAKE_CXX_FLAGS_INIT "${_arm_b} -fno-use-linker-plugin")

# libatomic for 64-bit atomics on 32-bit ARM (job_pool/render_thread).
set(CMAKE_EXE_LINKER_FLAGS_INIT "-latomic")

# Search programs on the host; libs/headers ONLY in the ARM sysroot (never the
# host x86 SDL/OpenGL/OpenAL/Vorbis — that would create mixed-arch links).
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
