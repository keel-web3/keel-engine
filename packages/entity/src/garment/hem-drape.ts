// Garment program `garment/hem-drape` (SYSTEM.md §9.z): a pant hem drapes round the shoe as cloth. Not a rigid cut
// tube: a small ring of cloth (R rows x N columns round the shin) whose top row is pinned to the pant leg's own cone (the
// seam: the leg above it stays the garment mesh) and whose rows below hang free, hold the pant's fixed length along the
// leg path, bend like denim, fall under gravity and collide with the shoe's field all the way round (vamp, quarters,
// heel counter, heel block, sole; garment/shoe-field.ts), the shin under the pant and the floor. What comes out is the
// §9.x state: a soft break over the vamp at the front, the drape over the heel counter at the back, folds stacking when
// the pant is long; never a hole at the back, never into the shoe.
//
// Solver: position-based dynamics (XPBD for the soft constraints) on a fixed 30 Hz tick, Gauss-Seidel in a fixed order,
// only + - * / sqrt and KEEL dmath trig: deterministic per seed and pose history, warm-started frame to frame; a cold
// start (a still, a cut, a tier change up) is the analytic conform plus a settle, so a still and a played take agree.
// Every frame the ring is first carried rigidly with the leg and the shoe (each particle by its row: the seam's frame at
// the top, the shoe's at the hem), so the frames between ticks follow the foot without a lag; a ring's `phase` offsets
// its tick by half (left and right legs alternate frames). The per-frame cost is capped (hemBudget): the farthest hero
// drops to near when the frame's hems would pass HEM_FRAME_CAP_MS at the phone proxy.
// Tiers (SCREEN_TIERS): hero full solve, near fewer iterations, mid the analytic conform only, far nothing (the leg keeps
// its cone hem). Only the ring is computed; nothing is baked.
import { dcos, dsin } from "@keel-engine/core/dmath";
import { SCREEN_TIERS } from "@keel-engine/lod";
import { SURFACE_CLASSES } from "../contact/table.ts";
import { placedDistance, placedValue, type PlacedField, type V3 } from "./shoe-field.ts";

export type { V3 } from "./shoe-field.ts";
export type HemTier = "hero" | "near" | "mid" | "far";
export type HemFit = "skinny" | "slim" | "straight" | "baggy";
/** SYSTEM.md §9.x hem states. `tucked` and `cuffed` are recipe states: the ring is not used for a tucked hem. */
export type HemState = "over-break" | "stack" | "tucked" | "cuffed" | "cropped";

/** Per tier: the solver tick (s), constraint iterations per tick, the cold-start settle (ticks). */
export const HEM_TIER_SOLVE = {
  hero: { tick: 1 / 30, iterations: 5, settle: 40 },
  near: { tick: 1 / 30, iterations: 3, settle: 24 },
} as const;

/** The denim's laws from the §9 class table: wall thickness, friction on leather (shoe), skin (bare foot) and floor. */
export function denimLaws() {
  const T = SURFACE_CLASSES, denim = T.cls("fabric.denim");
  const fr = (b: string) => { const f = T.law("fabric.denim", b).friction; return { s: f.static, k: f.kinetic }; };
  return { wall: denim.thickness, shoe: fr("fabric.leather"), skin: fr("skin"), floor: fr("rigid") };
}

export interface HemSpec {
  readonly fit: HemFit;
  /** rows (the seam row included) and columns round the leg; default 8 x 20 */
  readonly rows?: number; readonly cols?: number;
  /** the seam's distance above the ankle along the shin (m): above every shaft's collar; default 12 cm */
  readonly seamAbove?: number;
  /** Designed hem above the ankle along the shin (m). Zero is full length. */
  readonly hemAbove?: number;
  /** the pant leg's radius at the knee (shin side) and its hem opening (m): clothing's PANT_PROFILES kneeShin, hemBooted */
  readonly kneeR: number; readonly hemR: number;
  /** cloth wall (m); default the class table's fabric.denim thickness */
  readonly wall?: number;
  /** the hem's length past the ankle along the leg path (m): clothing's wardrobe.bottom.break */
  readonly breakAllowance: number;
  /** the leg under the pant (skin + sock, m) at the knee and the ankle */
  readonly skinKnee?: number; readonly skinAnkle?: number;
  /** standoff from every collider beyond half the wall (m); default 2 mm (§9) */
  readonly standoff?: number;
  /** extra particle radius for the render surface's sag between particles (m); default 1.5 mm */
  readonly margin?: number;
  /** seed: the folds' phase (+-3 mm a column in the conform), so left and right do not stack alike */
  readonly seed?: number;
  /** soft constraints' compliance (XPBD alpha, m/N): bend along the leg, round the ring, shear */
  readonly compliance?: { readonly bend?: number; readonly ring?: number; readonly shear?: number };
  /** velocity damping per 60 Hz step (0..1; scaled to the tier's tick) */
  readonly damping?: number;
  /** 0 or 1: the tick's phase (half a tick apart: a pair of legs alternates frames) */
  readonly phase?: number;
}

export interface HemFrame {
  /** knee and ankle joints (solve space: y up, gravity -y) */
  readonly knee: V3; readonly ankle: V3;
  /** the foot's forward (solve space): column 0 faces it */
  readonly forward: V3;
  /** knee and hip flexion (rad, 0 straight): the pant rides up the shin seated (fixed length along the leg path) */
  readonly kneeFlex?: number; readonly hipFlex?: number;
  /** the shoe (and bare foot) this frame */
  readonly shoe?: PlacedField | null;
  readonly floorY: number;
  /** frame time (s) */
  readonly dt: number;
  readonly tier: HemTier;
}

/** Ride-up of the hem for a pose (m): fabric pulled round the bent knee and hip (fixed length along the leg path). The
 *  bent knee lengthens the front's path over the kneecap and shortens the back's, so the back keeps slack: a column's
 *  ride-up is the fitted one at the front and the sides, less `back` of it toward the heel (1 - back max(0, -cos angle
 *  from the toe)). A uniform ride-up lifted the back of a seated straight hem 4-8 mm clear of the boot's collar; sharing
 *  it (the front 1.5x) opened the seated front instead. */
export const RIDE_UP = { knee: 0.03, hip: 0.012, back: 0.5 } as const;
/** Clearance past the particle radius (m) beyond which a particle cannot put the render surface between it and its
 *  neighbours into the shoe: a B-spline stays in its control hull, and a convex shoe bulges between two resting
 *  particles by span^2 / 8 r (about 2.5 mm at a 2 cm span over a 2 cm heel radius); 6 mm still left samples drawn
 *  1.04 mm in on the rig's takes, 8 mm keeps every drawn frame within 1 mm. The diagnose judges the drawn surface. */
const NEAR = 0.008;
const SQRT3 = Math.sqrt(3);
export const rideUp = (kneeFlex = 0, hipFlex = 0) => RIDE_UP.knee * Math.max(0, kneeFlex) + RIDE_UP.hip * Math.max(0, hipFlex);

const hash01 = (seed: number, i: number) => {
  let h = Math.imul((seed >>> 0) ^ Math.imul(i + 1, 0x9e3779b9), 0x85ebca6b) >>> 0;
  h = Math.imul(h ^ (h >>> 13), 0xc2b2ae35) >>> 0; h ^= h >>> 16;
  return (h >>> 0) / 4294967296;
};

export interface HemDrapeStats { ticks: number; iterations: number; constraints: number; lookups: number; ms: number; cold: boolean }

/** One pant leg's hem ring. */
export class HemDrape {
  readonly R: number; readonly N: number; readonly spec: Required<Omit<HemSpec, "compliance">> & { compliance: { bend: number; ring: number; shear: number } };
  /** particle positions (solve space), row-major: index = row * N + col */
  readonly x: Float64Array; readonly xp: Float64Array;
  /** per particle: 0 free, 1 on the shoe, 2 on skin (bare foot), 3 on the floor, 4 on the shin; contact depth, normal */
  readonly contact: Uint8Array; readonly depth: Float64Array; readonly cn: Float64Array;
  /** the particle radius against colliders (m): half the wall plus the standoff */
  readonly rad: number;
  readonly laws: ReturnType<typeof denimLaws>;
  /** the last frame's state and tier ("far": inactive) */
  tier: HemTier = "far";
  warm = false;
  readonly stats: HemDrapeStats = { ticks: 0, iterations: 0, constraints: 0, lookups: 0, ms: 0, cold: false };
  // constraints (fixed order): a, b, rest, compliance (0: hard), kind (0 bilateral, 1 stretch-only with a floor), lambda
  private ca: Int32Array; private cb: Int32Array; private crest: Float64Array; private calpha: Float64Array; private ckind: Uint8Array; private clam: Float64Array;
  private atil: Float64Array; private invMass: Float64Array;
  private cosA: Float64Array; private sinA: Float64Array; private phase: Float64Array;
  /** this frame's geometry */
  readonly axis: V3 = [0, -1, 0]; readonly e1: V3 = [0, 0, 1]; readonly e2: V3 = [1, 0, 0]; readonly seam: V3 = [0, 0, 0];
  seamR = 0; length = 0; seamAbove = 0; /** per column: its free length (the ride-up shared round the ring) */ colLength = new Float64Array(0); private lastSeam: V3 = [0, 0, 0]; private lastPin: Float64Array;
  private ring0: number[] = [];
  /** the carry: each particle in the shoe's built frame and in the seam's frame (axis, e1, e2) at the last frame */
  private locS: Float64Array; private locL: Float64Array; private hasLoc = false; private acc = 0; private pinNow: Float64Array;

