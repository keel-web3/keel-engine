// [anatomy] The body section: base and build slots (planned: bodyOf / body-B bases land here) and the proportion record's
// inputs (SYSTEM.md §8). The population's bands come from the content packs (packs/humans, packs/animals); a character
// names a population, a size and any segment drivers, and @keel-engine/entity/proportion solves the rest.
// Saved characters (SKYWAY's Her and Him) declare their own recipes in their game, not here.
import type { Pack, Primitive } from "../types.ts";
import { recipe } from "./util.ts";
import { BODY_SLOTS } from "./slots.ts";

const O = "anatomy";
const P = (id: string, node: string, lo: number, hi: number, unit: string, d: string): Primitive => ({
  id, node, owner: O, type: { kind: "number", lo, hi, unit }, stage: "body.shape", description: d, vis128: "high", tier: "core",
});
/** driver presets in SD given size: every species that has the segment honours them; others skip them */
const PRESETS: readonly [string, string, Record<string, { z: number }>, string[]][] = [
  ["long-legs", "legs long for the stature (hip joint +1.2 SD; the trunk shortens through the stature link)", { hipJointHeight: { z: 1.2 } }, ["long legs", "high crotch", "short torso"]],
  ["short-legs", "legs short for the stature (hip joint -1.2 SD)", { hipJointHeight: { z: -1.2 } }, ["short legs", "long torso"]],
  ["long-torso", "long trunk (hip-to-acromion +1.2 SD)", { hipToAcromion: { z: 1.2 } }, ["long torso", "low hips"]],
  ["broad-shoulders", "broad shoulders (biacromial +1.3 SD)", { biacromial: { z: 1.3 } }, ["broad shoulders"]],
  ["narrow-shoulders", "narrow shoulders (biacromial -1.3 SD)", { biacromial: { z: -1.3 } }, ["narrow shoulders"]],
  ["wide-hips", "wide hips (hip breadth +1.3 SD)", { hipBreadth: { z: 1.3 } }, ["wide hips"]],
  ["narrow-hips", "narrow hips (hip breadth -1.3 SD)", { hipBreadth: { z: -1.3 } }, ["narrow hips"]],
  ["long-arms", "long arms (upper arm and forearm +1 SD)", { upperArm: { z: 1 }, forearm: { z: 1 } }, ["long arms", "hands low against the thigh"]],
  ["heavy-build", "heavier for the stature (body mass +1.3 SD; breadths follow through their group)", { mass: { z: 1.3 } }, ["heavy build", "soft mass"]],
  ["slight-build", "lighter for the stature (body mass -1.3 SD)", { mass: { z: -1.3 } }, ["slight build", "light frame"]],
  ["small-head", "small head for the body (head height -1.2 SD)", { headHeight: { z: -1.2 } }, ["small head"]],
  ["large-head", "large head for the body (head height +1.2 SD)", { headHeight: { z: 1.2 } }, ["large head"]],
];

export const BODY_PACK: Pack = {
  id: "body", owner: O, version: "0.2.0", description: "keel.character@1 body: base and build (planned) and the proportion record's inputs",
  primitives: [
    { id: "body.base", node: "body.base", owner: O, type: { kind: "enum", values: ["slim", "athletic", "curvy-soft", "heavy", "tall-lean", "short-stocky"] }, stage: "body.basis", description: "the base body archetype (all share one topology and skeleton)", vis128: "high", tier: "core" },
    P("body.muscle", "body.build", 0, 1, "", "muscle 0..1 (MakeHuman macro)"),
    P("body.weight", "body.build", 0, 1, "", "body weight / fat 0..1"),
    P("body.cup", "body.build", 0, 1, "", "bust 0..1"),
    { id: "body.population", node: "population", owner: O, type: { kind: "json", shape: "a registered population id: species.sex.age (human.female.adult)" }, stage: "body.proportion",
      default: { f: { kind: "const", value: "human.female.adult" }, m: { kind: "const", value: "human.male.adult" } },
      description: "which population's proportion bands the body is solved from (species, sex, age band); the frame picks the adult human band when unset", vis128: "high", tier: "core" },
    { id: "body.proportion.size", node: "body.proportion", owner: O, type: { kind: "number", lo: 0.05, hi: 2.5, unit: "m" }, scale: { kind: "linear", jnd: 0.01 }, stage: "body.proportion",
      description: "the population's size driver in metres: barefoot stature for a person (soles to skull top), withers height for a quadruped; unset = drawn from the band by the seed", vis128: "high", tier: "core" },
    { id: "body.proportion.drivers", node: "body.proportion", owner: O, type: { kind: "json", shape: "{ segmentId: metres | { z } | { value, outlier: true, reason } }" }, stage: "body.proportion",
      default: { any: { kind: "const", value: {} } },
      description: "segment drivers: a length in metres, { z } in SD given size, or a flagged outlier with a reason; linked segments follow through the bands' correlations and links", vis128: "medium", tier: "core" },
    ...BODY_SLOTS,
  ],
  recipes: [
    ...["slim", "athletic", "curvy-soft", "heavy", "tall-lean", "short-stocky"].map((b) => recipe("body.base", b, O, `${b.replace("-", " ")} base body`, { "body.base": b }, { features: [`${b.replace("-", " ")} build`], status: "planned" })),
    recipe("body.proportion", "typical", O, "no driver: every segment at its expected value for the size, plus the seed's residual", { "body.proportion.drivers": {} }, { features: ["ordinary proportions"], rarity: { f: 6, m: 6 } }),
    ...PRESETS.map(([s, d, drivers, features]) => recipe("body.proportion", s, O, d, { "body.proportion.drivers": drivers }, { features, rarity: { f: 1, m: 1 }, tags: ["proportion-preset"] })),
  ],
};
