# Host validation of the SM1.x translator's GLSL ES 3.00 dialect (macos/d3d9metal/sm1_translate.cpp,
# the spelling android/d3d9gles compiles): Wine's shader assembler (linux/d3dx/wine, the same sources
# libd3dx builds), the translator and tests/sm1glslcheck.cpp, the generated source checked with
# glslangValidator at run time. A standalone project on purpose -- the game's build needs SDL3,
# FFmpeg, vkd3d-shader and the engine, none of which this check touches:
#
#   cmake -S linux/tests -B build/sm1glslcheck [-D<what>:<where> ...]
#   cmake --build build/sm1glslcheck
#   build/sm1glslcheck/sm1glslcheck [game folder]     (GLSLANG_VALIDATOR picks the validator)
#
# WINE_INCLUDE, VKD3D_INCLUDE, BISON_EXECUTABLE and FLEX_EXECUTABLE default to what this machine has
# (the Android toolchain's extracted pieces, see below); pass -D to override any of them.
cmake_minimum_required(VERSION 3.25)
project(sm1glslcheck C CXX)

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(WINE_DIR ${ROOT}/linux/d3dx/wine)
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# Wine's Windows SDK headers, as android/build.sh finds them.
if(NOT WINE_INCLUDE)
  foreach(cand /usr/include/wine/wine/windows
               "$ENV{HOME}/android-toolchain/wine-headers/extracted/usr/include/wine/wine/windows")
    if(EXISTS "${cand}/windows.h")
      set(WINE_INCLUDE "${cand}" CACHE PATH "Wine's Windows SDK headers")
      break()
    endif()
  endforeach()
endif()
if(NOT WINE_INCLUDE OR NOT EXISTS "${WINE_INCLUDE}/windows.h")
  message(FATAL_ERROR "Wine's Windows SDK headers not found: pass -DWINE_INCLUDE=<...>/wine/wine/windows")
endif()

# vkd3d-shader's headers: d3dcompiler_private.h includes vkd3d_shader.h (the assembler itself calls
# nothing of it; only the checked-in header files are needed, no library).
if(NOT VKD3D_INCLUDE)
  set(VKD3D_INCLUDE ${ROOT}/third_party/macos-arm64/vkd3d-shader/include/vkd3d CACHE PATH "vkd3d-shader's headers")
endif()
if(NOT EXISTS "${VKD3D_INCLUDE}/vkd3d_shader.h")
  message(FATAL_ERROR "vkd3d_shader.h not found under ${VKD3D_INCLUDE}: pass -DVKD3D_INCLUDE")
endif()

# Wine's asmshader.y needs bison 3 (the system's 2.x fails on it, as macos/CMakeLists.txt says).
# Default to the Android SDK's buildtools extraction when PATH has none, as with the headers above.
# One wrinkle: a distro's bison binary carries its data directory as a compiled-in absolute path
# (Debian/Ubuntu: /usr/share/bison). If that directory is not on this machine -- bison extracted
# from a .deb without the system package -- bison fails with "m4sugar.m4: cannot open", and
# BISON_DATADIR is ignored. Fix it with a symlink whose path is the same length as the compiled-in
# one, so no offset in the binary shifts, and a copy of the binary patched to that path:
#
#   ln -sfn <datadir> /tmp/bs && cp "$(command -v bison)" /tmp/bison-patched \
#       && sed -i 's|/usr/share/bison|/tmp/bs|g' /tmp/bison-patched
#
# then pass -DBISON_EXECUTABLE=/tmp/bison-patched. (A shorter path works too, NUL-padded to the
# original's length.)
find_program(HOST_BISON NAMES bison)
find_program(HOST_FLEX NAMES flex)
if(NOT BISON_EXECUTABLE AND NOT HOST_BISON AND EXISTS "$ENV{HOME}/android-toolchain/buildtools/ex/usr/bin/bison")
  set(BISON_EXECUTABLE "$ENV{HOME}/android-toolchain/buildtools/ex/usr/bin/bison" CACHE FILEPATH "bison")
endif()
if(NOT FLEX_EXECUTABLE AND NOT HOST_FLEX AND EXISTS "$ENV{HOME}/android-toolchain/buildtools/ex/usr/bin/flex")
  set(FLEX_EXECUTABLE "$ENV{HOME}/android-toolchain/buildtools/ex/usr/bin/flex" CACHE FILEPATH "flex")
endif()
find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)

