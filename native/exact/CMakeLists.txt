# keel_exact: Level 3 of Pixels. Triangles drawn on the CPU in integer maths, so any CPU or WebAssembly host gives the same pixels. No platform code.
add_library(keel_exact STATIC src/raster.cpp src/png.cpp)
target_include_directories(keel_exact PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
if(MSVC)
  target_compile_options(keel_exact PRIVATE /W4)
else()
  target_compile_options(keel_exact PRIVATE -Wall -Wextra -Wpedantic)
endif()
