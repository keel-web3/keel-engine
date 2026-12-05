// Contact as data: the global surface classes and the class-pair contact law table (keel/surface-classes).
// A surface class names what a surface is (skin, fabric.denim, seat.foam.bolster, rigid.panel); the table says how any
// two classes react in contact (allowance, the gate's tolerance, skin, who yields, friction, slide, touch, cloth
// settle, the red thresholds). @keel-engine/entity's contact/classes.ts freezes, resolves and hashes it.
//
// Lengths are 0.1 mm on a strict grid (an off-grid value throws: what is hashed is what was written), friction and
// shares are thousandths. Structural types only: the codec imports no engine package.

import { alt, array, dyn, enumOf, extend, fixed, map, named, nullable, num, optional, ref, string, struct, tuple, uint, union, varuint } from "../schema.ts";
import type { Infer } from "../schema.ts";
type AnyStruct = ReturnType<typeof struct>;

/** 0..0.5 m to 0.1 mm, strict: allowances, skins, thickness, tolerances. */
export const contactLength = fixed(0, 0.5, 0.0001, { off: "strict" });
/** Friction coefficients, 0..2 in thousandths, strict. */
export const contactMu = fixed(0, 2, 0.001, { off: "strict" });
/** A share 0..1 in thousandths, strict (stiffness, yield). */
export const contactShare = fixed(0, 1, 0.001, { off: "strict" });

const ClassId = ref("classes");
const Friction = struct({ static: contactMu, kinetic: contactMu });

export const CLOTH_SETTLE = struct({
  mode: enumOf(["drape", "pin", "slide", "float"]),
  /** Tangential speed below which a resting point sticks (m/s, mm/s grid). */
  stickBelow: fixed(0, 2, 0.001, { off: "strict" }),
  rest: contactLength,
});

/** A surface class as of 1.0.0 .. 1.2.0 (frozen: the old table layouts hold it). */
const SURFACE_CLASS_1_0 = struct({
  id: ClassId,
  parent: optional(ClassId),
  kind: optional(enumOf(["rigid", "compliant", "cloth", "skin", "strand"], { other: true })),
  thickness: optional(contactLength),
  compress: optional(contactLength),
  stiffness: optional(contactShare),
  friction: optional(Friction),
  priority: optional(uint(8)),
  settle: optional(CLOTH_SETTLE),
  slide: optional(contactLength),
  note: optional(string()),
}, { open: true });
/** 1.3.0 (P4 sit): foam load curves and tissue pressure, so a seat compresses by load. */
const SURFACE_CLASS_1_3 = extend(SURFACE_CLASS_1_0, {
  /** Foam: its thickness over the frame (m), IFD at 25 % (N, ASTM D3574 on the 323 cm² indenter), and the sag factor
   *  IFD65 / IFD25. */
  foam: optional(struct({ depth: contactLength, ifd25: fixed(0, 2000, 1, { off: "strict" }), sag: fixed(1, 8, 0.01, { off: "strict" }) })),
  /** Soft tissue / padding: the pressure (Pa) at which half of `compress` is taken up. */
  halfPressure: optional(fixed(0, 500000, 100, { off: "strict" })),
});
/** 1.4.0 (seated tissue rows): the fields of a class whose value is not yet verified against a cited source (amber). */
export const SURFACE_CLASS = extend(SURFACE_CLASS_1_3, {
  unverified: optional(array(string())),
});

/** The law patch as of keel/surface-classes 1.1.0. Later fields are extension groups (extend()), so a table that does
 *  not use them encodes to exactly its 1.1.0 bytes: old pinned tables keep their hashes (SYSTEM §1). */
