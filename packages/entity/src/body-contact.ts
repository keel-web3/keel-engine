// Named, reusable contact rules for an animated body in a seat, on the SAME contact-layers grid (1 cm hash, red/amber).
//
//   import { contactPreset, selfContactObjects, selfContactBounds, seatFromTriangles } from "@keel-engine/entity/body-contact";
//   const seat = seatFromTriangles(cabinTriangles, { seatX, cushionZ });           // seat.upholstery + seat.back, one helper
//   const layers = createContactLayers({
//     objects: [...carObjects, ...seat.objects("car.cabin"), ...selfContactObjects()],
//     rules: contactPreset(["head-into-seat", "arm-into-body", "thigh-into-bolster", "foot-through-seat", "planted-foot-slide"]),
//   });
//   layers.check({ tick, phases, transforms, body, bounds: selfContactBounds(posedBody) });
//
// Presets (rule ids are the preset name, or `name:sub` when a preset expands to several rules):
//   head-into-seat      head, hair, neck, shoulders NOT_INSIDE seat.back (seat back + headrest), 12 mm foam, every seat phase
//   seated-inside-seat  torso, shoulders, head, neck, hair NOT_INSIDE seat.back while seated (and reclined), 12 mm foam
//   arm-into-body       upper arm, forearm, hand NOT_INSIDE own torso / thighs (posed skin), armpit + shoulder root excused
//   leg-into-body       thigh, calf, boot NOT_INSIDE own chest (torso garment above the hips): a knee hauled into the chest
//   hair-into-body      hair NOT_INSIDE own chest and arms (posed skin)
//   hand-through-prop   hands BELOW every prop / affordance top (`prop.*`: armrest, handle, rail), 6 mm
//   leg-into-leg        thigh and calf NOT_INSIDE the other leg (gait crossing), crotch excused
//   thigh-into-bolster  pelvis, thighs, calves BELOW seat.upholstery (cushion and both bolsters, from the mesh), 12 mm
//   foot-through-seat   soles and boots BELOW seat.upholstery while boarding / seated (boot to the pedal over the bolster)
//   planted-foot-slide  soles NO_SLIDE on each floor (ground, footwell) while planted
//
// Body part names (labels you give the posed vertices): `<body>.head|neck|torso|pelvis`, `<body>.shoulder.<side>`,
// `<body>.upperarm.<side>`, `<body>.forearm.<side>`, `<body>.hand.<side>`, `<body>.thigh.<side>`, `<body>.calf.<side>`,
// `<body>.foot.<side>`, `<body>.sole.<side>`; side = left|right. Default body prefix "driver".
import { dhypot } from "@keel-engine/core";
import { SURFACE_CLASSES, bodyContactTolerances } from "./contact/table.ts";
import {
  meshTriangles, parseContactRule, shellFromMesh, sphereBound, surfaceHeight, topSurfaceFromMesh,
  type ContactBound, type ContactObject, type ContactRule, type ShellBound, type V3,
} from "./contact-layers.ts";

export type ContactPresetName = "head-into-seat" | "seated-inside-seat" | "arm-into-body" | "leg-into-body" | "hair-into-body" | "leg-into-leg" | "thigh-into-bolster"
  | "foot-through-seat" | "planted-foot-slide" | "hand-through-prop";
export const CONTACT_PRESET_NAMES: readonly ContactPresetName[] = ["head-into-seat", "seated-inside-seat", "arm-into-body", "leg-into-body", "hair-into-body", "leg-into-leg",
  "thigh-into-bolster", "foot-through-seat", "planted-foot-slide", "hand-through-prop"];

/** Tolerances (m). Seat foam compresses 12 mm; skin against skin gets 3 mm (two garment layers' depth bias). */
/** From the class-pair law table (contact/table.ts, keel/surface-classes): skin x seat.foam, skin x skin, strand.hair x
 *  skin, skin x rigid.prop, and the floors' slide and plant contact. Before P3 these were literals (12, 3, 3, 5, 6, 12,
 *  4, 6 mm); test/contact-classes.test.ts pins that the table reads the same. */
export const BODY_CONTACT_TOLERANCES = bodyContactTolerances(SURFACE_CLASSES);

