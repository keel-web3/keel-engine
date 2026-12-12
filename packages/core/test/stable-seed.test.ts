// [stable-seed] The stable seed scheme: keyed fields, rendezvous picks, rerolls. Stability properties over 5,000
// seeds (a new field, a new option, a reorder, a removal), the weight distribution, fixed golden vectors, and the
// JS <-> Solidity fixture (contracts/test/StableSeed.t.sol checks the same file).
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { keccak256 } from "../src/keccak.ts";
import {
  SEED_SCHEME_DEFAULT, createRerollBook, epochOf, fieldEpochOf, fieldId, hexOf, nameId, rendezvous, rerollFieldKey, rerollSeed, seedBytes32, seedStream,
  tokenSeedStream,
} from "../src/stable-seed.ts";
import { stableSeedVectors } from "./stable-seed-vectors.ts";

const N = 5000;
const seeds = Array.from({ length: N }, (_, i) => `token-${i}`);
const pickAll = (entries: readonly (readonly [string, number])[], path = "hair") => seeds.map((s) => seedStream(s, "test.hero").at(path).weighted(entries));
const HAIR = [["short", 4], ["long", 2], ["bun", 2], ["spiky", 2], ["pony", 2], ["none", 1]] as const;

test("keccak256 is Ethereum's (empty input, 'abc')", () => {
  assert.equal(hexOf(keccak256(new Uint8Array())), "0xc5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470");
  assert.equal(hexOf(nameId("abc")), "0x4e03657aea45a94fc7d47ba826c8d667c0d1e6e33a64a036ec44f58fa12d6c45");
});

test("the plain API is the stable scheme", () => assert.equal(SEED_SCHEME_DEFAULT, "v2"));

test("seeds: bytes32 hex is the chain's seed; numbers and digit strings are uint256; other strings hash", () => {
  assert.equal(hexOf(seedBytes32("0x01")), "0x" + "0".repeat(63) + "1");
  assert.equal(hexOf(seedBytes32(1)), hexOf(seedBytes32(1n)));
  assert.equal(hexOf(seedBytes32("0x01")), hexOf(seedBytes32(1)));
  assert.equal(hexOf(seedBytes32("7")), hexOf(seedBytes32(7)));
  assert.equal(hexOf(seedBytes32("kebab")), hexOf(nameId("kebab")));
  assert.throws(() => seedBytes32(-1));
  assert.throws(() => seedBytes32(1.5));
});

test(`a new field never changes another field (${N} seeds, any draw order)`, () => {
  for (const s of seeds) {
    const v1 = seedStream(s, "test.hero"), v2 = seedStream(s, "test.hero");
    const a1 = v1.at("height").f(), b1 = v1.at("hair").weighted(HAIR), c1 = v1.at("eyes").int(0, 9);
    // revision 2 adds "freckles" and "scar" and draws in a different order
    const scar = v2.at("scar").chance(0.1), c2 = v2.at("eyes").int(0, 9), fr = v2.at("freckles").f(), b2 = v2.at("hair").weighted(HAIR), a2 = v2.at("height").f();
    assert.equal(a1, a2); assert.equal(b1, b2); assert.equal(c1, c2);
    void scar; void fr;
  }
});

test("sub-draws stay keyed under their field", () => {
  const a = seedStream("x", "s").at("f"), b = seedStream("x", "s").at("f");
  const seq = [a.f(), a.f(), a.f()];
  seedStream("x", "s").at("other").f();
  assert.deepEqual([b.f(), b.f(), b.f()], seq);
  assert.notEqual(seq[0], seq[1]);
});

test(`adding an option moves only the tokens that land on it, its weight share (${N} seeds)`, () => {
  const before = pickAll(HAIR), after = pickAll([...HAIR, ["mohawk", 3]]);
  let moved = 0;
  for (let i = 0; i < N; i += 1) if (before[i] !== after[i]) { assert.equal(after[i], "mohawk", `seed ${i}: ${before[i]} -> ${after[i]}`); moved += 1; }
  assert.equal(after.filter((v) => v === "mohawk").length, moved);
  const share = moved / N, want = 3 / 16;
  assert.ok(Math.abs(share - want) < 0.02, `moved ${share.toFixed(4)}, want ${want.toFixed(4)}`);
});

test(`reordering a list changes nothing (${N} seeds)`, () => {
  const before = pickAll(HAIR), after = pickAll([...HAIR].reverse()), shuffled = pickAll([HAIR[3], HAIR[0], HAIR[5], HAIR[1], HAIR[4], HAIR[2]]);
  assert.deepEqual(after, before);
  assert.deepEqual(shuffled, before);
});

