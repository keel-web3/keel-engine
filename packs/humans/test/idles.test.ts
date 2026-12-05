// packs/humans brings its idles: every character has an idle style on keel/entity's layers, plays every held state
// seeded and deterministic, breathes 12-16 a minute and keeps the state's contacts; the characters idle differently.
import { test } from "node:test";
import assert from "node:assert/strict";
import { IDLE_SETS } from "@keel-engine/entity";
import { IDLE_STATES_OF_PACK, IDLE_STYLES, idlesFor, pack } from "../src/index.ts";

const breaths = (id: string, seed: number) => {
  const p = idlesFor(id, "standing", { seed });
  let n = 0, prev = p.at(0).breath.value;
  for (let i = 1; i < 120 * 30; i += 1) { const v = p.at(i / 30).breath.value; if (prev < 0 && v >= 0) n += 1; prev = v; }
  return n / 2;
};

test("every character in the pack has an idle style, and plays every held state", () => {
  assert.deepEqual(Object.keys(IDLE_STYLES).sort(), pack.entities.map((e) => e.id).sort());
  assert.deepEqual([...IDLE_STATES_OF_PACK].sort(), ["handoff", "leaning", "seated-car", "seated-chair", "standing"]);
  for (const e of pack.entities) for (const state of IDLE_STATES_OF_PACK) {
    const a = idlesFor(e.id, state, { seed: 9, enter: 1 }), b = idlesFor(e.id, state, { seed: 9, enter: 1 });
    assert.deepEqual(a.rules, IDLE_SETS[state].contacts);
    assert.deepEqual(a.at(17.3), b.at(17.3), `${e.id} ${state}: deterministic`);
    assert.equal(a.at(1).weight, 0, "blends in from its entry");
    assert.ok(a.events(0, 120).length > 20, `${e.id} ${state}: alive`);
  }
  assert.throws(() => idlesFor("anthro-yeti", "standing"), /no character "anthro-yeti"/);
});

test("every character breathes 12-16 a minute; a bear slower than a mouse", () => {
  for (const id of Object.keys(IDLE_STYLES)) for (const seed of [1, 5]) {
    const n = breaths(id, seed);
    assert.ok(n >= 12 && n <= 16, `${id} #${seed}: ${n}`);
  }
  assert.ok(breaths("anthro-bear", 1) < breaths("anthro-mouse", 1));
});

test("the characters idle differently; a style can be adjusted per use", () => {
  const sig = (id: string) => JSON.stringify(idlesFor(id, "standing", { seed: 3 }).events(0, 60).map((e) => [e.layer, e.t.toFixed(2)]));
  assert.equal(new Set(Object.keys(IDLE_STYLES).map(sig)).size, Object.keys(IDLE_STYLES).length);
  const calm = idlesFor("human", "seated-chair", { seed: 3, style: { breathsPerMin: 12.5, fidgets: { phone: 0 } } });
  assert.equal(calm.style.breathsPerMin, 12.5);
  assert.ok(calm.events(0, 900).every((e) => !e.what.startsWith("phone")));
});
