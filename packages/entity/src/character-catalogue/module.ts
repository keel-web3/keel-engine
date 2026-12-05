import { defineManifest } from "@keel-engine/runtime";
import { schemaEntry } from "@keel-engine/codec";
import { CHARACTER } from "./document.ts";

// (The catalogue is data plus pure functions over it; the keel.character@1 document schema travels in the manifest.)
export const manifest = defineManifest({
  id: "keel/character-catalogue",
  version: "0.1.0",
  kind: "runtime",
  needs: ["keel/runtime@^0.1", "keel/core@^0.1", "keel/codec@^0.1", "keel/entity@^0.1"],
  provides: ["character/catalogue@1.0.0", "character/document@1.0.0"],
  contents: { schemas: [schemaEntry(CHARACTER)] },
  title: "KEEL character catalogue",
  description: "The categorised catalogue every generative character is composed from: taxonomy nodes, owner-registered primitives and recipes, keel.character@1 documents (picks + overrides + seed), resolution with provenance, stage keys, and the portrait -> recipe pipeline.",
});