test(`removing an option moves only the tokens that had it (${N} seeds)`, () => {
  const before = pickAll(HAIR), after = pickAll(HAIR.filter(([k]) => k !== "bun"));
  for (let i = 0; i < N; i += 1) if (before[i] !== "bun") assert.equal(after[i], before[i], `seed ${i}`);
  assert.ok(!after.includes("bun"));
});

test("raising one weight only pulls tokens into that option", () => {
  const before = pickAll(HAIR), after = pickAll(HAIR.map(([k, w]) => [k, k === "none" ? 3 : w] as const));
  for (let i = 0; i < N; i += 1) if (before[i] !== after[i]) assert.equal(after[i], "none");
});

test("picks follow the weights (20,000 draws, within 4 sigma) and a zero weight never wins", () => {
  const W = [["a", 5], ["b", 3], ["c", 1], ["d", 1], ["z", 0]] as const, n = 20000, total = 10;
  const count: Record<string, number> = {};
  for (let i = 0; i < n; i += 1) { const v = seedStream(i, "dist").at("x").weighted(W); count[v] = (count[v] ?? 0) + 1; }
  for (const [k, w] of W) {
    const p = w / total, got = (count[k] ?? 0) / n, sd = Math.sqrt((p * (1 - p)) / n);
    assert.ok(Math.abs(got - p) <= 4 * sd + 1e-12, `${k}: ${got} vs ${p}`);
  }
  const u: Record<string, number> = {};
  for (let i = 0; i < n; i += 1) { const v = seedStream(i, "dist").at("y").pick(["p", "q", "r", "s"]); u[v] = (u[v] ?? 0) + 1; }
  for (const k of ["p", "q", "r", "s"]) assert.ok(Math.abs(u[k]! / n - 0.25) < 4 * Math.sqrt(0.25 * 0.75 / n), `${k}: ${u[k]}`);
});

test("int, f and chanceOf are in range and integer-exact", () => {
  for (let i = 0; i < 2000; i += 1) {
    const S = seedStream(i, "r").at("v");
    const k = S.int(-3, 3), f = S.f();
    assert.ok(Number.isInteger(k) && k >= -3 && k <= 3); assert.ok(f >= 0 && f < 1);
    assert.equal(typeof S.chanceOf(1, 3), "boolean");
  }
  assert.throws(() => seedStream(1, "r").at("v").weighted([["a", 0.5], ["b", 1]]), /integer/u);
  assert.throws(() => seedStream(1, "r").at("v").pick(["a", "a"]), /share the key/u);
  assert.throws(() => seedStream(1, "r").at("v").pick([{}]), /key/u);
  assert.equal(seedStream(1, "r").at("v").pick([{ id: "x" }, { id: "y" }], (o) => o.id).id.length, 1);
});

test("golden vectors: fixed seeds give fixed values", () => {
  assert.equal(hexOf(fieldId(`0x${"00".repeat(31)}01`, "entity", "hair")), hexOf(keccak256(new Uint8Array([...seedBytes32(1), ...nameId("entity"), ...nameId("hair")]))));
  const S = seedStream("0x" + "ab".repeat(32), "my-game.hero");
  assert.equal(S.at("hair").id, S.at("hair").id);
  const golden = {
    fid: S.at("hair").id,
    u: S.at("hair").u().toString(16),
    int: seedStream("0x" + "ab".repeat(32), "my-game.hero").at("height").int(150, 200),
    pick: seedStream("0x" + "ab".repeat(32), "my-game.hero").at("hair").weighted(HAIR),
    reroll: hexOf(rerollSeed("0x" + "ab".repeat(32), 1)),
  };
  assert.deepEqual(golden, GOLDEN);
});

// Written once from this implementation; any change to the scheme fails here (and in the Foundry test).
const GOLDEN = {
  fid: "0xda82b0078b5a0d72457b04f59175e1cfeca10d52207ca23c5ab6f5e49e579b4e",
  u: "863e2c839dea95164a3df7ec7169b91f528edfbafb815884b77e98e9b21b0dd0",
  int: 157,
  pick: "spiky",
  reroll: "0xaa7256f520a7f9935fdcb8b9a063abef688d957f63c27b1727dcefed1989c43e",
};

