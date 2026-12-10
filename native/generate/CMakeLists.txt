# keel_generate: when things generate (MOLTEN.md, "When things generate"). Paths, prepare, target profiles, fix, the cache, shipped packs,
# level sources and envelope checks, over keel_core and keel_codec. No platform code.
#
#   keel_generate          the engine: a thing's path to its bytes, in live, on_load, first_run or build
#   keel_generate_sources  real sources over keel_flora and keel_elevation. A module adds its own beside these
#   keel_generate_levels   `file` and `derive` level sources, over keel_exact
#   keel_generate_tool     the command line: key, get, pack, envelope
#   keel_generate_web      the WebAssembly face the browser loader in web/ drives. Only under emscripten
add_library(keel_generate STATIC src/errors.cpp src/path.cpp src/plan.cpp src/target.cpp src/store.cpp src/pack.cpp src/envelope.cpp src/engine.cpp)
target_include_directories(keel_generate PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(keel_generate PUBLIC keel_codec)

add_library(keel_generate_sources STATIC src/sources.cpp)
target_link_libraries(keel_generate_sources PUBLIC keel_generate keel_flora keel_elevation keel_lit keel_core)

add_library(keel_generate_levels STATIC src/glb.cpp src/derive.cpp src/levels.cpp)
target_link_libraries(keel_generate_levels PUBLIC keel_generate keel_exact keel_core PRIVATE keel_lit)

foreach(lib keel_generate keel_generate_sources keel_generate_levels)
  if(MSVC)
    target_compile_options(${lib} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4>)
  else()
    target_compile_options(${lib} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic -Wno-unused-parameter>)
  endif()
endforeach()

# The engine digest: every generating source file, by name and bytes, in sorted order. A cache entry keyed on it dies with the code that made it.
# It reads text with line ends as they are in git, so Mac, PC and WebAssembly builds of one commit agree.
file(GLOB_RECURSE _engine_inputs CONFIGURE_DEPENDS LIST_DIRECTORIES false
  "${CMAKE_CURRENT_SOURCE_DIR}/bake/shape.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/bake/glb.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/../keel/src/shapes/*" "${CMAKE_CURRENT_SOURCE_DIR}/../keel/include/keel/shapes*.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/../media/src/png.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/../media/src/rgba_png.hpp" "${CMAKE_CURRENT_SOURCE_DIR}/../exact/include/keel/exact/*"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/include/keel/generate/*.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/../keel/src/flora/*" "${CMAKE_CURRENT_SOURCE_DIR}/../keel/src/elevation/*" "${CMAKE_CURRENT_SOURCE_DIR}/../keel/src/lit/*" "${CMAKE_CURRENT_SOURCE_DIR}/../keel/src/core/*" "${CMAKE_CURRENT_SOURCE_DIR}/../exact/src/*")
list(SORT _engine_inputs)
set(_engine_header "${CMAKE_CURRENT_BINARY_DIR}/keel_engine_digest.h")
add_custom_command(OUTPUT "${_engine_header}"
  COMMAND ${CMAKE_COMMAND} "-DOUT=${_engine_header}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}/.." "-DINPUTS=${_engine_inputs}" -P "${CMAKE_CURRENT_SOURCE_DIR}/engine-digest.cmake"
  DEPENDS ${_engine_inputs} "${CMAKE_CURRENT_SOURCE_DIR}/engine-digest.cmake" VERBATIM)
add_custom_target(keel_engine_digest DEPENDS "${_engine_header}")
add_dependencies(keel_generate keel_engine_digest)
set_source_files_properties(src/engine.cpp PROPERTIES OBJECT_DEPENDS "${_engine_header}")

if(EMSCRIPTEN)
  add_executable(keel_generate_web web/main.cpp)
  target_link_libraries(keel_generate_web PRIVATE keel_generate_sources keel_generate_levels keel_shape_export)
  target_link_options(keel_generate_web PRIVATE -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=KeelGenerate -sENVIRONMENT=web,worker,node -sALLOW_MEMORY_GROWTH=1 -sFILESYSTEM=0
    -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToNewUTF8,HEAPU8 -sEXPORTED_FUNCTIONS=_malloc,_free)
  set_target_properties(keel_generate_web PROPERTIES SUFFIX ".mjs")
else()
  add_executable(keel_generate_tool tools/main.cpp)
  target_link_libraries(keel_generate_tool PRIVATE keel_generate_sources keel_generate_levels keel_shape_export)
endif()

# Standalone C++ modeling and baking, exposed as native files or owned arrays in WebAssembly.
add_library(keel_shape_export STATIC bake/shape.cpp bake/glb.cpp)
target_include_directories(keel_shape_export PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(keel_shape_export PUBLIC keel_shapes keel_codec PRIVATE keel_generate_levels keel_media)
if(EMSCRIPTEN)
  add_executable(keel_shape_web bake/web.cpp)
  target_link_libraries(keel_shape_web PRIVATE keel_shape_export)
  target_link_options(keel_shape_web PRIVATE --bind --no-entry -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,worker,node
    -sALLOW_MEMORY_GROWTH=1 -sFILESYSTEM=0)
  set_target_properties(keel_shape_web PROPERTIES SUFFIX ".mjs")
else()
  add_executable(keel_shape_bake bake/main.cpp)
  target_link_libraries(keel_shape_bake PRIVATE keel_shape_export keel_generate_levels keel_media keel_platform)
endif()

if(KEEL_BUILD_TESTS)
  add_executable(keel_generate_test test/main.cpp test/levels_test.cpp test/shape_bake_test.cpp)
  target_link_libraries(keel_generate_test PRIVATE keel_generate_sources keel_generate_levels keel_shape_export keel_media)
  if(EMSCRIPTEN)
    target_link_options(keel_generate_test PRIVATE -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2MB -sENVIRONMENT=node -sEXIT_RUNTIME=1)
    set_target_properties(keel_generate_test PROPERTIES SUFFIX ".cjs")
  endif()
  add_test(NAME keel_generate COMMAND keel_generate_test)
endif()
