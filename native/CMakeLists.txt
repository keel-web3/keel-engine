# KEEL native: the KEEL engine in C++20, held to the TypeScript engine by the shared vectors in ../vectors.
#
#   keel       the engine, no platform code: deterministic math, seeds, colour, the bit codec, specimen programs, meshes, rigs,
#              matter, particles. See keel/CMakeLists.txt.
#   keel_exact the exact renderer, Level 3 of Pixels: integer triangles on the CPU, no platform code.
#   keel_media the files a game imports: PNG, WAV, OGG Vorbis, TTF and OTF (media/), shared with `molten import`.
#   keel_generate when things generate: paths, prepare, targets, fix, the cache, shipped packs, level sources, envelopes.
#   keel_gpu   the live mesh renderer: keel_gpu_core on keel::gpu::Gfx, keel_gpu with SDL3's GPU layer (Metal, Vulkan, D3D12),
#              keel_gpu_gl with GL (WebGL2, desktop GL). Off unless KEEL_BUILD_GPU is on. Under emscripten it needs no SDL.
#
# Private code plugs in from a companion checkout: see README.md and cmake/plugin.cmake.
cmake_minimum_required(VERSION 3.20)
project(keel_native VERSION 0.1.0 LANGUAGES C CXX)

option(KEEL_BUILD_TESTS "Build the shared vector runner" ON)
set(KEEL_TARGET_PACKS "" CACHE STRING "Folders of target packs, each with a native/ folder")
option(KEEL_BUILD_GPU "Build keel_gpu (needs SDL3 natively, nothing under emscripten)" OFF)
option(KEEL_WASM_PARTS "Build the standalone WebAssembly parts in parts/. Under emscripten only" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Bit-exact floating point everywhere, not just in keel: a fused multiply-add rounds once instead of twice, and the TypeScript
# engine (and the golden vectors) never fuse. This must hold for every translation unit that inlines keel headers.
if(MSVC)
  add_compile_options(/fp:precise /utf-8)
else()
  add_compile_options(-ffp-contract=off -fno-fast-math)
endif()
# KEEL's JSON reader throws, and WebAssembly builds turn exceptions off unless asked.
if(EMSCRIPTEN AND KEEL_WASM_PARTS)
  # Standalone parts have no JavaScript runtime to catch through, so exceptions are WebAssembly's own, and every file has the same optimisation.
  set(KEEL_PARTS_OPT "-Oz" CACHE STRING "Optimisation for the WebAssembly parts: -Oz for size, -O3 for speed. The trial weighs both")
  add_compile_options(${KEEL_PARTS_OPT} -flto -fwasm-exceptions)
  add_link_options(${KEEL_PARTS_OPT} -flto -fwasm-exceptions)
elseif(EMSCRIPTEN)
  add_compile_options(-fexceptions)
  add_link_options(-fexceptions)
endif()

include(cmake/plugin.cmake)

add_subdirectory(keel)
add_subdirectory(exact)
add_subdirectory(generate)
add_subdirectory(media)
add_subdirectory(platform)

if(KEEL_BUILD_GPU)
  # Off where there's no SDL: the GL backend alone, which is all a WebAssembly build uses too.
  option(KEEL_GPU_SDL "Build keel_gpu's SDL backend" ON)
  if(NOT EMSCRIPTEN AND KEEL_GPU_SDL)
    include(cmake/sdl3.cmake)
  endif()
  add_subdirectory(gpu)
endif()

keel_load_plugin()

if(EMSCRIPTEN AND KEEL_WASM_PARTS)
  add_subdirectory(parts)
endif()

if(KEEL_BUILD_TESTS)
  enable_testing()
  add_subdirectory(keel/test)
endif()
