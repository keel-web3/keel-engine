// Actions on sockets: a body socket (hand.L/R, foot.L/R) meets an object's socket.
//
// Nothing new to declare. An object already says where it can be held, sat on or stood on: @keel-engine/object sockets
// of kind "grab", "seat", "top", "anchor" (pos, normal, extent). A body already says where it holds things: the
// humanoid contract's hand sockets (bodies.ts: the palm's centre, palm out -y, "a held thing's grip runs along the
// socket's x"). An ACTION is the verb between them: which body socket goes to which kind of object socket, the frame it
// solves to, its timing, its contact rules and its tolerances. The same `grip` therefore works on a steering wheel, a
// door handle, a test rod or a gun grip; only the socket differs.
//
// Each object (or object type, or generated seed) may override an action's defaults for one of its sockets: an offset
// in the socket's frame, a roll about its axis, a finger curl, an approach, the timing. Overrides layer over the default
// (`layer`), and are stored with the object's declaration (a car's in the project that makes the car).
//
// PANELS (press, type): a screen, keypad or touch panel is a socket of kind "panel": `pos` its centre, `normal` out of the
// glass toward the user, `axis` the panel's horizontal (screen right), `extent` its half width and height. `press` puts
// one fingertip on it (reach, a tap, hold, lift away); `type` puts both hands over it and taps alternately at a
// cadence, the way a person works a console. Both read the same socket, so a terminal, a kiosk or a wall panel needs
// only the socket declared on its OBJECT (never on the scene).
//
// After the body is posed, `actionResidual` measures what was actually achieved against the socket: how far the palm
// (or sole) is from the frame, how far it is turned, how deep any fingertip is in the object, how far the tips are off
// it. Out of tolerance it says so in one line, with the override that would close the gap:
//   NEEDS OVERRIDE wedge.wheel grip.right: palm 2.3 cm off frame, fingers 4 mm into rim; suggest offset [..], curl +0.15
// within tolerance: "default OK" (or "override OK").
//
//   const grip = trigger("grip", { side: "right", socket: wheelRight, override: CAR.wheel["grip.right"] });
//   const { frame, weight } = grip.at(t);              // drive the hand's IK toward frame by weight
//   const r = actionResidual("grip", socket, override, { palm, tips }, surface);  // after posing
//   if (!r.ok) console.log(r.line);

import { dacos, dcos, dexp, dhypot, dsin } from "@keel-engine/core";

export type V3 = readonly [number, number, number];
/** A socket frame: origin and its axes (columns x, y, z) in the same space as the posed body. */
export interface ActionFrame { readonly p: V3; readonly x: V3; readonly y: V3; readonly z: V3 }

/** An object's socket as @keel-engine/object declares it (kind, pos, normal, extent), plus the axis a grab runs along. */
export interface ActionSocket {
  /** "<object>.<socket>" for reports ("wedge.wheel grip.right"). */
  readonly name: string;
  readonly kind: "grab" | "seat" | "top" | "anchor" | "panel" | (string & {});
  readonly pos: V3;
  /** Out of the object's surface, toward where the palm / sole / hips go (unit). */
  readonly normal: V3;
  /** grab: the bar's direction, which the hand's x lies along (unit). Others: the facing (+z). */
  readonly axis: V3;
  /** grab: [half length, radius of the bar]; seat/top: half extents [x, z]; panel: half [width, height]. */
  readonly extent?: readonly [number, number];
}

/** The hand's orientation and contact distance as it holds a socket. A
 * palm may point across a bar, along a handle, or diagonally across a case.
 */
export interface GripPattern {
  /** Wrist-to-fingers direction in the socket frame. The palm faces -y. */
  readonly palmForward: V3;
  /** Distance from the surface to the palm origin, in metres. */
  readonly standoff?: number;
}