export interface PresetOptions {
  /** Body part prefix (default "driver"). */
  body?: string;
  /** Phases in which the seat rules apply (default every boarding phase from the transfer on). */
  seatPhases?: readonly string[];
  /** Phases for the foot rule (default the transfer and seated phases). */
  footPhases?: readonly string[];
  /** Floors for planted-foot-slide: object id -> contact height (default ground 4 mm, footwell 6 mm). */
  floors?: Readonly<Record<string, number>>;
  /** Phases for seated-inside-seat (default seated, recline, waiting). */
  seatedPhases?: readonly string[];
  /** Prop / affordance surfaces for hand-through-prop (object ids, default none). */
  props?: readonly string[];
  /** Override tolerances (metres) by preset name. */
  tolerance?: Partial<Record<ContactPresetName, number>>;
}

const SEAT_PHASES = ["transfer", "latch", "departure", "descent", "seated", "recline", "egress", "sit", "waiting", "stand"];

/** One rule line per preset (or several, `name:sub`): pass the result to createContactLayers as [id, text] via parse. */
export function contactPresetLines(names: readonly ContactPresetName[] | "all" = "all", o: PresetOptions = {}): { id: string; text: string }[] {
  const b = o.body ?? "driver";
  const seat = (o.seatPhases ?? SEAT_PHASES).join("|"), foot = (o.footPhases ?? SEAT_PHASES).join("|");
  const tol = (n: ContactPresetName, d: number) => `${((o.tolerance?.[n] ?? d) * 1000).toFixed(1)}mm`;
  const out: { id: string; text: string }[] = [];
  for (const n of names === "all" ? CONTACT_PRESET_NAMES : names) {
    if (n === "head-into-seat") out.push({ id: n, text: `${b}.head,${b}.hair,${b}.neck,${b}.shoulder.* NOT_INSIDE seat.back during ${seat} tol ${tol(n, BODY_CONTACT_TOLERANCES.foam)}` });
    if (n === "seated-inside-seat") out.push({ id: n, text: `${b}.torso,${b}.shoulder.*,${b}.head,${b}.hair,${b}.neck NOT_INSIDE seat.back during ${(o.seatedPhases ?? ["seated", "recline", "waiting"]).join("|")} tol ${tol(n, BODY_CONTACT_TOLERANCES.foam)}` });
    if (n === "leg-into-body") out.push({ id: n, text: `${b}.thigh.*,${b}.calf.*,${b}.foot.* NOT_INSIDE self.chest except self.crotch tol ${tol(n, BODY_CONTACT_TOLERANCES.skin)}` });
    if (n === "hair-into-body") {
      out.push({ id: `${n}:chest`, text: `${b}.hair NOT_INSIDE self.chest except self.neck tol ${tol(n, BODY_CONTACT_TOLERANCES.hair)}` });
      for (const side of ["left", "right"] as const) out.push({ id: `${n}:arm.${side}`, text: `${b}.hair NOT_INSIDE self.arm.${side} except self.neck tol ${tol(n, BODY_CONTACT_TOLERANCES.hair)}` });
    }
    if (n === "hand-through-prop") for (const prop of o.props ?? []) out.push({ id: `${n}:${prop}`, text: `${prop} BELOW ${b}.hand.* tol ${tol(n, BODY_CONTACT_TOLERANCES.prop)}` });
    if (n === "arm-into-body") for (const side of ["left", "right"] as const) {
      const arm = `${b}.upperarm.${side},${b}.forearm.${side},${b}.hand.${side}`;
      out.push({ id: `${n}:${side}-torso`, text: `${arm} NOT_INSIDE self.torso except self.shoulder.${side} tol ${tol(n, BODY_CONTACT_TOLERANCES.skin)}` });
      for (const leg of ["left", "right"] as const) out.push({ id: `${n}:${side}-thigh.${leg}`, text: `${arm} NOT_INSIDE self.leg.${leg} except self.crotch tol ${tol(n, BODY_CONTACT_TOLERANCES.hand)}` });
    }
    if (n === "leg-into-leg") for (const [side, other] of [["left", "right"], ["right", "left"]] as const)
      out.push({ id: `${n}:${side}`, text: `${b}.thigh.${side},${b}.calf.${side},${b}.foot.${side} NOT_INSIDE self.leg.${other} except self.crotch tol ${tol(n, BODY_CONTACT_TOLERANCES.skin)}` });
    if (n === "thigh-into-bolster") out.push({ id: n, text: `seat.upholstery BELOW ${b}.pelvis,${b}.thigh.*,${b}.calf.* during ${seat} tol ${tol(n, BODY_CONTACT_TOLERANCES.foam)}` });
    if (n === "foot-through-seat") out.push({ id: n, text: `seat.upholstery BELOW ${b}.sole.*,${b}.foot.* during ${foot} tol ${tol(n, BODY_CONTACT_TOLERANCES.foam)}` });
    if (n === "planted-foot-slide") for (const [floor, contact] of Object.entries(o.floors ?? { ground: BODY_CONTACT_TOLERANCES.floorContact, footwell: BODY_CONTACT_TOLERANCES.footwellContact }))
      out.push({ id: `${n}:${floor}`, text: `${floor} NO_SLIDE ${b}.sole.* tol ${tol(n, BODY_CONTACT_TOLERANCES.slide)} contact ${(contact * 1000).toFixed(1)}mm` });
  }
  return out;
}

