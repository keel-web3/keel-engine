// keel/character/custom format 4: a 1/1 is ONLY its pins. "It just tells the generator which things to pick and the
// variance for it" (the owner, 2026-12-10). A pin is a generator slot id (a keel.character@1 primitive path or a
// pickable node, registered in the KEEL character catalogue) and its value on the slot's grid. Everything the pins
// leave open takes the slot's frozen default (DEFAULT_RECIPE). The typed view the runtime reads (recipe.ts
// CharacterRecipe) is rebuilt from the pins on decode; it is never stored.
//
// Bytes: [4][codec: kind, slug, name, slot deltas, value codes]. A slot's number is its index in SLOTS. SLOTS is
// APPEND-ONLY, grouped with reserved capacity so a growing vocabulary never renumbers another slot:
//      0 ..  63  core scalars                         64 .. 127  face.var.<FACE_FIELDS[i]>   (z-score grid)
//    128 .. 143  body.neck.<NECK_FIELDS[i]>          144 .. 207  performance.signature.<IDLES[i]> (weight)
//    208 ..      further scalars, appended
// A slot's grid (its quantiser) and DEFAULT_RECIPE are frozen with it: changing either would change what old bytes mean.
import { array, constant, decodeRaw, encodeRaw, named, string, struct, varuint } from "@keel-engine/codec/runtime";
import { FACE_FIELDS, NECK_FIELDS } from "@keel-engine/entity/character-face";
import { BEARDS, BEARD_TEXTURES, CUTS } from "@keel-engine/entity/character-hair";
import { BASES, EYEWEAR, HEADWEAR, IDLES, LEGACY_FORMATS, MINT_CAMERAS, MINT_LIGHTS, MINT_POSES4, MINT_SCENES, PROPS, PROP_VARIANTS4, TOPS4, withFormat, type CharacterRecipe } from "./recipe.ts";

// ------------------------------------------------------------------ quantisers (value <-> unsigned integer code)
type Q =
  | { readonly kind: "fixed"; readonly lo: number; readonly hi: number; readonly step: number }
  | { readonly kind: "enum"; readonly values: readonly string[] }
  | { readonly kind: "rgb8" }
  | { readonly kind: "int"; readonly lo: number; readonly hi: number }
  | { readonly kind: "u5x3" }
  | { readonly kind: "int6x3" };
const fx = (lo: number, hi: number, step: number): Q => ({ kind: "fixed", lo, hi, step });
const en = (values: readonly string[]): Q => ({ kind: "enum", values });
const U5 = fx(0, 1, 1 / 32), Z = fx(-3.2, 3.15, 0.05), LEN = fx(0, 0.6, 0.0005), SG = fx(-1, 1, 1 / 32), CTL = fx(-2, 2, 1 / 512), RGB: Q = { kind: "rgb8" };

function codeOf(q: Q, v: unknown, path: string): number {
  const bad = () => new Error(`custom-character pin ${path}: ${JSON.stringify(v)} is not on its grid`);
  switch (q.kind) {
    case "fixed": { const n = Math.round(((v as number) - q.lo) / q.step); if (!(n >= 0 && q.lo + n * q.step <= q.hi + q.step * 1e-6)) throw bad(); return n; }
    case "enum": { const i = q.values.indexOf(v as string); if (i < 0) throw bad(); return i; }
    case "rgb8": { const c = v as number[]; return c[0]! * 65536 + c[1]! * 256 + c[2]!; }
    case "int": { const n = (v as number) - q.lo; if (!(Number.isInteger(n) && n >= 0 && (v as number) <= q.hi)) throw bad(); return n; }
    case "u5x3": { const c = v as number[]; return c.reduce((a, x) => a * 33 + Math.round(x * 32), 0); }
    case "int6x3": { const c = v as number[]; return c.reduce((a, x) => a * 64 + (x + 32), 0); }
  }
}
const r6 = (v: number) => Math.round(v * 1e6) / 1e6;
function valueOf(q: Q, n: number): unknown {
  switch (q.kind) {
    case "fixed": return q.step === 1 / 512 || q.step === 1 / 32 || q.step === 1 / 64 || q.step === 1 / 16 || q.step === 1 / 8 ? q.lo + n * q.step : r6(q.lo + n * q.step);
    case "enum": { const v = q.values[n]; if (v === undefined) throw new Error(`custom-character: enum code ${n} out of range`); return v; }
    case "rgb8": return [Math.floor(n / 65536) % 256, Math.floor(n / 256) % 256, n % 256];
    case "int": return q.lo + n;
    case "u5x3": return [Math.floor(n / 1089) % 33, Math.floor(n / 33) % 33, n % 33].map((x) => x / 32);
    case "int6x3": return [Math.floor(n / 4096) % 64, Math.floor(n / 64) % 64, n % 64].map((x) => x - 32);
  }
}