const CONTACT_LAW_PATCH_1_1 = struct({
  allowance: optional(contactLength),
  tolerance: optional(contactLength),
  skin: optional(contactLength),
  yieldA: optional(contactShare),
  friction: optional(Friction),
  slide: optional(contactLength),
  touch: optional(contactLength),
  settle: optional(CLOTH_SETTLE),
  red: optional(struct({ depth: contactLength, sustainFrames: varuint() })),
  /** Held rows: red only when the overlap stays above the allowance longer than this, s (at most 0.5 s). */
  hold: optional(fixed(0, .5, .001, { off: "strict" })),
}, { open: true });
const CONTACT_LAW_PATCH_1_2 = extend(CONTACT_LAW_PATCH_1_1, {
  /** 1.2.0 (collision contract): solid / soft / ignore. */
  behaviour: optional(enumOf(["solid", "soft", "ignore"])),
  /** 1.2.0: the per-tier tolerance column (hero is the tolerance; a row sets mid / far). */
  tierTolerance: optional(struct({ mid: optional(contactLength), far: optional(contactLength) })),
});
export const CONTACT_LAW_PATCH = extend(CONTACT_LAW_PATCH_1_2, {
  /** 1.3.0 (P4 sit): scales the compliant side's IFD for this pair (a named override makes one car's seat firmer). */
  ifdScale: optional(fixed(0.25, 4, 0.01, { off: "strict" })),
});

/** A row of the class-pair table: unordered (a, b), class ids or globs ("fabric.*", "*"). */
const PAIR_RULE_1_1 = struct({ a: string(), b: string(), law: CONTACT_LAW_PATCH, during: optional(array(string())), note: optional(string()) }, { open: true });
/** 1.5.0 (strands on layered clothing): a row's law fields whose value is not yet verified against a cited source. */
export const PAIR_RULE = extend(PAIR_RULE_1_1, { unverified: optional(array(string())) });

const classTable = (cls: AnyStruct, pair: AnyStruct = PAIR_RULE) => named("keel/surface-classes", struct({
  id: string(),
  version: string(),
  classes: array(cls),
  pairs: array(pair),
  byMaterial: map(ref("mats"), ClassId),
  byRole: map(ref("roles"), ClassId),
}, { open: true }), { doc: "The global surface classes and the class-pair contact law table." });
export const CLASS_TABLE_1_3 = classTable(SURFACE_CLASS_1_3, PAIR_RULE_1_1);
export const CLASS_TABLE_1_4 = classTable(SURFACE_CLASS, PAIR_RULE_1_1);
export const CLASS_TABLE = classTable(SURFACE_CLASS);

export type ClassTableRecord = Infer<typeof CLASS_TABLE>;

/*
 * The table's earlier layouts, frozen exactly as they shipped. A hash is over a document's bytes, and the bytes carry
 * the schema's short id, so a table is hashed in the OLDEST layout that holds its content: a 1.0.0 or 1.1.0 table
 * keeps the hash it was pinned with when the codec grows (SYSTEM §1, old recipes keep rendering the same).
 *   1.0.0 (P1)   laws without hold, rows without during
 *   1.1.0        + hold, + during (the bolster law)
 *   1.2.0        + behaviour, + tierTolerance (the collision contract)
 *   1.3.0        + class foam / halfPressure, + law ifdScale (P4 sit)
 *   1.4.0        + class unverified (seated tissue rows skin.glute / skin.thigh)
 *   1.5.0        + row unverified (strands on layered clothing: the strand x fabric friction rows): CLASS_TABLE
 * Never edit these; add a layout instead.
 */
const LAW_1_0 = struct({
  allowance: optional(contactLength), tolerance: optional(contactLength), skin: optional(contactLength), yieldA: optional(contactShare),
  friction: optional(Friction), slide: optional(contactLength), touch: optional(contactLength), settle: optional(CLOTH_SETTLE),
  red: optional(struct({ depth: contactLength, sustainFrames: varuint() })),
}, { open: true });
const tableLayout = (pair: AnyStruct) => named("keel/surface-classes", struct({
  id: string(), version: string(), classes: array(SURFACE_CLASS_1_0), pairs: array(pair),
  byMaterial: map(ref("mats"), ClassId), byRole: map(ref("roles"), ClassId),
}, { open: true }), { doc: "The global surface classes and the class-pair contact law table." });
export const CLASS_TABLE_1_0 = tableLayout(struct({ a: string(), b: string(), law: LAW_1_0, note: optional(string()) }, { open: true }));
export const CLASS_TABLE_1_1 = tableLayout(struct({ a: string(), b: string(), law: CONTACT_LAW_PATCH_1_1, during: optional(array(string())), note: optional(string()) }, { open: true }));
export const CLASS_TABLE_1_2 = tableLayout(struct({ a: string(), b: string(), law: CONTACT_LAW_PATCH_1_2, during: optional(array(string())), note: optional(string()) }, { open: true }));
/** Layouts oldest first, with the law / row fields each one added. */
export const CLASS_TABLE_LAYOUTS = [
  { version: "1.0.0", schema: CLASS_TABLE_1_0, law: [] as readonly string[], row: [] as readonly string[], cls: [] as readonly string[] },
  { version: "1.1.0", schema: CLASS_TABLE_1_1, law: ["hold"], row: ["during"], cls: [] },
  { version: "1.2.0", schema: CLASS_TABLE_1_2, law: ["behaviour", "tierTolerance"], row: [], cls: [] },
  { version: "1.3.0", schema: CLASS_TABLE_1_3, law: ["ifdScale"], row: [], cls: ["foam", "halfPressure"] },
  { version: "1.4.0", schema: CLASS_TABLE_1_4, law: [], row: [], cls: ["unverified"] },
  { version: "1.5.0", schema: CLASS_TABLE, law: [], row: ["unverified"], cls: [] },
] as const;