/** The presets as parsed rules for createContactLayers. */
export function contactPresetRules(names: readonly ContactPresetName[] | "all" = "all", o: PresetOptions = {}): ContactRule[] {
  return contactPresetLines(names, o).map(l => parseContactRule(l.text, l.id));
}

/** Which preset a rule id belongs to ("arm-into-body:left-torso" -> "arm-into-body"); undefined for other rules. */
export const presetOf = (ruleId: string) => CONTACT_PRESET_NAMES.find(n => ruleId === n || ruleId.startsWith(n + ":"));

/* ------------------------------------------------------------------ self contact */

/** Dynamic objects for self contact: bounds come per tick from selfContactBounds. */
export function selfContactObjects(): ContactObject[] {
  return [
    { id: "self.torso", note: "own torso skin incl. the hips, posed this tick (for the arms)" },
    { id: "self.chest", note: "own torso garment above the hips, posed this tick (for legs and hair)" },
    { id: "self.leg.left", note: "own left leg skin (thigh + calf), posed this tick" },
    { id: "self.leg.right", note: "own right leg skin, posed this tick" },
    { id: "self.arm.left", note: "own left arm skin (sleeve + hand), posed this tick" },
    { id: "self.arm.right", note: "own right arm skin (sleeve + hand), posed this tick" },
    { id: "self.shoulder.left", note: "shoulder root + armpit (excused for the arm)" },
    { id: "self.shoulder.right", note: "shoulder root + armpit (excused for the arm)" },
    { id: "self.crotch", note: "inner thighs at the crotch (excused)" },
    { id: "self.neck", note: "the hair's roots against the neck and collar (excused for the hair)" },
  ];
}

/**
 * Outward per-corner directions for a skin wrapped around a bone chain: away from the closest point on the polyline
 * (hip -> knee -> ankle, pelvis -> neck). Use it for limbs and the torso, whose rendered winding may be either way.
 */
export function outwardFromAxis(triangles: ArrayLike<number>, axis: readonly V3[]): Float32Array {
  const out = new Float32Array(triangles.length);
  for (let i = 0; i + 2 < triangles.length; i += 3) {
    const x = triangles[i]!, y = triangles[i + 1]!, z = triangles[i + 2]!;
    let best = Infinity;
    for (let s = 0; s + 1 < Math.max(2, axis.length); s++) {
      const a = axis[s]!, b = axis[Math.min(s + 1, axis.length - 1)]!;
      const ab0 = b[0] - a[0], ab1 = b[1] - a[1], ab2 = b[2] - a[2], l2 = ab0 * ab0 + ab1 * ab1 + ab2 * ab2 || 1;
      const t = Math.max(0, Math.min(1, ((x - a[0]) * ab0 + (y - a[1]) * ab1 + (z - a[2]) * ab2) / l2));
      const dx = x - (a[0] + ab0 * t), dy = y - (a[1] + ab1 * t), dz = z - (a[2] + ab2 * t), d = dx * dx + dy * dy + dz * dz;
      if (d < best) { best = d; out[i] = dx; out[i + 1] = dy; out[i + 2] = dz; }
    }
  }
  return out;
}