  constructor(spec: HemSpec) {
    const laws = denimLaws();
    this.laws = laws;
    this.spec = {
      fit: spec.fit, rows: spec.rows ?? 8, cols: spec.cols ?? 20, seamAbove: spec.seamAbove ?? 0.12, hemAbove: Math.max(0,spec.hemAbove??0), kneeR: spec.kneeR, hemR: spec.hemR,
      wall: spec.wall ?? laws.wall, breakAllowance: spec.breakAllowance, skinKnee: spec.skinKnee ?? 0.045, skinAnkle: spec.skinAnkle ?? 0.036,
      standoff: spec.standoff ?? 0.002, margin: spec.margin ?? 0.0015, seed: spec.seed ?? 0, damping: spec.damping ?? 0.06, phase: spec.phase ?? 0,
      compliance: { bend: spec.compliance?.bend ?? 4e-6, ring: spec.compliance?.ring ?? 1e-6, shear: spec.compliance?.shear ?? 2e-6 },
    };
    const R = this.R = this.spec.rows, N = this.N = this.spec.cols, P = R * N;
    this.x = new Float64Array(P * 3); this.xp = new Float64Array(P * 3); this.lastPin = new Float64Array(N * 3); this.pinNow = new Float64Array(N * 3);
    this.locS = new Float64Array(P * 3); this.locL = new Float64Array(P * 3);
    this.contact = new Uint8Array(P); this.depth = new Float64Array(P); this.cn = new Float64Array(P * 3);
    this.rad = this.spec.wall / 2 + this.spec.standoff + this.spec.margin;
    this.cosA = new Float64Array(N); this.sinA = new Float64Array(N); this.phase = new Float64Array(N);
    for (let j = 0; j < N; j++) { const a = 2 * Math.PI * j / N; this.cosA[j] = dcos(a); this.sinA[j] = dsin(a); this.phase[j] = (hash01(this.spec.seed, j) - 0.5) * 0.006; }
    // constraints, in this order: column edges (hard), ring edges (stretch-only, hard), column bend skips, ring skips,
    // shear diagonals (soft)
    const a: number[] = [], b: number[] = [], kind: number[] = [], alpha: number[] = [];
    const id = (i: number, j: number) => i * N + ((j % N) + N) % N;
    const C = this.spec.compliance;
    for (let i = 0; i < R - 1; i++) for (let j = 0; j < N; j++) { a.push(id(i, j)); b.push(id(i + 1, j)); kind.push(0); alpha.push(0); }
    for (let i = 1; i < R; i++) for (let j = 0; j < N; j++) { a.push(id(i, j)); b.push(id(i, j + 1)); kind.push(1); alpha.push(0); }
    for (let i = 0; i < R - 2; i++) for (let j = 0; j < N; j++) { a.push(id(i, j)); b.push(id(i + 2, j)); kind.push(0); alpha.push(C.bend); }
    for (let i = 1; i < R; i++) for (let j = 0; j < N; j++) { a.push(id(i, j)); b.push(id(i, j + 2)); kind.push(0); alpha.push(C.ring); }
    // (one diagonal a quad, its direction alternating by row: no handedness in the drape)
    for (let i = 0; i < R - 1; i++) for (let j = 0; j < N; j++) {
      if (i & 1) { a.push(id(i, j + 1)); b.push(id(i + 1, j)); } else { a.push(id(i, j)); b.push(id(i + 1, j + 1)); }
      kind.push(0); alpha.push(C.shear);
    }
    const M = a.length;
    this.ca = Int32Array.from(a); this.cb = Int32Array.from(b); this.ckind = Uint8Array.from(kind); this.calpha = Float64Array.from(alpha);
    this.crest = new Float64Array(M); this.clam = new Float64Array(M); this.atil = new Float64Array(M);
    this.invMass = new Float64Array(P); for (let k = N; k < P; k++) this.invMass[k] = 1;
  }

  /** The rest tube's radius at row i (m): the pant cone continued from the seam to the hem opening, then the opening. */
  radiusAt(i: number): number {
    const s = this.spec, t = Math.min(1, (i / (this.R - 1)) * this.length / Math.max(.01,s.seamAbove-s.hemAbove));
    return this.seamR + (s.hemR - this.seamR) * t;
  }

  /** This frame's leg geometry: axis, the ring's frame, the seam, the free length; the constraints' rest lengths. */
  private frameGeometry(f: HemFrame): void {
    const s = this.spec, R = this.R, N = this.N;
    const ax = f.ankle[0] - f.knee[0], ay = f.ankle[1] - f.knee[1], az = f.ankle[2] - f.knee[2], L = Math.sqrt(ax * ax + ay * ay + az * az) || 1;
    const a = this.axis; a[0] = ax / L; a[1] = ay / L; a[2] = az / L;
    // column 0 faces the foot's forward, square to the shin
    const fd = f.forward[0] * a[0] + f.forward[1] * a[1] + f.forward[2] * a[2];
    let e1x = f.forward[0] - a[0] * fd, e1y = f.forward[1] - a[1] * fd, e1z = f.forward[2] - a[2] * fd;
    const l1 = Math.sqrt(e1x * e1x + e1y * e1y + e1z * e1z) || 1; e1x /= l1; e1y /= l1; e1z /= l1;
    this.e1[0] = e1x; this.e1[1] = e1y; this.e1[2] = e1z;
    this.e2[0] = a[1] * e1z - a[2] * e1y; this.e2[1] = a[2] * e1x - a[0] * e1z; this.e2[2] = a[0] * e1y - a[1] * e1x;
    const above = Math.min(s.seamAbove, 0.8 * L);
    this.seamAbove = above;
    this.seam[0] = f.ankle[0] - a[0] * above; this.seam[1] = f.ankle[1] - a[1] * above; this.seam[2] = f.ankle[2] - a[2] * above;
    const crop=Math.min(s.hemAbove,Math.max(0,above-.025));
    const hanging=above-crop;
    this.seamR = s.kneeR + (s.hemR - s.kneeR) * ((L - above) / (L-crop));
    const ru = rideUp(f.kneeFlex, f.hipFlex);
    if (this.colLength.length !== N) this.colLength = new Float64Array(N);
    let sum = 0;
    for (let j = 0; j < N; j++) { const c = this.cosA[j]!; sum += this.colLength[j] = Math.max(0.5 * hanging, hanging + s.breakAllowance - ru * (1 - RIDE_UP.back * Math.max(0, -c))); }
    // (the mean column: the rest tube's flare and the compression measure read it)
    this.length = sum / N;
    const H = this.colLength, M = this.crest.length;
    const r: number[] = []; for (let i = 0; i < R; i++) r.push(this.radiusAt(i));
    this.ring0 = r;
    let m = 0;
    const sin1 = dsin(Math.PI / N), sin2 = dsin(2 * Math.PI / N);
    for (let i = 0; i < R - 1; i++) for (let j = 0; j < N; j++) { const h = H[j]! / (R - 1); this.crest[m++] = Math.sqrt(h * h + (r[i + 1]! - r[i]!) ** 2); }
    for (let i = 1; i < R; i++) { const d = 2 * r[i]! * sin1; for (let j = 0; j < N; j++) this.crest[m++] = d; }
    for (let i = 0; i < R - 2; i++) for (let j = 0; j < N; j++) { const h = H[j]! / (R - 1); this.crest[m++] = Math.sqrt(4 * h * h + (r[i + 2]! - r[i]!) ** 2); }
    for (let i = 1; i < R; i++) { const d = 2 * r[i]! * sin2; for (let j = 0; j < N; j++) this.crest[m++] = d; }
    for (let i = 0; i < R - 1; i++) {
      // the diagonal from (i, j) to (i + 1, j + 1) on the rest tube
      const c0 = r[i]!, c1 = r[i + 1]!, ca = dcos(2 * Math.PI / N);
      for (let j = 0; j < N; j++) { const h = (H[j]! + H[(j + 1) % N]!) / 2 / (R - 1); this.crest[m++] = Math.sqrt(h * h + c0 * c0 + c1 * c1 - 2 * c0 * c1 * ca); }
    }
    if (m !== M) throw new Error("hem-drape: constraint count");
  }

