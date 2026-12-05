// Contact as data: the global surface classes and the class-pair contact law table (keel/surface-classes).
// A surface class names what a surface is (skin, fabric.denim, seat.foam.bolster, rigid.panel); the table says how any
// two classes react in contact (allowance, the gate's tolerance, skin, who yields, friction, slide, touch, cloth
// settle, the red thresholds). @keel-engine/entity's contact/classes.ts freezes, resolves and hashes it.
//
// Lengths are 0.1 mm on a strict grid (an off-grid value throws: what is hashed is what was written), friction and
// shares are thousandths. Structural types only: the codec imports no engine package.

import { array, enumOf, fixed, map, named, optional, ref, string, struct, uint, varuint } from "../schema.ts";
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
}, { open: true });

/** A row of the class-pair table: unordered (a, b), class ids or globs ("fabric.*", "*"). */
export const PAIR_RULE = struct({ a: string(), b: string(), law: CONTACT_LAW_PATCH, note: optional(string()) }, { open: true });

export const CLASS_TABLE = named("keel/surface-classes", struct({
  id: string(),
  version: string(),
  classes: array(SURFACE_CLASS),
  pairs: array(PAIR_RULE),
  byMaterial: map(ref("mats"), ClassId),
  byRole: map(ref("roles"), ClassId),
}, { open: true }), { doc: "The global surface classes and the class-pair contact law table." });

export type ClassTableRecord = Infer<typeof CLASS_TABLE>;
