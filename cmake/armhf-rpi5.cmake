# CMake toolchain: build the reimplementation as a 32-bit ARM (armhf) binary
# on the RPI5 (aarch64 host with the armhf cross-compiler + 32-bit multiarch
# libs). The original `dgf` is 32-bit ARM; a 32-bit fn-ptr fits the uint32_t
# DALUpdaterCommand fields directly, matching the original ABI.
#
# Build on the RPI5 (which has /usr/bin/arm-linux-gnueabihf-g++ + the
# /usr/lib/arm-linux-gnueabihf 32-bit libs):
#   cmake -S . -B build-armhf -DCMAKE_TOOLCHAIN_FILE=cmake/armhf-rpi5.cmake
#   cmake --build build-armhf -j
# The resulting build-armhf/dgf is a 32-bit ARM ELF, runnable on the RPI5 via
# its armhf (32-bit) compatibility layer.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

# armhf cross compilers (installed on the RPI5 as arm-linux-gnueabihf-*).
set(CMAKE_C_COMPILER   arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)

# The 32-bit (armhf) runtime + dev libs live in the multiarch dir
# /usr/lib/arm-linux-gnueabihf (the aarch64 ones are in
# /usr/lib/aarch64-linux-gnu and must NOT be used). Point the finders at the
# armhf multiarch tree; headers are shared under /usr/include.
set(CMAKE_FIND_ROOT_PATH /usr/lib/arm-linux-gnueabihf /usr/include)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# 64-bit atomics need libatomic on armv7 (job_pool/render_thread).
set(CMAKE_CXX_FLAGS_INIT "-march=armv7-a+fp+simd -mfloat-abi=hard")
