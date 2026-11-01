// The TypeScript side of bake's hybrid records: what native/keel/test/vectors/bake_hybrid_ops.cpp is held to.

import { readRecord, recordBytes, recordPrefix } from "../../packages/bake/src/hybrid.ts";
import { HYBRID_POPULATION } from "../../packages/codec/src/schemas/hybrid.ts";
import { fromJSON, schemaId, toJSON } from "../../packages/codec/src/index.ts";
import type { HybridRecord } from "../../packages/codec/src/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { s, sOf, u, uOf, type Op } from "./tokens.ts";

const int = (r: () => number, n: number): number => Math.floor(r() * n);
/** A record's JSON view, made up: nothing here depends on a generator existing. */
export function drawnRecord(seed: number, count: number): string {
  const r = drawer(seed), units = (chance: number): number[] => { const o: number[] = []; for (let i = 0; i < count; i += 1) if (r() < chance) o.push(i); return o; };
  const parts = Array.from({ length: 1 + int(r, 5) }, () => Uint8Array.from({ length: 1 + int(r, 12) }, () => int(r, 256)));
  const record = {
    recipe: { modules: ["games/mine@1.0.0", "packs/humans@1.0.0"], seed: `seed-${seed}`, count, ...(r() < 0.5 ? { cast: "crowd" } : {}) },
    exceptions: units(0.1).map((unit) => ({ unit, look: 1 + int(r, 4), wears: { hat: 1 + int(r, 3) } })),
    pins: units(0.05).map((unit) => ({ unit, body: { entity: "human", body: int(r, 3), coverage: {} }, wear: [{ attribute: "hat", variant: int(r, 4) }], anim: { idle: int(r, 5) } })),
    parts,
    explicit: units(0.08).map((unit) => ({ unit, layer: r() < 0.5 ? "body" : "wear", part: int(r, parts.length), ...(r() < 0.5 ? { slot: "head" } : {}) })),
  };
  return JSON.stringify(toJSON(HYBRID_POPULATION, fromJSON(HYBRID_POPULATION, toJSON(HYBRID_POPULATION, record as unknown as HybridRecord))));
}

export const BAKE_HYBRID_OPS: Record<string, Op> = {
  "bake.hybrid.schema": () => [s(schemaId(HYBRID_POPULATION))],
  "bake.hybrid.record": ([text, keep]) => {
    const record = fromJSON(HYBRID_POPULATION, JSON.parse(sOf(text!))) as HybridRecord, bytes = recordBytes(record), back = recordBytes(readRecord(bytes)), cut = recordBytes(recordPrefix(record, uOf(keep!)));
    return [sha(bytes), u(bytes.length), sha(back), sha(cut), sha(recordBytes(recordPrefix(record, 0)))];
  },
  "bake.hybrid.refuses": ([text, keep]) => {
    let thrown = "none";
    try { recordPrefix(fromJSON(HYBRID_POPULATION, JSON.parse(sOf(text!))) as HybridRecord, uOf(keep!)); } catch (e) { thrown = (e as Error).message; }
    return [s(thrown)];
  },
};
