# CMake toolchain file for mingw-w64 cross-compilation (Windows x86-64)
# Static-links SDL2 into the .exe (no SDL2.dll needed), links opengl32 (system DLL),
# leaves OpenAL optional (game runs without audio if OpenAL32.dll not present).

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(MINGW_PREFIX x86_64-w64-mingw32)
set(CMAKE_C_COMPILER   ${MINGW_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${MINGW_PREFIX}-g++)
set(CMAKE_RC_COMPILER  ${MINGW_PREFIX}-windres)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE NEVER)

# SDL2 cross-compile root (from SDL2-devel-2.30.11-mingw.zip)
set(SDL2_ROOT "${CMAKE_CURRENT_LIST_DIR}/SDL2-2.30.11/x86_64-w64-mingw32")
set(SDL2_INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/SDL2-2.30.11/include/SDL2")
set(SDL2_STATIC_LIBRARY "${SDL2_ROOT}/lib/libSDL2.a")
set(SDL2_MAIN_LIBRARY "${SDL2_ROOT}/lib/libSDL2main.a")
set(SDL2_DLL "${SDL2_ROOT}/bin/SDL2.dll")

# Mingw sysroot for system libraries (opengl32.dll, gdi32.dll, etc.)
set(MINGW_SYSROOT "/usr/x86_64-w64-mingw32")
