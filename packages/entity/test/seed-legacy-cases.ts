// The legacy guard's cases: every seeded generator that already ships, over fixed seeds, reduced to one SHA-256 per
// case. test/seed-legacy-guard.test.ts compares them with test/fixtures/seed-legacy-5fe12403.json, which
// tools/seed-legacy-goldens.ts wrote at 5fe12403 (before the stable seed scheme existed). Not a test file itself.
import { createHash } from "node:crypto";
import { createRoll, deriveSeed, stream } from "@keel-engine/core/rng";
import { KINDS, entityOf } from "../src/species.ts";
import { choiceStream } from "../src/seed-scheme.ts";
import { idlePersonality } from "../src/idles.ts";
import * as Face from "../src/character-face/index.ts";
import * as Hair from "../src/character-hair/index.ts";
import * as Tattoo from "../src/character-look/tattoo/index.ts";
import { seedNecklace } from "../src/character-look/necklace.ts";
import * as Foot from "../src/footwear/index.ts";
import { standardCatalogue } from "../src/character-catalogue/index.ts";

// The published (pre-stable) choice stream. At 5fe12403 this was the plain choiceStream(seed, name); since stable
// seeds the plain call is v2 and the published stream is named (the golden is the same bytes).
const V1 = { scheme: "v1" } as never;

export const sha = (v: unknown): string => createHash("sha256").update(JSON.stringify(v, (_k, x) => (ArrayBuffer.isView(x) ? Array.from(x as unknown as ArrayLike<number>) : x))).digest("hex").slice(0, 24);

// The legacy draw surface: what any caller of a v1 stream can observe.
export const drawsOf = (S: { f(): number; between(a: number, b: number): number; int(a: number, b: number): number; pick<T>(l: readonly T[]): T; chance(p: number): boolean; weighted<T>(e: ReadonlyArray<readonly [T, number]>): T }) =>
  [S.f(), S.f(), S.between(-2, 3), S.int(0, 9), S.pick(["a", "b", "c", "d", "e"]), S.chance(0.3), S.weighted([["x", 0.2], ["y", 1.5], ["z", 3]]), S.f()];

const SEG_F = { stature: 1.6285, upperArm: 0.311, forearm: 0.24, hand: 0.18, neck: 0.0848, thigh: 0.407, shank: 0.374, biacromial: 0.365, hipToAcromion: 0.488 };
const SEG_M = { stature: 1.7564, upperArm: 0.337, forearm: 0.262, hand: 0.193, neck: 0.09, thigh: 0.43, shank: 0.4, biacromial: 0.41, hipToAcromion: 0.52 };

/**
 * Every case, by name: name -> short SHA-256 of its outputs. The look and jewellery generators (and the catalogue,
 * which assembles the look) import jewellery/ear.ts, whose parameter properties Node's strip-only TypeScript cannot
 * load; under plain `node --test` those cases are left out and named in `skipped` (run the guard with
 * --experimental-transform-types to include them).
 */
export async function legacyCases(): Promise<{ cases: Record<string, string>; skipped: string[] }> {
  const skipped: string[] = [];
  const Look = await import("../src/character-look/index.ts").catch(() => undefined);
  const out: Record<string, string> = {};
  const seeds: (string | number)[] = [0, 1, 2, 7, 42, 1234, "7", "abc", "seed-a", "0xa11ce", `0x${"5a".repeat(32)}`];
  const names = ["kind", "species", "hair", "body.height", "hair.style.length", "look.top.colour", "pick.hair", "footwear.program", "face.mouth.width", "performance.idle.sway"];
  out["choiceStream"] = sha(seeds.flatMap((s) => names.map((n) => drawsOf(choiceStream(s, n, V1)))));
  out["core.stream"] = sha(seeds.map((s) => drawsOf(stream(createRoll(deriveSeed(String(s), "ui/theme/x")), 0))));
  for (const kind of KINDS) out[`entityOf.${kind}`] = sha(seeds.map((s) => entityOf(String(s), { kind })));
  out["entityOf.free"] = sha(seeds.map((s) => entityOf(String(s))));
  out["idlePersonality"] = sha(seeds.map((s) => idlePersonality(s)));
  const charts = { f: Tattoo.proportionCharts({ sex: "f", seg: SEG_F }), m: Tattoo.proportionCharts({ sex: "m", seg: SEG_M }) };
  for (const frame of ["f", "m"] as const) {
    const ss = Array.from({ length: 24 }, (_, i) => i);
    out[`faceOf.${frame}`] = sha(ss.map((s) => Face.faceOf(s, { frame })));
    out[`skinOf.${frame}`] = sha(ss.map((s) => Face.skinOf(s, { frame, face: Face.faceOf(s, { frame }) })));
    out[`neckOf.${frame}`] = sha(ss.map((s) => Face.neckOf(s, { frame, age: 20 + (s % 50) })));
    out[`mouthOf.${frame}`] = sha(ss.map((s) => Face.mouth.mouthOf(s, { frame })));
    out[`hairOf.${frame}`] = sha(ss.map((s) => Hair.hairOf(s, { frame })));
    if (Look) {
      out[`lookOf.${frame}`] = sha(ss.map((s) => Look.lookOf(s, { frame })));
      out[`seedJewellery.${frame}`] = sha(ss.map((s) => Look.seedJewellery(`j${s}`, { frame })));
    } else skipped.push(`lookOf.${frame}`, `seedJewellery.${frame}`);
    out[`seedNecklace.${frame}`] = sha(ss.map((s) => seedNecklace(s, frame)));
    out[`seedTattoos.${frame}`] = sha(Array.from({ length: 200 }, (_, s) => Tattoo.seedTattoos(s, { frame, age: 40, charts: charts[frame] })));
  }
  const ss = Array.from({ length: 24 }, (_, i) => i);
  out["footwearOf"] = sha(ss.map((s) => [Foot.footwearOf(s), Foot.footwearOf(`x${s}`, { family: "SYNTH" })]));
  out["polishOf"] = sha(ss.map((s) => Foot.polishOf(`p${s}`)));
  out["barefootOf"] = sha(ss.map((s) => Foot.barefootOf(`b${s}`)));
  if (!Look) { skipped.push("catalogue.f", "catalogue.m"); return { cases: out, skipped }; }
  const cat = standardCatalogue({ look: Look, hair: Hair, footwear: Foot, face: Face, idle: { idlePersonality } } as never);
  for (const frame of ["f", "m"] as const) {
    out[`catalogue.${frame}`] = sha(Array.from({ length: 12 }, (_, s) => {
      const r = cat.resolve({ schema: "keel.character@1", engine: "lock", catalogue: cat.hash, frame, seed: String(s), picks: {}, overrides: {} });
      return [Object.fromEntries(r.values), cat.assemble(r)];
    }));
  }
  return { cases: out, skipped };
}