// ------------------------------------------------------------------ the slot table
type Draft = any; // eslint-disable-line @typescript-eslint/no-explicit-any
export interface Slot { readonly i: number; readonly path: string; readonly q: Q; get(r: CharacterRecipe): unknown; set(d: Draft, v: unknown): void }
const at = (keys: string) => {
  const ks = keys.split(".");
  return {
    get: (r: CharacterRecipe) => ks.reduce<any>((o, k) => o?.[k], r), // eslint-disable-line @typescript-eslint/no-explicit-any
    set: (d: Draft, v: unknown) => { let o = d; for (const k of ks.slice(0, -1)) o = o[k]; o[ks[ks.length - 1]!] = v; },
  };
};
const idx = (keys: string, i: number) => ({
  get: (r: CharacterRecipe) => (at(keys).get(r) as unknown[])[i],
  set: (d: Draft, v: unknown) => { (at(keys).get(d) as unknown[])[i] = v; },
});
/** a sparse [key, value] list (face z, neck z, idles): absent = no pin */
const entry = (keys: string, key: string) => ({
  get: (r: CharacterRecipe) => (at(keys).get(r) as [string, number][]).find(([k]) => k === key)?.[1],
  set: (d: Draft, v: unknown) => { const l = at(keys).get(d) as [string, number][]; l.push([key, v as number]); l.sort(([a], [b]) => a.localeCompare(b)); },
});

