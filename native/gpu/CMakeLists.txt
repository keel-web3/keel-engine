# keel_gpu: the live mesh renderer on SDL3's GPU layer. Shaders are embedded (src/generated/shaders.inc, from native/tools/shaders.mjs).
file(GLOB KEEL_GPU_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
add_library(keel_gpu STATIC ${KEEL_GPU_SOURCES})
target_include_directories(keel_gpu PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(keel_gpu PUBLIC ${KEEL_SDL_TARGET})
if(NOT MSVC)
  target_compile_options(keel_gpu PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()
