// keel.character@1 held props: the things a character holds in a hand (accessories.prop), as data. Each entry is the
// prop's shape parameters and its grip spec: where the hand closes on it (the handle as a capsule in prop space), how
// (a power grip: the handle across the palm on the knuckle line, the fingers wrapped round it, the thumb over the index)
// and the pose it is shown in (the prop's axis aimed, held beside the face at a gap). A renderer builds the mesh from the
// shape and seats it in the hand's grip frame: the prop is parented to the hand, its handle capsule where the grip solve
// put it, so it moves with the hand and the fingers close on its surface. The shared grip (the wheel grip's
// contact-gated per-joint curl) is the renderer's; this file only says what is gripped.
//
// Append-only: ids and their numbers are pinned in tokens (custom-character pins accessories.prop.kind / .variant).

export type GripKind = "power";

/** A handle as a capsule in prop space (m): the prop's origin is the grip's centre, +y along the handle toward the
 *  working end, +z toward the spine (a blade's edge at -z: the palm side, toward the fingertips in a power grip). */
export interface GripSpec {
  kind: GripKind;
  /** the capsule's radius and half length, at scale 1 (the handle's mean section; an oval handle's mean radius) */
  radius: number;
  halfLen: number;
  /** where the hand sits along the handle (m from its centre, + toward the working end; 0 centred) */
  along: number;
}

/** The pose a held prop is shown in: its axis aimed `up` (driver space), beside the face at a clearance (m). */
export interface HeldPose {
  aim: [number, number, number];
  clearance: [number, number];
}

export interface KnifeShape {
  /** blade length, width at the heel and toward the tip, the tip's taper (0 none .. 1), rounded tip, serrations */
  L: number; w0: number; w1: number; tip: number; round?: boolean;
  serr?: { pitch: number; depth: number };
  curve: number;
  /** the handle's length (m) */
  handle: number;
}

export interface HeldProp {
  id: string;
  kind: "knife";
  variant: string;
  shape: KnifeShape;
  grip: GripSpec;
  pose: HeldPose;
  /** materials: the working part's finish and the handle's */
  finish: { blade: "stainless"; handle: "polymer" | "wood" };
}

// (the hand toward the bolster: the handle's centre 1.8 cm past the hand's middle toward the butt)
const KNIFE_GRIP = (handle: number): GripSpec => ({ kind: "power", radius: 0.0118, halfLen: handle * 0.5, along: -0.018 });
const BESIDE_CHEEK: HeldPose = { aim: [0.05, 1, -0.05], clearance: [0.03, 0.06] };

/** The registry: accessories.prop/knife-<variant>. A new prop is appended here and as a recipe in the catalogue (its
 *  randomPick and attribute-set registration decide whether a random mint can roll it). */
export const HELD_PROPS: readonly HeldProp[] = [
  { id: "knife-bread", kind: "knife", variant: "bread", finish: { blade: "stainless", handle: "polymer" }, pose: BESIDE_CHEEK,
    shape: { L: 0.26, w0: 0.036, w1: 0.033, tip: 0, round: true, serr: { pitch: 0.011, depth: 0.0032 }, curve: 0, handle: 0.125 }, grip: KNIFE_GRIP(0.125) },
  { id: "knife-doner", kind: "knife", variant: "doner", finish: { blade: "stainless", handle: "polymer" }, pose: BESIDE_CHEEK,
    shape: { L: 0.36, w0: 0.036, w1: 0.03, tip: 0.6, curve: 0.012, handle: 0.13 }, grip: KNIFE_GRIP(0.13) },
  { id: "knife-cleaver", kind: "knife", variant: "cleaver", finish: { blade: "stainless", handle: "wood" }, pose: BESIDE_CHEEK,
    shape: { L: 0.19, w0: 0.085, w1: 0.09, tip: 0.05, curve: 0, handle: 0.12 }, grip: KNIFE_GRIP(0.12) },
  { id: "knife-chef", kind: "knife", variant: "chef", finish: { blade: "stainless", handle: "polymer" }, pose: BESIDE_CHEEK,
    shape: { L: 0.22, w0: 0.048, w1: 0.004, tip: 0, curve: 0.01, handle: 0.12 }, grip: KNIFE_GRIP(0.12) },
];

export function heldProp(kind: string, variant: string): HeldProp | null {
  return HELD_PROPS.find((p) => p.kind === kind && p.variant === variant) ?? null;
}

/** The grip at a scale: the capsule the hand closes on (m). */
export function gripAt(p: HeldProp, scale: number): { radius: number; halfLen: number; along: number } {
  return { radius: p.grip.radius * scale, halfLen: p.grip.halfLen * scale, along: p.grip.along * scale };
}
