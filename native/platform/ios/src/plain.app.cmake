# The plain app's libraries. A build whose level hands the app the editor's shapes (MOLTEN_LEVEL_SHAPES in its molten_world.hpp,
# as every play build of a game with a level) meshes and draws them with keel/platform/level_shapes.hpp, and one that hands it
# the catalog's generators (MOLTEN_LEVEL_GENS) runs them with keel/platform/level_gens.hpp; any other build links
# what it always did. A change to molten_world.hpp configures again, so a kept tree follows the level.
if(EXISTS "${KEEL_APP_SOURCE}/molten_world.hpp")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KEEL_APP_SOURCE}/molten_world.hpp")
  file(STRINGS "${KEEL_APP_SOURCE}/molten_world.hpp" _keel_level_shapes REGEX "^#define MOLTEN_LEVEL_SHAPES")
  if(_keel_level_shapes)
    set(KEEL_APP_LIBS keel_shapes keel_codec keel_bake keel_gpu_core)
  endif()
  # A level's catalog generators (MOLTEN_LEVEL_GENS) run their C++ ports: keel/platform/level_gens.hpp.
  file(STRINGS "${KEEL_APP_SOURCE}/molten_world.hpp" _keel_level_gens REGEX "^#define MOLTEN_LEVEL_GENS")
  if(_keel_level_gens)
    list(APPEND KEEL_APP_LIBS keel_biome keel_flora keel_terrain keel_codec keel_bake keel_gpu_core)
  endif()
endif()
