# The engine, as one static library per module so a module builds and tests on its own:
#
#   keel_core      deterministic math (fdlibm), seeds and streams, colour (OKLCH ramps)
#   keel_codec     JSON and canonical JSON, sha256, the bit codec, specimen programs (decode, encode, read, patterns)
#   keel_specimen  meshes, rigs, matter, particles: program -> posed geometry (needs core and codec)
#   keel           all of them
#
# Sources are globbed per module folder (src/<module>/*.cpp, *.c) and headers live flat in include/keel/. No platform or GPU
# code belongs here: it builds and tests headless on any host.
function(keel_module name)
  file(GLOB _src CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.c")
  add_library(keel_${name} STATIC ${_src})
  target_include_directories(keel_${name} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/${name}")
  if(MSVC)
    target_compile_options(keel_${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4>)
  else()
    target_compile_options(keel_${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic -Wno-unused-parameter>)
  endif()
endfunction()

keel_module(core)
keel_module(codec)
target_link_libraries(keel_codec PUBLIC keel_core)
keel_module(specimen)
target_link_libraries(keel_specimen PUBLIC keel_core keel_codec)

add_library(keel INTERFACE)
target_link_libraries(keel INTERFACE keel_specimen keel_codec keel_core)
