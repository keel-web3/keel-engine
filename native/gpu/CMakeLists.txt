# keel_gpu: the live mesh renderer.
#
#   keel_gpu_core   MeshPass on keel::gpu::Gfx: no SDL, no GL
#   keel_gpu        adds the SDL GPU backend. Embedded shaders: src/generated/shaders.inc, from native/tools/shaders.mjs
#   keel_gpu_gl     adds the GL backend: WebGL2 under emscripten, desktop GL natively. Live shaders: src/generated/gles_text.inc,
#                   from native/tools/meshpass/gen-shaders.mjs --gles
#
# A WebAssembly build links keel_gpu_gl and pulls no SDL.
function(keel_gpu_warnings target)
  if(NOT MSVC)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  endif()
endfunction()

set(_gpu "${CMAKE_CURRENT_SOURCE_DIR}")
add_library(keel_gpu_core STATIC "${_gpu}/src/mesh_pass.cpp" "${_gpu}/src/mesh_pass_project.cpp" "${_gpu}/src/mesh_pass_shaders.cpp" "${_gpu}/src/mesh_pass_gles.cpp")
target_include_directories(keel_gpu_core PUBLIC "${_gpu}/include" PRIVATE "${_gpu}/src")
keel_gpu_warnings(keel_gpu_core)

add_library(keel_gpu_gl STATIC "${_gpu}/src/gfx_gl.cpp" "${_gpu}/src/gles_text.cpp")
target_include_directories(keel_gpu_gl PRIVATE "${_gpu}/src")
target_link_libraries(keel_gpu_gl PUBLIC keel_gpu_core)
keel_gpu_warnings(keel_gpu_gl)

if(KEEL_SDL_TARGET)
  add_library(keel_gpu STATIC "${_gpu}/src/gfx_sdl.cpp" "${_gpu}/src/shaders.cpp")
  target_include_directories(keel_gpu PRIVATE "${_gpu}/src")
  target_link_libraries(keel_gpu PUBLIC keel_gpu_core ${KEEL_SDL_TARGET})
  keel_gpu_warnings(keel_gpu)
endif()

# gles_check: fails if a shader, live or embedded, calls a banned built-in.
add_executable(keel_gles_check "${_gpu}/test/gles_check.cpp" "${_gpu}/src/shaders.cpp")
target_include_directories(keel_gles_check PRIVATE "${_gpu}/src")
target_link_libraries(keel_gles_check PRIVATE keel_gpu_gl keel_bake keel_lit)

# gfx_smoke: a real MeshPass frame through each backend. Off unless asked.
option(KEEL_BUILD_GFX_SMOKE "Build gfx_smoke, a MeshPass frame on each backend" OFF)
if(KEEL_BUILD_GFX_SMOKE)
  add_executable(gfx_smoke "${_gpu}/test/gfx_smoke.cpp")
  target_link_libraries(gfx_smoke PRIVATE keel_gpu_gl keel_bake)
  if(EMSCRIPTEN)
    target_link_options(gfx_smoke PRIVATE -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH=1 -sSINGLE_FILE=1)
    set_target_properties(gfx_smoke PROPERTIES SUFFIX ".html")
  else()
    if(TARGET keel_gpu)
      target_link_libraries(gfx_smoke PRIVATE keel_gpu)
      target_compile_definitions(gfx_smoke PRIVATE KEEL_SMOKE_SDL=1)
    endif()
    if(APPLE)
      target_link_libraries(gfx_smoke PRIVATE "-framework OpenGL")
    endif()
  endif()
endif()
