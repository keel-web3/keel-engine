# The shared vector runner: every suite in ../../../vectors, plus any a plug-in adds, through one executable and one ctest case.
add_executable(keel_vectors vectors/main.cpp vectors/core_ops.cpp vectors/specimen_ops.cpp vectors/look_ops.cpp vectors/elevation_ops.cpp vectors/maths_ops.cpp vectors/screen_ops.cpp vectors/retro_ops.cpp vectors/physics_ops.cpp vectors/road_ops.cpp vectors/tree_ops.cpp vectors/tree_growth_ops.cpp vectors/tree_render_ops.cpp vectors/bake_store_ops.cpp vectors/bake_view_ops.cpp vectors/bake_indexed_ops.cpp vectors/bake_stream_ops.cpp vectors/bake_portrait_ops.cpp vectors/bake_art_ops.cpp vectors/bake_mesh_ops.cpp vectors/bake_draw_ops.cpp vectors/bake_shaders_ops.cpp vectors/bake_hybrid_ops.cpp vectors/city_ops.cpp vectors/architecture_ops.cpp vectors/lit_ops.cpp vectors/lit_geo_ops.cpp vectors/lit_scene_ops.cpp vectors/lit_shader_ops.cpp vectors/terrain_ops.cpp vectors/materials_ops.cpp vectors/lod_ops.cpp vectors/shapes_ops.cpp vectors/tiles_ops.cpp vectors/flora_ops.cpp vectors/biome_ops.cpp vectors/input_ops.cpp vectors/camera_ops.cpp vectors/world_ops.cpp
  vectors/level_ops.cpp vectors/worldgen_ops.cpp vectors/generate_ops.cpp)
target_link_libraries(keel_vectors PRIVATE keel_generate_sources keel_generate_levels keel_generate keel_exact keel_worldgen keel_level keel_world keel_camera keel_input keel_biome keel_flora keel_tiles keel_lod keel_shapes keel_materials keel_terrain keel_lit keel_architecture keel_city keel_tree-growth keel_tree-render keel_tree-mechanics keel_road keel_physics keel_elevation keel_bake keel_particles keel_entity keel_codec keel_core)
target_include_directories(keel_vectors PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

get_property(_plugin_ops GLOBAL PROPERTY KEEL_PLUGIN_OPS)
get_property(_plugin_vectors GLOBAL PROPERTY KEEL_PLUGIN_VECTORS)
if(_plugin_ops)
  target_link_libraries(keel_vectors PRIVATE ${_plugin_ops})
  target_compile_definitions(keel_vectors PRIVATE KEEL_HAS_PLUGIN_OPS=1)
endif()

if(EMSCRIPTEN)
  # Node's own file system, so the same command reads the same files. Stack for the deep JSON suites.
  target_link_options(keel_vectors PRIVATE -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2MB -sENVIRONMENT=node -sEXIT_RUNTIME=1)
  # .cjs: the repository's package.json says type module, and Emscripten's Node loader is CommonJS.
  set_target_properties(keel_vectors PROPERTIES SUFFIX ".cjs")
endif()

set(_args --vectors "${CMAKE_CURRENT_SOURCE_DIR}/../../../vectors")
foreach(dir ${_plugin_vectors})
  list(APPEND _args --vectors "${dir}")
endforeach()
add_test(NAME keel_vectors COMMAND keel_vectors ${_args})

# One object alone: what a single generated thing costs when it links only its own modules. tools/native-size.mjs reports it.
add_executable(keel_one_object size/one_object.cpp)
target_link_libraries(keel_one_object PRIVATE keel_bake)
add_executable(keel_one_ground size/one_ground.cpp)
target_link_libraries(keel_one_ground PRIVATE keel_elevation)
if(EMSCRIPTEN)
  foreach(one keel_one_object keel_one_ground)
    target_link_options(${one} PRIVATE -sENVIRONMENT=node)
    set_target_properties(${one} PROPERTIES SUFFIX ".cjs")
  endforeach()
endif()
