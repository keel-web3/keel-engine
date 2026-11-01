import { defineManifest } from "@keel-engine/runtime";

export const manifest = defineManifest({
  id: "fixtures/web-parts-scene", version: "0.1.0", kind: "game",
  needs: ["keel/runtime@^0.1", "keel/core@^0.1", "keel/city@^0.1", "keel/road@^0.1", "keel/vehicle@^0.1", "keel/driver@^0.1", "keel/camera@^0.1", "keel/bake@^0.1", "keel/terrain@^0.1", "keel/materials@^0.1", "keel/builder@^0.1", "keel/decal@^0.1", "keel/ui@^0.1", "keel/studio@^0.1", "keel/world@^0.1", "keel/replay@^0.1", "keel/proof@^0.1", "keel/worldgen@^0.1", "keel/particles@^0.1"],
  title: "Web parts scene",
  description: "A seeded city race for measuring a page with and without WebAssembly parts: everything built at start, then cars, camera, effects and a real WebGL draw each frame.",
});
