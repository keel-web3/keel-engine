import { defineManifest } from "@keel-engine/runtime";

// Every dual module on one page but keel/tiles: it needs keel/lit, whose bytes hold outside URLs, and the SDK refuses those on any page.
export const manifest = defineManifest({
  id: "fixtures/web-parts-all", version: "0.1.0", kind: "game",
  needs: ["keel/runtime@^0.1", "keel/alchemy@^0.1", "keel/arena@^0.1", "keel/bake@^0.1", "keel/builder@^0.1", "keel/camera@^0.1", "keel/capture@^0.1", "keel/city@^0.1", "keel/codec@^0.1", "keel/core@^0.1", "keel/decal@^0.1", "keel/driver@^0.1", "keel/handheld@^0.1", "keel/import@^0.1", "keel/materials@^0.1", "keel/proof@^0.1", "keel/replay@^0.1", "keel/road@^0.1", "keel/studio@^0.1", "keel/terrain@^0.1",  "keel/ui@^0.1", "keel/vehicle@^0.1", "keel/world@^0.1", "keel/worldgen@^0.1"],
  title: "All parts", description: "Every dual module on one page, to prove each part loads.",
});
