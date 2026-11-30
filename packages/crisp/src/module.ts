import { defineManifest } from "@keel-engine/runtime";

// (The policy -- classes, routes, the ladder -- is pure; the crisp layer and its GLSL draw through keel/lit.)
export const manifest = defineManifest({
  id: "keel/crisp",
  version: "0.1.0",
  kind: "runtime",
  needs: ["keel/lit@^0.1", "keel/lod@^0.1"],
  title: "KEEL Engine importance and crisp layers",
  description: "Importance and crisp layers: recipes mark text, faces and detail by importance, and the renderer keeps them legible while the rest is stylized or drawn at a lower resolution.",
});