/** Per-object adjustments, all optional, all in the socket's own frame (x = axis, y = normal, z = x × y). */
export interface ActionOverride {
  readonly offset?: V3;
  /** Roll of the palm about the socket's axis (rad). */
  readonly roll?: number;
  /** Extra finger curl over the action's default (rad per joint). */
  readonly curl?: number;
  readonly gripPattern?: GripPattern;
  /** Approach direction override (socket frame, unit). */
  readonly approach?: V3;
  readonly timing?: Partial<ActionTiming>;
  /** Why it exists (shown in reports). */
  readonly note?: string;
}

/** Fractions of the action's duration: reach to `contact`, hold until `release`, let go by 1. */
export interface ActionTiming { readonly duration: number; readonly contact: number; readonly release: number }
export interface ActionTolerance { readonly frame: number; readonly angle: number; readonly penetration: number; readonly gap: number }

export interface ActionDef {
  readonly name: string;
  readonly part: "hand" | "foot" | "hips" | "head";
  /** Object socket kinds it accepts. */
  readonly accepts: readonly string[];
  /** Where the body socket sits from the object socket along its normal: the palm's thickness, the sole, the seat. */
  readonly standoff: number;
  readonly curl: number;
  readonly timing: ActionTiming;
  readonly tolerance: ActionTolerance;
  /** contact-layers rules (parseContactRule grammar), `{part}` and `{object}` filled in at bind. */
  readonly rules: readonly string[];
  /** Panel verbs: how far the fingertip dips into the tap (m), and how many taps a second (0: one tap in the hold). */
  readonly travel?: number;
  readonly cadence?: number;
  /** Panel verb with both hands: their distance apart along the panel's axis (m). */
  readonly spread?: number;
}

const T = (duration: number, contact: number, release: number): ActionTiming => ({ duration, contact, release });
const TOL: ActionTolerance = { frame: .015, angle: .35, penetration: .004, gap: .012 };

/** The verbs. A new one is data; a new object never needs code. */
export const ACTIONS: Readonly<Record<string, ActionDef>> = {
  grip: { name: "grip", part: "hand", accepts: ["grab"], standoff: .013, curl: 1.15, timing: T(.6, .55, 1), tolerance: TOL,
    rules: ["{part}.* NOT_INSIDE {object} tol 4mm", "{object} MUST_TOUCH {part}.palm tol 12mm"] },
  release: { name: "release", part: "hand", accepts: ["grab"], standoff: .05, curl: .2, timing: T(.35, 0, .2), tolerance: { ...TOL, frame: .05 },
    rules: ["{part}.* NOT_INSIDE {object} tol 4mm"] },
  brace: { name: "brace", part: "hand", accepts: ["grab", "anchor", "top"], standoff: .012, curl: .25, timing: T(.5, .6, 1), tolerance: TOL,
    rules: ["{part}.* NOT_INSIDE {object} tol 4mm", "{object} MUST_TOUCH {part}.palm tol 12mm"] },
  push: { name: "push", part: "hand", accepts: ["anchor", "grab"], standoff: .012, curl: .15, timing: T(.7, .4, .85), tolerance: TOL,
    rules: ["{part}.* NOT_INSIDE {object} tol 4mm"] },
  sit: { name: "sit", part: "hips", accepts: ["seat"], standoff: 0, curl: 0, timing: T(1.2, .8, 1), tolerance: { ...TOL, frame: .03 },
    rules: ["{object} BELOW {part}.* tol 12mm", "{object} MUST_TOUCH {part}.pelvis tol 12mm"] },
  "step-on": { name: "step-on", part: "foot", accepts: ["top", "anchor"], standoff: 0, curl: 0, timing: T(.5, .7, 1), tolerance: { ...TOL, frame: .03 },
    rules: ["{object} BELOW {part}.sole tol 6mm", "{object} NO_SLIDE {part}.sole tol 12mm contact 4mm"] },
  // PANELS. One fingertip: the pad meets the glass (standoff 4 mm), one tap in the middle of the hold.
  press: { name: "press", part: "hand", accepts: ["panel", "anchor"], standoff: .004, curl: .6, timing: T(1, .45, .8), tolerance: { ...TOL, frame: .02, penetration: .006 },
    travel: .008, cadence: 0, rules: ["{part}.* NOT_INSIDE {object} tol 6mm", "{object} MUST_TOUCH {part}.palm tol 60mm"] },
  // Both hands over the keys, a hand's width apart, alternating taps; the palms float 2 cm above the surface.
  type: { name: "type", part: "hand", accepts: ["panel"], standoff: .02, curl: .55, timing: T(2.4, .3, .9), tolerance: { ...TOL, frame: .03, penetration: .008, gap: .03 },
    travel: .012, cadence: 5.5, spread: .2, rules: ["{part}.* NOT_INSIDE {object} tol 6mm", "{object} MUST_TOUCH {part}.palm tol 60mm"] },
  "look-at": { name: "look-at", part: "head", accepts: ["anchor", "grab", "seat", "top", "view"], standoff: 0, curl: 0, timing: T(.4, .5, 1), tolerance: { ...TOL, frame: Infinity }, rules: [] },
};

