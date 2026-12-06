// Garment program `garment/hem-drape` (SYSTEM.md §9.z): a pant hem drapes round the shoe as cloth. Not a rigid cut
// tube: a small ring of cloth (R rows x N columns round the shin) whose top row is pinned to the pant leg's own cone (the
// seam: the leg above it stays the garment mesh) and whose rows below hang free, hold the pant's fixed length along the
// leg path, bend like denim, fall under gravity and collide with the shoe's field all the way round (vamp, quarters,
// heel counter, heel block, sole; garment/shoe-field.ts), the shin under the pant and the floor. What comes out is the
// §9.x state: a soft break over the vamp at the front, the drape over the heel counter at the back, folds stacking when
// the pant is long; never a hole at the back, never into the shoe.
//
// Solver: position-based dynamics (XPBD for the soft constraints) on a fixed 120 Hz tick, Gauss-Seidel in a fixed order,
// only + - * / sqrt and KEEL dmath trig: deterministic per seed and pose history, warm-started frame to frame; a cold
// start (a still, a cut, a tier change up) is the analytic conform plus a settle, so a still and a played take agree.
// Tiers (SCREEN_TIERS): hero full solve, near fewer iterations, mid the analytic conform only, far nothing (the leg keeps
// its cone hem). Only the ring is computed; nothing is baked.
import { dcos, dsin } from "@keel-engine/core/dmath";
import { SURFACE_CLASSES } from "../contact/table.ts";
import { placedDistance, type PlacedField, type V3 } from "./shoe-field.ts";

export type { V3 } from "./shoe-field.ts";
export type HemTier = "hero" | "near" | "mid" | "far";
export type HemFit = "skinny" | "slim" | "straight" | "baggy";
/** SYSTEM.md §9.x hem states. `tucked` and `cuffed` are recipe states: the ring is not used for a tucked hem. */
export type HemState = "over-break" | "stack" | "tucked" | "cuffed" | "cropped";