test("the JS <-> Solidity fixture is what this code computes", () => {
  const file = JSON.parse(readFileSync(new URL("./fixtures/stable-seed-vectors.json", import.meta.url), "utf8"));
  assert.deepEqual(file, JSON.parse(JSON.stringify(stableSeedVectors())));
  // the add-option and reorder cases in the fixture keep the stability rules too
  const byList = (name: string) => (file.picks as { list: string; key: string }[]).filter((p) => p.list === name).map((p) => p.key);
  assert.deepEqual(byList("hair-reordered"), byList("hair"));
  byList("hair+mohawk").forEach((k, i) => assert.ok(k === byList("hair")[i] || k === "mohawk"));
  byList("uniform+added").forEach((k, i) => assert.ok(k === byList("uniform")[i] || k === "gold"));
});

test("rendezvous matches its definition: the option holding the smallest 64-bit node", () => {
  for (let i = 0; i < 200; i += 1) {
    const d = keccak256(new Uint8Array([i, i >> 8]));
    const keys = ["a", "b", "c", "d"].map(nameId), weights = [1, 5, 9, 2];
    let best = -1, min = -1n;
    keys.forEach((k, o) => {
      for (let j = 0; j < weights[o]!; j += 1) {
        const block = Math.floor(j / 4), buf = new Uint8Array(68);
        buf.set(d); buf.set(k, 32); buf[67] = block;
        const h = BigInt(hexOf(keccak256(buf)));
        const lane = (h >> BigInt(192 - 64 * (j % 4))) & ((1n << 64n) - 1n);
        if (best < 0 || lane < min) { best = o; min = lane; }
      }
    });
    assert.equal(rendezvous(d, keys, weights), best);
  }
});

// ---------------------------------------------------------------- rerolls

const look = (book: ReturnType<typeof createRerollBook>, t: number) => {
  const S = tokenSeedStream(book, t, `0x${(t * 7919 + 1).toString(16)}`, "test.hero");
  return [S.at("hair").weighted(HAIR), S.at("eyes").int(0, 999), S.at("height").int(0, 999999)].join("|");
};

test(`epoch 0 is the plain seed: an empty reroll book changes nothing (${N} tokens)`, () => {
  const book = createRerollBook();
  for (let t = 0; t < N; t += 1) {
    const S = seedStream(`0x${(t * 7919 + 1).toString(16)}`, "test.hero");
    assert.equal(look(book, t), [S.at("hair").weighted(HAIR), S.at("eyes").int(0, 999), S.at("height").int(0, 999999)].join("|"));
  }
  assert.equal(hexOf(rerollSeed("0x1234", 0)), hexOf(seedBytes32("0x1234")));
});

test(`a reroll changes only its token, range or field (${N} tokens)`, () => {
  const book = createRerollBook(), base = Array.from({ length: N }, (_, t) => look(book, t));
  book.reroll(17);
  book.rerollRange(100, 199);
  book.rerollField(5, "test.hero", "hair");
  let changed = 0;
  for (let t = 0; t < N; t += 1) {
    const now = look(book, t), targeted = t === 17 || (t >= 100 && t <= 199);
    if (t === 5) {
      const [h0, e0, x0] = base[t]!.split("|"), [, e1, x1] = now.split("|");
      assert.equal(e1, e0); assert.equal(x1, x0); void h0; // only hair may move
      assert.equal(fieldEpochOf(book, 5, "test.hero", "hair"), 3); assert.equal(fieldEpochOf(book, 5, "test.hero", "eyes"), 0);
    } else if (!targeted) assert.equal(now, base[t], `token ${t} moved`);
    else if (now !== base[t]) changed += 1;
  }
  assert.ok(changed >= 100, `${changed} of 101 targeted tokens look different`);
});

test("rerolls: epochs only grow, the latest action wins, a restore replays the old look exactly", () => {
  const book = createRerollBook();
  const original = look(book, 12);
  assert.equal(book.reroll(12), 1);
  const first = look(book, 12);
  assert.equal(book.rerollRange(10, 19), 2); // a later range restarts a token rerolled before
  assert.equal(epochOf(book, 12), 2);
  assert.notEqual(look(book, 12), first);
  book.rerollField(12, "test.hero", "hair");
  book.restore(12, 1);
  assert.equal(look(book, 12), first, "restore 1 replays epoch 1 (and drops the older field reroll)");
  book.restore(12, 0);
  assert.equal(look(book, 12), original);
  assert.throws(() => book.restore(12, 99), /already used/u);
  assert.equal(book.lastEpoch, 3);
  assert.equal(rerollFieldKey("test.hero", "hair"), hexOf(keccak256(new Uint8Array([...nameId("test.hero"), ...nameId("hair")]))));
});
