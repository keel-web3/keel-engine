# The Android app's native library, libmain.so, on the NDK. Its own top level: build_apk.sh runs it, and nothing else includes it.
#
#   KEEL_ANDROID_APP    smoke: gfx_smoke's MeshPass frame. game: a Molten game, with
#   KEEL_ANDROID_GAME   the game's own file (ENTRY.android.cpp), and
#   KEEL_GAME_SOURCE    the C++ `molten` wrote for it, and
#   KEEL_TEXT_SHADERS   text_shaders.inc, from tools/text_shaders.mjs.
cmake_minimum_required(VERSION 3.22)
project(keel_android LANGUAGES C CXX)

set(KEEL_ANDROID_APP "game" CACHE STRING "smoke or game")
set(KEEL_ANDROID_GAME "" CACHE FILEPATH "The game's ENTRY.android.cpp")
set(KEEL_GAME_SOURCE "" CACHE PATH "Molten's C++ for the game")
set(KEEL_GAME_INCLUDES "" CACHE STRING "More include folders for the game's file")
set(KEEL_GAME_LIBS "" CACHE STRING "Targets the game's file links")
set(KEEL_TEXT_SHADERS "" CACHE FILEPATH "text_shaders.inc")

# keel_native sets these for itself. This file's own code inlines keel headers, so it needs the same.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-ffp-contract=off -fno-fast-math)

set(KEEL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(KEEL_BUILD_GPU ON CACHE BOOL "" FORCE)
set(_here "${CMAKE_CURRENT_SOURCE_DIR}")
# A creator's own file may share the adapter's basename.
get_filename_component(_game_real "${KEEL_ANDROID_GAME}" REALPATH)
get_filename_component(_adapter_real "${_here}/src/plain_capture.android.cpp" REALPATH)
set(_plain_capture OFF)
if(_game_real STREQUAL _adapter_real)
  set(_plain_capture ON)
endif()
if(_plain_capture)
  # The adapter draws the very same plain App, including any level shapes and generators.
  set(KEEL_APP_SOURCE "${KEEL_GAME_SOURCE}")
  include("${_here}/../ios/src/plain.app.cmake")
  list(APPEND KEEL_GAME_LIBS ${KEEL_APP_LIBS})
endif()

# On the build machine: the game on a Gfx that draws nothing, to collect its shader text. No SDL.
if(KEEL_ANDROID_APP STREQUAL "harvest")
  set(KEEL_GPU_SDL OFF CACHE BOOL "" FORCE)
  add_subdirectory(../.. keel_native)
  add_executable(keel_harvest "${_here}/tools/harvest.cpp" "${KEEL_ANDROID_GAME}")
  target_include_directories(keel_harvest PRIVATE "${_here}/include" "${KEEL_GAME_SOURCE}" ${KEEL_GAME_INCLUDES})
  target_compile_definitions(keel_harvest PRIVATE MOLTEN_SAVE_STORE=keel_android_save_store)
  if(_plain_capture)
    target_compile_definitions(keel_harvest PRIVATE KEEL_ANDROID_HARVEST=1)
    target_include_directories(keel_harvest PRIVATE "${_here}/../ios/include")
  endif()
  set_source_files_properties("${KEEL_ANDROID_GAME}" PROPERTIES COMPILE_OPTIONS "-w")
  target_link_libraries(keel_harvest PRIVATE keel_platform keel_gpu_core ${KEEL_GAME_LIBS})
  return()
endif()

add_subdirectory(../.. keel_native)
add_library(keel_platform_android STATIC "${_here}/src/android_platform.cpp")
target_include_directories(keel_platform_android PUBLIC "${_here}/include")
target_link_libraries(keel_platform_android PUBLIC keel_platform SDL3::SDL3-static)

if(KEEL_ANDROID_APP STREQUAL "smoke")
  add_library(main SHARED "${_here}/src/smoke_main.cpp")
  target_link_libraries(main PRIVATE keel_gpu keel_gpu_gl keel_bake)
  target_compile_definitions(main PRIVATE KEEL_SMOKE_SDL=1)
else()
  add_library(main SHARED "${_here}/src/android_main.cpp" "${KEEL_ANDROID_GAME}")
  target_include_directories(main PRIVATE "${KEEL_GAME_SOURCE}" ${KEEL_GAME_INCLUDES})
  target_compile_definitions(main PRIVATE MOLTEN_SAVE_STORE=keel_android_save_store KEEL_TEXT_SHADERS="${KEEL_TEXT_SHADERS}")
  if(KEEL_MOBILE_CAPTURE)
    target_compile_definitions(main PRIVATE KEEL_MOBILE_CAPTURE=1)
  endif()
  if(_plain_capture)
    if(NOT KEEL_MOBILE_CAPTURE)
      message(FATAL_ERROR "The plain Android App adapter is capture-only")
    endif()
    target_compile_definitions(main PRIVATE KEEL_ANDROID_PLAIN_CAPTURE=1)
    target_include_directories(main PRIVATE "${_here}/../ios/include")
  endif()
  set_source_files_properties("${KEEL_ANDROID_GAME}" PROPERTIES COMPILE_OPTIONS "-w")
  target_link_libraries(main PRIVATE keel_platform_android keel_gpu keel_exact ${KEEL_GAME_LIBS})
endif()
# SDL's Java finds SDL_main and JNI_OnLoad by name in here, so neither can be dropped.
target_link_libraries(main PRIVATE SDL3::SDL3-static android log)
target_link_options(main PRIVATE -Wl,--undefined=JNI_OnLoad -Wl,--undefined=SDL_main -Wl,-z,max-page-size=16384)