# Probe the bison above against a trivial grammar: if its compiled-in data directory is missing,
# say so here with the fix, rather than letting the build fail obscurely on the real grammar.
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/sm1glslcheck_probe.y "%%\nstart: ;\n%%\n")
execute_process(COMMAND ${BISON_EXECUTABLE} -o ${CMAKE_CURRENT_BINARY_DIR}/sm1glslcheck_probe.c
                          ${CMAKE_CURRENT_BINARY_DIR}/sm1glslcheck_probe.y
  RESULT_VARIABLE probe_rc ERROR_VARIABLE probe_err OUTPUT_QUIET)
if(NOT probe_rc EQUAL 0 AND probe_err MATCHES "m4sugar")
  message(WARNING
    "bison ${BISON_EXECUTABLE} cannot find its data directory:\n  ${probe_err}\n"
    "  Fix (see the comment above find_package(BISON)): symlink the real data directory to a\n"
    "  same-length path and patch a copy of the binary to it, then re-run cmake with\n"
    "  -DBISON_EXECUTABLE=<the patched copy>.")
endif()

# The assembler's parser and lexer, generated as libd3dx generates them (linux/d3dx/CMakeLists.txt);
# the asmshader_ prefix comes from the .y and .l files themselves.
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${GEN})
bison_target(asmshader_parser ${WINE_DIR}/d3dcompiler_43/asmshader.y ${GEN}/asmshader.tab.c
  DEFINES_FILE ${GEN}/asmshader.tab.h)
flex_target(asmshader_lexer ${WINE_DIR}/d3dcompiler_43/asmshader.l ${GEN}/asmshader.yy.c)
add_flex_bison_dependency(asmshader_lexer asmshader_parser)

add_executable(sm1glslcheck
  sm1glslcheck.cpp
  sm1glslcheck_stubs.c
  ${ROOT}/macos/d3d9metal/sm1_translate.cpp
  ${WINE_DIR}/d3dcompiler_43/asmparser.c
  ${WINE_DIR}/d3dcompiler_43/bytecodewriter.c
  ${WINE_DIR}/d3dcompiler_43/utils.c
  ${ROOT}/linux/d3dx/port/d3dx_port.c        # the debug backing wine/debug.h's stand-in needs
  ${BISON_asmshader_parser_OUTPUTS}
  ${FLEX_asmshader_lexer_OUTPUTS})

# Wine's sources as libd3dx compiles them: the d3dx9_43 flavour's defines, no fast math (Wine's code
# is written for IEEE semantics). No -fdeclspec: that one is the macOS build's Apple-clang flag; the
# host's gcc has no such option. The tree's wine/ include goes in front of everything: it has this
# build's wine/debug.h stand-in and the list/rbtree headers the SDK package does not ship.
# d3dx_port.c alone also gets the PiratesFopen() declaration (sm1glslcheck_stubs.h) in its place of
# the d3dx library's winshim; -include and its file are two list items on purpose -- CMake strips
# the SHELL: prefix from target_compile_options() but not from source-file COMPILE_OPTIONS.
set_source_files_properties(
  ${WINE_DIR}/d3dcompiler_43/asmparser.c ${WINE_DIR}/d3dcompiler_43/bytecodewriter.c
  ${WINE_DIR}/d3dcompiler_43/utils.c
  ${GEN}/asmshader.tab.c ${GEN}/asmshader.yy.c
  PROPERTIES COMPILE_OPTIONS "-w;-fno-fast-math;-fshort-wchar;-fno-strict-aliasing;-fwrapv")
set_source_files_properties(${ROOT}/linux/d3dx/port/d3dx_port.c
  PROPERTIES COMPILE_OPTIONS
  "-w;-fno-fast-math;-fshort-wchar;-fno-strict-aliasing;-fwrapv;-include;${CMAKE_CURRENT_SOURCE_DIR}/sm1glslcheck_stubs.h")
# The translator and the test: plain C++, no Windows headers, no fast math.
set_source_files_properties(sm1glslcheck.cpp ${ROOT}/macos/d3d9metal/sm1_translate.cpp
  PROPERTIES COMPILE_OPTIONS "-fno-rtti;-fno-exceptions;-fno-fast-math")
target_compile_definitions(sm1glslcheck PRIVATE D3DX_SDK_VERSION=43 D3D_COMPILER_VERSION=43 __WINESRC__ _GNU_SOURCE)
target_include_directories(sm1glslcheck PRIVATE
  ${WINE_DIR}/include
  ${WINE_DIR}/d3dcompiler_43
  ${GEN}
  ${VKD3D_INCLUDE}
  ${ROOT}/macos/d3d9metal)
target_include_directories(sm1glslcheck SYSTEM PRIVATE ${WINE_INCLUDE})
target_link_libraries(sm1glslcheck PRIVATE pthread)