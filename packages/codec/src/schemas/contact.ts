// Contact as data: the global surface classes and the class-pair contact law table (keel/surface-classes).
// A surface class names what a surface is (skin, fabric.denim, seat.foam.bolster, rigid.panel); the table says how any
// two classes react in contact (allowance, the gate's tolerance, skin, who yields, friction, slide, touch, cloth
// settle, the red thresholds). @keel-engine/entity's contact/classes.ts freezes, resolves and hashes it.
//
// Lengths are 0.1 mm on a strict grid (an off-grid value throws: what is hashed is what was written), friction and
// shares are thousandths. Structural types only: the codec imports no engine package.

import { alt, array, dyn, enumOf, fixed, map, named, num, optional, ref, string, struct, tuple, uint, union, varuint } from "../schema.ts";
import type { Infer } from "../schema.ts";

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

export const SURFACE_CLASS = struct({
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

export const CONTACT_LAW_PATCH = struct({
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

/** A row of the class-pair table: unordered (a, b), class ids or globs ("fabric.*", "*"). */
export const PAIR_RULE = struct({ a: string(), b: string(), law: CONTACT_LAW_PATCH, during: optional(array(string())), note: optional(string()) }, { open: true });

export const CLASS_TABLE = named("keel/surface-classes", struct({
  id: string(),
  version: string(),
  classes: array(SURFACE_CLASS),
  pairs: array(PAIR_RULE),
  byMaterial: map(ref("mats"), ClassId),
  byRole: map(ref("roles"), ClassId),
}, { open: true }), { doc: "The global surface classes and the class-pair contact law table." });

export type ClassTableRecord = Infer<typeof CLASS_TABLE>;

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

/* ------------------------------------------------------------------ collision events (keel/collision-report@1) */
// The swept collision checker's output (pairing/recipes/COLLISION-CONTRACT.md §5): field order IS the serialisation
// order. Lengths on the 0.1 mm grid (the checker rounds before encoding), points at 10 µm, ticks at 120 Hz.

/** A depth or gap, m, 0.1 mm, -4..4 m. */
export const collisionLength = fixed(-4, 4, 0.0001);
/** A world point component, 10 µm, ±1 km. */
export const collisionCoord = fixed(-1000, 1000, 0.00001);
const P3 = tuple([collisionCoord, collisionCoord, collisionCoord]);
const TIER = enumOf(["hero", "mid", "far"]);
export const COLLISION_SIDE = struct({ object: string(), layer: string(), proxy: string(), covers: array(string()), class: string() });
export const COLLISION_RULE = union("kind", {
  table: struct({ table: string(), row: string(), at: string() }),
  override: struct({ id: string(), at: string() }),
  obligation: struct({ id: string(), at: string() }),
});
export const COLLISION_EVENT = named("keel/collision-event", struct({
  kind: enumOf(["tunnel", "penetration", "missed-contact", "over-compression"]),
  tier: TIER,
  pin: optional(string()),
  a: COLLISION_SIDE,
  b: COLLISION_SIDE,
  ticks: tuple([varuint(), varuint()]),
  worst: struct({ tick: varuint(), value: collisionLength, point: P3 }),
  limit: collisionLength,
  behaviour: enumOf(["solid", "soft", "ignore"]),
  rule: COLLISION_RULE,
  action: optional(struct({ id: string(), at: string() })),
  sweep: optional(struct({ from: varuint(), to: varuint(), toi: fixed(0, 1, 0.0001) })),
}), { doc: "One collision event: the pair, kind, tier, tick span, worst value, the rule it broke, the action that owns it." });
export const COLLISION_REPORT = named("keel/collision-report", struct({
  schema: string(),
  contactHash: string(),
  take: string(),
  hz: varuint(),
  tiersRun: array(TIER),
  events: array(COLLISION_EVENT),
}), { doc: "The swept collision checker's report for one take: deterministic bytes (hash = sha256 of these)." });
export type CollisionEventRecord = Infer<typeof COLLISION_EVENT>;
export type CollisionReportRecord = Infer<typeof COLLISION_REPORT>;