/**
 * Outward per-corner directions from the mesh's own winding, oriented per group by an area-weighted vote against
 * outwardFromAxis. A straight pelvis -> neck axis says nothing true about a lap, a shirt hem or a hip flare (faces
 * nearly parallel to the axis direction flip at random), and a hand resting 5 cm above such a face then read as 5 cm
 * (saturated) inside. The winding is right face by face; the vote only fixes a group that is wound inside-out
 * (a mirrored or back-face-drawn piece). `groups` = triangle counts of the concatenated source meshes (default: one).
 */
export function outwardByWinding(triangles: ArrayLike<number>, axis: readonly V3[], groups?: readonly number[]): Float32Array {
  const count = Math.floor(triangles.length / 9), out = new Float32Array(count * 9), ax = outwardFromAxis(triangles, axis);
  const spans = groups?.length ? groups : [count];
  let t0 = 0;
  for (const g of spans) {
    const t1 = Math.min(count, t0 + g);
    let vote = 0;
    for (let t = t0; t < t1; t++) {
      const o = t * 9, T = triangles;
      const e1: V3 = [T[o + 3]! - T[o]!, T[o + 4]! - T[o + 1]!, T[o + 5]! - T[o + 2]!], e2: V3 = [T[o + 6]! - T[o]!, T[o + 7]! - T[o + 1]!, T[o + 8]! - T[o + 2]!];
      const n: V3 = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]];
      for (let k = 0; k < 3; k++) { out[o + k * 3] = n[0]; out[o + k * 3 + 1] = n[1]; out[o + k * 3 + 2] = n[2]; }
      const a: V3 = [ax[o]! + ax[o + 3]! + ax[o + 6]!, ax[o + 1]! + ax[o + 4]! + ax[o + 7]!, ax[o + 2]! + ax[o + 5]! + ax[o + 8]!], la = dhypot(...a) || 1;
      vote += (n[0] * a[0] + n[1] * a[1] + n[2] * a[2]) / la;
    }
    if (vote < 0) for (let i = t0 * 9; i < t1 * 9; i++) out[i] = -out[i]!;
    t0 = t1;
  }
  return out;
}

/** A posed skin: world triangles, its bone axis, and optionally the triangle counts of its source meshes. */
export interface SelfSkin { triangles: ArrayLike<number>; axis: readonly V3[]; groups?: readonly number[] }

export interface PosedSelf {
  /** World triangles of the posed torso skin incl. the hips (shirt / jacket + the denim seat, no arms), axis pelvis -> neck. */
  torso?: SelfSkin | undefined;
  /** The torso garment alone (no denim): what a knee or the hair must not enter. */
  chest?: SelfSkin | undefined;
  /** World triangles of each posed leg (denim) and its bone chain hip -> knee -> ankle. */
  legs?: Partial<Record<"left" | "right", SelfSkin>> | undefined;
  /** World triangles of each posed arm (sleeve and hand) and its chain shoulder -> wrist (-> hand). */
  arms?: Partial<Record<"left" | "right", SelfSkin>> | undefined;
  /** Shoulder joints (the arm's root). The film checker excuses arm skin within 9 cm of it (sleeve head and armpit). */
  shoulders?: Partial<Record<"left" | "right", V3>> | undefined;
  /** Neck centre: hair lying against the neck and collar within `neckRadius` (default 9 cm) is excused. */
  neck?: V3 | undefined;
  neckRadius?: number;
  /** Hip joints: the crotch exclusion sits between them, below. */
  hips?: Partial<Record<"left" | "right", V3>> | undefined;
  /** Skin thickness counted as "inside" (default 5 cm: deeper reads as >= 5 cm). */
  thickness?: number;
  /**
   * Which side of a self skin is inside. "winding" (default): each face's own winding, per group oriented by
   * outwardByWinding, each layer for itself, open rims outside, and every inside confirmed by ray parity across
   * the bone axis. "axis": outward from the bone axis per face (the old reading: false insides on laps and hems).
   */
  sign?: "winding" | "axis";
  shoulderRadius?: number;
  crotchRadius?: number;
}

