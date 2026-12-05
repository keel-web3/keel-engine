// Surface classes and the class-pair contact law table: the GLOBAL layer of KEEL's placement & contact recipes
// (pairing/keel-recipes/DESIGN.md §1-2). Label a surface with a class (skin, fabric.denim, seat.foam.bolster,
// rigid.panel, floor) and anything touching it reacts by the law of the two classes: how much overlap is fine
// (allowance), what the gate reads as a violation (tolerance), the clearance a push leaves (skin), who yields, friction,
// slide, the touch gap, how cloth settles, and when it is an authoring defect (red).
//
//   const table = defineClassTable({ id: "keel/surface-classes", version: "1.0.0", classes: [...], pairs: [...] });
//   table.law("fabric.denim", "seat.foam.bolster")   // a ResolvedLaw with its provenance (row, file:line)
//
// Resolution (DESIGN §2.1), per field:
//   1. rows matching (A, B) directly or reversed (reversed: yieldA flips); a pattern matches its class and every
//      descendant ("seat.foam" matches seat.foam.bolster; "fabric.*" is the same as "fabric"; "*" matches all);
//   2. the most specific row that sets the field wins (specificity = literal segments of both sides);
//   3. two rows of equal specificity setting one field differently, for any pair of the table's classes, is a freeze
//      error naming both rows (resolution is never order-dependent);
//   4. a field no row sets is derived from the two classes (inherited down the class tree).
// Caps (DESIGN §2.4, amended for today's numbers, see NOTES): an allowance or tolerance past its class-kind cap, or a
// red threshold looser than 2 cm / 30 frames, throws at freeze with the row's file:line.
//
// Plain arithmetic and Math.sqrt only (IEEE-exact): the same table resolves to the same bits everywhere.

import { CLASS_TABLE, CLASS_TABLE_LAYOUTS, encode, sha256, toHex } from "@keel-engine/codec";
import { SCREEN_TIERS, tierMinPx, type ScreenTier } from "@keel-engine/lod";

export type ClassId = string;
/** A class id or a pattern: "seat.foam", "fabric.*", "*". */
export type ClassGlob = string;
export type SurfaceKind = "rigid" | "compliant" | "cloth" | "skin" | "strand";

export interface ClothSettle {
  /** drape: falls under gravity until contact, then sticks within friction. pin: held where it landed.
   *  slide: rests but slides freely. float: keeps only the clearance. */
  readonly mode: "drape" | "pin" | "slide" | "float";
  /** Tangential speed below which a resting point sticks (m/s). */
  readonly stickBelow: number;
  /** Rest offset above the surface after settling (m). */
  readonly rest: number;
}
export interface Friction { readonly static: number; readonly kinetic: number }
/**
 * 1.2.0 (collision contract §1). solid: never interpenetrate beyond the tier's tolerance (the resolver pushes out
 * beyond the allowance). soft: may compress up to the allowance (phase rows apply); beyond it over-compression, beyond
 * the tolerance a penetration. ignore: the pair is never generated (not compiled, checked or resolved).
 */
export type PairBehaviour = "solid" | "soft" | "ignore";
export const PAIR_BEHAVIOURS: readonly PairBehaviour[] = ["solid", "soft", "ignore"];
/** Collision tiers, finest first: the renderer's screen tiers (@keel-engine/lod SCREEN_TIERS). */
export type Tier = ScreenTier;
export interface TierTolerance { readonly hero: number; readonly mid: number; readonly far: number }
/** Pixel floors (approved 2026-12-05): below this much of a picture pixel at a tier's smallest size, nothing is read. */
export const PX_FLOOR: { readonly [t in Tier]: number } = Object.freeze({ hero: 0, mid: .5, far: 1 });
/** The reference height the pixel floors are measured on (a person's stature, m). */
export const REFERENCE_HEIGHT = 1.7;

