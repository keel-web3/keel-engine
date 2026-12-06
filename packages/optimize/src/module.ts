import { defineManifest } from "@keel-engine/runtime";

export const manifest = defineManifest({
  id: "keel/optimize",
  version: "0.1.0",
  kind: "runtime",
  needs: [],
  title: "KEEL post-generation optimiser",
  description: "After a character, car or scene is generated from its seed: cull covered layers, merge exact static parts, pick screen-size view tiers with hysteresis and fades, and budget shadows and lights per view. Cached per scene; nothing is baked offline.",
});
