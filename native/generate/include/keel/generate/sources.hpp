// Real sources. Each module adds its own: path words here are the names its manifest in native/keel/manifest already uses.
//
//   plant(type: boxwood, seed: 3)                       a whole plant, flora's save_plant
//   plant(type: boxwood, seed: 3).art.level[low]        one LOD level: full, mid, low, or `detail: 0.3`
//   plant(type: boxwood, seed: 3).leaf[2]               one part alone: tube, leaf or lump, by the order the recipe made them
//   plant(type: boxwood, seed: 3).leaf[2].art.level[low]
//   plant.art.shader                                    the shader chunk every plant reads, as text
//   foliage(seed: 7).art.texture                        the sprite atlas, exact. `size` sets its cell width
//   foliage(seed: 7).daisy[1].art.texture               one sprite alone
//   hills(seed: 7, w: 64, h: 64)                        a height grid, in slices, elevation's save_grid
#pragma once

#include "keel/generate/engine.hpp"

namespace keel::generate {

void add_flora_sources(Engine& engine);
void add_elevation_sources(Engine& engine);

}  // namespace keel::generate
