// keel/biome: the height function over the part. createBiome builds live scene objects and stays in JavaScript.
const KINDS = ["plain", "hills", "ridges", "dunes", "hummocks", "terraces", "crags"];
export const overrides = (kp, js) => ({
  noise2: (x, z, seed) => kp.x.kp_noise2(x, z, seed),
  fbm(x, z, seed, octaves = 4) {
    return Number.isInteger(octaves) && octaves >= 0 && octaves < 64 ? kp.x.kp_fbm(x, z, seed, octaves) : js.fbm(x, z, seed, octaves);
  },
  reliefHeight(relief, x, z, seed) {
    const kind = KINDS.indexOf(relief.kind);
    return kind < 0 ? js.reliefHeight(relief, x, z, seed) : kp.x.kp_relief(kind, relief.amp, relief.scale, x, z, seed);
  },
});