/** Per tier: the solver tick (s), constraint iterations per tick, the cold-start settle (ticks). */
export const HEM_TIER_SOLVE = {
  hero: { tick: 1 / 60, iterations: 5, settle: 40 },
  near: { tick: 1 / 60, iterations: 2, settle: 24 },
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
  /** velocity damping per tick (0..1) */
  readonly damping?: number;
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

/** Ride-up of the hem for a pose (m): fabric pulled round the bent knee and hip (fixed length along the leg path). */
export const RIDE_UP = { knee: 0.03, hip: 0.012 } as const;
/** Clearance past the particle radius (m) beyond which a particle cannot put the render surface between it and its
 *  neighbours into the shoe: a B-spline stays in its control hull, and a convex shoe bulges between two resting
 *  particles by span^2 / 8 r (about 2.5 mm at a 2 cm span over a 2 cm heel radius), so 6 mm leaves margin; the
 *  diagnose's hem.intersect judges the drawn surface regardless. */
const NEAR = 0.006;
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
  seamR = 0; length = 0; seamAbove = 0; private lastSeam: V3 = [0, 0, 0]; private lastPin: Float64Array;
  private ring0: number[] = [];

  constructor(spec: HemSpec) {
    const laws = denimLaws();
    this.laws = laws;
    this.spec = {
      fit: spec.fit, rows: spec.rows ?? 8, cols: spec.cols ?? 20, seamAbove: spec.seamAbove ?? 0.12, kneeR: spec.kneeR, hemR: spec.hemR,
      wall: spec.wall ?? laws.wall, breakAllowance: spec.breakAllowance, skinKnee: spec.skinKnee ?? 0.045, skinAnkle: spec.skinAnkle ?? 0.036,
      standoff: spec.standoff ?? 0.002, margin: spec.margin ?? 0.0015, seed: spec.seed ?? 0, damping: spec.damping ?? 0.06,
      compliance: { bend: spec.compliance?.bend ?? 4e-6, ring: spec.compliance?.ring ?? 1e-6, shear: spec.compliance?.shear ?? 2e-6 },
    };
    const R = this.R = this.spec.rows, N = this.N = this.spec.cols, P = R * N;
    this.x = new Float64Array(P * 3); this.xp = new Float64Array(P * 3); this.lastPin = new Float64Array(N * 3);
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
    const s = this.spec, t = Math.min(1, (i / (this.R - 1)) * this.length / s.seamAbove);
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
    this.seamR = s.kneeR + (s.hemR - s.kneeR) * ((L - above) / L);
    this.length = Math.max(0.5 * above, above + s.breakAllowance - rideUp(f.kneeFlex, f.hipFlex));
    const h = this.length / (R - 1), M = this.crest.length;
    const r: number[] = []; for (let i = 0; i < R; i++) r.push(this.radiusAt(i));
    this.ring0 = r;
    let m = 0;
    const sin1 = dsin(Math.PI / N), sin2 = dsin(2 * Math.PI / N);
    for (let i = 0; i < R - 1; i++) { const d = Math.sqrt(h * h + (r[i + 1]! - r[i]!) ** 2); for (let j = 0; j < N; j++) this.crest[m++] = d; }
    for (let i = 1; i < R; i++) { const d = 2 * r[i]! * sin1; for (let j = 0; j < N; j++) this.crest[m++] = d; }
    for (let i = 0; i < R - 2; i++) { const d = Math.sqrt(4 * h * h + (r[i + 2]! - r[i]!) ** 2); for (let j = 0; j < N; j++) this.crest[m++] = d; }
    for (let i = 1; i < R; i++) { const d = 2 * r[i]! * sin2; for (let j = 0; j < N; j++) this.crest[m++] = d; }
    for (let i = 0; i < R - 1; i++) {
      // the diagonal from (i, j) to (i + 1, j + 1) on the rest tube
      const c0 = r[i]!, c1 = r[i + 1]!, ca = dcos(2 * Math.PI / N);
      const d = Math.sqrt(h * h + c0 * c0 + c1 * c1 - 2 * c0 * c1 * ca);
      for (let j = 0; j < N; j++) this.crest[m++] = d;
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
  /** per particle: 1 when it may be within NEAR of the shoe (pushSurfaceOut reads it) */
  near: Uint8Array = new Uint8Array(0);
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
    // (temporal coherence, §9: the field is 1-Lipschitz, so a particle that has moved less than its last clearance past
    // the radius since its last lookup cannot touch; the clearance is kept per particle and reset each frame)
    const lp = this.lastP, cl = this.clear[k]!;
    const mv = cl > 0 ? Math.sqrt((px - lp[o]!) ** 2 + (py - lp[o + 1]!) ** 2 + (pz - lp[o + 2]!) ** 2) : 0;
    // (near the shoe, by the same bound: the render push-out samples only spans with a near particle)
    this.near[k] = cl > 0 && cl - mv > NEAR ? 0 : 1;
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
    this.stats.ticks++; this.stats.iterations += iterations;
  }

  /** The analytic conform (the mid tier; the cold start of the others): each column marched down the rest tube from the
   *  seam, sagging toward gravity, sliding over the shoe's offset surface and the floor at its fixed length; where the
   *  floor stops it, the rest stacks in folds outward. */
  conform(f: HemFrame): void {
    const R = this.R, N = this.N, x = this.x, h = this.length / (R - 1), rad = this.rad, a = this.axis;
    const pinned = this.lastPin; this.pin(pinned);
    const p: V3 = [0, 0, 0], n: V3 = [0, 0, 0];
    for (let j = 0; j < N; j++) {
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
    if (this.clear.length !== this.R * this.N) { this.clear = new Float64Array(this.R * this.N); this.lastP = new Float64Array(this.R * this.N * 3); this.safe = new Float64Array(this.R * this.N * 3); this.safeOk = new Uint8Array(this.R * this.N); this.near = new Uint8Array(this.R * this.N).fill(1); }
    this.clear.fill(0); this.safeOk.fill(0);
    if (f.tier === "far") { this.tier = "far"; this.warm = false; return "far"; }
    if (f.tier === "mid") { this.conform(f); this.tier = "mid"; this.warm = false; this.finish(t0); return "mid"; }
    const S = HEM_TIER_SOLVE[f.tier];
    const jump = Math.sqrt((prevSeam[0] - this.seam[0]) ** 2 + (prevSeam[1] - this.seam[1]) ** 2 + (prevSeam[2] - this.seam[2]) ** 2);
    const rank = (t: HemTier) => (t === "hero" ? 0 : t === "near" ? 1 : t === "mid" ? 2 : 3);
    const to = new Float64Array(this.N * 3); this.pin(to);
    if (!this.warm || jump > 0.08 || rank(f.tier) < rank(prevTier) && prevTier !== "near" && prevTier !== "hero") {
      // cold: the conform, then a settle in place (heavier damping, the pins still)
      this.conform(f);
      for (let t = 0; t < S.settle; t++) this.tick(f, S.tick, S.iterations, to, to, 1, 0.25);
      this.stats.cold = true;
    } else {
      const from = Float64Array.from(this.lastPin);
      const ticks = Math.max(1, Math.min(4, Math.round(f.dt / S.tick)));
      for (let t = 0; t < ticks; t++) this.tick(f, S.tick, S.iterations, from, to, (t + 1) / ticks, this.spec.damping);
    }
    this.lastPin.set(to);
    this.tier = f.tier; this.warm = true;
    this.finish(t0);
    return f.tier;
  }

  private finish(t0: number) { this.stats.ms = (typeof performance !== "undefined" ? performance.now() : Date.now()) - t0; }

  /** Forget the warm state (a cut). */
  reset(): void { this.warm = false; this.tier = "far"; }
}

// ---- render surface ----------------------------------------------------------------------------------------------------
/** The ring as a smooth tube: a uniform cubic B-spline round the ring (periodic) and down the rows, `around` x `along`
 *  samples per particle span. A B-spline stays inside its particles' hull, so it never overshoots into the shoe where a
 *  column folds over the vamp (Catmull-Rom did, by up to 3 cm); mirrored phantoms past the ends make the seam row and
 *  the hem edge exact (the seam stays invisible). positions/normals are the cloth's mid surface; the renderer offsets
 *  the walls by +-wall/2. */
export interface HemSurface { readonly rows: number; readonly cols: number; readonly p: Float64Array; readonly n: Float64Array }
let _ring = new Float64Array(0);
export function hemSurface(h: HemDrape, around = 3, along = 2, out?: HemSurface): HemSurface {
  const R = h.R, N = h.N, rows = (R - 1) * along + 1, cols = N * around;
  const p = out?.p ?? new Float64Array(rows * cols * 3), n = out?.n ?? new Float64Array(rows * cols * 3), x = h.x;
  // (separable: each output row's ring of N control points first, from the four particle rows round it, then round
  // the ring; the basis weights per sample offset are fixed)
  const w = (t: number, out: Float64Array, o: number) => { const t2 = t * t, t3 = t2 * t, u = 1 - t; out[o] = u * u * u / 6; out[o + 1] = (3 * t3 - 6 * t2 + 4) / 6; out[o + 2] = (-3 * t3 + 3 * t2 + 3 * t + 1) / 6; out[o + 3] = t3 / 6; };
  const wv = new Float64Array(around * 4); for (let q = 0; q < around; q++) w(q / around, wv, q * 4);
  const wu = new Float64Array(4), ring = _ring.length >= N * 3 ? _ring : (_ring = new Float64Array(N * 3));
  // (rows past the ends mirrored about the end row: P(-1) = 2 P(0) - P(1), so the curve passes through the end rows)
  const at = (i: number, j: number, c: number) => i < 0 ? 2 * x[j * 3 + c]! - x[(-i * N + j) * 3 + c]! : i > R - 1 ? 2 * x[((R - 1) * N + j) * 3 + c]! - x[((2 * (R - 1) - i) * N + j) * 3 + c]! : x[(i * N + j) * 3 + c]!;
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
    // rows run down the leg, columns run e1 -> e2: (down x round) points outward
    let nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx; const l = Math.sqrt(nx * nx + ny * ny + nz * nz) || 1;
    nx /= l; ny /= l; nz /= l;
    n[o] = nx; n[o + 1] = ny; n[o + 2] = nz;
  }
  return out ?? { rows, cols, p, n };
}

/** Push the surface's inner wall out of the shoe (render belt and braces between particles: a convex shoe bulges
 *  between two particles on it). Returns how many samples moved and the worst depth found (the report logs it). */
let _span = new Uint8Array(0);
export function pushSurfaceOut(h: HemDrape, s: HemSurface, shoe: PlacedField | null | undefined): { count: number; worst: number } {
  if (!shoe) return { count: 0, worst: 0 };
  const half = h.spec.wall / 2, need = half + 0.0005, p: V3 = [0, 0, 0], n: V3 = [0, 0, 0];
  const R = h.R, N = h.N, along = (s.rows - 1) / (R - 1), around = s.cols / N, near = h.near;
  let moved = 0, worst = 0;
  // (a sample whose 4x4 control particles are all far from the shoe cannot be in it: skip its lookup; per span once)
  const useNear = near.length === R * N, span = useNear ? (_span.length >= R * N ? _span : (_span = new Uint8Array(R * N))) : _span;
  if (useNear) for (let i = 0; i < R; i++) for (let j = 0; j < N; j++) {
    let any = 0;
    for (let di = -1; di <= 2 && !any; di++) { const ii = i + di; if (ii < 0 || ii >= R) continue; for (let dj = -1; dj <= 2; dj++) if (near[ii * N + (j + dj + N) % N]) { any = 1; break; } }
    span[i * N + j] = any;
  }
  for (let k = 0; k < s.rows * s.cols; k++) {
    if (useNear) { const r = Math.floor(k / s.cols), c = k % s.cols; if (!span[Math.min(R - 1, Math.floor(r / along)) * N + Math.floor(c / around)]) continue; }
    const o = k * 3; p[0] = s.p[o]!; p[1] = s.p[o + 1]!; p[2] = s.p[o + 2]!;
    const d = placedDistance(shoe, p, n);
    if (d < need) {
      const nl = Math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) || 1, dd = need - d;
      for (let it = 0; it < 3; it++) {
        s.p[o] += n[0] / nl * dd; s.p[o + 1] += n[1] / nl * dd; s.p[o + 2] += n[2] / nl * dd;
        p[0] = s.p[o]!; p[1] = s.p[o + 1]!; p[2] = s.p[o + 2]!;
        const d2 = placedDistance(shoe, p, n); if (d2 >= need - 1e-4) break;
      }
      moved++; if (half - d > worst) worst = half - d;
    }
  }
  return { count: moved, worst };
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