const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const scl = (a: V3, s: number): V3 => [a[0] * s, a[1] * s, a[2] * s];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const norm = (a: V3): V3 => { const l = dhypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
const rot = (v: V3, k: V3, a: number): V3 => {
  const c = dcos(a), s = dsin(a), d = dot(k, v);
  return add(add(scl(v, c), scl(cross(k, v), s)), scl(k, d * (1 - c)));
};
const r3 = (v: V3) => `[${v.map(n => n.toFixed(3)).join(", ")}]`;

/** An action by name (throws on an unknown verb, listing the known ones). */
export function actionDef(name: string): ActionDef {
  const def = ACTIONS[name];
  if (!def) throw new RangeError(`No action "${name}" (known: ${Object.keys(ACTIONS).join(", ")}).`);
  return def;
}

/** Overrides layered: the action default < the object type's < this object's (or seed's). Offsets add, the rest replace. */
export function layer(...overrides: readonly (ActionOverride | undefined)[]): ActionOverride {
  let offset: V3 = [0, 0, 0], roll = 0, curl = 0;
  let out: { -readonly [K in keyof ActionOverride]: ActionOverride[K] } = {};
  for (const o of overrides) {
    if (!o) continue;
    if (o.offset) offset = add(offset, o.offset);
    roll += o.roll ?? 0; curl += o.curl ?? 0;
    out = { ...out, ...o, timing: { ...out.timing, ...o.timing } };
  }
  return { ...out, offset, roll, curl };
}

/** The socket's own frame (x = axis, y = normal, z = x × y), turned by the override's roll about x. */
export function socketFrame(socket: ActionSocket, override: ActionOverride = {}): ActionFrame {
  const y0 = norm(socket.normal);
  const x = norm(sub(socket.axis, scl(y0, dot(socket.axis, y0))));
  const y = rot(y0, x, override.roll ?? 0);
  return { p: socket.pos, x, y, z: cross(x, y) };
}
/** A point in a frame -> the frame's space, and back. */
export const fromFrame = (f: ActionFrame, l: V3): V3 => add(f.p, add(add(scl(f.x, l[0]), scl(f.y, l[1])), scl(f.z, l[2])));
export const toFrame = (f: ActionFrame, w: V3): V3 => { const d = sub(w, f.p); return [dot(d, f.x), dot(d, f.y), dot(d, f.z)]; };

/**
 * Where the body socket should be for `action` on `socket`: the palm's centre (or sole, or hips) at the bar's surface
 * plus the action's standoff along the normal, plus the override's offset; its frame in the hand socket's convention
 * (palm out -y facing the object, the grip along x).
 */
export function actionTarget(action: string, socket: ActionSocket, override: ActionOverride = {}): ActionFrame {
  const def = actionDef(action);
  if (!def.accepts.includes(socket.kind)) throw new TypeError(`${def.name} takes sockets of kind ${def.accepts.join("/")}; ${socket.name} is "${socket.kind}".`);
  const f = socketFrame(socket, override);
  const radius = socket.kind === "grab" ? socket.extent?.[1] ?? 0 : 0;
  const o = override.offset ?? [0, 0, 0];
  const pattern = action === "grip" ? override.gripPattern : undefined;
  const standoff = pattern?.standoff ?? def.standoff;
  if (!Number.isFinite(standoff) || standoff < 0) throw new RangeError(`Invalid grip standoff on ${socket.name}`);
  const p = fromFrame(f, [o[0], radius + standoff + o[1], o[2]]);
  if (!pattern) return { ...f, p };
  const [along, out, across] = pattern.palmForward;
  if (![along, out, across].every(Number.isFinite) || dhypot(along, across) <= 1e-8) {
    throw new RangeError(`Invalid palm direction on ${socket.name}`);
  }
  const x = norm(add(scl(f.x, along), scl(f.z, across)));
  return { p, x, y: f.y, z: cross(x, f.y) };
}

export interface ActionSample {
  readonly phase: "reach" | "hold" | "release" | "done";
  readonly weight: number;
  readonly frame: ActionFrame;
  readonly curl: number;
  /** Panel verbs: how far into the tap the fingertip is (0 away .. 1 deepest). The frame already carries it. */
  readonly tap?: number;
  /** `type` with side "both": each hand's own frame and tap (the frame above is the right hand's). */
  readonly hands?: { readonly left: { readonly frame: ActionFrame; readonly tap: number }; readonly right: { readonly frame: ActionFrame; readonly tap: number } };
}
export interface ActionPlay {
  readonly action: ActionDef;
  readonly side: "left" | "right" | "both";
  readonly socket: ActionSocket;
  readonly override: ActionOverride;
  /** Seconds since the trigger. The socket may move (a wheel turning): pass its frame now. */
  at(seconds: number, socket?: ActionSocket): ActionSample;
  /** contact-layers rule lines for the gate, filled in for this body part and object. */
  readonly rules: readonly string[];
}

const smooth = (u: number) => { const t = Math.min(1, Math.max(0, u)); return t * t * (3 - 2 * t); };

/** Fire a verb at a socket. Same call for a wheel, a handle, a rod or a gun. */
export function trigger(action: string, { side = "right", socket, override = {}, partName, objectName }: {
  side?: "left" | "right" | "both"; socket: ActionSocket; override?: ActionOverride; partName?: string; objectName?: string;
}): ActionPlay {
  const def = actionDef(action);
  actionTarget(action, socket, override);   // (validates the kind up front)
  const timing = { ...def.timing, ...override.timing };
  const part = partName ?? `${def.part}.${side === "left" ? "L" : "R"}`;
  const object = objectName ?? socket.name.split(" ")[0]!;
  return {
    action: def, side, socket, override,
    rules: def.rules.map(r => r.replaceAll("{part}", part).replaceAll("{object}", object)),
    at(seconds, now = socket) {
      const u = seconds / timing.duration;
      const base = actionTarget(action, now, override);
      const curl = def.curl + (override.curl ?? 0);
      const phase: ActionSample["phase"] = u >= 1 ? "done" : u < timing.contact ? "reach" : u < timing.release ? "hold" : "release";
      const weight = u >= 1 ? (timing.release >= 1 ? 1 : 0)
        : phase === "reach" ? smooth(u / Math.max(1e-6, timing.contact))
        : phase === "hold" ? 1 : 1 - smooth((u - timing.release) / Math.max(1e-6, 1 - timing.release));
      const shown = phase === "reach" ? curl * weight : curl;
      if (!def.travel) return { phase, weight, frame: base, curl: shown };
      // Panel verbs: the tap is a dip of the fingertip into the panel along its normal, inside the hold.
      const held = phase === "hold" ? (u - timing.contact) / Math.max(1e-6, timing.release - timing.contact) : -1;
      const tapAt = (h: number, offset = 0) => {
        if (h < 0) return 0;
        if (!def.cadence) { const q = (h - .5) / .16; return dexp(-(q * q)); }
        const x = (h * (timing.release - timing.contact) * timing.duration * def.cadence + offset) % 1;
        return x < .5 ? dsin(x * 2 * Math.PI) : 0;
      };
      const dip = (f: ActionFrame, tap: number, along = 0): ActionFrame => ({ ...f, p: add(add(f.p, scl(f.x, along)), scl(f.y, -tap * def.travel!)) });
      if (side === "both") {
        const half = (def.spread ?? .2) / 2, lt = tapAt(held, 0), rt = tapAt(held, .5);
        const left = dip(base, lt, -half), right = dip(base, rt, half);
        return { phase, weight, frame: right, curl: shown, tap: Math.max(lt, rt), hands: { left: { frame: left, tap: lt }, right: { frame: right, tap: rt } } };
      }
      const tap = tapAt(held);
      return { phase, weight, frame: dip(base, tap), curl: shown, tap };
    },
  };
}

/** What the body actually did: the posed body socket, and (hands) the fingertip pads. */
export interface ActionPosed {
  readonly palm: ActionFrame | { readonly p: V3 };
  readonly tips?: readonly V3[];
  /** Fingertip-to-object distances measured by the host on its own skin (m, - inside), instead of tips + surface. */
  readonly tipDistances?: readonly number[];
}

export interface ActionResidual {
  readonly ok: boolean;
  /** Palm (body socket) distance from the target frame's origin (m) and its offset in the socket frame. */
  readonly frameOff: number;
  readonly offsetInSocket: V3;
  /** Angle between the palm's y and the target's y (rad), NaN if only a point was given. */
  readonly angleOff: number;
  /** Deepest fingertip inside the object (m, 0 if none) and the largest fingertip gap off it (m). */
  readonly penetration: number;
  readonly gap: number;
  /** The override that would close the residual (to layer over the current one). */
  readonly suggest: ActionOverride;
  readonly line: string;
}

/**
 * Measure the achieved action against its socket. `surface(p)` is the signed distance from p to the object (m, - inside),
 * e.g. contact-layers boundDistance of the object's tag. `overridden` only changes the OK wording.
 */
export function actionResidual(action: string, socket: ActionSocket, override: ActionOverride, posed: ActionPosed,
  surface?: (p: V3) => number, overridden = !!(override.offset || override.roll || override.curl)): ActionResidual {
  const def = actionDef(action);
  const target = actionTarget(action, socket, override);
  const off = toFrame({ ...socketFrame(socket, override), p: target.p }, posed.palm.p);
  const frameOff = dhypot(off[0], off[1], off[2]);
  const angleOff = "y" in posed.palm ? dacos(Math.max(-1, Math.min(1, dot(norm(posed.palm.y), target.y)))) : NaN;
  let penetration = 0, gap = 0;
  const distances = posed.tipDistances ?? (surface && posed.tips ? posed.tips.map(surface) : []);
  for (const d of distances) {
    penetration = Math.max(penetration, -d);
    gap = Math.max(gap, d);
  }
  const tol = def.tolerance;
  const bad: string[] = [];
  // (palm off its frame AND the tips off the object: the hand never got there -- no override of the object fixes that; the
  // body has to come closer. Palm off its frame with the tips on the object: the declared frame is off -- an offset fixes it.)
  const unreached = frameOff > tol.frame && distances.length > 0 && gap > tol.gap;
  if (unreached) bad.push(`out of reach: ${def.part} ${(frameOff * 100).toFixed(1)} cm short; move the body ${r3(scl(sub(target.p, posed.palm.p), 1))}`);
  else if (frameOff > tol.frame) bad.push(`${def.part} ${(frameOff * 100).toFixed(1)} cm off frame`);
  if (angleOff > tol.angle) bad.push(`turned ${(angleOff * 180 / Math.PI).toFixed(0)} deg`);
  const what = socket.name.split(" ")[0]!.split(".").at(-1) ?? "object";
  if (penetration > tol.penetration) bad.push(`fingers ${(penetration * 1000).toFixed(0)} mm into ${what}`);
  if (gap > tol.gap && !unreached) bad.push(`fingertips ${(gap * 1000).toFixed(0)} mm off it`);
  // (the offset that puts the declared frame where the body socket really is; a curl that closes / opens the wrap by the
  // tip error over a ~9 cm finger)
  // (only once the palm is on its frame: tips measured from a palm that missed say nothing about the wrap)
  const curlFix = frameOff > tol.frame ? 0 : penetration > tol.penetration ? -penetration / .09 : gap > tol.gap ? gap / .09 : 0;
  const suggest: ActionOverride = {
    ...(frameOff > tol.frame && !unreached ? { offset: off } : {}),
    ...(angleOff > tol.angle && "y" in posed.palm ? { roll: Math.sign(dot(cross(target.y, posed.palm.y), target.x)) * angleOff } : {}),
    ...(curlFix ? { curl: curlFix } : {}),
  };
  const ok = bad.length === 0;
  const hint = [suggest.offset ? `offset ${r3(suggest.offset)}` : "", suggest.roll ? `roll ${suggest.roll >= 0 ? "+" : ""}${suggest.roll.toFixed(2)}` : "",
    suggest.curl ? `curl ${suggest.curl >= 0 ? "+" : ""}${suggest.curl.toFixed(2)}` : ""].filter(Boolean).join(", ");
  const line = ok ? `${overridden ? "override" : "default"} OK ${socket.name} ${def.name}: ${(frameOff * 1000).toFixed(0)} mm, tips ${(penetration * 1000).toFixed(0)} mm in / ${(gap * 1000).toFixed(0)} mm off`
    : unreached ? `NEEDS POSITION ${socket.name} ${def.name}: ${bad.join(", ")}`
    : `NEEDS OVERRIDE ${socket.name} ${def.name}: ${bad.join(", ")}; suggest ${hint}`;
  return { ok, frameOff, offsetInSocket: off, angleOff, penetration, gap, suggest, line };
}

/** A grab socket on a moving part: its frame in the part's local space, carried by the part's current matrix (column-major 4x4). */
export function socketOnPart(local: ActionSocket, m: ArrayLike<number>): ActionSocket {
  const P = (v: V3): V3 => [m[0]! * v[0] + m[4]! * v[1] + m[8]! * v[2] + m[12]!, m[1]! * v[0] + m[5]! * v[1] + m[9]! * v[2] + m[13]!, m[2]! * v[0] + m[6]! * v[1] + m[10]! * v[2] + m[14]!];
  const D = (v: V3): V3 => norm([m[0]! * v[0] + m[4]! * v[1] + m[8]! * v[2], m[1]! * v[0] + m[5]! * v[1] + m[9]! * v[2], m[2]! * v[0] + m[6]! * v[1] + m[10]! * v[2]]);
  return { ...local, pos: P(local.pos), normal: D(local.normal), axis: D(local.axis) };
}

/** A finite grip-bearing edge in the object's frame (metres).
 * The tangent points from start to end. The face normal points toward the palm. */
export interface GripEdge {
  readonly name: string;
  readonly start: V3;
  readonly end: V3;
  readonly normal: V3;
  /** Round handle radius. Omit for an edge already on the object's surface. */
  readonly radius?: number;
  readonly pattern?: GripPattern;
}

/** Move an authored edge with its part (rigid column-major matrix).
 * The endpoints carry along the real edge and the normal carries its facing.
 */
export function gripEdgeOnPart(edge: GripEdge, matrix: ArrayLike<number>): GripEdge {
  const socket = {
    name: edge.name, kind: "grab", pos: edge.start, normal: edge.normal, axis: sub(edge.end, edge.start),
  };
  const { pos: start, normal } = socketOnPart(socket, matrix);
  const { pos: end } = socketOnPart({ ...socket, pos: edge.end }, matrix);
  return { ...edge, start, end, normal };
}

/** Move from a palm contact frame to the wrist using the measured palm
 * position in wrist coordinates. Finger solving stays with the posed rig. */
export function gripWristFrame(palm: ActionFrame, palmFromWrist: V3): ActionFrame {
  return { ...palm, p: fromFrame(palm, scl(palmFromWrist, -1)) };
}

export interface GripConnection {
  readonly socket: ActionSocket;
  readonly override?: ActionOverride;
}

export interface GripAttempt extends GripConnection {
  readonly source: "edge" | "authored";
  readonly accepted: boolean;
  /** Unreachable candidates may have no measurable pose. */
  readonly residual?: ActionResidual;
  readonly axisOff?: number;
}

const finite3 = (v: V3) => v.every(Number.isFinite);

/** Resolve a hand placement using the host's real rig and contact probes.
 * Try the center and then positions along the finite edge. A named connection
 * is a fallback and must earn the same contact proof as a generated placement.
 * The callback samples a pose without committing it to the scene.
 */
export function fitEdgeGrip(
  edges: readonly GripEdge[],
  halfSpan: number,
  probe: (target: ActionFrame, connection: GripConnection) =>
    { readonly palm: ActionFrame; readonly tipDistances: readonly number[] } | undefined,
  authored: readonly GripConnection[] = [],
): { readonly grip?: GripAttempt; readonly attempts: readonly GripAttempt[] } {
  if (!(Number.isFinite(halfSpan) && halfSpan > 0)) throw new RangeError("Expected a positive measured hand half span");
  const attempts: GripAttempt[] = [];
  const tolerance = actionDef("grip").tolerance;

  function tryGrip(connection: GripConnection, source: GripAttempt["source"]) {
    const { socket, override = {} } = connection;
    const target = actionTarget("grip", socket, override);
    const posed = probe(target, connection);
    if (!posed || !posed.tipDistances.length || !posed.tipDistances.every(Number.isFinite) ||
        ![posed.palm.p, posed.palm.x, posed.palm.y, posed.palm.z].every(finite3)) {
      attempts.push({ ...connection, source, accepted: false });
      return;
    }
    const residual = actionResidual("grip", socket, override, posed);
    const axisOff = dacos(Math.max(-1, Math.min(1, dot(norm(posed.palm.x), target.x))));
    const accepted = residual.ok && axisOff <= tolerance.angle;
    const attempt = { ...connection, source, residual, axisOff, accepted };
    attempts.push(attempt);
    if (accepted) return attempt;
  }

  for (const edge of edges) {
    const { name, start, end, normal, radius = 0 } = edge;
    if (![start, end, normal].every(finite3) || !Number.isFinite(radius) || radius < 0) {
      throw new RangeError(`Invalid grip edge ${name}`);
    }
    const tangent = sub(end, start);
    const length = dhypot(tangent[0], tangent[1], tangent[2]);
    const axis = norm(tangent);
    const outward = sub(normal, scl(axis, dot(normal, axis)));
    if (length <= 1e-8 || dhypot(outward[0], outward[1], outward[2]) <= 1e-8) throw new RangeError(`Degenerate grip edge ${name}`);
    const travel = length / 2 - halfSpan;
    if (travel < -1e-8) continue;
    const centre = scl(add(start, end), .5);
    for (const fraction of (travel > 1e-8 ? [0, -.5, .5, -1, 1] : [0])) {
      const offset = fraction * Math.max(0, travel);
      const socket: ActionSocket = {
        name, kind: "grab", pos: add(centre, scl(axis, offset)), axis, normal: norm(outward),
        extent: [length / 2 - Math.abs(offset), radius],
      };
      const grip = tryGrip({ socket, ...(edge.pattern ? { override: { gripPattern: edge.pattern } } : {}) }, "edge");
      if (grip) return { grip, attempts };
    }
  }
  for (const connection of authored) {
    const grip = tryGrip(connection, "authored");
    if (grip) return { grip, attempts };
  }
  return { attempts };
}

/** The rigid object frame that places its local grip frame on the solved hand
 * frame. Use the actual posed hand at the attachment tick and while held. */
export function alignActionFrames(local: ActionFrame, target: ActionFrame): ActionFrame {
  const axis = (v: V3): V3 => add(add(scl(target.x, dot(local.x, v)), scl(target.y, dot(local.y, v))), scl(target.z, dot(local.z, v)));
  const x = axis([1, 0, 0]), y = axis([0, 1, 0]), z = axis([0, 0, 1]);
  const localOrigin = add(add(scl(x, local.p[0]), scl(y, local.p[1])), scl(z, local.p[2]));
  return { p: sub(target.p, localOrigin), x, y, z };
}