  /** The seam row's pinned positions for this frame. */
  private pin(out: Float64Array): void {
    const N = this.N, r = this.seamR;
    for (let j = 0; j < N; j++) {
      const c = this.cosA[j]!, s = this.sinA[j]!;
      out[j * 3] = this.seam[0] + r * (c * this.e1[0] + s * this.e2[0]);
      out[j * 3 + 1] = this.seam[1] + r * (c * this.e1[1] + s * this.e2[1]);
      out[j * 3 + 2] = this.seam[2] + r * (c * this.e1[2] + s * this.e2[2]);
    }
  }

  // ---- collision -----------------------------------------------------------------------------------------------------
  private _p: V3 = [0, 0, 0]; private _n: V3 = [0, 0, 0]; private _tag = new Uint8Array(1);
  /** the shoe field's bounding sphere this frame (solve space): particles outside it skip the lookup */
  private sc: V3 = [0, 0, 0]; private sr2 = 0;
  /** per particle: the clearance at its last shoe lookup (0: look) and where it was */
  private clear: Float64Array = new Float64Array(0); private lastP: Float64Array = new Float64Array(0);
  /** per particle: its last known-outside position this frame (the swept resolve's start) */
  private safe: Float64Array = new Float64Array(0); private safeOk: Uint8Array = new Uint8Array(0);
  private bound(f: HemFrame): void {
    if (!f.shoe) return;
    const F = f.shoe.field, c = F.cell, hx = (F.dims[0] - 1) * c / 2, hy = (F.dims[1] - 1) * c / 2, hz = (F.dims[2] - 1) * c / 2;
    f.shoe.pose.fwd([F.origin[0] + hx, F.origin[1] + hy, F.origin[2] + hz], this.sc);
    const r = Math.sqrt(hx * hx + hy * hy + hz * hz) + this.rad + 0.01; this.sr2 = r * r;
  }
  /** Push particle k out of the shin, the shoe and the floor; record its contact. */
  private collide(k: number, f: HemFrame, knee: V3): void {
    const x = this.x, o = k * 3, rad = this.rad, s = this.spec;
    let px = x[o]!, py = x[o + 1]!, pz = x[o + 2]!;
    let kind = 0, depth = 0, nx = 0, ny = 0, nz = 0;
    // the shin under the pant (a cone knee -> ankle, continued 4 cm under the ankle into the shoe's collar)
    {
      const a = this.axis, L = Math.sqrt((f.ankle[0] - knee[0]) ** 2 + (f.ankle[1] - knee[1]) ** 2 + (f.ankle[2] - knee[2]) ** 2);
      let t = (px - knee[0]) * a[0] + (py - knee[1]) * a[1] + (pz - knee[2]) * a[2];
      if (t > L + 0.04) t = L + 0.04; if (t < 0) t = 0;
      const cx = knee[0] + a[0] * t, cy = knee[1] + a[1] * t, cz = knee[2] + a[2] * t;
      let rx = px - cx, ry = py - cy, rz = pz - cz; const rl = Math.sqrt(rx * rx + ry * ry + rz * rz);
      const rr = s.skinKnee + (s.skinAnkle - s.skinKnee) * Math.min(1, t / L) + rad;
      if (rl < rr) {
        if (rl > 1e-9) { rx /= rl; ry /= rl; rz /= rl; } else { rx = this.e1[0]; ry = this.e1[1]; rz = this.e1[2]; }
        const dd = rr - rl; px += rx * dd; py += ry * dd; pz += rz * dd; kind = 4; depth = dd; nx = rx; ny = ry; nz = rz;
      }
    }
    // the floor before the shoe: a particle the floor lifts into a sole's welt is then pushed out of it sideways
    if (py < f.floorY + rad) { const dd = f.floorY + rad - py; py += dd; if (dd >= depth) { kind = 3; depth = dd; nx = 0; ny = 1; nz = 0; } }
    // (temporal coherence, §9: the sampled field is sqrt3-Lipschitz, so a particle that has moved less than its last
    // clearance past the radius / sqrt3 since its last lookup cannot touch; the clearance is kept per particle and reset each frame)
    const lp = this.lastP, cl = this.clear[k]!;
    // (sqrt3: the sampled field's Lipschitz constant, as pushSurfaceOut's skip)
    const mv = cl > 0 ? SQRT3 * Math.sqrt((px - lp[o]!) ** 2 + (py - lp[o + 1]!) ** 2 + (pz - lp[o + 2]!) ** 2) : 0;
    if (f.shoe && cl - mv <= rad && (px - this.sc[0]) ** 2 + (py - this.sc[1]) ** 2 + (pz - this.sc[2]) ** 2 < this.sr2) {
      const p = this._p; p[0] = px; p[1] = py; p[2] = pz;
      let d = placedDistance(f.shoe, p, this._n, this._tag);
      this.stats.lookups++;
      const sf = this.safe;
      if (d < 0 && this.safeOk[k]) {
        // swept (§9): it crossed a wall since its last known-outside position; back along that path to the crossing (a
        // nearest-surface push from deep inside can exit the wrong side: out through a sole's bottom)
        let ax = sf[o]!, ay = sf[o + 1]!, az = sf[o + 2]!, bx = px, by = py, bz = pz;
        for (let it = 0; it < 6; it++) {
          p[0] = (ax + bx) / 2; p[1] = (ay + by) / 2; p[2] = (az + bz) / 2;
          if (placedDistance(f.shoe, p, this._n) < 0) { bx = p[0]; by = p[1]; bz = p[2]; } else { ax = p[0]; ay = p[1]; az = p[2]; }
        }
        this.stats.lookups += 6;
        px = ax; py = ay; pz = az; p[0] = px; p[1] = py; p[2] = pz;
        d = placedDistance(f.shoe, p, this._n, this._tag); this.stats.lookups++;
      }
      this.clear[k] = d; lp[o] = px; lp[o + 1] = py; lp[o + 2] = pz;
      if (d < rad) {
        const n = this._n, nl = Math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (nl > 1e-9) {
          const dd = rad - d; px += n[0] / nl * dd; py += n[1] / nl * dd; pz += n[2] / nl * dd;
          if (dd >= depth) { kind = this._tag[0] === 1 ? 2 : 1; depth = dd; nx = n[0] / nl; ny = n[1] / nl; nz = n[2] / nl; }
          // pushed under the floor (out through a sole's bottom): back up to the floor and out sideways, along the
          // normal's level part, until clear (a particle is never trapped between a sole and the floor)
          if (py < f.floorY + rad) {
            py = f.floorY + rad;
            for (let pass = 0; pass < 3; pass++) {
              p[0] = px; p[1] = py; p[2] = pz;
              const d2 = placedDistance(f.shoe, p, n); this.stats.lookups++;
              if (d2 >= rad) break;
              let hx = n[0], hz = n[2]; const hl = Math.sqrt(hx * hx + hz * hz);
              if (hl < 1e-6) { hx = px - f.ankle[0]; hz = pz - f.ankle[2]; const l2 = Math.sqrt(hx * hx + hz * hz) || 1; hx /= l2; hz /= l2; } else { hx /= hl; hz /= hl; }
              px += hx * (rad - d2 + 0.001); pz += hz * (rad - d2 + 0.001);
            }
            this.clear[k] = 0;
          }
        }
      }
    }
    if (f.shoe) {
      // the last known-outside position (a skipped lookup is outside by the Lipschitz bound)
      const cl2 = this.clear[k]!;
      if (cl2 >= 0 || !this.safeOk[k]) { if (cl2 >= 0) { this.safe[o] = px; this.safe[o + 1] = py; this.safe[o + 2] = pz; this.safeOk[k] = 1; } }
    }
    x[o] = px; x[o + 1] = py; x[o + 2] = pz;
    if (kind) { this.contact[k] = kind; this.depth[k] = Math.max(this.depth[k]!, depth); this.cn[o] = nx; this.cn[o + 1] = ny; this.cn[o + 2] = nz; }
  }