/* ------------------------------------------------------------------ object types: typed anchors, classed layers (P2) */

/** A position or size in an object's own frame at 10 µm (the boundary-set hash's precision), within ±100 m. */
export const contactCoord = fixed(-100, 100, 0.00001);
/** A direction component at 10 µm. */
export const contactDir = fixed(-1, 1, 0.00001);
const C3 = tuple([contactCoord, contactCoord, contactCoord]);
const D3 = tuple([contactDir, contactDir, contactDir]);

/** A boundary primitive (layer-solver.ts Prim). */
export const CONTACT_PRIM = union("kind", {
  plane: struct({ normal: D3, offset: contactCoord, halfExtent: optional(tuple([contactCoord, contactCoord])), origin: optional(C3), tangent: optional(D3) }),
  sphere: struct({ center: C3, radius: contactCoord }),
  capsule: struct({ a: C3, b: C3, radius: contactCoord }),
  box: struct({ center: C3, axes: tuple([D3, D3, D3]), half: C3, round: optional(contactCoord) }),
}, { capacity: 8 });

export const ANCHOR_KINDS = ["seat", "top", "grab", "panel", "stand", "hang", "rest", "hpoint", "heel", "view", "range", "anchor"] as const;
/** How an anchor was derived: an op over the type's own triangles, its selector and numeric params. */
export const DERIVE_SPEC = struct({ op: string(), from: optional(string()), params: optional(map(string(), num())) }, { open: true });
/** A typed anchor; a legacy anchor is a bare point ([x, y, z] == kind "anchor"). */
export const TYPED_ANCHOR = alt([C3, struct({
  kind: enumOf(ANCHOR_KINDS, { other: true }),
  pos: C3, normal: optional(D3), axis: optional(D3), extent: optional(tuple([contactCoord, contactCoord])),
  class: optional(ClassId), derive: optional(DERIVE_SPEC),
}, { open: true })]);

export const CLASSED_LAYER = struct({ id: ref("layers"), class: ClassId, prim: CONTACT_PRIM, allowance: optional(contactLength), note: optional(string()) }, { open: true });

/** One object type's contact declaration: labels, its boundary recipe, typed anchors, recipes, body proxies. */
export const CONTACT_TYPE = named("keel/contact-type", struct({
  type: string(),
  version: varuint(),
  labels: array(struct({ select: string(), class: ClassId })),
  boundary: union("kind", {
    authored: struct({ layers: array(CLASSED_LAYER) }),
    derived: struct({ deriver: string(), params: dyn() }),
  }),
  anchors: map(ref("anchors"), TYPED_ANCHOR, { order: "kept" }),
  recipes: array(ref("recipes")),
  proxies: optional(array(struct({ id: ref("proxies"), from: string(), to: string(), radius: contactCoord, class: ClassId }))),
  source: string(),
}, { open: true }), { doc: "One object type's contact declaration: surface labels, boundary recipe, typed anchors, recipes." });