/** This tick's bounds for selfContactObjects(), from the posed skin. Missing inputs leave their rules skipped. */
export function selfContactBounds(p: PosedSelf): Record<string, ContactBound> {
  const thickness = p.thickness ?? .05, out: Record<string, ContactBound> = {};
  const outward = (s: SelfSkin) => p.sign === "axis" ? outwardFromAxis(s.triangles, s.axis) : outwardByWinding(s.triangles, s.axis, s.groups);
  // Body skins are open (neck, cuffs, hems, and the pelvis piece cut from the jeans): nearest to a rim is outside.
  const shell = (s: SelfSkin) => shellFromMesh(s.triangles, { thickness, cell: .04, outward: outward(s), openRims: p.sign === "axis" ? "face-sign" : "outside", groups: p.sign === "axis" ? undefined : s.groups, confirm: p.sign === "axis" ? undefined : { axis: s.axis } });
  if (p.torso && p.torso.triangles.length >= 9) out["self.torso"] = shell(p.torso);
  if (p.chest && p.chest.triangles.length >= 9) out["self.chest"] = shell(p.chest);
  for (const side of ["left", "right"] as const) {
    const leg = p.legs?.[side];
    if (leg && leg.triangles.length >= 9) out[`self.leg.${side}`] = shell(leg);
    const arm = p.arms?.[side];
    if (arm && arm.triangles.length >= 9) out[`self.arm.${side}`] = shellFromMesh(arm.triangles, { thickness: Math.min(thickness, .03), cell: .04, outward: outward(arm), openRims: p.sign === "axis" ? "face-sign" : "outside", groups: p.sign === "axis" ? undefined : arm.groups, confirm: p.sign === "axis" ? undefined : { axis: arm.axis } });
    const sh = p.shoulders?.[side];
    if (sh) out[`self.shoulder.${side}`] = sphereBound(sh, p.shoulderRadius ?? .09);
  }
  if (p.neck) out["self.neck"] = sphereBound(p.neck, p.neckRadius ?? .09);
  const L = p.hips?.left, R = p.hips?.right;
  if (L && R) {
    const w = dhypot(L[0] - R[0], L[1] - R[1], L[2] - R[2]);
    out["self.crotch"] = sphereBound([(L[0] + R[0]) / 2, (L[1] + R[1]) / 2 - .05, (L[2] + R[2]) / 2], p.crotchRadius ?? Math.max(.06, w * .5));
  }
  return out;
}

/* ------------------------------------------------------------------ the seat, from the mesh */

export interface SeatSelection {
  /** Seat centre line (cabin x) and cushion centre (cabin z). */
  seatX: number; cushionZ: number;
  /** +1 when the driver faces +Z in cabin space (the back is at lower z). */
  forward?: 1 | -1;
  /** Upholstery box: |x - seatX| < halfWidth, |z - cushionZ| < halfDepth, y in (bottom, top). Defaults: SKYWAY buckets. */
  halfWidth?: number; halfDepth?: number; bottom?: number; top?: number;
  /** Seat back + headrest box behind the cushion: |x - seatX| < backHalfWidth, z from cushionZ - forward*backDepth to
   *  cushionZ - forward*backFront, y from backBottom to backTop. */
  backHalfWidth?: number; backDepth?: number; backFront?: number; backBottom?: number; backTop?: number;
  cell?: number;
  /** Cushion depth window (how far under the top is still "in" the foam). */
  cushionDepth?: number;
  backThickness?: number;
}

/**
 * The seat as the rig and the gate both see it, from the cockpit's own triangles (cabin space):
 *   upholstery  top surface of cushion AND both bolsters (top-facing faces, |n.y| >= .5|n|, highest wins), `height(x,z)`
 *               is the same grid the rig loads the legs on (seatSurfaceFromCar);
 *   back        seat back and headrest as a foam skin (faces facing the driver, plus the headrest all round).
 * `triangles` must be in cabin space, door excluded, transparent and no-colour-write materials excluded.
 */
