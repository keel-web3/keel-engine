// Footwear: the foot interface. A shoe never reads a body directly: the host measures its character's foot into a
// FootSpec (any body: the SKYWAY film driver's FOOT constants, a parametric body's foot and ball bones) and attaches the
// result to two frames it already has: the foot frame (the shoe's own origin, the ankle) and the ball crease (a bend
// about a floor-level axis at `ShoeStance.crease`). Switching bodies means writing a new measuring adapter, nothing else.
//
// Frame (the "ankle frame", the film's footwear.ts convention): the ankle joint at the origin, +y up, +z toward the
// toes, +x the foot's lateral side (a LEFT foot: the right foot is its mirror in x). Units: metres (or any one unit,
// consistently: the film passes body space).

export interface FootSpec {
  /** heel back to the longest toe's tip, bare */
  readonly length: number;
  /** the ankle joint ahead of the heel's back */
  readonly back: number;
  /** the ankle joint over the bare sole */
  readonly ankle: number;
  /** full width across the ball (1st to 5th metatarsal heads) */
  readonly ballWidth: number;
  /** full width across the heel */
  readonly heelWidth: number;
  /** dorsum height over the bare sole at the midfoot (instep) */
  readonly instep: number;
  /** the leg just above the ankle: half-width across (x) and half-depth (z, Achilles to the front of the shin), and
   *  (optional) its centre relative to the ankle */
  readonly leg: { readonly rx: number; readonly rz: number; readonly x?: number; readonly z?: number };
  /** optional: the foot's centre line off the ankle (x) at the heel and across the ball */
  readonly centre?: { readonly heel: number; readonly ball: number };
  /** optional: the measured foot, in the shoe's stance (the foot posed for this heel height): stations along z with
   *  the lateral and medial extents (x) and the top over the footbed. The last never cuts inside it (+ ease). */
  readonly profile?: FootProfile;
  /** optional: the measured foot's own points in the stance (x, y, z flat): where one would stand outside the last's
   *  form (the medial arch of a foot pitched on a high heel, which the plan and dome profile do not describe), the
   *  last swells over it by the ease */
  readonly hull?: ArrayLike<number>;
  /** optional: the cleft between the first and second toes in the stance (a thong's post goes there): its plantar
   *  point and its dorsal point (ankle frame) */
  readonly toeGap?: { readonly base: readonly [number, number, number]; readonly top: readonly [number, number, number] };
}

export interface FootProfile {
  readonly z: readonly number[];
  readonly lat: readonly number[];
  readonly med: readonly number[];
  readonly top: readonly number[];
  /** sections of the ankle and leg (foot and calf together) by height y (ankle frame): x and z extents */
  readonly leg?: { readonly y: readonly number[]; readonly x0: readonly number[]; readonly x1: readonly number[]; readonly z0: readonly number[]; readonly z1: readonly number[];
    /** the rear half's (behind the section's middle) lateral extents: the heel and the Achilles are narrower than the
     *  malleoli ahead of them, so the topline hugs them */
    readonly bx0?: readonly number[]; readonly bx1?: readonly number[] };
}

/** Linear lookup in a profile column (0 outside its stations). */
export function profileAt(p: FootProfile, col: readonly number[], z: number): number {
  const Z = p.z, n = Z.length;
  if (n === 0 || z < Z[0]! || z > Z[n - 1]!) return 0;
  let i = 0; while (i < n - 2 && z > Z[i + 1]!) i++;
  const u = (z - Z[i]!) / Math.max(1e-9, Z[i + 1]! - Z[i]!);
  return col[i]! + (col[i + 1]! - col[i]!) * Math.min(1, Math.max(0, u));
}

/** The mean adult foot every shoe program is built on once (graded to a person by `fitShoe`). */
export const FOOT_MEAN: FootSpec = {
  length: 0.25, back: 0.074, ankle: 0.064, ballWidth: 0.094, heelWidth: 0.068, instep: 0.066, leg: { rx: 0.034, rz: 0.043 },
};

/** A fixed-order, fixed-precision text of a foot (the cache key's foot part). */
export function footKey(f: FootSpec): string {
  const n = (v: number) => (Math.round(v * 1e6) / 1e6).toFixed(6);
  const base = [f.length, f.back, f.ankle, f.ballWidth, f.heelWidth, f.instep, f.leg.rx, f.leg.rz, f.leg.x ?? 0, f.leg.z ?? 0, f.centre?.heel ?? 0, f.centre?.ball ?? 0].map(n).join(",");
  const P = f.profile, Lg = P?.leg;
  const prof = P ? "|" + [P.z, P.lat, P.med, P.top, ...(Lg ? [Lg.y, Lg.x0, Lg.x1, Lg.z0, Lg.z1, ...(Lg.bx0 && Lg.bx1 ? [Lg.bx0, Lg.bx1] : [])] : [])].map((c) => c.map(n).join(",")).join(";") : "";
  // the measured points: their count and a fixed-order checksum (0.1 mm), not the whole cloud
  let hk = "";
  if (f.hull && f.hull.length) { let h = 0; for (let i = 0; i < f.hull.length; i++) h = (Math.imul(h, 31) + Math.round(f.hull[i]! * 1e4)) | 0; hk = `|h${f.hull.length}:${h >>> 0}`; }
  const tg = f.toeGap ? "|g" + [...f.toeGap.base, ...f.toeGap.top].map(n).join(",") : "";
  return base + prof + hk + tg;
}

/** The same foot scaled (e.g. real metres -> a host's body space). */
export function scaleFoot(f: FootSpec, s: number): FootSpec {
  const m = (c: readonly number[]) => c.map((v) => v * s);
  return {
    length: f.length * s, back: f.back * s, ankle: f.ankle * s, ballWidth: f.ballWidth * s, heelWidth: f.heelWidth * s, instep: f.instep * s,
    leg: { rx: f.leg.rx * s, rz: f.leg.rz * s, ...(f.leg.x !== undefined ? { x: f.leg.x * s } : {}), ...(f.leg.z !== undefined ? { z: f.leg.z * s } : {}) },
    ...(f.centre ? { centre: { heel: f.centre.heel * s, ball: f.centre.ball * s } } : {}),
    ...(f.toeGap ? { toeGap: { base: f.toeGap.base.map((v) => v * s) as [number, number, number], top: f.toeGap.top.map((v) => v * s) as [number, number, number] } } : {}),
    ...(f.profile ? { profile: { z: m(f.profile.z), lat: m(f.profile.lat), med: m(f.profile.med), top: m(f.profile.top),
      ...(f.profile.leg ? { leg: { y: m(f.profile.leg.y), x0: m(f.profile.leg.x0), x1: m(f.profile.leg.x1), z0: m(f.profile.leg.z0), z1: m(f.profile.leg.z1) } } : {}) } } : {}),
  };
}
