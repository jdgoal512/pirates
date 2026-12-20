# The Android build of the modern game: the same src/ and engine as linux/, built with the NDK.
# Design: docs/features/android_port.md. Direct3D 9 is android/d3d9gles (our own, on OpenGL ES 3.0 — the
# Android twin of macos/d3d9metal). Of the linux/ libraries, winshim, miles (the SDL3 software mixer) and bink
# (Bink on FFmpeg, static, built by android/build_ffmpeg.sh) are built as they are; d3dx is the Android
# stand-in of android/d3dx_min until the full Wine d3dx gets an Android build. PIRATES_OBJECT_ONLY=ON still
# compiles to objects only.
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

# DEPS: SDL3 and FFmpeg (include/ + lib/; SDL3 by android/build.sh, FFmpeg by android/build_ffmpeg.sh),
# vkd3d-shader later.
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

option(PIRATES_OBJECT_ONLY "Compile the game to objects only (no executable to link)" OFF)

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
# linux/bink links ${SDL3_LIBRARY} for its clock; common.cmake's default is the .so, and Android's SDL3 is
# static. (FFMPEG_PREFIX/FFMPEG_LIBRARIES default to DEPS, where build_ffmpeg.sh installs them.)
set(SDL3_LIBRARY ${DEPS}/lib/libSDL3.a)
# The game is a shared library (libpirates64.so), not an executable: the APK's SDLActivity loads it and calls
# its SDL_main (linux/winshim/main.cpp); a bare ELF cannot run SDL video on Android anyway.
set(PIRATES_GAME_SHARED ON)
include(${ROOT}/linux/common.cmake)

# The libraries: winshim, miles and bink are linux/'s (bink over the static FFmpeg android/build_ffmpeg.sh
# installs under DEPS); d3dx is the Android stand-in of android/d3dx_min. (The pirates_add_libraries() macro
# would also build linux/'s d3dx, which needs a vkd3d-shader build for Android that android/build.sh does not
# do yet.)
add_subdirectory(${ROOT}/linux/winshim ${CMAKE_BINARY_DIR}/winshim)
add_subdirectory(${ROOT}/linux/miles ${CMAKE_BINARY_DIR}/miles)
add_subdirectory(${ROOT}/android/d3dx_min ${CMAKE_BINARY_DIR}/d3dx)
add_subdirectory(${ROOT}/linux/bink ${CMAKE_BINARY_DIR}/bink)

# Direct3D 9 on OpenGL ES 3.0: android/d3d9gles, mirroring macos/d3d9metal. The SM1 shader translator is
# macos/d3d9metal's (sm1_translate.cpp), compiled here rather than copied. Its Direct3DCreate9 is resolved at
# the game library's link (the engine's IsD3D9Create references it statically, as on macOS and Linux).
add_library(d3d9gles STATIC
  d3d9gles/d3d9_entry.cpp d3d9gles/device.cpp d3d9gles/device_draw.cpp d3d9gles/ff_state.cpp
  d3d9gles/formats.cpp d3d9gles/gl_backend.cpp d3d9gles/log.cpp d3d9gles/pso_cache.cpp
  d3d9gles/resources.cpp d3d9gles/vertex_layout.cpp
  ${ROOT}/macos/d3d9metal/sm1_translate.cpp)
target_include_directories(d3d9gles PRIVATE d3d9gles ${ROOT}/macos/d3d9metal ${ROOT}/linux/d3dx/wine/d3dx9_36)
target_compile_options(d3d9gles PRIVATE -fno-rtti -fexceptions -Wall -Wno-unused-variable)
set_target_properties(d3d9gles PROPERTIES CXX_STANDARD 20 CXX_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
target_link_libraries(d3d9gles PRIVATE win_compat)

if(PIRATES_OBJECT_ONLY)
  # The objects need what an executable would link for: the compat headers and the engine's include dirs. (Linking
  # an OBJECT library propagates their INTERFACE includes and definitions to it.)
  target_link_libraries(${PIRATES_GAME_TARGET} PRIVATE win_compat ${ENGINE_LIBS})
else()
  # The shared library (libpirates64.so) absorbs everything static but the system's own libraries: SDL3
  # (static, from DEPS — its Android audio backends want OpenSLES and aaudio, its GL loader wants GLESv3, its
  # platform code wants android and log), the NDK's static libc++ needing no flags here. android-30 is the
  # floor: libaaudio.so's stubs start there.
  # --no-dependent-libraries: the engine's sources carry MSVC-style #pragma comment(lib, "D3DX9.lib") (a Windows
  # SDK leftover); clang embeds those in the objects' .deplibs section and lld would go looking for the library.
  target_link_options(${PIRATES_GAME_TARGET} PRIVATE -Wl,--no-dependent-libraries)
  target_link_libraries(${PIRATES_GAME_TARGET} PRIVATE win_compat
    -Wl,--start-group ${ENGINE_LIBS} winshim d3dx miles bink d3d9gles ${FFMPEG_LIBRARIES} -Wl,--end-group
    ${DEPS}/lib/libSDL3.a GLESv3 OpenSLES aaudio android log m dl)
endif()