export function seatFromTriangles(triangles: ArrayLike<number>, s: SeatSelection) {
  const fwd = s.forward ?? 1;
  const hw = s.halfWidth ?? .27, hd = s.halfDepth ?? .30, y0 = s.bottom ?? .22, y1 = s.top ?? .46, cell = s.cell ?? .01;
  const bw = s.backHalfWidth ?? .29, bDepth = s.backDepth ?? .55, bFront = s.backFront ?? .12, bY0 = s.backBottom ?? y1, bY1 = s.backTop ?? 1.45;
  const up: number[] = [], back: number[] = [];
  for (let t = 0; t + 8 < triangles.length; t += 9) {
    const ax = triangles[t]!, ay = triangles[t + 1]!, az = triangles[t + 2]!, bx = triangles[t + 3]!, by = triangles[t + 4]!, bz = triangles[t + 5]!, cx = triangles[t + 6]!, cy = triangles[t + 7]!, cz = triangles[t + 8]!;
    const mx = (ax + bx + cx) / 3, my = (ay + by + cy) / 3, mz = (az + bz + cz) / 3;
    const ux = bx - ax, uy = by - ay, uz = bz - az, wx = cx - ax, wy = cy - ay, wz = cz - az;
    const nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
    const topFacing = Math.abs(ny) >= .5 * dhypot(nx, ny, nz);
    const inUpholstery = Math.abs(mx - s.seatX) < hw && Math.abs(mz - s.cushionZ) < hd && my > y0 && my < y1;
    if (inUpholstery && topFacing) { for (let k = 0; k < 9; k++) up.push(triangles[t + k]!); continue; }
    const behind = (s.cushionZ - mz) * fwd;
    if (Math.abs(mx - s.seatX) < bw && behind > bFront && behind < bDepth && my > bY0 && my < bY1) for (let k = 0; k < 9; k++) back.push(triangles[t + k]!);
  }
  const upholstery = up.length ? topSurfaceFromMesh(up, { up: [0, 1, 0], cell, depth: s.cushionDepth ?? .10 }) : undefined;
  // The seat back is a solid, not a foam skin: a torso buried right through the front face (critic, c1 transfer) must
  // still read as inside, at its real depth. Faces point away from the back's own mid-line (per height band, so a
  // reclined back works). For a closed back mesh the nearest face decides inside/outside, so the shell needs half the
  // back's thickness: 20 cm covers a 40 cm bucket (SKYWAY's head sat 10+ cm deep, exactly at a 10 cm cap, and read
  // clean past it). Larger values make each query scan more triangles.
  let backBound: ShellBound | undefined;
  if (back.length) {
    const bands = 8, lo = new Array<number>(bands).fill(Infinity), hi = new Array<number>(bands).fill(-Infinity);
    for (let i = 0; i + 2 < back.length; i += 3) {
      const k = Math.min(bands - 1, Math.max(0, Math.floor((back[i + 1]! - bY0) / (bY1 - bY0) * bands)));
      lo[k] = Math.min(lo[k]!, back[i + 2]!); hi[k] = Math.max(hi[k]!, back[i + 2]!);
    }
    const axis: V3[] = [];
    for (let k = 0; k < bands; k++) if (Number.isFinite(lo[k]!)) axis.push([s.seatX, bY0 + (k + .5) / bands * (bY1 - bY0), (lo[k]! + hi[k]!) / 2]);
    if (axis.length === 1) axis.push([axis[0]![0], axis[0]![1] + .1, axis[0]![2]]);
    backBound = shellFromMesh(back, { thickness: s.backThickness ?? .20, cell: .04, outward: outwardFromAxis(back, axis) });
  }
  return {
    upholstery, back: backBound, triangles: { upholstery: Float32Array.from(up), back: Float32Array.from(back) },
    /** Height of the upholstery top at cabin (x, z), or undefined off the seat: the rig's SeatSurface.height. */
    height(x: number, z: number): number | undefined { if (!upholstery) return undefined; const h = surfaceHeight(upholstery, x, 0, z); return h === undefined ? undefined : -h; },
    /** Objects `seat.upholstery` and `seat.back`, following the given transform key (the cabin). */
    objects(follow = "car.cabin"): ContactObject[] {
      const o: ContactObject[] = [];
      if (upholstery) o.push({ id: "seat.upholstery", follow, bound: upholstery, note: "cushion + both bolsters, top surface from the mesh" });
      if (backBound) o.push({ id: "seat.back", follow, bound: backBound, note: "seat back + headrest, foam skin from the mesh" });
      return o;
    },
  };
}

/** Cabin-space triangles of a mesh list (helper for seatFromTriangles). */
export function cabinTriangles(meshes: readonly { position: ArrayLike<number>; index?: ArrayLike<number> | null | undefined; matrix: ArrayLike<number> }[]) {
  const parts = meshes.map(m => meshTriangles(m.position, m.index ?? null, m.matrix));
  const out = new Float32Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0; for (const p of parts) { out.set(p, at); at += p.length; }
  return out;
}