const CORE: readonly (readonly [string, Q, { get(r: CharacterRecipe): unknown; set(d: Draft, v: unknown): void }])[] = [
  ["body.rig", en(BASES), at("base")],
  ["face.age", { kind: "int", lo: 0, hi: 127 }, at("face.age")],
  ["face.lids.hooded", U5, at("face.hooded")],
  ["face.lids.monolid", U5, at("face.monolid")],
  ["face.skull.length", CTL, at("face.skull.length")],
  ["face.skull.breadth", CTL, at("face.skull.breadth")],
  ["face.skull.height", CTL, at("face.skull.height")],
  ["face.skull.round", CTL, at("face.skull.round")],
  ["skin.tone", RGB, at("skin.albedo")],
  ["skin.marks.stubble", fx(0, 2, 1 / 16), at("skin.stubble")],
  ["skin.marks.pores", fx(0, 2, 1 / 16), at("skin.pores")],
  ["skin.marks.ageSpots", U5, at("skin.ageSpots")],
  ["skin.marks.flush", U5, at("skin.flush")],
  ["skin.marks.freckles", U5, at("skin.freckles")],
  ["hair.style.cut", en(CUTS), at("hair.cut")],
  ["hair.style.length.top", LEN, idx("hair.length", 0)],
  ["hair.style.length.front", LEN, idx("hair.length", 1)],
  ["hair.style.length.sides", LEN, idx("hair.length", 2)],
  ["hair.style.length.back", LEN, idx("hair.length", 3)],
  ["hair.style.recession", U5, at("hair.recession")],
  ["hair.style.density", fx(0, 1.5, 1 / 32), at("hair.density")],
  ["hair.beard.kind", en(BEARDS), at("hair.beard.kind")],
  ["hair.beard.length.chin", LEN, idx("hair.beard.length", 0)],
  ["hair.beard.length.cheek", LEN, idx("hair.beard.length", 1)],
  ["hair.beard.length.moustache", LEN, idx("hair.beard.length", 2)],
  ["hair.beard.density", U5, at("hair.beard.density")],
  ["hair.beard.sideburns", U5, at("hair.beard.sideburns")],
  ["hair.beard.cheekLine", U5, at("hair.beard.cheekLine")],
  ["hair.beard.neckline", U5, at("hair.beard.neckline")],
  ["hair.beard.texture", en(BEARD_TEXTURES), at("hair.beard.texture")],
  ["hair.beard.coarse", U5, at("hair.beard.coarse")],
  ["look.hair.facial.pigment.melanin.eu", fx(0, 4, 1 / 32), at("look.facial.eu")],
  ["look.hair.facial.pigment.melanin.pheo", fx(0, 2, 1 / 32), at("look.facial.pheo")],
  ["look.hair.facial.pigment.grey", U5, at("look.facial.grey")],
  ["look.hair.facial.pigment.jitter", fx(0, 0.6, 1 / 64), at("look.facial.jitter")],
  ["look.hair.facial.moustacheDark", U5, at("look.facial.moustacheDark")],
  ["look.hair.brows", RGB, at("look.brows")],
  ["look.eyes.iris", RGB, at("look.iris")],
  ["look.eyes.iris2", RGB, at("look.iris2")],
  ["look.makeup.lip", RGB, at("look.lip")],
  ["look.makeup.lipGloss", fx(0, 4, 1 / 8), at("look.lipGloss")],
  ["accessories.eyewear", en(EYEWEAR), at("look.eyewear")],
  ["look.headwear.kind", en(HEADWEAR), at("look.headwear.kind")],
  ["look.headwear.colour", RGB, at("look.headwear.colour")],
  ["look.headwear.tilt", { kind: "int", lo: -32, hi: 31 }, at("look.headwear.tilt")],
  ["look.headwear.back", { kind: "int", lo: 0, hi: 31 }, at("look.headwear.back")],
  ["look.headwear.height", U5, at("look.headwear.height")],
  ["look.headwear.crown", fx(0.04, 0.2, 0.0025), at("look.headwear.crown")],
  ["look.headwear.top", fx(0.5, 1, 1 / 64), at("look.headwear.top")],
  ["look.headwear.perch", CTL, at("look.headwear.perch")],
  ["look.headwear.diameter", CTL, at("look.headwear.diameter")],
  ["look.hair.facial.zones.grey", { kind: "u5x3" }, at("look.beardZones.grey")],
  ["look.hair.facial.zones.edge", U5, at("look.beardZones.edge")],
  ["look.brows.density", fx(0, 2, 1 / 32), at("look.browGroom.density")],
  ["look.brows.hair", fx(0.5, 2, 1 / 32), at("look.browGroom.hair")],
  ["look.brows.strands", CTL, at("look.browGroom.strands")],
  ["wardrobe.top.recipe", en(TOPS4), at("wardrobe.top")],
  ["wardrobe.top.colour", RGB, at("wardrobe.colour")],
  ["wardrobe.top.wear", U5, at("wardrobe.wear")],
  ["accessories.prop.kind", en(PROPS), at("prop.kind")],
  ["accessories.prop.variant", en(PROP_VARIANTS4), at("prop.variant")],
  ["accessories.prop.scale", fx(0.5, 2, 1 / 32), at("prop.scale")],
  ["accessories.prop.handle", RGB, at("prop.handle")],
  ["accessories.prop.hand", en(["right", "left"]), at("prop.hand")],
];
const LATER: typeof CORE = [
  ["presentation.pose", en(MINT_POSES4), at("mint.pose")],
  ["presentation.scene", en(MINT_SCENES), at("mint.scene")],
  ["presentation.camera", en(MINT_CAMERAS), at("mint.camera")],
  ["presentation.light", en(MINT_LIGHTS), at("mint.light")],
  ["performance.expression.brows", SG, at("mint.expression.brows")],
  ["performance.expression.eyes", SG, at("mint.expression.eyes")],
  ["performance.expression.mouthOpen", U5, at("mint.expression.mouthOpen")],
  ["performance.expression.smile", SG, at("mint.expression.smile")],
  ["performance.expression.smirk", CTL, at("mint.expression.smirk")],
  ["performance.expression.lidRaise", CTL, at("mint.expression.lidRaise")],
  ["performance.expression.browLift", CTL, at("mint.expression.browLift")],
  ["presentation.head", { kind: "int6x3" }, at("mint.head")],
  ["body.neck.length", CTL, at("body.neckLength")],
  ["body.belly", CTL, at("body.belly")],
  ["body.chestSoft", CTL, at("body.chestSoft")],
  ["body.neck.forward", CTL, at("body.neckForward")],
  ["wardrobe.top.cling", CTL, at("wardrobe.cling")],
  ["wardrobe.top.scoop", CTL, at("wardrobe.scoop")],
  // (2026-12-10, Kebab Guy: appended; absent = the defaults above, so every earlier token reads unchanged)
  ["face.philtrum", fx(-0.006, 0.0124, 0.0002), at("face.philtrum")],
  ["face.iris.size", fx(0.75, 1.25, 1 / 64), at("face.iris")],
  ["face.caricature", fx(1, 1.75, 1 / 64), at("face.caricature")],
  // (2026-12-10, Kebab Guy round 2: the body's build, appended, unseeded)
  ["body.shoulder.width", fx(-0.02, 0.06, 0.0005), at("body.shoulderWidth")],
  ["body.arm.length", fx(-0.06, 0.1, 0.0005), at("body.armLength")],
  ["body.arm.muscle", U5, at("body.armMuscle")],
  ["skin.marks.weathered", U5, at("skin.weathered")],
  // (2026-12-10, Kebab Guy round 3: shared expression shapes and the teeth / mouth interior kit, appended, unseeded)
  ["performance.expression.browLower", U5, at("mint.expression.browLower")],
  ["performance.expression.browRaise", U5, at("mint.expression.browRaise")],
  ["performance.expression.noseWrinkle", U5, at("mint.expression.noseWrinkle")],
  ["performance.expression.mouthSquare", U5, at("mint.expression.mouthSquare")],
  ["performance.expression.mouthO", U5, at("mint.expression.mouthO")],
  ["performance.expression.teeth", U5, at("mint.expression.teeth")],
];