/** A resolved instance (a type at a seed / on its mesh): its classed layers and anchors, for the instance hash. */
export const CONTACT_INSTANCE = named("keel/contact-instance", struct({
  type: string(), version: varuint(), typeHash: string(), seed: optional(string()),
  layers: array(CLASSED_LAYER),
  anchors: map(ref("anchors"), TYPED_ANCHOR, { order: "kept" }),
}, { open: true }), { doc: "A resolved contact type instance: classed layers and typed anchors (its Hs)." });

export type ContactTypeRecord = Infer<typeof CONTACT_TYPE>;
export type ContactInstanceRecord = Infer<typeof CONTACT_INSTANCE>;

/* ------------------------------------------------------------------ the collision contract (1.2.0, approved 2026-12-05) */
// pairing/recipes/COLLISION-CONTRACT.md: tiers, pins, overrides, proxy chains, the compiled world's hash (Hc), and the
// checker's events and report. Field order in every struct below IS the serialisation order.

export const COLLISION_TIER = enumOf(["hero", "mid", "far"]);
const PairSel = struct({ a: string(), b: string() });

/** A collision proxy's shape (bone-relative positions at 10 µm). */
export const PROXY_SHAPE = union("kind", {
  sphere: struct({ bone: string(), center: C3, radius: contactCoord }),
  capsule: struct({ a: struct({ bone: string(), at: C3 }), b: struct({ bone: string(), at: C3 }), radius: contactCoord }),
  box: struct({ bone: string(), center: C3, half: C3, round: optional(contactCoord) }),
  sdf: struct({ region: string(), bones: array(string()) }),
  footprint: struct({ bone: string(), polygon: array(tuple([contactCoord, contactCoord])) }),
  layer: struct({ layer: string() }),
}, { capacity: 8 });
const COLLISION_PROXY_1 = struct({
  id: string(), layer: string(), class: string(), shape: PROXY_SHAPE,
  covers: optional(array(string())), rigidGroup: optional(string()),
});
/** @2 (strands on layered clothing): a worn proxy's garment stack layer and the body regions it covers. */
export const COLLISION_PROXY = struct({
  id: string(), layer: string(), class: string(), shape: PROXY_SHAPE,
  covers: optional(array(string())), rigidGroup: optional(string()),
  garment: optional(struct({ layer: string(), regions: array(string()) })),
});
const proxyChain = (proxy: AnyStruct, stack: boolean) => named("keel/collision-proxies", struct({
  hero: array(proxy), mid: array(proxy), far: array(proxy),
  dropped: optional(map(string(), string())),
  ...(stack ? { stack: optional(array(string())) } : {}),
}), { doc: "A type's collision proxies per tier (hero / mid / far) and the hero proxies dropped at coarser tiers." });
/**
 * One object type's proxy chain (ContactType.collision): a proxy set per tier, and the hero proxies dropped coarser.
 * Layouts oldest first; a chain encodes in the oldest that holds it, so chains with no garment keep their @1 bytes
 * (and every Hs / Hc built on them). Never edit a layout; add one.
 *   @1  proxies (collision contract)
 *   @2  + proxy garment { layer, regions }, + chain stack (the garment stack, lowest first; default GARMENT_LAYERS)
 */
export const PROXY_CHAIN_1 = proxyChain(COLLISION_PROXY_1, false);
export const PROXY_CHAIN = proxyChain(COLLISION_PROXY, true);
export const PROXY_CHAIN_LAYOUTS = [
  { version: 1, schema: PROXY_CHAIN_1, fields: [] as readonly string[] },
  { version: 2, schema: PROXY_CHAIN, fields: ["garment", "stack"] },
] as const;