export interface SurfaceClass {
  readonly id: ClassId;
  /** Omitted: from the dots ("fabric.denim" -> "fabric"). Every field below is inherited when omitted. */
  readonly parent?: ClassId;
  readonly kind?: SurfaceKind;
  /** Material thickness that reads as touching, not inside (m). */
  readonly thickness?: number;
  /** Give before resistance (m). */
  readonly compress?: number;
  /** 0..1: how quickly resistance rises past `compress` (shapes the yield split of two compliant sides). */
  readonly stiffness?: number;
  readonly friction?: Friction;
  /** Push priority: higher holds, lower yields (0..255). */
  readonly priority?: number;
  readonly settle?: ClothSettle;
  /** Planted slide tolerance on this surface (m). */
  readonly slide?: number;
  /** 1.3.0 (P4 sit): a compliant class's foam: thickness over the frame (m), IFD25 (N, ASTM D3574, 323 cm² indenter),
   *  sag factor IFD65 / IFD25. The sit solve compresses it by load (sit.ts foamCompression). */
  readonly foam?: Foam;
  /** 1.3.0: tissue / padding: the pressure (Pa) at which half of `compress` is taken up (sit.ts tissueCompression). */
  readonly halfPressure?: number;
  /** 1.4.0: the class's own fields whose values are not yet verified against a cited source (amber until they are);
   *  the citation for the rest is in `note`. Not inherited. */
  readonly unverified?: readonly (keyof SurfaceClassValues)[];
  readonly note?: string;
}
type SurfaceClassValues = Omit<SurfaceClass, "id" | "parent" | "kind" | "note" | "unverified">;
export interface Foam { readonly depth: number; readonly ifd25: number; readonly sag: number }
/** A class with every field resolved (own, inherited or the root default). */
export interface ResolvedClass extends Required<Omit<SurfaceClass, "parent" | "settle" | "note" | "foam" | "unverified">> {
  /** The class's own unverified fields ([] when every value is cited). */
  readonly unverified: readonly string[];
  readonly parent: ClassId | undefined;
  readonly foam: Foam | undefined;
  readonly settle: ClothSettle | undefined;
  readonly depth: number;
}

export interface ContactLaw {
  /** Overlap that is fine (compression of both sides), m: the runtime layer solver pushes only beyond it. */
  readonly allowance: number;
  /** The gate's reading threshold, m: a detected overlap beyond it is a violation. Default allowance + skin. */
  readonly tolerance: number;
  /** Clearance a push leaves beyond the allowance, m. */
  readonly skin: number;
  /** Share of a correction applied to side A (0: A holds, B yields; 1: A yields). */
  readonly yieldA: number;
  readonly friction: Friction;
  /** Planted point slide tolerance, m. */
  readonly slide: number;
  /** Most gap still counted as resting / touching, m. */
  readonly touch: number;
  readonly settle: ClothSettle | undefined;
  /** Above this raw depth, or held this many frames above 5 mm, the contact is an authoring defect. */
  readonly red: { readonly depth: number; readonly sustainFrames: number };
  /** Held laws (phase rows for transients): the gate marks red only when the overlap stays above the allowance for
   *  longer than this, s; 0 = not held (red beyond the tolerance, as before). See heldVerdict(). */
  readonly hold: number;
  /** 1.2.0: how the pair collides (derived from the two kinds when no row sets it: deriveBehaviour). */
  readonly behaviour: PairBehaviour;
  /** 1.2.0: the tolerance per collision tier. hero is `tolerance`; mid / far are a row's value or the pixel floor
   *  max(tolerance, PX_FLOOR[t] * REFERENCE_HEIGHT / tierMinPx(t)). */
  readonly tierTolerance: TierTolerance;
  /** 1.3.0 (P4 sit): scales the compliant side's IFD for this pair (default 1; a named override makes one car's seat
   *  firmer without a class per car). */
  readonly ifdScale: number;
}
export type LawField = keyof ContactLaw;
export const LAW_FIELDS: readonly LawField[] = ["allowance", "tolerance", "skin", "yieldA", "friction", "slide", "touch", "settle", "red", "hold", "behaviour", "tierTolerance", "ifdScale"];
/** What a row (or an override) may set: any law field; of the tier column only mid / far (hero is the tolerance). */
export type LawPatch = Partial<Omit<ContactLaw, "tierTolerance">> & { readonly tierTolerance?: { readonly mid?: number; readonly far?: number } };

/** A row of the class-pair table: unordered (a, b). */
export interface PairRule {
  readonly a: ClassGlob; readonly b: ClassGlob;
  readonly law: LawPatch;
  /** Phase rows: the row applies only while the contact is in one of these phases ("transfer", "egress", "stand"),
   *  and then outranks every static row. Without it a row applies in every phase (as before phases existed). Phase
   *  rows are capped by the transient cap (transientCap), not the static one. */
  readonly during?: readonly string[];
  readonly note?: string;
  /** 1.5.0: law fields this row sets whose value is not yet verified against a cited source (amber where read). */
  readonly unverified?: readonly LawField[];
  /** Where it was written (defaults to the table's file:line and the row index). Not hashed. */
  readonly at?: string;
}

export interface Provenance {
  readonly layer: "global" | "pack" | "type" | "seed" | "type-override" | "combo-override" | "recipe" | "derived";
  readonly id: string;
  readonly hash: string;
  readonly at: string;
}
/** A law with, per field, where its value came from. */
export interface ResolvedLaw extends ContactLaw {
  readonly a: ClassId; readonly b: ClassId;
  /** "fabric.*×seat.foam" (the row that set the allowance) or "derived". */
  readonly name: string;
  readonly from: Readonly<Partial<Record<LawField, Provenance>>>;
  /** 1.5.0: the fields whose value came from a row that flags it unverified ([] when every value is cited). */
  readonly unverified: readonly LawField[];
}

