// The JS <-> Solidity golden vectors for the stable seed scheme. tools/stable-seed-vectors.ts writes them to
// test/fixtures/stable-seed-vectors.json; test/stable-seed.test.ts checks the file still matches this code, and
// contracts/test/StableSeed.t.sol checks the contracts compute every value in it. Not a test file itself.
import { createRerollBook, epochOf, fieldEpochOf, fieldId, fieldStream, hexOf, rerollFieldKey, rerollSeed, seedStream, tokenSeedStream } from "../src/stable-seed.ts";

const seedAt = (i: number): string => {
  // Fixed, spread bytes32 seeds (a 32-bit mix, so no hash library is needed to read the fixture's provenance).
  let h = (0x9e3779b9 * (i + 1)) >>> 0, hex = "0x";
  for (let w = 0; w < 8; w += 1) { h = Math.imul(h ^ (h >>> 15), 0x2c1b3c6d) >>> 0; h = Math.imul(h ^ (h >>> 12), 0x297a2d39) >>> 0; h = (h ^ (h >>> 15)) >>> 0; hex += h.toString(16).padStart(8, "0"); }
  return hex;
};

/** Lists for the pick vectors: a base list, the same reordered, with an option added, and one removed. */
export const PICK_LISTS: readonly { readonly name: string; readonly entries: readonly (readonly [string, number])[] }[] = [
  { name: "uniform", entries: [["red", 1], ["green", 1], ["blue", 1]] },
  { name: "uniform+added", entries: [["red", 1], ["green", 1], ["blue", 1], ["gold", 1]] },
  { name: "hair", entries: [["short", 4], ["long", 2], ["bun", 2], ["spiky", 2], ["pony", 2], ["none", 1]] },
  { name: "hair-reordered", entries: [["pony", 2], ["none", 1], ["bun", 2], ["short", 4], ["spiky", 2], ["long", 2]] },
  { name: "hair+mohawk", entries: [["short", 4], ["long", 2], ["bun", 2], ["spiky", 2], ["pony", 2], ["none", 1], ["mohawk", 3]] },
  { name: "hair-bun", entries: [["short", 4], ["long", 2], ["spiky", 2], ["pony", 2], ["none", 1]] },
  { name: "zero-weight", entries: [["a", 0], ["b", 5], ["c", 0], ["d", 1]] },
  { name: "release", entries: [["inherited", 1447], ["mohawk", 60], ["fauxhawk", 80], ["pigtails", 92], ["braided-pigtails", 65], ["french-braid", 71], ["cornrows", 78], ["box-braids", 104], ["clown-wig", 3]] },
];

export interface StableSeedVectors {
  readonly schema: "keel.stable-seed-vectors@1";
  readonly fields: readonly { seed: string; stream: string; path: string; fieldEpoch: number; n: number; fid: string; draw: string; lo: number; hi: number; between: number; num: number; den: number; chance: boolean }[];
  readonly picks: readonly { seed: string; stream: string; path: string; list: string; keys: string[]; weights: number[]; index: number; key: string }[];
  readonly rerolls: {
    readonly ops: readonly { kind: number; a: number; b: number; stream: string; path: string; epoch: number }[];
    readonly queries: readonly { tokenId: number; seed: string; stream: string; path: string; epoch: number; fieldEpoch: number; rerolled: string; fid: string }[];
  };
}

/** Every vector, deterministically. */
export function stableSeedVectors(): StableSeedVectors {
  const fields: StableSeedVectors["fields"][number][] = [];
  const paths = ["body.height", "hair", "hair.colour", "eyes", "outfit.top", ""];
  for (let i = 0; i < 40; i += 1) {
    const seed = seedAt(i);
    for (let p = 0; p < 5; p += 1) {
      const stream = p % 2 ? "my-game.hero" : "entity", path = paths[(i + p) % paths.length]!;
      const fieldEpoch = p === 4 ? 1 + (i % 3) : 0, n = p === 3 ? i % 4 : 0;
      const fid = fieldId(seed, stream, path, fieldEpoch);
      const at = () => { const s = fieldStream(fid); for (let k = 0; k < n; k += 1) s.u(); return s; };
      const lo = i * 7, hi = lo + [1, 9, 99, 65535, 1e9][p]!;
      const num = 1 + (i % 9), den = 10;
      fields.push({ seed, stream, path, fieldEpoch, n, fid: hexOf(fid), draw: "0x" + at().u().toString(16).padStart(64, "0"), lo, hi, between: at().int(lo, hi), num, den, chance: at().chanceOf(num, den) });
    }
  }
  const picks: StableSeedVectors["picks"][number][] = [];
  for (let i = 0; i < 40; i += 1) {
    const seed = seedAt(1000 + i);
    for (const L of PICK_LISTS) {
      const v = seedStream(seed, "my-game.hero").at(`pick.${L.name.split(/[-+]/u)[0]}`).weighted(L.entries);
      picks.push({ seed, stream: "my-game.hero", path: `pick.${L.name.split(/[-+]/u)[0]}`, list: L.name, keys: L.entries.map(([k]) => k), weights: L.entries.map(([, w]) => w), index: L.entries.findIndex(([k]) => k === v), key: v });
    }
  }
  // A reroll story: kind 0 reroll(a), 1 rerollRange(a, b), 2 rerollField(a, stream, path), 3 restore(a, epoch).
  const book = createRerollBook();
  const ops: StableSeedVectors["rerolls"]["ops"][number][] = [
    { kind: 0, a: 3, b: 0, stream: "", path: "", epoch: 0 },
    { kind: 2, a: 5, b: 0, stream: "my-game.hero", path: "hair", epoch: 0 },
    { kind: 1, a: 10, b: 19, stream: "", path: "", epoch: 0 },
    { kind: 0, a: 12, b: 0, stream: "", path: "", epoch: 0 },
    { kind: 2, a: 14, b: 0, stream: "my-game.hero", path: "eyes", epoch: 0 },
    { kind: 1, a: 0, b: 4, stream: "", path: "", epoch: 0 },
    { kind: 3, a: 3, b: 0, stream: "", path: "", epoch: 1 },
    { kind: 2, a: 3, b: 0, stream: "my-game.hero", path: "hair", epoch: 0 },
    { kind: 3, a: 16, b: 0, stream: "", path: "", epoch: 0 },
  ];
  for (const o of ops) {
    if (o.kind === 0) book.reroll(o.a);
    else if (o.kind === 1) book.rerollRange(o.a, o.b);
    else if (o.kind === 2) book.rerollField(o.a, o.stream, o.path);
    else book.restore(o.a, o.epoch);
  }
  const queries: StableSeedVectors["rerolls"]["queries"][number][] = [];
  for (let t = 0; t < 24; t += 1) for (const path of ["hair", "eyes"]) {
    const seed = seedAt(5000 + t), stream = "my-game.hero";
    queries.push({
      tokenId: t, seed, stream, path, epoch: epochOf(book, t), fieldEpoch: fieldEpochOf(book, t, stream, path),
      rerolled: hexOf(rerollSeed(seed, epochOf(book, t))), fid: tokenSeedStream(book, t, seed, stream).at(path).id,
    });
  }
  void rerollFieldKey;
  return { schema: "keel.stable-seed-vectors@1", fields, picks, rerolls: { ops, queries } };
}