  // ---- the solve -----------------------------------------------------------------------------------------------------
  private tick(f: HemFrame, dt: number, iterations: number, pinFrom: Float64Array, pinTo: Float64Array, u: number, damping: number): void {
    const R = this.R, N = this.N, x = this.x, xp = this.xp, P = R * N, g = 9.81 * dt * dt, keep = 1 - damping;
    // integrate (position Verlet); the seam row follows its pin
    for (let k = N; k < P; k++) {
      const o = k * 3;
      const vx = (x[o]! - xp[o]!) * keep, vy = (x[o + 1]! - xp[o + 1]!) * keep, vz = (x[o + 2]! - xp[o + 2]!) * keep;
      xp[o] = x[o]!; xp[o + 1] = x[o + 1]!; xp[o + 2] = x[o + 2]!;
      x[o] += vx; x[o + 1] += vy - g; x[o + 2] += vz;
    }
    for (let j = 0; j < N; j++) for (let c = 0; c < 3; c++) {
      const o = j * 3 + c; xp[o] = x[o]!; x[o] = pinFrom[o]! + (pinTo[o]! - pinFrom[o]!) * u;
    }
    this.contact.fill(0); this.depth.fill(0);
    const ca = this.ca, cb = this.cb, crest = this.crest, ckind = this.ckind, calpha = this.calpha, lam = this.clam, at = this.atil, W = this.invMass;
    const M = ca.length, idt2 = 1 / (dt * dt), knee = f.knee;
    lam.fill(0);
    for (let m = 0; m < M; m++) at[m] = calpha[m]! * idt2;
    for (let it = 0; it < iterations; it++) {
      for (let m = 0; m < M; m++) {
        const ia = ca[m]!, ib = cb[m]!, wa = W[ia]!, wb = W[ib]!, w = wa + wb;
        if (w === 0) continue;
        const oa = ia * 3, ob = ib * 3;
        const dx = x[ob]! - x[oa]!, dy = x[ob + 1]! - x[oa + 1]!, dz = x[ob + 2]! - x[oa + 2]!;
        const d = Math.sqrt(dx * dx + dy * dy + dz * dz);
        if (d < 1e-12) continue;
        const rest = crest[m]!;
        let C = d - rest;
        if (ckind[m] === 1) {
          // round the ring: no stretch past 2 %, gathers down to 55 % (the hem narrows round the heel, never balloons)
          if (C > 0.02 * rest) C -= 0.02 * rest; else if (d < 0.55 * rest) C = d - 0.55 * rest; else continue;
        }
        const al = at[m]!;
        let dl: number;
        if (al > 0) { dl = (-C - al * lam[m]!) / (w + al); lam[m] += dl; } else dl = -C / w;
        const k = dl / d, sx = dx * k, sy = dy * k, sz = dz * k;
        x[oa] -= sx * wa; x[oa + 1] -= sy * wa; x[oa + 2] -= sz * wa;
        x[ob] += sx * wb; x[ob + 1] += sy * wb; x[ob + 2] += sz * wb;
      }
      this.stats.constraints += M;
      for (let k = N; k < P; k++) this.collide(k, f, knee);
    }
    // friction on the contacts: static under mu_s x depth, else the tangential step cut by mu_k x depth
    for (let k = N; k < P; k++) {
      const c = this.contact[k]!; if (!c || c === 4) continue;
      const mu = c === 2 ? this.laws.skin : c === 3 ? this.laws.floor : this.laws.shoe;
      const o = k * 3, n0 = this.cn[o]!, n1 = this.cn[o + 1]!, n2 = this.cn[o + 2]!;
      let tx = x[o]! - xp[o]!, ty = x[o + 1]! - xp[o + 1]!, tz = x[o + 2]! - xp[o + 2]!;
      const dn = tx * n0 + ty * n1 + tz * n2; tx -= n0 * dn; ty -= n1 * dn; tz -= n2 * dn;
      const tl = Math.sqrt(tx * tx + ty * ty + tz * tz), dep = this.depth[k]!;
      if (tl < 1e-12) continue;
      const cut = tl < mu.s * dep ? 1 : Math.min(1, mu.k * dep / tl);
      x[o] -= tx * cut; x[o + 1] -= ty * cut; x[o + 2] -= tz * cut;
    }
    // one projection pass on the shoe contacts after friction: a tangential step over a concave join (the shaft into the
    // heel counter) ends inside; out along the field's normal to the radius, the bookkeeping (contact, depth, the swept
    // start) left as the iterations set it
    if (f.shoe) {
      const p = this._p, n = this._n, rad = this.rad;
      for (let k = N; k < P; k++) {
        const c = this.contact[k]!; if (c !== 1 && c !== 2) continue;
        const o = k * 3; p[0] = x[o]!; p[1] = x[o + 1]!; p[2] = x[o + 2]!;
        const d = placedDistance(f.shoe, p, n); this.stats.lookups++;
        if (d >= rad) continue;
        const nl = Math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (nl < 1e-9) continue;
        const dd = rad - d; x[o] += n[0] / nl * dd; x[o + 1] += n[1] / nl * dd; x[o + 2] += n[2] / nl * dd;
        if (x[o + 1]! < f.floorY + rad) x[o + 1] = f.floorY + rad;
      }
    }
    this.stats.ticks++; this.stats.iterations += iterations;
  }

