# What linux/CMakeLists.txt and macos/CMakeLists.txt share. Include it after sources.cmake, the win_compat target
# (what every translation unit of the game and the engine gets) and these variables are set:
#   ROOT, DEPS (the default prefix of the third-party libraries), PIRATES_PLATFORM_ID (linux / macos),
#   PIRATES_PLATFORM_LABEL (Linux / macOS).
# The libraries under linux/ (winshim, d3dx, miles, bink) are built by both: they find SDL3, FFmpeg and vkd3d-shader
# through SDL3_PREFIX, FFMPEG_PREFIX and VKD3D_PREFIX, which are DEPS unless the includer sets them first.
foreach(prefix SDL3 FFMPEG VKD3D)
  if(NOT DEFINED ${prefix}_PREFIX)
    set(${prefix}_PREFIX ${DEPS})
  endif()
endforeach()
if(NOT DEFINED SDL3_LIBRARY)
  set(SDL3_LIBRARY ${SDL3_PREFIX}/lib/libSDL3.so)
endif()
if(NOT DEFINED FFMPEG_LIBRARIES)
  # Static FFmpeg, in link order.
  set(FFMPEG_LIBRARIES ${FFMPEG_PREFIX}/lib/libavformat.a ${FFMPEG_PREFIX}/lib/libavcodec.a
      ${FFMPEG_PREFIX}/lib/libswscale.a ${FFMPEG_PREFIX}/lib/libswresample.a ${FFMPEG_PREFIX}/lib/libavutil.a)
endif()

function(engine_library name)
  string(TOUPPER ${name} upper)
  set(sources ${${upper}_SOURCES})
  list(TRANSFORM sources PREPEND ${ROOT}/)
  add_library(${name} STATIC ${sources})
  target_include_directories(${name} PRIVATE ${GAMEBRYO_INCLUDE_DIRS})
  target_compile_definitions(${name} PRIVATE ${${upper}_DEFINES} _LIB)
  target_compile_options(${name} PRIVATE -fno-rtti -fno-exceptions -fdelayed-template-parsing -std=gnu++17 -Wno-everything)
  target_link_libraries(${name} PRIVATE win_compat)
endfunction()

set(ENGINE_LIBS NiSystem NiMain NiAnimation NiCollision NiParticle NiOldParticle NiDX9Renderer
    NSBShaderLib NiBinaryShaderLib NiD3DXEffectShaderLib)
foreach(lib ${ENGINE_LIBS})
  engine_library(${lib})
endforeach()

# winshim, d3dx, miles and bink. -DPIRATES_WITHOUT=miles;bink leaves libraries out (empty stand-ins), to compile the
# rest while one is in pieces. Each is added with the options given (the macOS build passes EXCLUDE_FROM_ALL, so that
# their test programs are not built).
set(PIRATES_LIBRARIES_DIR ${CMAKE_CURRENT_LIST_DIR})
macro(pirates_add_libraries)
  add_subdirectory(${PIRATES_LIBRARIES_DIR}/winshim ${CMAKE_BINARY_DIR}/winshim ${ARGN})
  foreach(part d3dx miles bink)
    if(part IN_LIST PIRATES_WITHOUT)
      add_library(${part} INTERFACE)
    else()
      add_subdirectory(${PIRATES_LIBRARIES_DIR}/${part} ${CMAKE_BINARY_DIR}/${part} ${ARGN})
    endif()
  endforeach()
endmacro()

# build_version.h, as tools/modern/stamp_version.ps1 writes it for the Windows build.
execute_process(COMMAND git -C ${ROOT} rev-parse --short HEAD OUTPUT_VARIABLE BUILD_COMMIT
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT BUILD_COMMIT)
  set(BUILD_COMMIT nogit)
endif()
string(TIMESTAMP BUILD_DATE "%Y%m%d")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/build_version.h CONTENT
"#ifndef PIRATES_BUILD_VERSION_H
#define PIRATES_BUILD_VERSION_H
#define PIRATES_BUILD_DATE \"${BUILD_DATE}\"
#define PIRATES_BUILD_COMMIT \"${BUILD_COMMIT}\"
#define PIRATES_BUILD_ID \"${BUILD_DATE}-${BUILD_COMMIT}-${PIRATES_PLATFORM_ID}\"
#define PIRATES_EXE_NAME \"pirates64\"
#define PIRATES_PRODUCT_NAME \"Sid Meier's Pirates! (64-bit rebuild, ${PIRATES_PLATFORM_LABEL})\"
#define PIRATES_VERSION_NUMBERS 1,0,2,0
#define PIRATES_VERSION_TEXT \"1, 0, 2, 0, (${BUILD_DATE}-${BUILD_COMMIT}-${PIRATES_PLATFORM_ID})\"
#endif
")

# The game: the source list of the Visual Studio project plus the SDL window, events and input (not in the Visual
# Studio project, which is Windows'). The includer links it.
list(TRANSFORM GAME_SOURCES PREPEND ${ROOT}/)
# PIRATES_OBJECT_ONLY (the Android build, until android/d3d9gles exists to link against): compile the game to
# objects instead of an executable. PIRATES_GAME_SHARED (the Android build): a shared library instead — the
# APK's SDLActivity loads it and calls its SDL_main (linux/winshim/main.cpp).
if(PIRATES_OBJECT_ONLY)
  set(PIRATES_GAME_TARGET pirates_game_objects)
  add_library(${PIRATES_GAME_TARGET} OBJECT ${GAME_SOURCES} ${ROOT}/src/platform/SdlHost.cpp)
elseif(PIRATES_GAME_SHARED)
  set(PIRATES_GAME_TARGET pirates64)
  add_library(${PIRATES_GAME_TARGET} SHARED ${GAME_SOURCES} ${ROOT}/src/platform/SdlHost.cpp)
else()
  set(PIRATES_GAME_TARGET pirates64)
  add_executable(${PIRATES_GAME_TARGET} ${GAME_SOURCES} ${ROOT}/src/platform/SdlHost.cpp)
endif()
target_include_directories(${PIRATES_GAME_TARGET} PRIVATE ${ROOT}/src ${CMAKE_CURRENT_BINARY_DIR}/generated
  ${GAMEBRYO_INCLUDE_DIRS} ${CMAKE_CURRENT_LIST_DIR}/miles/include ${CMAKE_CURRENT_LIST_DIR}/bink/include)
target_compile_definitions(${PIRATES_GAME_TARGET} PRIVATE PIRATES_BUGFIX PIRATES_MODERN PIRATES_DC PIRATES_PVP)
target_compile_options(${PIRATES_GAME_TARGET} PRIVATE -fno-rtti -fexceptions -Wno-everything -Werror=non-pod-varargs)