export interface ClassTableInput {
  readonly id: string;
  /** Exact semver. */
  readonly version: string;
  readonly classes: readonly SurfaceClass[];
  readonly pairs: readonly PairRule[];
  readonly byMaterial?: Readonly<Record<string, ClassId>>;
  readonly byRole?: Readonly<Record<string, ClassId>>;
}

export interface FrozenClassTable {
  readonly id: string; readonly version: string;
  readonly classes: readonly SurfaceClass[];
  readonly pairs: readonly PairRule[];
  readonly byMaterial: Readonly<Record<string, ClassId>>;
  readonly byRole: Readonly<Record<string, ClassId>>;
  /** sha256 of the table's canonical codec bytes, 16 hex digits (file:line and notes are not hashed). */
  readonly hash: string;
  readonly at: string;
  /** Packs that extended it, in order. */
  readonly packs: readonly string[];
  has(id: ClassId): boolean;
  cls(id: ClassId): ResolvedClass;
  /** The law for a class pair; with `phase`, phase rows for that phase apply (outranking static rows field by field). */
  law(a: ClassId, b: ClassId, phase?: string): ResolvedLaw;
  /** Every phase a row of this table names. */
  readonly phases: readonly string[];
  /** The class for a generated part with no label: by material, then by role. */
  classOf(part: { readonly material?: string; readonly role?: string }): ClassId | undefined;
}

export class ContactFreezeError extends Error { override name = "ContactFreezeError"; }

/* ------------------------------------------------------------------ constants */

export const CLASS_ID = /^[a-z][a-z0-9-]*(\.[a-z][a-z0-9-]*){0,3}$/;
const KINDS: readonly SurfaceKind[] = ["rigid", "compliant", "cloth", "skin", "strand"];
/** What a root class without a value gets. */
const ROOT_DEFAULTS = { thickness: 0, compress: 0, stiffness: .5, friction: { static: .5, kinetic: .4 }, priority: 50, slide: .012, halfPressure: 5000 } as const;
/** The solver's default skin (layer-solver.ts createLayerSolver skin), and cloth's. */
export const DEFAULT_SKIN = .002, CLOTH_SKIN = .0005;
/** The solver's red thresholds (layer-solver.ts redCorrection / sustainFrames): no row may loosen them. */
export const RED_DEPTH = .02, RED_SUSTAIN = 30;

/** Allowance caps by the two classes' kinds (DESIGN §2.4). The gate's tolerance is capped at the allowance cap + 6 mm
 *  (it must hold today's car.shell reading: a 2 mm allowance read at 10 mm, under the rigid 12 mm tolerance cap). */
export function allowanceCap(A: ResolvedClass, B: ResolvedClass): number {
  const k = [A.kind, B.kind].sort().join("×");
  // A compliant thing against a rigid one compresses by its own give (a cushion on a frame); anything else on a rigid
  // surface is held to 6 mm.
  if ((A.kind === "rigid" && B.kind === "compliant") || (B.kind === "rigid" && A.kind === "compliant")) return A.compress + B.compress + .004;
  if (A.kind === "rigid" || B.kind === "rigid") return .006;
  if (k === "skin×skin") return .005;
  if (A.kind === "strand" || B.kind === "strand") return .006;
  if (k === "cloth×cloth") return A.thickness + B.thickness + .003;
  if (A.kind === "compliant" || B.kind === "compliant") return A.compress + B.compress + .004;
  return A.compress + B.compress + .004;   // skin×cloth
}
export const toleranceCap = (A: ResolvedClass, B: ResolvedClass) => allowanceCap(A, B) + .006;
/**
 * The cap for phase (transient) rows: getting in or out, a thigh dragged over a bolster takes the foam toward
 * densification. 2 x the compliant side's compress + the body side's tissue + 4 mm, where a garment side's tissue is
 * its own give plus the skin under it (`skinCompress`). With no compliant side, the static cap (no transient loosening).
 * Tolerance: + 6 mm, as for the static cap.
 */
export function transientCap(A: ResolvedClass, B: ResolvedClass, skinCompress: number): number {
  const [C, O] = A.kind === "compliant" ? [A, B] : B.kind === "compliant" ? [B, A] : [undefined, undefined];
  if (!C || !O || O.kind === "compliant") return allowanceCap(A, B);
  const tissue = O.compress + (O.kind === "cloth" ? skinCompress : 0);
  return 2 * C.compress + tissue + .004;
}
/** Longest hold a held row may ask for (s): the solver's red sustain (RED_SUSTAIN frames at 60 Hz). */
export const MAX_HOLD = RED_SUSTAIN / 60;

/**
 * The behaviour of two classes when no row sets one (collision contract §1): a rigid side with no compliant side ->
 * solid; any compliant or cloth side -> soft; strand x strand -> ignore; skin x skin -> solid; strand x skin -> soft.
 */