/** A tier pin: named recipe data forcing, flooring or capping a tier. */
export const TIER_PIN = struct({
  id: string(), mode: enumOf(["force", "floor", "cap"]), tier: COLLISION_TIER,
  scope: union("kind", {
    object: struct({ object: string() }),
    pair: struct({ a: string(), b: string() }),
    action: struct({ action: string(), pair: optional(PairSel) }),
    shot: struct({ shot: string(), pair: optional(PairSel) }),
  }),
  during: optional(array(string())), reason: string(),
});
/** A named, logged override of the class-pair law for one type or one combo of types. */
export const CONTACT_OVERRIDE = struct({
  id: string(),
  scope: union("kind", { type: struct({ type: string() }), combo: struct({ types: tuple([string(), string()]) }) }),
  a: string(), b: string(), law: CONTACT_LAW_PATCH, during: optional(array(string())), reason: string(),
});
/** A tuck (strands on layered clothing): strands that lie under a garment stack layer, at some or all regions. */
export const CONTACT_TUCK = struct({ id: string(), strands: string(), under: string(), regions: optional(array(string())) });
const contactWorld = (tucks: boolean) => named("keel/contact-world", struct({
  table: string(), tableHash: string(),
  objects: array(struct({ object: string(), hash: string(), proxies: optional(string()) })),
  overrides: array(CONTACT_OVERRIDE), pins: array(TIER_PIN),
  policy: struct({ heroPx: varuint(), midPx: varuint(), farPx: varuint(), lodToTier: array(COLLISION_TIER) }),
  ...(tucks ? { tucks: optional(array(CONTACT_TUCK)) } : {}),
}), { doc: "The compiled contact world's identity (Hc): table + instances + overrides + pins + tier policy." });
/**
 * What Hc hashes: the table, every object's instance hash, the overrides and the pins (file:line never). Layouts
 * oldest first (a world with no tucks keeps its @1 Hc):
 *   @1  table, objects, overrides, pins, policy
 *   @2  + tucks (the recipe's hair.tuck, always active)
 */
export const CONTACT_WORLD_1 = contactWorld(false);
export const CONTACT_WORLD = contactWorld(true);
export const CONTACT_WORLD_LAYOUTS = [
  { version: 1, schema: CONTACT_WORLD_1, fields: [] as readonly string[] },
  { version: 2, schema: CONTACT_WORLD, fields: ["tucks"] },
] as const;

/** A signed length on the 0.1 mm grid (depths, gaps, limits), ±10 m. */
export const collisionLength = fixed(-10, 10, 0.0001);
export const EVENT_SIDE = struct({ object: string(), layer: string(), proxy: string(), covers: array(string()), class: string() });
/**
 * Event / report layouts, oldest first. A report encodes in the oldest layout that holds its events, so reports with
 * no `awaiting-dent` event keep their @1 bytes and hashes. Never edit a layout; add one.
 *   @1  tunnel, penetration, over-compression, missed-contact (collision contract, 6315c7d6)
 *   @2  + awaiting-dent: soft-pair sink within the sit solve's solved sink, before the cushion dent is live (amber)
 *   @3  + also: the secondary rule of a merged event (one event per cause: an obligation broken past its solved sink
 *       that also breaks its pair's table / override rule names the obligation as `rule` and the pair's as `also`)
 *   @4  + unverified: the law fields the event's verdict reads that the table flags unverified (amber, the list is
 *       the source note; sorted in LAW_FIELDS order)
 *   @5  + unverifiedClass: the unverified class fields behind the event's bound (an obligation's gapSource: the sit
 *       solve's sink read skin.glute halfPressure ...), sorted by class then field
 */
