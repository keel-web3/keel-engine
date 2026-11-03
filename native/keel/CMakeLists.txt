# The engine, one static library per TypeScript module, so a build links only what its entry reaches:
#
#   keel_core       packages/core: deterministic math (fdlibm), seeds and streams, colour, dither, curl
#   keel_codec      packages/codec: JSON and canonical JSON, sha256, the bit codec, specimen schema
#   keel_entity     packages/entity: rigs and posed skeletons
#   keel_particles  packages/particles: the particle pool and closed-form motion
#   keel_bake       packages/bake: look meshes, look tables, specimens, matter, sprites
#   keel_elevation  packages/elevation: the height field, hills, road grading, levelling, raycast
#   keel_physics    packages/physics: solids and the character
#   keel_road       packages/road: paths, graphs and fields
#   keel_tree-mechanics  packages/tree-mechanics: a tree's wood under wind, snow and weight
#   keel_shapes     packages/shapes: every primitive shape once, its distance, triangles, facets and solids

#   keel_tree-growth  keel-modules' tree-growth: trees grown from a seed, posed at any age
#   keel_input      packages/input: devices to one step's intents, and the arbiter
#   keel_camera     packages/camera: the rigs, the camera and the car cameras
#   keel_world      packages/world: settings with locks, named streams, target rules and the world runtime
#   keel_level      packages/level: the level document, generation, fairness, scatter, roads and the edit ops
#   keel_worldgen   packages/worldgen: climate biomes, the overworld, dungeons, wave function collapse, scatter and pipelines
#   keel            all of them, for a whole-engine build only
#
# keel_module(name DEPS ...) is the only place a dependency is stated. Each one must be in that module's `needs` in
# packages/<name>/src/module.ts, and every symbol must resolve inside it: tools/check-native-modules.mjs checks both.
# Sources are globbed per module folder (src/<module>/*.cpp, *.c) and headers live flat in include/keel/. No platform or GPU
# code belongs here: it builds and tests headless on any host.
function(keel_module name)
  cmake_parse_arguments(PARSE_ARGV 1 _m "" "" "DEPS")
  file(GLOB _src CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.c")
  add_library(keel_${name} STATIC ${_src})
  target_include_directories(keel_${name} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/${name}")
  if(MSVC)
    target_compile_options(keel_${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4>)
  else()
    target_compile_options(keel_${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic -Wno-unused-parameter>)
  endif()
  foreach(dep ${_m_DEPS})
    target_link_libraries(keel_${name} PUBLIC keel_${dep})
  endforeach()
endfunction()

keel_module(core)
keel_module(codec)
keel_module(entity DEPS core)
keel_module(particles DEPS core codec)
keel_module(bake DEPS core codec entity particles)
keel_module(elevation DEPS core)
keel_module(physics DEPS core)
keel_module(road DEPS core)
keel_module(tree-mechanics DEPS core)
keel_module(tree-growth DEPS core)
keel_module(lit DEPS core)
keel_module(tree-render DEPS core lit tree-growth)
keel_module(materials DEPS core)
keel_module(lod)
keel_module(shapes DEPS core)
keel_module(tiles DEPS core lit)
keel_module(flora DEPS core lit)
keel_module(biome DEPS core flora lit tiles)
keel_module(city DEPS core elevation road)
keel_module(architecture DEPS city core road)
keel_module(terrain DEPS core physics bake)
keel_module(input DEPS core)
keel_module(camera DEPS core physics)
keel_module(world DEPS core physics camera input particles entity codec)
keel_module(level DEPS core world codec terrain)
keel_module(worldgen DEPS core bake codec terrain world level)

add_library(keel INTERFACE)

target_link_libraries(keel INTERFACE keel_architecture keel_city keel_lit keel_tree-render keel_tree-growth keel_tree-mechanics keel_road keel_physics keel_elevation keel_bake keel_particles keel_entity keel_codec keel_core keel_terrain keel_biome keel_flora keel_tiles keel_lod keel_shapes keel_materials keel_input keel_camera keel_world keel_level keel_worldgen)