function buildSlots(): Slot[] {
  const out: Slot[] = [];
  const put = (i: number, path: string, q: Q, a: { get(r: CharacterRecipe): unknown; set(d: Draft, v: unknown): void }) => { if (out[i]) throw new Error(`slot ${i} taken`); out[i] = { i, path, q, ...a }; };
  if (CORE.length > 64 || FACE_FIELDS.length > 64 || NECK_FIELDS.length > 16 || IDLES.length > 64) throw new Error("custom-character: a slot group outgrew its reserved range");
  CORE.forEach(([p, q, a], i) => put(i, p, q, a));
  FACE_FIELDS.forEach((f, i) => put(64 + i, `face.var.${f}`, Z, entry("face.z", f)));
  NECK_FIELDS.forEach((f, i) => put(128 + i, `body.neck.${f}`, Z, entry("neck", f)));
  IDLES.forEach((f, i) => put(144 + i, `performance.signature.${f}`, fx(0, 4, 1 / 8), entry("idles", f)));
  LATER.forEach(([p, q, a], i) => put(208 + i, p, q, a));
  return out;
}
/** every slot by number (sparse: reserved numbers are empty) */
export const SLOTS: readonly (Slot | undefined)[] = buildSlots();
export const slotByPath = (path: string): Slot | undefined => SLOTS.find((s) => s?.path === path);

// ------------------------------------------------------------------ the frozen defaults (what an absent pin means)
/** FROZEN with format 4: an absent pin reads as this. Never edit a value here (it would change every token's look);
 *  a new slot's default is its neutral value, appended. */
export const DEFAULT_RECIPE: CharacterRecipe = deepFreeze({
  kind: "keel.character.custom", slug: "", name: "", base: "him",
  face: { age: 30, z: [], hooded: 0, monolid: 0, skull: { length: 0, breadth: 0, height: 0, round: 0 }, philtrum: 0, iris: 1, caricature: 1 },
  neck: [],
  body: { neckLength: 0, neckForward: 0, belly: 0, chestSoft: 0, shoulderWidth: 0, armLength: 0, armMuscle: 0 },
  skin: { albedo: [160, 120, 100], stubble: 1, pores: 1, ageSpots: 0, flush: 0, freckles: 0, weathered: 0 },
  hair: { cut: "crop", length: [0, 0, 0, 0], recession: 0, density: 1, beard: { kind: "none", length: [0, 0, 0], density: 1, sideburns: 0, cheekLine: 0.3125, neckline: 0.8125, texture: "wavy", coarse: 0.59375 } },
  look: {
    facial: { eu: 0, pheo: 0, grey: 0, jitter: 0.203125, moustacheDark: 0 },
    brows: [0, 0, 0], iris: [0, 0, 0], iris2: [0, 0, 0], lip: [0, 0, 0], lipGloss: 0.5, eyewear: "none",
    headwear: { kind: "none", colour: [0, 0, 0], tilt: 0, back: 0, height: 0.5, crown: 0.115, top: 0.796875, perch: 0, diameter: 0 },
    beardZones: { grey: [0, 0, 0], edge: 0.5 },
    browGroom: { density: 0, hair: 1, strands: 0 },
  },
  wardrobe: { top: "him-tee-crew", colour: [228, 228, 228], wear: 0, cling: 0, scoop: 0 },
  prop: { kind: "none", variant: "bread", scale: 1, handle: [26, 26, 26], hand: "right" },
  idles: [],
  mint: { pose: "stand", scene: "studio", camera: "three-quarter", light: "studio", expression: { brows: 0, eyes: 0, mouthOpen: 0, smile: 0, smirk: 0, lidRaise: 0, browLift: 0, browLower: 0, browRaise: 0, noseWrinkle: 0, mouthSquare: 0, mouthO: 0, teeth: 0 }, head: [0, 0, 0] },
} as CharacterRecipe);
function deepFreeze<T>(o: T): T { if (o && typeof o === "object") { Object.values(o).forEach(deepFreeze); Object.freeze(o); } return o; }