  /** The analytic conform (the mid tier; the cold start of the others): each column marched down the rest tube from the
   *  seam, sagging toward gravity, sliding over the shoe's offset surface and the floor at its fixed length; where the
   *  floor stops it, the rest stacks in folds outward. */
  conform(f: HemFrame): void {
    const R = this.R, N = this.N, x = this.x, rad = this.rad, a = this.axis;
    const pinned = this.lastPin; this.pin(pinned);
    const p: V3 = [0, 0, 0], n: V3 = [0, 0, 0];
    for (let j = 0; j < N; j++) {
      const h = this.colLength[j]! / (R - 1);
      const c = this.cosA[j]!, s = this.sinA[j]!;
      const ox = c * this.e1[0] + s * this.e2[0], oy = c * this.e1[1] + s * this.e2[1], oz = c * this.e1[2] + s * this.e2[2];
      let qx = pinned[j * 3]!, qy = pinned[j * 3 + 1]!, qz = pinned[j * 3 + 2]!;
      x[j * 3] = qx; x[j * 3 + 1] = qy; x[j * 3 + 2] = qz;
      let folds = 0;
      for (let i = 1; i < R; i++) {
        const r0 = this.ring0[i - 1]!, r1 = this.ring0[i]! + (i === R - 1 ? 0 : this.phase[j]!);
        // the rest step: down the axis and out by the flare; sag: gravity's share grows down the column
        const sag = 0.35 * (i / (R - 1));
        let dx = a[0] * h + ox * (r1 - r0), dy = a[1] * h + oy * (r1 - r0) - sag * h, dz = a[2] * h + oz * (r1 - r0);
        let l = Math.sqrt(dx * dx + dy * dy + dz * dz); dx /= l; dy /= l; dz /= l;
        // marched in quarter steps (a shoe's wall is thinner than a row step), each slid over the shoe and the floor
        // and put back on its own sphere (the column's fixed length)
        let blocked = false, sx = qx, sy = qy, sz = qz;
        const hq = h / 4;
        for (let sub = 0; sub < 4; sub++) {
          p[0] = sx + dx * hq; p[1] = sy + dy * hq; p[2] = sz + dz * hq;
          for (let pass = 0; pass < 2; pass++) {
            if (f.shoe) {
              const d = placedDistance(f.shoe, p, n); this.stats.lookups++;
              if (d < rad) { const nl = Math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) || 1; p[0] += n[0] / nl * (rad - d); p[1] += n[1] / nl * (rad - d); p[2] += n[2] / nl * (rad - d); }
            }
            if (p[1] < f.floorY + rad) { p[1] = f.floorY + rad; blocked = true; }
            const ex = p[0] - sx, ey = p[1] - sy, ez = p[2] - sz, el = Math.sqrt(ex * ex + ey * ey + ez * ez) || 1;
            p[0] = sx + ex * hq / el; p[1] = sy + ey * hq / el; p[2] = sz + ez * hq / el;
          }
          // the next quarter keeps the slid direction, bent back toward the rest step (the cloth follows the surface)
          const ex = p[0] - sx, ey = p[1] - sy, ez = p[2] - sz, el = Math.sqrt(ex * ex + ey * ey + ez * ez) || 1;
          dx = 0.5 * dx + 0.5 * ex / el; dy = 0.5 * dy + 0.5 * ey / el; dz = 0.5 * dz + 0.5 * ez / el;
          l = Math.sqrt(dx * dx + dy * dy + dz * dz) || 1; dx /= l; dy /= l; dz /= l;
          sx = p[0]; sy = p[1]; sz = p[2];
        }
        if (blocked && p[1] < f.floorY + rad + 0.25 * h) {
          // on the floor: the rest of the length folds up and out (a stack), alternating
          folds++;
          const out = 0.45 * h, up = (folds & 1 ? 0.55 : 0.25) * h;
          p[0] = qx + ox * out; p[1] = Math.max(qy - 0.1 * h, f.floorY + rad) + up * 0.2; p[2] = qz + oz * out;
          if (f.shoe) for (let pass = 0; pass < 3; pass++) {
            const d = placedDistance(f.shoe, p, n); this.stats.lookups++;
            if (d >= rad) break;
            const nl = Math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) || 1; p[0] += n[0] / nl * (rad - d); p[1] += n[1] / nl * (rad - d); p[2] += n[2] / nl * (rad - d);
            if (p[1] < f.floorY + rad) p[1] = f.floorY + rad;
          }
        }
        x[(i * N + j) * 3] = p[0]; x[(i * N + j) * 3 + 1] = p[1]; x[(i * N + j) * 3 + 2] = p[2];
        qx = p[0]; qy = p[1]; qz = p[2];
      }
    }
    this.xp.set(this.x);
    this.contact.fill(0); this.depth.fill(0);
    const knee = f.knee;
    for (let k = N; k < R * N; k++) this.collide(k, f, knee);
  }

  /** Step one frame. Returns the tier actually run. */
  step(f: HemFrame): HemTier {
    const t0 = typeof performance !== "undefined" ? performance.now() : Date.now();
    this.stats.ticks = 0; this.stats.iterations = 0; this.stats.constraints = 0; this.stats.lookups = 0; this.stats.cold = false;
    const prevSeam: V3 = [this.seam[0], this.seam[1], this.seam[2]], prevTier = this.tier;
    this.frameGeometry(f);
    this.bound(f);
    // (the shoe moved with the foot since the last frame: every particle looks again once)
    if (this.clear.length !== this.R * this.N) { this.clear = new Float64Array(this.R * this.N); this.lastP = new Float64Array(this.R * this.N * 3); this.safe = new Float64Array(this.R * this.N * 3); this.safeOk = new Uint8Array(this.R * this.N); }
    this.clear.fill(0); this.safeOk.fill(0);
    if (f.tier === "far") { this.tier = "far"; this.warm = false; this.hasLoc = false; return "far"; }
    if (f.tier === "mid") { this.conform(f); this.tier = "mid"; this.warm = false; this.hasLoc = false; this.finish(t0); return "mid"; }
    const S = HEM_TIER_SOLVE[f.tier];
    const jump = Math.sqrt((prevSeam[0] - this.seam[0]) ** 2 + (prevSeam[1] - this.seam[1]) ** 2 + (prevSeam[2] - this.seam[2]) ** 2);
    const rank = (t: HemTier) => (t === "hero" ? 0 : t === "near" ? 1 : t === "mid" ? 2 : 3);
    const to = this.pinNow; this.pin(to);
    // (damping is per 60 Hz step: compounded over the tick)
    const damp = 1 - Math.pow(1 - this.spec.damping, S.tick * 60);
    if (!this.warm || jump > 0.08 || rank(f.tier) < rank(prevTier) && prevTier !== "near" && prevTier !== "hero") {
      // cold: the conform, then a settle in place (heavier damping, the pins still)
      this.conform(f);
      // (the settle at 60 Hz: a cold drape falls from the conform, and the finer step keeps it out of the shoe)
      for (let t = 0; t < S.settle; t++) this.tick(f, 1 / 60, S.iterations, to, to, 1, 0.25);
      this.stats.cold = true;
      this.acc = this.spec.phase ? S.tick / 2 : 0;
      this.lastPin.set(to);
    } else {
      // carried with the leg and the shoe to this frame's pose, then the ticks that fall due
      this.carry(f, to);
      this.acc += f.dt;
      let ticks = Math.floor((this.acc + 1e-9) / S.tick);
      this.acc -= ticks * S.tick;
      if (ticks > 2) ticks = 2;
      if (ticks > 0) {
        const from = this.lastPin;
        // (the pins were carried exactly; the ticks run from this frame's start to its end with the pins held)
        for (let t = 0; t < ticks; t++) this.tick(f, S.tick, S.iterations, to, to, 1, damp);
        from.set(to);
        this.store(f);
      }
      return this.done(f, t0);
    }
    this.store(f);
    return this.done(f, t0);
  }
  private done(f: HemFrame, t0: number): HemTier { this.tier = f.tier; this.warm = true; this.finish(t0); return f.tier; }

  /** Each particle where the leg and the shoe have taken it since the last frame: the seam's frame (axis, e1, e2 about
   *  the seam) for the top row, the shoe's for the hem edge, blended linearly by row, from where the last tick left them;
   *  the velocity is kept (xp moves too).
   *  The seam row is this frame's pins. */
  private carry(f: HemFrame, pins: Float64Array): void {
    const R = this.R, N = this.N, x = this.x, xp = this.xp, a = this.axis, e1 = this.e1, e2 = this.e2, sm = this.seam;
    for (let j = 0; j < N; j++) for (let c = 0; c < 3; c++) { const o = j * 3 + c; xp[o] = pins[o]! - (x[o]! - xp[o]!); x[o] = pins[o]!; }
    if (!this.hasLoc) return;
    const q = this._p, out = this._n, shoe = f.shoe;
    for (let i = 1; i < R; i++) {
      const w = shoe ? i / (R - 1) : 0;
      for (let j = 0; j < N; j++) {
        const k = i * N + j, o = k * 3, l0 = this.locL[o]!, l1 = this.locL[o + 1]!, l2 = this.locL[o + 2]!;
        let nx = sm[0] + a[0] * l0 + e1[0] * l1 + e2[0] * l2, ny = sm[1] + a[1] * l0 + e1[1] * l1 + e2[1] * l2, nz = sm[2] + a[2] * l0 + e1[2] * l1 + e2[2] * l2;
        if (w > 0) {
          q[0] = this.locS[o]!; q[1] = this.locS[o + 1]!; q[2] = this.locS[o + 2]!;
          shoe!.pose.fwd(q, out);
          nx += (out[0] - nx) * w; ny += (out[1] - ny) * w; nz += (out[2] - nz) * w;
        }
        const dx = nx - x[o]!, dy = ny - x[o + 1]!, dz = nz - x[o + 2]!;
        x[o] = nx; x[o + 1] = ny; x[o + 2] = nz; xp[o] += dx; xp[o + 1] += dy; xp[o + 2] += dz;
      }
    }
  }
  /** Keep the particles in the seam's and the shoe's frames after a tick: until the next tick they are carried from
   *  these (the frames between change nothing else). */
  private store(f: HemFrame): void {
    const P = this.R * this.N, x = this.x, a = this.axis, e1 = this.e1, e2 = this.e2, sm = this.seam, q = this._p, out = this._n;
    for (let k = this.N; k < P; k++) {
      const o = k * 3, dx = x[o]! - sm[0], dy = x[o + 1]! - sm[1], dz = x[o + 2]! - sm[2];
      this.locL[o] = dx * a[0] + dy * a[1] + dz * a[2]; this.locL[o + 1] = dx * e1[0] + dy * e1[1] + dz * e1[2]; this.locL[o + 2] = dx * e2[0] + dy * e2[1] + dz * e2[2];
      if (f.shoe) { q[0] = x[o]!; q[1] = x[o + 1]!; q[2] = x[o + 2]!; f.shoe.pose.inv(q, out); this.locS[o] = out[0]; this.locS[o + 1] = out[1]; this.locS[o + 2] = out[2]; }
    }
    this.hasLoc = true;
  }

  private finish(t0: number) { this.stats.ms = (typeof performance !== "undefined" ? performance.now() : Date.now()) - t0; }

  /** Forget the warm state (a cut). */
  reset(): void { this.warm = false; this.tier = "far"; this.hasLoc = false; }
}

// ---- budget ------------------------------------------------------------------------------------------------------------
/** Per person (both legs) at the phone proxy (desktop x4), ms: the ceilings the tiers are held to (contactHero 1.0, a
 *  near 0.3 per person); and the frame's cap on every hem together. */