export function deriveBehaviour(A: Pick<ResolvedClass, "kind">, B: Pick<ResolvedClass, "kind">): PairBehaviour {
  const has = (k: SurfaceKind) => A.kind === k || B.kind === k;
  if (has("rigid") && !has("compliant")) return "solid";
  if (has("compliant") || has("cloth")) return "soft";
  if (A.kind === "strand" && B.kind === "strand") return "ignore";
  if (A.kind === "skin" && B.kind === "skin") return "solid";
  return "soft";
}
const gridLen = (x: number) => Math.round(x * 1e4) / 1e4;
/** The pixel floor of a tier, m, on the 0.1 mm grid: PX_FLOOR[t] picture pixels of a REFERENCE_HEIGHT body at the
 *  tier's smallest size (mid 5.3 mm at 160 px, far 13.3 mm at the 128 px LOD). */
export function pixelFloor(tier: Tier, policy = SCREEN_TIERS): number {
  return PX_FLOOR[tier] > 0 ? gridLen(PX_FLOOR[tier] * REFERENCE_HEIGHT / tierMinPx(tier, policy)) : 0;
}

/**
 * The gate's verdict on one contact's overlap series (m per tick, `hz` ticks per second) under a law.
 *   held law (hold > 0): red when the overlap stays above the allowance for longer than `hold`, or ever exceeds the
 *     allowance by more than red.depth (2 cm: a hold never hides a 2 cm+ defect); above the tolerance otherwise: amber;
 *   other laws: red above the tolerance (as the gate reads today).
 */
export function heldVerdict(law: Pick<ContactLaw, "allowance" | "tolerance" | "hold" | "red">, depths: ArrayLike<number>, hz = 60): { red: boolean; amber: boolean; worst: number; longestAbove: number } {
  let worst = 0, run = 0, longest = 0;
  for (let i = 0; i < depths.length; i++) { const d = depths[i]!; worst = Math.max(worst, d); run = d > law.allowance ? run + 1 : 0; longest = Math.max(longest, run); }
  const longestAbove = longest / hz;
  if (!(law.hold > 0)) return { red: worst > law.tolerance, amber: false, worst, longestAbove };
  const red = longestAbove > law.hold + 1e-9 || worst - law.allowance > law.red.depth;
  return { red, amber: !red && worst > law.tolerance, worst, longestAbove };
}

/* ------------------------------------------------------------------ matching */

const segments = (id: string) => id.split(".");
const normal = (p: ClassGlob) => p.endsWith(".*") ? p.slice(0, -2) : p;
/** Does pattern p match class c (c itself or a descendant)? */
export function matches(p: ClassGlob, c: ClassId): boolean {
  const q = normal(p);
  return q === "*" || c === q || c.startsWith(q + ".");
}
/** Literal segments: "*" 0, "seat" 1, "seat.foam" and "seat.foam.*" 2. */
export const specificity = (p: ClassGlob) => normal(p) === "*" ? 0 : segments(normal(p)).length;

/* ------------------------------------------------------------------ the caller's file:line */