// ------------------------------------------------------------------ pins <-> view
export type Pins = ReadonlyMap<string, unknown>;
const same = (a: unknown, b: unknown) => JSON.stringify(a) === JSON.stringify(b);

/** The view's pins: every slot whose value differs from the frozen default (slot path -> value). */
export function pinsOf(r: CharacterRecipe): Map<string, unknown> {
  const out = new Map<string, unknown>();
  for (const s of SLOTS) if (s) { const v = s.get(r); if (v !== undefined && !same(v, s.get(DEFAULT_RECIPE))) out.set(s.path, v); }
  return out;
}
/** The view of a set of pins over the frozen defaults. */
export function recipeOfPins(pins: Pins, id: { slug: string; name: string }): CharacterRecipe {
  const d = JSON.parse(JSON.stringify(DEFAULT_RECIPE)) as Draft;
  d.slug = id.slug; d.name = id.name;
  for (const [path, v] of pins) { const s = slotByPath(path); if (!s) throw new Error(`custom-character: no slot ${path}`); s.set(d, v); }
  return d as CharacterRecipe;
}

/** Format 4's schema: the identity, then the pins as ascending slot-number deltas and their value codes. */
export const CharacterPinsV4 = named("keel/character/custom", struct({
  kind: constant("keel.character.custom"),
  slug: string({ max: 32 }),
  name: string({ max: 48 }),
  slots: array(varuint({ k: 0 }), { max: 1024 }),
  codes: array(varuint({ k: 3 }), { max: 1024 }),
}), { version: 4, doc: "A 1/1 character as generator pins: slot numbers (keel/character/custom SLOTS, append-only) and their quantised values; every open slot takes the frozen default." });
export const CURRENT_FORMAT = 4;

export function encodeCharacter(r: CharacterRecipe): Uint8Array {
  const pins = pinsOf(r);
  const list = [...pins].map(([path, v]) => { const s = slotByPath(path)!; return [s.i, codeOf(s.q, v, path)] as const; }).sort((a, b) => a[0] - b[0]);
  const slots = list.map(([i], k) => (k ? i - list[k - 1]![0] - 1 : i));
  return withFormat(4, encodeRaw(CharacterPinsV4, { kind: "keel.character.custom", slug: r.slug, name: r.name, slots, codes: list.map(([, c]) => c) }));
}
/** The pins in a format-4 recipe (slot path -> value), in slot order. */
export function decodePins(bytes: Uint8Array): { slug: string; name: string; pins: Map<string, unknown> } {
  if (bytes[0] !== 4) throw new Error(`custom-character: not a format-4 recipe (${bytes[0]})`);
  const b = decodeRaw(CharacterPinsV4, bytes.subarray(1));
  if (b.slots.length !== b.codes.length) throw new Error("custom-character: slots and codes differ in length");
  const pins = new Map<string, unknown>();
  let i = -1;
  b.slots.forEach((dlt, k) => { i += dlt + 1; const s = SLOTS[i]; if (!s) throw new Error(`custom-character: slot ${i} is not defined`); pins.set(s.path, valueOf(s.q, b.codes[k]!)); });
  return { slug: b.slug, name: b.name, pins };
}
export function decodeCharacter(bytes: Uint8Array): CharacterRecipe {
  if (bytes[0] === 4) { const p = decodePins(bytes); return recipeOfPins(p.pins, p); }
  const read = LEGACY_FORMATS[bytes[0]!];
  if (!read) throw new Error(`custom-character: unknown recipe format ${bytes[0]}`);
  return read(bytes.subarray(1));
}
/** Is this a custom-character recipe (the gallery resolver's sniff): a known format byte that decodes cleanly. */
export function isCharacterRecipe(bytes: Uint8Array): boolean {
  try { return decodeCharacter(bytes).kind === "keel.character.custom"; } catch { return false; }
}