export const HEM_PHONE_MS = { hero: 1.0, near: 0.3, mid: 0.05, far: 0 } as const;
export const HEM_FRAME_CAP_MS = 1.5;

/** The hem tier for a person's on-screen height (px, SCREEN_TIERS): contactHero hero, renderNear near, mid, far. */
export function hemTierForPx(px: number, policy = SCREEN_TIERS): HemTier {
  return px >= policy.contactHero ? "hero" : px >= policy.renderNear ? "near" : px >= policy.mid ? "mid" : "far";
}

export interface HemPerson { readonly id: string | number; readonly px: number; readonly distance: number; readonly pin?: HemTier }
/** Every hem person's tier this frame: by screen size (a shot may pin one), then while the frame's hems would pass the
 *  cap at the phone proxy, the farthest hero drops to near (a pinned hero last). Deterministic: ties by id. */
export function assignHemTiers(people: readonly HemPerson[], o: { cap?: number; cost?: Readonly<Record<HemTier, number>> } = {}): Map<string | number, HemTier> {
  const cap = o.cap ?? HEM_FRAME_CAP_MS, cost = o.cost ?? HEM_PHONE_MS, out = new Map<string | number, HemTier>();
  let total = 0;
  for (const p of people) { const t = p.pin ?? hemTierForPx(p.px); out.set(p.id, t); total += cost[t]; }
  const heroes = people.filter((p) => out.get(p.id) === "hero")
    .sort((a, b) => (a.pin === "hero" ? 1 : 0) - (b.pin === "hero" ? 1 : 0) || b.distance - a.distance || String(a.id).localeCompare(String(b.id)));
  for (const p of heroes) {
    if (total <= cap) break;
    out.set(p.id, "near"); total += cost.near - cost.hero;
  }
  return out;
}

/** The per-frame cap across separately-updated people: each asks for its tier with the frame number; a new frame
 *  resolves the last frame's asks (one frame behind: a person's first frame takes its own screen tier, capped alone). */
export class HemBudget {
  private frame = Number.NaN; private asks: HemPerson[] = []; private tiers = new Map<string | number, HemTier>();
  constructor(private readonly o: { cap?: number; cost?: Readonly<Record<HemTier, number>> } = {}) {}
  tier(frame: number, p: HemPerson): HemTier {
    if (frame !== this.frame) { if (this.asks.length) this.tiers = assignHemTiers(this.asks, this.o); this.asks = []; this.frame = frame; }
    this.asks.push(p);
    return this.tiers.get(p.id) ?? assignHemTiers([p], this.o).get(p.id)!;
  }
}

// ---- render surface ----------------------------------------------------------------------------------------------------
/** The ring as a smooth tube: a uniform cubic B-spline round the ring (periodic) and down the rows, `around` x `along`
 *  samples per particle span. A B-spline stays inside its particles' hull, so it never overshoots into the shoe where a
 *  column folds over the vamp (Catmull-Rom did, by up to 3 cm); mirrored phantoms past the ends make the seam row and
 *  the hem edge exact (the seam stays invisible). positions/normals are the cloth's mid surface; the renderer offsets
 *  the walls by +-wall/2. */
export interface HemSurface { readonly rows: number; readonly cols: number; readonly p: Float64Array; readonly n: Float64Array }
let _ring = new Float64Array(0), _q = new Float64Array(0);
const _ci = new Map<number, Float64Array>();
/** The inverse of the cyclic (1, 4, 1) / 6 matrix of size N as its first row: sqrt3 (r^k + r^(N-k)) / (1 - r^N),
 *  r = sqrt3 - 2 (the B-spline's interpolation weights round a closed ring). */
function cyclicInverse(N: number): Float64Array {
  let c = _ci.get(N);
  if (!c) {
    const r = Math.sqrt(3) - 2, rN = Math.pow(r, N);
    c = new Float64Array(N);
    for (let k = 0; k < N; k++) c[k] = Math.sqrt(3) * (Math.pow(r, k) + Math.pow(r, N - k)) / (1 - rN);
    _ci.set(N, c);
  }
  return c;
}
/** The open column's interpolation matrix (R x R, row-major): control rows C with C[0] = X[0], C[R-1] = X[R-1] and
 *  (C[i-1] + 4 C[i] + C[i+1]) / 6 = X[i] inside (the mirrored end rows make the curve pass through the end rows). */
const _ccol = new Map<number, Float64Array>();
function columnInverse(R: number): Float64Array {
  let M = _ccol.get(R);
  if (!M) {
    // A C = X, A tridiagonal: identity end rows, (1, 4, 1) / 6 inside; inverted by Gauss-Jordan once per R
    const A = new Float64Array(R * R), I = new Float64Array(R * R);
    for (let i = 0; i < R; i++) { I[i * R + i] = 1; if (i === 0 || i === R - 1) A[i * R + i] = 1; else { A[i * R + i - 1] = 1 / 6; A[i * R + i] = 4 / 6; A[i * R + i + 1] = 1 / 6; } }
    for (let c = 0; c < R; c++) {
      const pv = A[c * R + c]!;
      for (let k = 0; k < R; k++) { A[c * R + k] /= pv; I[c * R + k] /= pv; }
      for (let r = 0; r < R; r++) { if (r === c) continue; const f = A[r * R + c]!; if (!f) continue; for (let k = 0; k < R; k++) { A[r * R + k] -= f * A[c * R + k]!; I[r * R + k] -= f * I[c * R + k]!; } }
    }
    M = I; _ccol.set(R, M);
  }
  return M;
}
let _xc = new Float64Array(0);
export function hemSurface(h: HemDrape, around = 3, along = 2, out?: HemSurface): HemSurface {
  const R = h.R, N = h.N, rows = (R - 1) * along + 1, cols = N * around;
  const p = out?.p ?? new Float64Array(rows * cols * 3), n = out?.n ?? new Float64Array(rows * cols * 3);
  // (separable: each output row's ring of N control points first, from the four particle rows round it, then round
  // the ring; the basis weights per sample offset are fixed)
  const w = (t: number, out: Float64Array, o: number) => { const t2 = t * t, t3 = t2 * t, u = 1 - t; out[o] = u * u * u / 6; out[o + 1] = (3 * t3 - 6 * t2 + 4) / 6; out[o + 2] = (-3 * t3 + 3 * t2 + 3 * t + 1) / 6; out[o + 3] = t3 / 6; };
  const wv = new Float64Array(around * 4); for (let q = 0; q < around; q++) w(q / around, wv, q * 4);
  const wu = new Float64Array(4), ring = _ring.length >= N * 3 ? _ring : (_ring = new Float64Array(N * 3));
  // round the ring the spline interpolates the particles: an approximating B-spline shrinks a convex ring toward its
  // centre (into the shoe it wraps, 7-9 mm at a resting hem); the control ring Q solves (Q[j-1] + 4 Q[j] + Q[j+1]) / 6
  // = X[j] through the exact circulant inverse.
  const ci = cyclicInverse(N), Q = _q.length >= R * N * 3 ? _q : (_q = new Float64Array(R * N * 3));
  // down the columns it interpolates too (the control rows through the column inverse): an approximating column cut
  // the corner where the cloth folds over a raked boot's collar lip (9 mm in before the push-out on the raked test,
  // 7.7 interpolated; drawn within 1 mm either way)
  let x = h.x;
  {
    const Mc = columnInverse(R), X = _xc.length >= R * N * 3 ? _xc : (_xc = new Float64Array(R * N * 3)), x0 = h.x;
    for (let i = 0; i < R; i++) for (let j = 0; j < N; j++) for (let c = 0; c < 3; c++) {
      let v = 0; for (let k = 0; k < R; k++) v += Mc[i * R + k]! * x0[(k * N + j) * 3 + c]!;
      X[(i * N + j) * 3 + c] = v;
    }
    x = X;
  }
  for (let i = 0; i < R; i++) for (let j = 0; j < N; j++) {
    let qx = 0, qy = 0, qz = 0;
    for (let k = 0; k < N; k++) { const o = (i * N + (j + k) % N) * 3, w = ci[k]!; qx += w * x[o]!; qy += w * x[o + 1]!; qz += w * x[o + 2]!; }
    const o = (i * N + j) * 3; Q[o] = qx; Q[o + 1] = qy; Q[o + 2] = qz;
  }
  // (rows past the ends mirrored about the end row: P(-1) = 2 P(0) - P(1), so the curve passes through the end rows)
  const at = (i: number, j: number, c: number) => i < 0 ? 2 * Q[j * 3 + c]! - Q[(-i * N + j) * 3 + c]! : i > R - 1 ? 2 * Q[((R - 1) * N + j) * 3 + c]! - Q[((2 * (R - 1) - i) * N + j) * 3 + c]! : Q[(i * N + j) * 3 + c]!;
  for (let r = 0; r < rows; r++) {
    const i = Math.min(R - 2, Math.floor(r / along)), u = r / along - i;
    w(u, wu, 0);
    for (let j = 0; j < N; j++) for (let c = 0; c < 3; c++)
      ring[j * 3 + c] = wu[0]! * at(i - 1, j, c) + wu[1]! * at(i, j, c) + wu[2]! * at(i + 1, j, c) + wu[3]! * at(i + 2, j, c);
    for (let j = 0; j < N; j++) {
      const j0 = ((j - 1 + N) % N) * 3, j1 = j * 3, j2 = ((j + 1) % N) * 3, j3 = ((j + 2) % N) * 3;
      for (let k = 0; k < around; k++) {
        const o = (r * cols + j * around + k) * 3, b0 = wv[k * 4]!, b1 = wv[k * 4 + 1]!, b2 = wv[k * 4 + 2]!, b3 = wv[k * 4 + 3]!;
        for (let c = 0; c < 3; c++) p[o + c] = b0 * ring[j0 + c]! + b1 * ring[j1 + c]! + b2 * ring[j2 + c]! + b3 * ring[j3 + c]!;
      }
    }
  }
  // normals: central differences, outward (away from the leg axis' side of the tube)
  for (let r = 0; r < rows; r++) for (let q = 0; q < cols; q++) {
    const o = (r * cols + q) * 3, r0 = Math.max(0, r - 1), r1 = Math.min(rows - 1, r + 1), q0 = (q + cols - 1) % cols, q1 = (q + 1) % cols;
    const ux = p[(r1 * cols + q) * 3]! - p[(r0 * cols + q) * 3]!, uy = p[(r1 * cols + q) * 3 + 1]! - p[(r0 * cols + q) * 3 + 1]!, uz = p[(r1 * cols + q) * 3 + 2]! - p[(r0 * cols + q) * 3 + 2]!;
    const vx = p[(r * cols + q1) * 3]! - p[(r * cols + q0) * 3]!, vy = p[(r * cols + q1) * 3 + 1]! - p[(r * cols + q0) * 3 + 1]!, vz = p[(r * cols + q1) * 3 + 2]! - p[(r * cols + q0) * 3 + 2]!;
    // The angular basis is e2 = down × e1. Round × down points out.
    let nx = vy * uz - vz * uy, ny = vz * ux - vx * uz, nz = vx * uy - vy * ux; const l = Math.sqrt(nx * nx + ny * ny + nz * nz) || 1;
    nx /= l; ny /= l; nz /= l;
    n[o] = nx; n[o + 1] = ny; n[o + 2] = nz;
  }
  return out ?? { rows, cols, p, n };
}