const COLLISION_RULE = union("kind", {
  table: struct({ table: string(), row: string(), at: string() }),
  override: struct({ id: string(), at: string() }),
  obligation: struct({ id: string(), at: string() }),
});
const eventLayout = (kinds: readonly string[], also = false, unverified = false, unverifiedClass = false) => struct({
  kind: enumOf(kinds as string[]),
  tier: COLLISION_TIER,
  pin: optional(string()),
  a: EVENT_SIDE, b: EVENT_SIDE,
  ticks: tuple([varuint(), varuint()]),
  worst: struct({ tick: varuint(), value: collisionLength, point: C3 }),
  limit: collisionLength,
  behaviour: enumOf(["solid", "soft", "ignore"]),
  rule: COLLISION_RULE,
  ...(also ? { also: optional(COLLISION_RULE) } : {}),
  ...(unverified ? { unverified: optional(array(string())) } : {}),
  ...(unverifiedClass ? { unverifiedClass: optional(array(struct({ class: string(), field: string() }))) } : {}),
  action: nullable(struct({ id: string(), at: string() })),
  sweep: optional(struct({ from: varuint(), to: varuint(), toi: fixed(0, 1, 0.0001) })),
});
const reportLayout = (event: AnyStruct) => named("keel/collision-report", struct({
  contactHash: string(), take: string(), hz: varuint(), tiersRun: array(COLLISION_TIER), events: array(event),
}), { doc: "A collision checker report: Hc, the take, the tiers run, and the sorted events." });
const EVENT_KINDS_1 = ["tunnel", "penetration", "over-compression", "missed-contact"] as const;
export const COLLISION_EVENT_1 = eventLayout(EVENT_KINDS_1);
export const COLLISION_EVENT_2 = eventLayout([...EVENT_KINDS_1, "awaiting-dent"]);
export const COLLISION_EVENT_3 = eventLayout([...EVENT_KINDS_1, "awaiting-dent"], true);
export const COLLISION_EVENT_4 = eventLayout([...EVENT_KINDS_1, "awaiting-dent"], true, true);
export const COLLISION_EVENT = eventLayout([...EVENT_KINDS_1, "awaiting-dent"], true, true, true);
export const COLLISION_REPORT_1 = reportLayout(COLLISION_EVENT_1);
export const COLLISION_REPORT_2 = reportLayout(COLLISION_EVENT_2);
export const COLLISION_REPORT_3 = reportLayout(COLLISION_EVENT_3);
export const COLLISION_REPORT_4 = reportLayout(COLLISION_EVENT_4);
/** The checker's report: deterministic bytes (events sorted; hash over everything else). */
export const COLLISION_REPORT = reportLayout(COLLISION_EVENT);
/** Oldest first: what each layout added (event kinds, event fields). */
export const COLLISION_REPORT_LAYOUTS = [
  { version: 1, schema: COLLISION_REPORT_1, kinds: [] as readonly string[], fields: [] as readonly string[] },
  { version: 2, schema: COLLISION_REPORT_2, kinds: ["awaiting-dent"], fields: [] },
  { version: 3, schema: COLLISION_REPORT_3, kinds: [], fields: ["also"] },
  { version: 4, schema: COLLISION_REPORT_4, kinds: [], fields: ["unverified"] },
  { version: 5, schema: COLLISION_REPORT, kinds: [], fields: ["unverifiedClass"] },
] as const;
export type CollisionEventRecord = Infer<typeof COLLISION_EVENT>;
export type CollisionReportRecord = Infer<typeof COLLISION_REPORT>;

/* ------------------------------------------------------------------ P4 sit: the body the sit solve reads (S1) */

const sitLen = fixed(0, 3, 0.00001);
const sitArea = fixed(0, 1, 0.000001);
/** A sitting body: mass and the segment / patch geometry the sit solve reads (a bucket's or a person's). Hashed for the
 *  sit cache key. Lengths at 10 µm, areas at 1 mm², mass at 10 g. */
const sitBody = (tissue: boolean) => named("keel/sit-body", struct({
  id: string(), layer: string(), sex: enumOf(["female", "male"]),
  mass: fixed(0, 400, 0.01), massSource: string(),
  hipHalfWidth: sitLen,
  ischial: struct({ below: sitLen, behind: sitLen, halfWidth: sitLen, radius: sitLen, area: sitArea, class: string() }),
  thigh: struct({ length: sitLen, radius: sitLen, radiusKnee: sitLen, area: sitArea, class: string() }),
  shank: struct({ length: sitLen }),
  sacrum: struct({ above: sitLen, behind: sitLen, area: sitArea, class: string() }),
  trunk: struct({ length: sitLen, comAbove: sitLen, scapulaAt: fixed(0, 1, 0.001), scapulaBehind: sitLen, scapulaHalfWidth: sitLen, area: sitArea, class: string() }),
  segmentsSource: string(),
  /** @2: the tissue class under each region's garment (skin.glute under the ischia, skin.thigh under the thighs). */
  ...(tissue ? { tissue: struct({ ischial: string(), thigh: string(), sacrum: string(), trunk: string() }) } : {}),
}, { open: true }), { doc: "A sitting body for the sit solve: mass, patches and segments." });
/** keel/sit-body @1 (05aaf55d), frozen: a body with no per-region tissue classes keeps its hash. */
export const SIT_BODY_1 = sitBody(false);
export const SIT_BODY = sitBody(true);
