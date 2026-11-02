// keel/biome.hpp's catalogue (biome_ids, biome_spec), as far as the space game's surface table reads it, from its TS ancestor
// packages/biome/src/biomes.ts (src/biome/biomes.inc is that file written out). Fields carry the C++ names: temperature and rain
// sit on the spec, as BiomeSpec has them, not under `climate`.
import { BIOMES } from '../../../packages/biome/src/biomes.ts'

let catalogue = null
function all() {
  if (catalogue) return catalogue
  const specs = Object.values(BIOMES).map((b) => ({
    id: b.id,
    label: b.label,
    temperature: b.climate.temperature,
    rain: b.climate.rain,
    ground: b.ground.map((l) => ({ name: l.name, ramp: [...l.ramp], when: l.when ? { ...l.when } : null })),
    plants: b.plants.map((p) => ({ kind: p.kind, per100: p.per100, size: [p.size[0], p.size[1]] })),
    trees: b.trees ? b.trees.map((t) => ({ species: t.species, per100: t.per100 })) : null,
  }))
  catalogue = { specs, ids: specs.map((s) => s.id) }
  return catalogue
}

export const biome_ids = () => all().ids
export function biome_spec(id) {
  for (const b of all().specs) if (b.id === id) return b
  throw new Error('Unknown biome ' + id + '.')
}