/** Front-face winding for a HemSurface wall and turned-up lip. Outer
 * vertices come first, then matching inner vertices in the same row order. */
export function hemTubeIndices(rows: number, cols: number): Uint32Array {
  const offset = rows * cols;
  const indices = new Uint32Array(((rows - 1) * 4 + 2) * cols * 3);
  let index = 0;
  for (let row = 0; row < rows - 1; row++) {
    for (let col = 0; col < cols; col++) {
      const next = (col + 1) % cols;
      const a = row * cols + col, b = row * cols + next;
      const c = a + cols, d = b + cols;
      indices.set([a,b,c,b,d,c,offset+a,offset+c,offset+b,offset+b,offset+c,offset+d], index);
      index += 12;
    }
  }
  for (let col = 0; col < cols; col++) {
    const a = offset - cols + col, b = offset - cols + (col + 1) % cols;
    indices.set([a,b,offset+a,b,offset+b,offset+a], index);
    index += 6;
  }
  return indices;
}

/** The field's gradient at p by central differences 1 mm apart (solve space), into n: the fallback where the cell's own
 *  gradient points along the surface. */
function fdGradient(shoe: PlacedField, p: V3, n: V3): void {
  const e = 0.001, q: V3 = [p[0], p[1], p[2]];
  for (let a = 0; a < 3; a++) { q[a] = p[a] + e; const hi = placedValue(shoe, q); q[a] = p[a] - e; const lo = placedValue(shoe, q); q[a] = p[a]; n[a] = (hi - lo) / (2 * e); }
}

/** Push the surface's inner wall out of the shoe (render belt and braces between particles: a convex shoe bulges
 *  between two particles on it). Returns how many samples moved, the worst depth found (the report logs it) and how
 *  many samples it looked up. */
let _span = new Uint8Array(0), _dk = new Float64Array(0);
export function pushSurfaceOut(h: HemDrape, s: HemSurface, shoe: PlacedField | null | undefined): { count: number; worst: number; checked: number } {
  // (every tier that draws; deterministic, no skip across frames: a temporal skip let the rig's heels draw 3-5 mm in.
  // The span limit is exact this frame: each particle's distance is looked up where it is now (value only), and only
  // the spans with a control particle within NEAR of the shoe, or in contact, sample the field. The
  // stale per-tick flag it replaces flagged most of the ring on a carried frame. Samples are checked by value; the
  // gradient is read only for the ones it pushes, re-checked to 3 passes.)
  if (!shoe || h.tier === "far") return { count: 0, worst: 0, checked: 0 };
  const half = h.spec.wall / 2, need = half + 0.0005, p: V3 = [0, 0, 0], n: V3 = [0, 0, 0];
  const R = h.R, N = h.N, along = (s.rows - 1) / (R - 1), around = s.cols / N, contact = h.contact, x = h.x, lim = NEAR;
  if (_span.length < R * N) { _span = new Uint8Array(R * N); _dk = new Float64Array(R * N); }
  const span = _span, dk = _dk;
  // the field's bounding sphere (solve space): a particle outside it is at least its distance to the sphere away
  const F = shoe.field, c = F.cell, hx = (F.dims[0] - 1) * c / 2, hy = (F.dims[1] - 1) * c / 2, hz = (F.dims[2] - 1) * c / 2;
  const sc: V3 = [0, 0, 0]; shoe.pose.fwd([F.origin[0] + hx, F.origin[1] + hy, F.origin[2] + hz], sc);
  const sr = Math.sqrt(hx * hx + hy * hy + hz * hz) + lim;
  let checked = 0;
  for (let k = 0; k < R * N; k++) {
    const o = k * 3; p[0] = x[o]!; p[1] = x[o + 1]!; p[2] = x[o + 2]!;
    dk[k] = (p[0] - sc[0]) ** 2 + (p[1] - sc[1]) ** 2 + (p[2] - sc[2]) ** 2 > sr * sr ? Infinity : placedValue(shoe, p);
  }
  for (let i = 0; i < R; i++) for (let j = 0; j < N; j++) {
    let any = 0;
    for (let di = -1; di <= 2 && !any; di++) { const ii = i + di; if (ii < 0 || ii >= R) continue; for (let dj = -1; dj <= 2; dj++) { const k = ii * N + (j + dj + N) % N; if (dk[k]! < lim || contact[k] === 1 || contact[k] === 2) { any = 1; break; } } }
    span[i * N + j] = any;
  }
  let moved = 0, worst = 0;
  for (let k = 0; k < s.rows * s.cols; k++) {
    const r = Math.floor(k / s.cols), cc = k % s.cols;
    if (!span[Math.min(R - 1, Math.floor(r / along)) * N + Math.floor(cc / around)]) continue;
    const o = k * 3; p[0] = s.p[o]!; p[1] = s.p[o + 1]!; p[2] = s.p[o + 2]!;
    const d = placedValue(shoe, p); checked++;
    if (d < need) {
      // out along the field's normal; a step that does not gain (the cell gradient turns sideways next to a thin heel
      // counter or the collar's lip: a sample drawn 0.8 mm in ended 1.15 mm in) is taken back and retried along the
      // central-difference gradient at 1 mm, then halved; at most 6 steps, the best position kept
      let cur = d, fd = false;
      for (let it = 0; it < 6 && cur < need - 1e-4; it++) {
        if (fd) fdGradient(shoe, p, n); else placedDistance(shoe, p, n);
        const nl = Math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) || 1;
        let dd = need - cur, ok = false;
        for (let half2 = 0; half2 < 3 && !ok; half2++, dd /= 2) {
          p[0] = s.p[o]! + n[0] / nl * dd; p[1] = s.p[o + 1]! + n[1] / nl * dd; p[2] = s.p[o + 2]! + n[2] / nl * dd;
          const d2 = placedValue(shoe, p);
          if (d2 > cur + 1e-6) { s.p[o] = p[0]; s.p[o + 1] = p[1]; s.p[o + 2] = p[2]; cur = d2; ok = true; }
        }
        p[0] = s.p[o]!; p[1] = s.p[o + 1]!; p[2] = s.p[o + 2]!;
        if (!ok) { if (fd) break; fd = true; }
      }
      moved++; if (half - d > worst) worst = half - d;
    }
  }
  return { count: moved, worst, checked };
}

