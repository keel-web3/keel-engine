// Footwear: one shoe, built. last -> pattern (design) -> upper -> sole (+ heel) -> program details -> the stance the
// foot takes in it (heel height as a FOOT POSE: the foot pitched, the toes flat, not a stretched mesh).
import { datan2 } from "@keel-engine/core/dmath";
import { buildLast, smooth, type Last, type V3 } from "./last.ts";
import { designFor, type Design } from "./design.ts";
import { buildUpper, type UpperInfo } from "./upper.ts";
import { buildSole, type SoleInfo } from "./sole.ts";
import { buildDetails } from "./details.ts";
import { MeshBuilder, RES, type ShoeMesh, type ShoeRes } from "./mesh.ts";
import type { FootSpec } from "./foot.ts";
import { OPEN_PROGRAMS, type ShoeGeometry } from "./recipe.ts";
import { buildOpen } from "./open.ts";

/** How the foot stands in the shoe (ankle frame: the ankle at the origin, the floor at `floor`). */
export interface ShoeStance {
  /** the floor under the standing shoe (y; negative) and the ankle's lift over the bare-foot stance */
  readonly floor: number;
  readonly lift: number;
  /** the foot's pitch in the shoe (rad, heel up / plantarflexion: the heel height as a pose) */
  readonly footPitch: number;
  /** the ball crease: the forefoot's bend axis, a lateral (x) line on the floor at z = crease; the obliquity of the
   *  bend weights (dz per dx toward medial); the bend limit (rad) */
  readonly crease: number; readonly creaseSlope: number; readonly maxBend: number;
  /** floor contacts (z): the heel's back contact and the sole's toe tip; the sole's rocker radius at the crease */
  readonly heelContact: number; readonly toeTip: number; readonly rocker: number;
  /** the collar/shaft top over the floor at the back, and the topline ring (outer face; for trouser hems) */
  readonly collarBack: number;
  readonly collar: readonly V3[];
}

export interface BuiltShoe {
  readonly mesh: ShoeMesh;
  readonly stance: ShoeStance;
  readonly last: Last;
  readonly ms: { last: number; upper: number; sole: number; details: number };
}

const now = () => (typeof performance !== "undefined" ? performance.now() : Date.now());

/** Build a shoe (a LEFT shoe in the ankle frame; mirror x for the right) for this foot and geometry, at a level of
 *  detail (RES[lod]); pass the last of an earlier level to build the others without rebuilding it. */
export function buildShoe(foot: FootSpec, g: ShoeGeometry, res: ShoeRes = RES[0], prebuilt?: Last): BuiltShoe {
  const t0 = now();
  const last = prebuilt ?? buildLast(foot, g);
  const t1 = now();
  const L = foot.length;
  const footPitch = datan2(Math.max(g.heel, g.sole) - g.sole, 0.72 * L - 0.035);
  const bend = (p: V3) => smooth((p[2] - (last.crease - last.creaseSlope * p[0]) + 0.022) / 0.024);
  if (OPEN_PROGRAMS.has(g.program)) {
    // open: a footbed and straps (the visible foot is the body's, see barefoot.ts)
    const mb = new MeshBuilder(res);
    const o = buildOpen(last, mb);
    const t2 = now();
    return {
      mesh: mb.finish(bend), last,
      stance: {
        floor: last.floor, lift: last.lift, footPitch, crease: last.crease, creaseSlope: last.creaseSlope, maxBend: o.maxBend,
        heelContact: o.heelContact, toeTip: o.toeTip, rocker: 0.004, collarBack: o.collarBack, collar: o.collar,
      },
      ms: { last: t1 - t0, upper: t2 - t1, sole: 0, details: 0 },
    };
  }
  const d: Design = designFor(last);
  const mb = new MeshBuilder(res);
  const up: UpperInfo = buildUpper(last, d, mb);
  const t2 = now();
  const sole: SoleInfo = buildSole(last, up.featherLat, up.featherMed, mb);
  const t3 = now();
  buildDetails(last, d, up, mb);
  const t4 = now();
  // the ball crease bend weights: forefoot past an oblique line (1st metatarsal head ahead of the 5th). The blend
  // lies BEHIND the crease (full weight at it): anything ahead of the ball joint that kept some foot weight would dip
  // through the floor when the heel rises about the ball at toe-off
  const mesh = mb.finish(bend);
  const top = up.grid[0]!.map((col) => col[col.length - 1]!);
  return {
    mesh, last,
    stance: {
      floor: last.floor, lift: last.lift, footPitch, crease: last.crease, creaseSlope: last.creaseSlope, maxBend: d.maxBend,
      heelContact: sole.heelContact, toeTip: sole.toeTip, rocker: 0.006,
      collarBack: top[0]![1] - last.floor, collar: top,
    },
    ms: { last: t1 - t0, upper: t2 - t1, sole: t3 - t2, details: t4 - t3 },
  };
}
