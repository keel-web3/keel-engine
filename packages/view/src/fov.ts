// Smart FOV, aspect-preserving framing, and recipe-bounds visibility/occlusion maths.
//
// Builds camera FOV adaptation and frustum / screen-space culling directly out of a recipe's
// axis-aligned bounds [x0, y0, z0, x1, y1, z1], so every view (16:9, portrait, ultrawide, mobile,
// mirror, PiP) agrees on exact angular projections without duplicating geometry or ad-hoc heuristics.

const D2R = Math.PI / 180;
const R2D = 180 / Math.PI;

export type BoundsLike = readonly [number, number, number, number, number, number];
export type Vec3Like = readonly [number, number, number];

export interface BoundingSphere {
  readonly cx: number;
  readonly cy: number;
  readonly cz: number;
  readonly radius: number;
}

/** Exact centre and enclosing sphere radius of an axis-aligned recipe box. */
export function boundsSphere(b: BoundsLike): BoundingSphere {
  const cx = (b[0] + b[3]) * 0.5;
  const cy = (b[1] + b[4]) * 0.5;
  const cz = (b[2] + b[5]) * 0.5;
  const hx = (b[3] - b[0]) * 0.5;
  const hy = (b[4] - b[1]) * 0.5;
  const hz = (b[5] - b[2]) * 0.5;
  return { cx, cy, cz, radius: Math.hypot(hx, hy, hz) };
}

/**
 * Aspect-preserving vertical FOV (degrees) from an authored reference aspect (default 16:9).
 * - Wider than reference: vertical FOV stays locked (shows more world horizontally).
 * - Narrower than reference: retains a smooth share of authored horizontal field so subjects
 *   never clip out in 4:3, 1:1, or 9:16 portrait without turning into fisheye.
 */
export function fovForAspect(
  authoredFovDeg: number,
  aspect: number,
  options: { readonly refAspect?: number; readonly horizontalLoss?: number; readonly maxFovDeg?: number } = {},
): number {
  const ref = options.refAspect ?? 16 / 9;
  const maxFov = options.maxFovDeg ?? 105;
  if (!(aspect > 0) || aspect >= ref * 0.995) return authoredFovDeg;
  const r = aspect / ref;
  const keep = 1 - (options.horizontalLoss ?? 0.34) * (1 - r);
  const hf = 2 * Math.atan(Math.tan((authoredFovDeg * D2R) * 0.5) * ref) * keep;
  const vf = (2 * Math.atan(Math.tan(hf * 0.5) / aspect)) * R2D;
  return Math.min(Math.max(authoredFovDeg, vf), maxFov);
}

/**
 * Minimum vertical FOV (degrees) needed to fit a recipe's bounding sphere at distance `distance`
 * with `fill` (0..1) of the viewport height (and `fill` of width when narrow).
 */
export function fovToFitBounds(
  bounds: BoundsLike,
  distance: number,
  aspect: number,
  fill = 0.72,
  clampRange: readonly [number, number] = [18, 105],
): number {
  const { radius } = boundsSphere(bounds);
  if (!(radius > 0) || !(distance > radius)) return clampRange[1];
  // Exact angular half-span of a sphere: asin(r / d)
  const halfAng = Math.asin(Math.min(0.999, radius / distance));
  const targetHalfV = Math.atan(Math.tan(halfAng) / Math.max(0.1, fill));
  const targetHalfFromH = Math.atan(Math.tan(halfAng) / (Math.max(0.1, fill) * Math.max(0.25, aspect)));
  const fovDeg = 2 * Math.max(targetHalfV, targetHalfFromH) * R2D;
  return Math.min(clampRange[1], Math.max(clampRange[0], fovDeg));
}

/** Exact projected screen-space diameter (px) of a sphere of `radius` at view depth `distance`. */
export function sphereScreenPx(radius: number, distance: number, fovDeg: number, viewportHeight: number): number {
  const tanHalf = Math.tan((fovDeg * D2R) * 0.5);
  return (2 * radius * viewportHeight) / (2 * Math.max(1e-3, distance) * tanHalf);
}

export interface RecipeVisibility {
  readonly visible: boolean;
  readonly reason: "ok" | "behind" | "cone" | "distance" | "subpixel";
  readonly distance: number;
  readonly screenPx: number;
}

/**
 * Sound spherical-cone frustum, distance-horizon, and sub-pixel occlusion test directly from a
 * recipe's local bounds placed at `worldPos` (with optional uniform scale).
 */
export function testRecipeVisibility(
  bounds: BoundsLike,
  worldPos: Vec3Like,
  camPos: Vec3Like,
  camForward: Vec3Like,
  fovDeg: number,
  aspect: number,
  viewportHeight: number,
  options: { readonly scale?: number; readonly maxDistance?: number; readonly minScreenPx?: number; readonly near?: number } = {},
): RecipeVisibility {
  const s = boundsSphere(bounds);
  const sc = options.scale ?? 1;
  const r = s.radius * sc;
  const dx = worldPos[0] + s.cx * sc - camPos[0];
  const dy = worldPos[1] + s.cy * sc - camPos[1];
  const dz = worldPos[2] + s.cz * sc - camPos[2];
  const dist = Math.hypot(dx, dy, dz);
  const surfaceDist = Math.max(0, dist - r);

  if (options.maxDistance !== undefined && surfaceDist > options.maxDistance) {
    return { visible: false, reason: "distance", distance: dist, screenPx: 0 };
  }

  // Forward projection along unit camera forward
  const fl = Math.hypot(camForward[0], camForward[1], camForward[2]) || 1;
  const fx = camForward[0] / fl, fy = camForward[1] / fl, fz = camForward[2] / fl;
  const along = dx * fx + dy * fy + dz * fz;
  const near = options.near ?? 0.05;
  if (along + r < near) {
    return { visible: false, reason: "behind", distance: dist, screenPx: 0 };
  }

  // Exact bounding cone of the perspective frustum: tan(halfDiag) = tan(fov/2) * sqrt(1 + aspect^2)
  const tanV = Math.tan((fovDeg * D2R) * 0.5);
  const tanDiag = tanV * Math.hypot(1, aspect);
  const sinDiag = tanDiag / Math.hypot(1, tanDiag);
  const cosDiag = 1 / Math.hypot(1, tanDiag);
  if (dist > r && along < dist * cosDiag - r * (1 / Math.max(1e-4, cosDiag))) {
    // Tight sphere-vs-cone test: distance from cone axis > along * tanDiag + r / cosDiag
    const perp2 = Math.max(0, dist * dist - along * along);
    const maxPerp = Math.max(0, along) * tanDiag + r / Math.max(1e-4, cosDiag);
    if (along <= 0 ? dist > r && -along > r * sinDiag + r : perp2 > maxPerp * maxPerp) {
      return { visible: false, reason: "cone", distance: dist, screenPx: 0 };
    }
  }

  const px = dist <= r ? viewportHeight : sphereScreenPx(r, Math.max(near, along), fovDeg, viewportHeight);
  if (options.minScreenPx !== undefined && px < options.minScreenPx) {
    return { visible: false, reason: "subpixel", distance: dist, screenPx: px };
  }
  return { visible: true, reason: "ok", distance: dist, screenPx: px };
}