// ---- §9.x state and diagnose -------------------------------------------------------------------------------------------
export interface HemFinding { readonly rule: "hem.intersect" | "hem.gap" | "hem.state-illegal"; readonly worst: number; readonly where: string; readonly count: number }
export interface HemReport {
  readonly state: HemState; readonly compression: number; readonly reversals: number; readonly frontContact: boolean; readonly findings: readonly HemFinding[]; readonly gapByCol: Float64Array;
  /** the render pass's push-out (belt and braces, §9): samples it moved and the worst depth it found before the move
   *  (m). Logged so it is visible, never silently hidden; hem.intersect judges the drawn surface after it. */
  readonly pushed: { readonly count: number; readonly worst: number };
}
/** §9.x legality (footwear owns the rules; SKYWAY passes their module's verdict): null when legal, else why. */
export type HemLegality = (state: HemState, fit: HemFit) => string | null;
/** Per tier: hem.intersect tolerance (m) and the gap a sector may open before skin reads (m). */
export const HEM_TOLERANCE = { hero: { intersect: 0.001, gap: 0.003 }, near: { intersect: 0.0015, gap: 0.004 }, mid: { intersect: 0.003, gap: 0.006 }, far: { intersect: Infinity, gap: Infinity } } as const;

/** Classify the solved ring's §9.x state and run the diagnose rules on it (one frame). `surface`: the drawn surface
 *  (after pushSurfaceOut; pass `pushed` from it); omitted, the particles. */
export function hemReport(h: HemDrape, f: HemFrame, opts: { surface?: HemSurface; pushed?: { count: number; worst: number }; legality?: HemLegality; tucked?: boolean } = {}): HemReport {
  const R = h.R, N = h.N, x = h.x, a = h.axis, findings: HemFinding[] = [];
  const tol = HEM_TOLERANCE[f.tier];
  // compression: the free span's mean axial reach over its rest length; reversals: up-down turns down the columns
  let reach = 0, reversals = 0;
  for (let j = 0; j < N; j++) {
    const last = ((R - 1) * N + j) * 3;
    reach += (x[last]! - x[j * 3]!) * a[0] + (x[last + 1]! - x[j * 3 + 1]!) * a[1] + (x[last + 2]! - x[j * 3 + 2]!) * a[2];
    let prev = 0;
    for (let i = 1; i < R; i++) {
      const o = (i * N + j) * 3, q = ((i - 1) * N + j) * 3;
      const s = Math.sign((x[o]! - x[q]!) * a[0] + (x[o + 1]! - x[q + 1]!) * a[1] + (x[o + 2]! - x[q + 2]!) * a[2] - 1e-4);
      if (prev && s && s !== prev) reversals++;
      if (s) prev = s;
    }
  }
  const compression = reach / N / h.length;
  const revMean = reversals / N;
  // the front sector (+-45 deg of column 0) of the hem edge (last two rows) on the shoe
  let frontContact = false;
  const front = Math.max(1, Math.round(N / 8));
  for (let i = R - 2; i < R; i++) for (let d = -front; d <= front; d++) { const k = i * N + ((d % N) + N) % N; if (h.contact[k] === 1 || h.contact[k] === 2) frontContact = true; }
  // the gap round the hem: per column, how much leg skin shows under the hem edge before the shoe covers it (m). Probed
  // on the leg itself (a line on the skin cone at the column's angle, marched down from the hem edge's lowest point in
  // 2 mm steps): skin is covered where the field is inside the shoe (the shaft or collar round the leg); the length out
  // in the open is the gap. No collar loop needed (KEEL's collar runs on down a closed upper's instep).
  const gapByCol = new Float64Array(N);
  let anyContact = false; for (let k = N; k < R * N; k++) if (h.contact[k] && h.contact[k] !== 4) anyContact = true;
  if (f.shoe) {
    const p: V3 = [0, 0, 0], n: V3 = [0, 0, 0], rProbe = 0.8 * h.spec.skinAnkle, cosA = h["cosA"], sinA = h["sinA"];
    for (let j = 0; j < N; j++) {
      // (a column whose hem edge rests on the shoe closes onto it: the skin under it is enclosed, not seen; the probe
      // below would otherwise count the space between the skin and the collar's throat as open)
      const ce = h.contact[(R - 1) * N + j]!, cp = h.contact[(R - 2) * N + j]!;
      if (ce === 1 || ce === 2 || cp === 1 || cp === 2) { gapByCol[j] = 0; continue; }
      let low = -Infinity;
      for (let i = R - 2; i < R; i++) { const o = (i * N + j) * 3; const t = (x[o]! - h.seam[0]) * a[0] + (x[o + 1]! - h.seam[1]) * a[1] + (x[o + 2]! - h.seam[2]) * a[2]; if (t > low) low = t; }
      const ox = cosA[j]! * h.e1[0] + sinA[j]! * h.e2[0], oy = cosA[j]! * h.e1[1] + sinA[j]! * h.e2[1], oz = cosA[j]! * h.e1[2] + sinA[j]! * h.e2[2];
      // (only above the ankle: below it is the foot, in or on the shoe; a sandal's bare foot is its own layer)
      const ankleT = Math.min(h.spec.seamAbove, h.seamAbove);
      let g = 0;
      for (let step = 0; step < 40; step++) {
        const t = low + 0.002 * (step + 0.5);
        if (t > ankleT) break;
        p[0] = h.seam[0] + a[0] * t + ox * rProbe; p[1] = h.seam[1] + a[1] * t + oy * rProbe; p[2] = h.seam[2] + a[2] * t + oz * rProbe;
        if (p[1] < f.floorY || placedDistance(f.shoe, p, n) < 0) break;
        g += 0.002;
      }
      gapByCol[j] = g;
    }
  }
  let state: HemState;
  const gapAll = f.shoe ? Array.from(gapByCol).every((g) => g > tol.gap) : false;
  if (opts.tucked) state = "tucked";
  else if (compression < 0.8 || revMean >= 2) state = "stack";
  else if (gapAll && !anyContact) state = "cropped";
  else state = "over-break";
  // hem.intersect: the inner wall (the cloth's side toward the shoe) inside the shoe past the tier's tolerance
  if (f.shoe && state !== "tucked") {
    const half = h.spec.wall / 2, p: V3 = [0, 0, 0], n: V3 = [0, 0, 0];
    let count = 0, worst = 0, where = "";
    const S = opts.surface;
    const total = S ? S.rows * S.cols : R * N, src = S ? S.p : x;
    for (let k = S ? 0 : N; k < total; k++) {
      p[0] = src[k * 3]!; p[1] = src[k * 3 + 1]!; p[2] = src[k * 3 + 2]!;
      const d = placedDistance(f.shoe, p, n) - half;
      if (d < -tol.intersect) { count++; if (-d > worst) { worst = -d; where = S ? `surface r${Math.floor(k / S.cols)} c${k % S.cols}` : `particle r${Math.floor(k / N)} c${k % N}`; } }
    }
    if (count) findings.push({ rule: "hem.intersect", worst, where, count });
  }
  // hem.gap: skin between the hem and the shoe outside `cropped`; the heel sector named
  if (state !== "cropped" && state !== "tucked" && f.shoe) {
    let count = 0, worst = 0, where = "";
    for (let j = 0; j < N; j++) {
      const g = gapByCol[j]!;
      if (g > tol.gap) {
        count++;
        if (g > worst) { worst = g; const deg = Math.round(360 * j / N); where = `col ${j} (${deg} deg from the toe${Math.abs(deg - 180) <= 60 ? ", heel" : ""})`; }
      }
    }
    if (count) findings.push({ rule: "hem.gap", worst, where, count });
  }
  if (opts.legality) { const why = opts.legality(state, h.spec.fit); if (why) findings.push({ rule: "hem.state-illegal", worst: 1, where: why, count: 1 }); }
  return { state, compression, reversals: revMean, frontContact, findings, gapByCol, pushed: opts.pushed ?? { count: 0, worst: 0 } };
}
