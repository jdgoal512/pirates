# The Android build of the modern game: the same src/ and engine as linux/, built with the NDK.
# Design: docs/features/android_port.md. The linux/ libraries (winshim, miles, bink, d3dx) are built by
# linux/common.cmake; Direct3D 9 is android/d3d9gles (not yet written) — until it links, configure with
# PIRATES_OBJECT_ONLY=ON (the default) and the game compiles to objects.
#
# Configure through android/build.sh, which sets the NDK toolchain and locates SDL3 and Wine's headers. By hand:
#   cmake -S android -B build/android/aarch64 -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
#     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 \
#     -DWINE_INCLUDE=/path/to/wine/wine/windows -DDEPS=$PWD/android/deps/arm64-v8a
cmake_minimum_required(VERSION 3.19)
project(pirates64 C CXX)

if(NOT ANDROID)
  message(FATAL_ERROR "configure through the Android NDK toolchain (android/build.sh does this)")
endif()

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

# DEPS: SDL3 now (include/ + lib/, installed by android/build.sh), FFmpeg and vkd3d-shader later.
if(NOT DEFINED DEPS)
  set(DEPS ${CMAKE_CURRENT_SOURCE_DIR}/deps/${ANDROID_ABI} CACHE PATH "third-party libraries for ${ANDROID_ABI}")
endif()
# WINE_INCLUDE: Wine's Windows SDK headers (the linux build takes them from /usr/include/wine/wine/windows).
if(NOT DEFINED WINE_INCLUDE)
  message(FATAL_ERROR "WINE_INCLUDE must point at Wine's Windows SDK headers (the 'windows' directory)")
endif()

include(${ROOT}/linux/sources.cmake)
list(TRANSFORM GAMEBRYO_INCLUDE_DIRS PREPEND ${ROOT}/)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(PIRATES_OBJECT_ONLY "Compile the game to objects only (until android/d3d9gles links)" ON)
if(NOT DEFINED PIRATES_WITHOUT)
  # miles, bink and d3dx need FFmpeg / vkd3d-shader for Android, which android/build.sh does not build yet.
  set(PIRATES_WITHOUT "miles;bink;d3dx" CACHE STRING "libraries left out (empty stand-ins)")
endif()

# What every translation unit of the game and the engine gets: Windows' types and keywords. As linux/'s, minus
# -mavx2 -mfma (x86-64's; aarch64 has no such flags, and x86_64 Android keeps its SSE2 baseline), plus
# PIRATES_LINUX (the game's non-Windows branches are Android's too; PIRATES_ANDROID marks what is only
# Android's — see linux/compat/pirates_android.h).
add_library(win_compat INTERFACE)
target_include_directories(win_compat INTERFACE
  ${ROOT}/linux/compat/include
  ${ROOT}/build/casefix)
target_include_directories(win_compat SYSTEM INTERFACE
  ${WINE_INCLUDE}
  ${DEPS}/include)
target_compile_definitions(win_compat INTERFACE
  WIN32 _WINDOWS _DX9 NDEBUG PIRATES_LINUX PIRATES_ANDROID
  WINE_UNICODE_NATIVE "__vectorcall=")
target_compile_options(win_compat INTERFACE
  -include ${ROOT}/linux/compat/pirates_android.h
  -fdeclspec -fshort-wchar -fno-strict-aliasing -fwrapv
  -fno-delete-null-pointer-checks  # `if (this == NULL)` as in the original (clang drops it)
  -ffast-math -fno-finite-math-only)

set(PIRATES_PLATFORM_ID android)
set(PIRATES_PLATFORM_LABEL Android)
include(${ROOT}/linux/common.cmake)
pirates_add_libraries()

# The objects need what an executable would link for: the compat headers and the engine's include dirs. (Linking
# an OBJECT library propagates their INTERFACE includes and definitions to it.)
if(PIRATES_OBJECT_ONLY)
  target_link_libraries(${PIRATES_GAME_TARGET} PRIVATE win_compat ${ENGINE_LIBS})
endif()