export function callerLine(skip: RegExp = /\/contact\/classes\.ts:/): string {
  const lines = (new Error().stack ?? "").split("\n").slice(1).map(l => l.trim());
  const ext = lines.find(l => /:\d+:\d+\)?$/.test(l) && !skip.test(l) && !/\/contact\/classes\.ts:/.test(l) && !/(^at |\()node:/.test(l));
  // Repo-relative where it can be (packages/..., packs/..., skyway/...): reports read the same on every machine.
  return ext?.replace(/^at\s+/, "").replace(/^.*\((.*)\)$/, "$1").replace(/^file:\/\//, "").replace(/:\d+$/, "").replace(/^.*?\/((?:packages|packs|skyway)\/)/, "$1") ?? "unknown";
}

/* ------------------------------------------------------------------ freeze */

const freezeDeep = <T>(o: T): T => { if (o && typeof o === "object") { for (const v of Object.values(o)) freezeDeep(v); Object.freeze(o); } return o; };
const sameValue = (a: unknown, b: unknown) => JSON.stringify(a) === JSON.stringify(b);

/** The table's hashed form: codec canonical bytes (strict grids; `at` and notes out). */
function recordOf(t: ClassTableInput) {
  const strip = <T extends object>(o: T) => Object.fromEntries(Object.entries(o).filter(([k, v]) => v !== undefined && k !== "note" && k !== "at")) as T;
  const law = (l: LawPatch) => strip({ ...l, ...(l.red ? { red: { depth: l.red.depth, sustainFrames: l.red.sustainFrames } } : {}), ...(l.tierTolerance ? { tierTolerance: strip({ ...l.tierTolerance }) } : {}) }) as never;
  return {
    id: t.id, version: t.version,
    classes: t.classes.map(c => strip({ ...c })) as never,
    pairs: t.pairs.map(p => ({ a: p.a, b: p.b, law: law(p.law), ...(p.during ? { during: [...p.during] } : {}), ...(p.unverified ? { unverified: [...p.unverified] } : {}) })),
    byMaterial: { ...(t.byMaterial ?? {}) }, byRole: { ...(t.byRole ?? {}) },
  };
}
/** The oldest codec layout that holds the table's content (old tables keep their pinned hashes as the codec grows). */
export function classTableLayout(t: ClassTableInput): (typeof CLASS_TABLE_LAYOUTS)[number] {
  const uses = (L: (typeof CLASS_TABLE_LAYOUTS)[number]) =>
    t.pairs.some(r => L.row.some(f => (r as unknown as Record<string, unknown>)[f] !== undefined) || L.law.some(f => (r.law as Record<string, unknown>)[f] !== undefined))
    || t.classes.some(c => L.cls.some(f => (c as unknown as Record<string, unknown>)[f] !== undefined));
  let i = CLASS_TABLE_LAYOUTS.length - 1;
  while (i > 0 && !uses(CLASS_TABLE_LAYOUTS[i]!)) i--;
  return CLASS_TABLE_LAYOUTS[i]!;
}
export function classTableHash(t: ClassTableInput): string {
  let bytes: Uint8Array;
  try { bytes = encode(classTableLayout(t).schema as typeof CLASS_TABLE, recordOf(t) as never); }
  catch (e) { throw new ContactFreezeError(`class table ${t.id}@${t.version}: not on the codec grid (lengths 0.1 mm, friction and shares 0.001): ${(e as Error).message}`); }
  return toHex(sha256(bytes)).slice(0, 16);
}

/** Freeze a class table: validate, resolve every class, check every class pair for ambiguity and caps, hash. */
export function defineClassTable(input: ClassTableInput, at = callerLine()): FrozenClassTable {
  return freezeTable(input, at, []);
}

/**
 * A pack's extension: it may ADD classes (under existing parents) and pair rows that mention at least one of its own
 * new classes on a side; it may not add a row about classes it doesn't own (that is a global change: DESIGN §2.1).
 */
export function extendClassTable(base: FrozenClassTable, ext: { readonly pack: string; readonly classes?: readonly SurfaceClass[]; readonly pairs?: readonly PairRule[] }, at = callerLine()): FrozenClassTable {
  const own = new Set((ext.classes ?? []).map(c => c.id));
  for (const c of ext.classes ?? []) if (base.has(c.id)) throw new ContactFreezeError(`pack ${ext.pack}: class ${c.id} already exists in ${base.id}@${base.version} (at ${at})`);
  for (const [i, r] of (ext.pairs ?? []).entries()) {
    const mine = (p: ClassGlob) => [...own].some(c => normal(p) === c || normal(p).startsWith(c + "."));
    if (!mine(r.a) && !mine(r.b)) throw new ContactFreezeError(`pack ${ext.pack}: row ${r.a}×${r.b} names none of the pack's own classes (${[...own].join(", ") || "none"}): only ${base.id} changes global rows (at ${r.at ?? `${at}#pairs[${i}]`})`);
  }
  const rowsAt = (rows: readonly PairRule[], where: string) => rows.map((r, i) => ({ ...r, at: r.at ?? `${where}#pairs[${i}]` }));
  return freezeTable({
    id: base.id, version: base.version,
    classes: [...base.classes, ...(ext.classes ?? [])],
    pairs: [...base.pairs, ...rowsAt(ext.pairs ?? [], at)],
    byMaterial: base.byMaterial, byRole: base.byRole,
  }, base.at, [...base.packs, ext.pack]);
}

function freezeTable(input: ClassTableInput, at: string, packs: readonly string[]): FrozenClassTable {
  const bad = (why: string): never => { throw new ContactFreezeError(`class table ${input.id}@${input.version}: ${why}`); };
  if (!/^\d+\.\d+\.\d+$/.test(input.version)) bad(`version must be exact semver (got "${input.version}") (at ${at})`);
  const pairs: PairRule[] = input.pairs.map((r, i) => ({ ...r, at: r.at ?? `${at}#pairs[${i}]` }));
  // Classes: ids, parents, kinds.
  const byId = new Map<string, SurfaceClass>();
  for (const c of input.classes) {
    if (!CLASS_ID.test(c.id)) bad(`class id "${c.id}" must be dotted lower-case, at most 4 segments (at ${at})`);
    if (byId.has(c.id)) bad(`class ${c.id} is defined twice (at ${at})`);
    if (c.kind !== undefined && !KINDS.includes(c.kind)) bad(`class ${c.id}: kind "${c.kind}" is not one of ${KINDS.join(", ")}`);
    byId.set(c.id, c);
  }
  const parentOf = (c: SurfaceClass) => c.parent ?? (c.id.includes(".") ? c.id.slice(0, c.id.lastIndexOf(".")) : undefined);
  for (const c of byId.values()) { const p = parentOf(c); if (p !== undefined && !byId.has(p)) bad(`class ${c.id}: parent ${p} is not defined (at ${at})`); }
  const resolved = new Map<string, ResolvedClass>();
  const resolve = (id: string, seen: string[] = []): ResolvedClass => {
    const done = resolved.get(id); if (done) return done;
    if (seen.includes(id)) bad(`class parents loop: ${[...seen, id].join(" -> ")}`);
    const c = byId.get(id)!, p = parentOf(c), up = p !== undefined ? resolve(p, [...seen, id]) : undefined;
    const kind = c.kind ?? up?.kind;
    if (!kind) bad(`root class ${id} needs a kind (at ${at})`);
    const r: ResolvedClass = {
      id, parent: p, kind: kind!, depth: up ? up.depth + 1 : 0,
      thickness: c.thickness ?? up?.thickness ?? ROOT_DEFAULTS.thickness, compress: c.compress ?? up?.compress ?? ROOT_DEFAULTS.compress,
      stiffness: c.stiffness ?? up?.stiffness ?? ROOT_DEFAULTS.stiffness, friction: c.friction ?? up?.friction ?? ROOT_DEFAULTS.friction,
      priority: c.priority ?? up?.priority ?? ROOT_DEFAULTS.priority, settle: c.settle ?? up?.settle, slide: c.slide ?? up?.slide ?? ROOT_DEFAULTS.slide,
      foam: c.foam ?? up?.foam, halfPressure: c.halfPressure ?? up?.halfPressure ?? ROOT_DEFAULTS.halfPressure,
      unverified: [...(c.unverified ?? [])],
    };
    for (const f of r.unverified) if ((c as unknown as Record<string, unknown>)[f] === undefined || ["id", "parent", "kind", "note", "unverified"].includes(f))
      bad(`class ${id}: unverified "${f}" must name one of its own value fields (at ${at})`);
    if (r.foam && r.kind !== "compliant") bad(`class ${id}: foam is for compliant classes (this one is ${r.kind}) (at ${at})`);
    if (r.foam && !(r.foam.depth > 0 && r.foam.ifd25 > 0 && r.foam.sag >= 1)) bad(`class ${id}: foam needs depth > 0, ifd25 > 0 and sag >= 1 (at ${at})`);
    if (!(r.halfPressure > 0)) bad(`class ${id}: halfPressure must be > 0 Pa (at ${at})`);
    resolved.set(id, freezeDeep(r));
    return r;
  };
  for (const id of byId.keys()) resolve(id);
  // Rows: patterns must name defined classes; red thresholds may only be stricter.
  for (const r of pairs) {
    for (const p of [r.a, r.b]) if (normal(p) !== "*" && !byId.has(normal(p))) bad(`row ${r.a}×${r.b}: no class "${normal(p)}" (at ${r.at})`);
    if (r.during && (!r.during.length || r.during.some(p => !/^[a-z][a-z0-9-]*$/.test(p)))) bad(`row ${r.a}×${r.b}: during must list phase names (got ${JSON.stringify(r.during)}) (at ${r.at})`);
    if (r.unverified) for (const f of r.unverified) if ((r.law as Record<string, unknown>)[f] === undefined)
      bad(`row ${r.a}×${r.b}: unverified "${f}" must name a law field the row sets (at ${r.at})`);
    if (r.law.behaviour !== undefined && !PAIR_BEHAVIOURS.includes(r.law.behaviour)) bad(`row ${r.a}×${r.b}: behaviour "${r.law.behaviour}" is not one of ${PAIR_BEHAVIOURS.join(", ")} (at ${r.at})`);
    if (r.law.tierTolerance && Object.keys(r.law.tierTolerance).some(k => k !== "mid" && k !== "far")) bad(`row ${r.a}×${r.b}: tierTolerance sets only mid / far (hero is the tolerance) (at ${r.at})`);
    if (r.law.ifdScale !== undefined && !(r.law.ifdScale >= .25 && r.law.ifdScale <= 4)) bad(`row ${r.a}×${r.b}: ifdScale ${r.law.ifdScale} is outside 0.25..4 (at ${r.at})`);
    if (r.law.hold !== undefined && !(r.law.hold >= 0 && r.law.hold <= MAX_HOLD + 1e-9)) bad(`row ${r.a}×${r.b}: hold ${r.law.hold} s is outside 0..${MAX_HOLD} s: a longer hold would hide a sustained defect (at ${r.at})`);
    if (r.law.red && (r.law.red.depth > RED_DEPTH || r.law.red.sustainFrames > RED_SUSTAIN))
      bad(`row ${r.a}×${r.b}: red ${r.law.red.depth * 100} cm / ${r.law.red.sustainFrames} frames is looser than ${RED_DEPTH * 100} cm / ${RED_SUSTAIN} frames: large corrections stay authoring defects (at ${r.at})`);
  }
  for (const k of Object.values({ ...(input.byMaterial ?? {}), ...(input.byRole ?? {}) })) if (!byId.has(k)) bad(`byMaterial/byRole names no class "${k}" (at ${at})`);
  const hash = classTableHash({ ...input, pairs });

  const cache = new Map<string, ResolvedLaw>();
  const phases = [...new Set(pairs.flatMap(r => r.during ?? []))].sort();
  function lawOf(a: ClassId, b: ClassId, phase?: string): ResolvedLaw {
    // A phase no row names resolves exactly as no phase (static rows only).
    if (phase !== undefined && !phases.includes(phase)) phase = undefined;
    const key = a + "|" + b + "|" + (phase ?? ""), hit = cache.get(key); if (hit) return hit;
    const A = resolved.get(a) ?? bad(`no class "${a}"`), B = resolved.get(b) ?? bad(`no class "${b}"`);
    // Candidate rows, with the side they matched on and their specificity.
    const cands: { r: PairRule; flip: boolean; s: number }[] = [];
    for (const r of pairs) {
      // A phase row applies only in its phases, and there it outranks every static row (+100 specificity).
      if (r.during && (phase === undefined || !r.during.includes(phase))) continue;
      const s = specificity(r.a) + specificity(r.b) + (r.during ? 100 : 0);
      if (matches(r.a, a) && matches(r.b, b)) cands.push({ r, flip: false, s });
      else if (matches(r.a, b) && matches(r.b, a)) cands.push({ r, flip: true, s });
    }
    const prov = (r: PairRule): Provenance => ({ layer: "global", id: `${input.id}@${input.version} ${r.a}×${r.b}${r.during ? ` during ${r.during.join("|")}` : ""}`, hash, at: r.at! });
    const from: Partial<Record<LawField, Provenance>> = {};
    const unverified: LawField[] = [];
    const pick = <F extends LawField>(f: F): ContactLaw[F] | undefined => {
      const setting = cands.filter(c => c.r.law[f] !== undefined);
      if (!setting.length) return undefined;
      const top = Math.max(...setting.map(c => c.s)), best = setting.filter(c => c.s === top);
      const value = (c: typeof best[number]) => (f === "yieldA" && c.flip ? 1 - (c.r.law.yieldA as number) : c.r.law[f]) as ContactLaw[F];
      for (const c of best.slice(1)) if (!sameValue(value(c), value(best[0]!)))
        bad(`ambiguous ${f} for ${a}×${b}: rows ${best[0]!.r.a}×${best[0]!.r.b} (at ${best[0]!.r.at}) and ${c.r.a}×${c.r.b} (at ${c.r.at}) are equally specific and disagree`);
      from[f] = prov(best[0]!.r);
      if (best[0]!.r.unverified?.includes(f)) unverified.push(f);
      return value(best[0]!);
    };
    const derived = (): Provenance => ({ layer: "derived", id: `${input.id}@${input.version} from ${a}, ${b}`, hash, at });
    const cloth = A.kind === "cloth" || A.kind === "strand" || B.kind === "cloth" || B.kind === "strand";
    const compliance = (c: ResolvedClass) => c.compress * (1 - c.stiffness);
    const or = <F extends LawField>(f: F, d: () => ContactLaw[F]): ContactLaw[F] => { const v = pick(f); if (v !== undefined) return v; from[f] = derived(); return d(); };
    // Derived lengths land on the table's 0.1 mm grid (0.01 + 0.002 is 0.012000000000000002; on the grid it is .012).
    const grid = (x: number) => Math.round(x * 1e4) / 1e4;
    const allowance = or("allowance", () => grid(A.compress + B.compress));
    const skin = or("skin", () => cloth ? CLOTH_SKIN : DEFAULT_SKIN);
    const law: ContactLaw = {
      allowance, skin,
      tolerance: or("tolerance", () => grid(allowance + skin)),
      yieldA: or("yieldA", () => A.priority < B.priority - 10 ? 1 : B.priority < A.priority - 10 ? 0 : (compliance(A) + compliance(B) > 0 ? compliance(A) / (compliance(A) + compliance(B)) : .5)),
      friction: or("friction", () => ({ static: Math.sqrt(A.friction.static * B.friction.static), kinetic: Math.sqrt(A.friction.kinetic * B.friction.kinetic) })),
      slide: or("slide", () => Math.min(A.slide, B.slide)),
      touch: or("touch", () => grid(allowance + .002)),
      settle: or("settle", () => (A.kind === "cloth" || A.kind === "strand" ? A.settle : undefined) ?? (B.kind === "cloth" || B.kind === "strand" ? B.settle : undefined)),
      red: or("red", () => ({ depth: RED_DEPTH, sustainFrames: RED_SUSTAIN })),
      hold: or("hold", () => 0),
      behaviour: or("behaviour", () => deriveBehaviour(A, B)),
      ifdScale: or("ifdScale", () => 1),
      tierTolerance: { hero: 0, mid: 0, far: 0 },
    };
    // Caps: a ROW past its cap is an error (it would hide a defect); a DERIVED value past it (two soft classes' gives
    // summed) is held to the cap.
    // A field set by a phase row is capped by the transient cap; every other field by the static cap.
    const phased = (f: LawField) => from[f]?.layer === "global" && / during /.test(from[f]!.id);
    const skinCompress = resolved.get("skin")?.compress ?? 0;
    const capA = phased("allowance") ? transientCap(A, B, skinCompress) : allowanceCap(A, B);
    const capT = phased("tolerance") ? transientCap(A, B, skinCompress) + .006 : toleranceCap(A, B);
    const eps = 1e-9;
    if (from.allowance?.layer === "derived" && law.allowance > capA) (law as { allowance: number }).allowance = grid(capA);
    if (from.tolerance?.layer === "derived" && law.tolerance > capT) (law as { tolerance: number }).tolerance = grid(capT);
    const where = phase !== undefined ? ` during ${phase}` : "";
    if (law.allowance > capA + eps) bad(`${a}×${b}${where}: allowance ${(law.allowance * 1000).toFixed(1)} mm is past the ${A.kind}×${B.kind} cap ${(capA * 1000).toFixed(1)} mm: an override or row may not hide a defect (at ${from.allowance?.at})`);
    if (law.tolerance > capT + eps) bad(`${a}×${b}${where}: tolerance ${(law.tolerance * 1000).toFixed(1)} mm is past the ${A.kind}×${B.kind} cap ${(capT * 1000).toFixed(1)} mm (at ${from.tolerance?.at})`);
    // The tier column (1.2.0): hero is the tolerance; mid / far a row's value or the pixel floor. Monotone (a coarser
    // tier never reads tighter), and an authored value may loosen at most to the larger of the tolerance cap and the
    // tier's pixel floor (an override cannot hide a defect the tier can see).
    {
      const row = pick("tierTolerance" as LawField) as unknown as { mid?: number; far?: number } | undefined;
      if (!row) from.tierTolerance = derived();
      const mid = row?.mid ?? Math.max(law.tolerance, pixelFloor("mid"));
      const far = row?.far ?? Math.max(mid, law.tolerance, pixelFloor("far"));
      for (const [t, v] of [["mid", mid], ["far", far]] as const) {
        if (v < law.tolerance - eps) bad(`${a}×${b}${where}: tierTolerance.${t} ${(v * 1000).toFixed(1)} mm is tighter than the hero tolerance ${(law.tolerance * 1000).toFixed(1)} mm (at ${from.tierTolerance?.at})`);
        const cap = Math.max(capT, law.tolerance, pixelFloor(t));
        if (v > cap + eps) bad(`${a}×${b}${where}: tierTolerance.${t} ${(v * 1000).toFixed(1)} mm is past its cap ${(cap * 1000).toFixed(1)} mm (at ${from.tierTolerance?.at})`);
      }
      if (far < mid - eps) bad(`${a}×${b}${where}: tierTolerance far ${(far * 1000).toFixed(1)} mm is tighter than mid ${(mid * 1000).toFixed(1)} mm (at ${from.tierTolerance?.at})`);
      (law as { tierTolerance: TierTolerance }).tierTolerance = { hero: law.tolerance, mid, far };
    }
    const name = from.allowance?.layer === "global" ? from.allowance.id.split(" ").slice(1).join(" ") : "derived";
    const out: ResolvedLaw = freezeDeep({ ...law, a, b, name, from, unverified: LAW_FIELDS.filter(f => unverified.includes(f)) });
    cache.set(key, out);
    return out;
  }
  // Every pair of the table's classes resolves (ambiguity and caps are freeze errors, not first-use errors).
  const ids = [...byId.keys()];
  for (let i = 0; i < ids.length; i++) for (let j = i; j < ids.length; j++) for (const ph of [undefined, ...phases]) lawOf(ids[i]!, ids[j]!, ph);

  const byMaterial = Object.freeze({ ...(input.byMaterial ?? {}) }), byRole = Object.freeze({ ...(input.byRole ?? {}) });
  return Object.freeze({
    id: input.id, version: input.version, classes: freezeDeep(input.classes.map(c => ({ ...c }))), pairs: freezeDeep(pairs), byMaterial, byRole, hash, at, packs: Object.freeze([...packs]),
    has: (id: ClassId) => byId.has(id),
    cls: (id: ClassId) => resolved.get(id) ?? bad(`no class "${id}"`),
    law: lawOf,
    phases: Object.freeze(phases),
    classOf: (p: { readonly material?: string; readonly role?: string }) => (p.material !== undefined ? byMaterial[p.material] : undefined) ?? (p.role !== undefined ? byRole[p.role] : undefined),
  });
}
