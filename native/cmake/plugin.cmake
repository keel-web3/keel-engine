# The native plug-in interface, version 1: how private code joins a build without entering this repository.
#
#   cmake --preset engine -DKEEL_PRIVATE_DIR=/path/to/keel-engine-private   (or set KEEL_PRIVATE_DIR in the environment)
#
# The directory holds plugin.json ({"format":"keel-native-plugin@1","interface":1}) and native/CMakeLists.txt, which runs after
# the public targets exist and may call the three functions below (KEEL_NATIVE_DIR names this folder). The dependency runs one way: a plug-in links keel_* targets,
# and nothing in this repository names a plug-in's files or needs one to build or to pass its vectors.
set(KEEL_NATIVE_INTERFACE 1)
set(KEEL_NATIVE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(KEEL_PRIVATE_DIR "$ENV{KEEL_PRIVATE_DIR}" CACHE PATH "Private companion checkout (optional)")
set_property(GLOBAL PROPERTY KEEL_PLUGIN_OPS "")
set_property(GLOBAL PROPERTY KEEL_PLUGIN_VECTORS "")

# keel_plugin_module(<name> ROOT <dir> [DEPS <keel target>...]): a static library keel_<name> from <dir>/src/<name>/*.{cpp,c},
# with <dir>/include on its public include path.
function(keel_plugin_module name)
  cmake_parse_arguments(ARG "" "ROOT" "DEPS" ${ARGN})
  file(GLOB _src CONFIGURE_DEPENDS "${ARG_ROOT}/src/${name}/*.cpp" "${ARG_ROOT}/src/${name}/*.c")
  add_library(keel_${name} STATIC ${_src})
  target_include_directories(keel_${name} PUBLIC "${ARG_ROOT}/include" PRIVATE "${ARG_ROOT}/src/${name}")
  target_link_libraries(keel_${name} PUBLIC ${ARG_DEPS})
endfunction()

# keel_plugin_ops(<target>): <target> defines void keel_plugin_ops(keel::vectors::Table&), which the vector runner calls.
function(keel_plugin_ops target)
  set_property(GLOBAL APPEND PROPERTY KEEL_PLUGIN_OPS ${target})
endfunction()

# keel_plugin_vectors(<dir>): <dir>/manifest.json lists more suites for the runner, in the format of ../vectors.
function(keel_plugin_vectors dir)
  set_property(GLOBAL APPEND PROPERTY KEEL_PLUGIN_VECTORS "${dir}")
endfunction()

function(keel_load_plugin)
  if(NOT KEEL_PRIVATE_DIR)
    return()
  endif()
  if(NOT EXISTS "${KEEL_PRIVATE_DIR}/plugin.json" OR NOT EXISTS "${KEEL_PRIVATE_DIR}/native/CMakeLists.txt")
    message(FATAL_ERROR "KEEL_PRIVATE_DIR=${KEEL_PRIVATE_DIR} has no plugin.json and native/CMakeLists.txt")
  endif()
  file(READ "${KEEL_PRIVATE_DIR}/plugin.json" _plugin)
  string(JSON _format GET "${_plugin}" format)
  string(JSON _interface GET "${_plugin}" interface)
  if(NOT _format STREQUAL "keel-native-plugin@1" OR NOT _interface EQUAL KEEL_NATIVE_INTERFACE)
    message(FATAL_ERROR "plug-in says ${_format} interface ${_interface}; this build needs keel-native-plugin@1 interface ${KEEL_NATIVE_INTERFACE}")
  endif()
  add_subdirectory("${KEEL_PRIVATE_DIR}/native" "${CMAKE_BINARY_DIR}/plugin")
endfunction()
