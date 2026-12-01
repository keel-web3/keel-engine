// Head fit: hats (and anything else worn over the head) fitted to the head they go on, so a hat recipe never
// carries a hand-tuned scale. Two halves:
//
//   1. a head anchor, which every figure derives from its own head: the crown, the head's half-width, half-depth
//      and height (measured from the head mesh with its hair, or given from bones), its forward and up axes, and
//      the brow line;
//   2. a hat's fit, which the hat recipe declares: its inner opening (half-width, half-depth), how high the inside
//      of its crown is over its origin, how far below the crown the brow sits, the tilt it is worn at and the scale
//      range it can be built at.
//
// fitHat() scales the hat so its opening clears the measured head's firm part and, when the hat declares a shell to
// cover with, its shell hides the whole head (hair and all), by a margin, keeps the scale in the
// hat's range (a small head still gets a hat that covers, a big head never gets a stretched one: it is clamped and
// warned about), and seats it on the crown, centred over the band, tilted as the recipe says.
//
//   const head = measureHead(restPositions, { pivot: headBone, neckY });
//   const fit = fitHat(head, GATOR.fit);                  // fit.scale, fit.origin, fit.tilt, fit.clearance, fit.warnings
//   hat.matrix = headBone * translate(fit.origin) * rotateY(fit.yaw) * rotateX(fit.tilt) * scale(fit.scale)
//
// A hat is a garment layer (layers.ts): it sits in the "accessory" layer, over the hair, so the ordered stack and
// its clearance checks apply to it like any other worn piece. Everything here is rest pose, one space, metres, plain
// arithmetic: the same input gives the same numbers on every platform.

type Num = ArrayLike<number>;
export type V3 = [number, number, number];

/** The layer a hat is worn in (layers.ts GARMENT_LAYERS). */
export const HAT_LAYER = "accessory" as const;

/** A head, as a hat sees it (rest pose, the figure's own space). */
export interface HeadAnchor {
  /** the top of the head (with its hair), on the head's centre line */
  crown: V3;
  /** the middle of the band a hat's opening goes round (centred across and front to back) */
  center: V3;
  /** across (to the right axis) and front to back, round `center`, at the band */
  halfWidth: number; halfDepth: number;
  /** crown over the neck */
  height: number;
  /** the brow line's height (up-axis coordinate) */
  browY: number;
  /** unit axes: where the face points, up, and right (up x forward) */
  forward: V3; up: V3; right: V3;
  /** how much of the band's extent is soft (hair that a hat presses in), 0 (a bare head) .. 1 */
  soft: number;
  /** how it was found: "mesh" (with a vertex count) or "bones" */
  source: "mesh" | "bones"; samples?: number;
}

export interface MeasureHeadOptions {
  /** the head bone's rest pivot (the search is centred on it) */
  pivot: V3;
  /** the neck's height along `up` (nothing under it counts) */
  neckY: number;
  /** the highest the crown can be (the figure's top), when hair or props stick up above the head */
  topY?: number;
  /** default [0, 0, 1] */
  forward?: V3;
  /** default [0, 1, 0] */
  up?: V3;
  /** how far from the pivot (across and front to back) a vertex can be and still be head or hair (m, default 0.22) */
  radius?: number;
  /** the band, as fractions of the head's height down from the crown (default [0.2, 0.5]) */
  band?: [number, number];
  /** the brow, as a fraction of the head's height down from the crown (default 0.42) */
  brow?: number;
  /** the percentile taken as the band's extent (outliers such as single flyaway strands drop out; default 0.97) */
  q?: number;
  /** how much of the extent is hair a hat presses in (the figure knows: 0 a bare head, default 0) */
  soft?: number;
}

const dot = (a: Num, b: Num) => a[0]! * b[0]! + a[1]! * b[1]! + a[2]! * b[2]!;
const norm = (a: Num): V3 => { const l = Math.sqrt(dot(a, a)) || 1; return [a[0]! / l, a[1]! / l, a[2]! / l]; };
const cross = (a: Num, b: Num): V3 => [a[1]! * b[2]! - a[2]! * b[1]!, a[2]! * b[0]! - a[0]! * b[2]!, a[0]! * b[1]! - a[1]! * b[0]!];
const pct = (s: number[], q: number) => s[Math.min(s.length - 1, Math.max(0, Math.floor(s.length * q)))]!;

/** The frame a head is measured in: forward made square to up, right = up x forward. */
function frame(forward: V3 = [0, 0, 1], up: V3 = [0, 1, 0]): { f: V3; u: V3; r: V3 } {
  const u = norm(up), fd = dot(forward, u);
  const f = norm([forward[0] - u[0] * fd, forward[1] - u[1] * fd, forward[2] - u[2] * fd]);
  return { f, u, r: cross(u, f) };
}

/**
 * A head anchor measured from rest-pose vertices (x, y, z triples: the head with its hair, or the whole figure:
 * only what is above the neck and near the pivot counts). The band's extents are percentiles, so a few stray strands
 * don't widen it.
 */
export function measureHead(positions: Num, o: MeasureHeadOptions): HeadAnchor {
  const { f, u, r } = frame(o.forward, o.up);
  const R = o.radius ?? 0.22, q = o.q ?? 0.97, band = o.band ?? [0.2, 0.5];
  const pu = dot(o.pivot, u), pr = dot(o.pivot, r), pf = dot(o.pivot, f);
  const pts: [number, number, number][] = [];   // (right, up, forward) offsets from the pivot's axis
  let top = -Infinity;
  for (let i = 0; i + 2 < positions.length; i += 3) {
    const p = [positions[i]!, positions[i + 1]!, positions[i + 2]!];
    const y = dot(p, u);
    if (y < o.neckY || (o.topY !== undefined && y > o.topY)) continue;
    const x = dot(p, r) - pr, z = dot(p, f) - pf;
    if (Math.abs(x) > R || Math.abs(z) > R) continue;
    pts.push([x, y, z]);
  }
  if (pts.length < 8) throw new RangeError(`measureHead: only ${pts.length} vertices above the neck near the pivot.`);
  // the crown: the highest point near the centre line (a little across and front to back)
  for (const p of pts) if (Math.abs(p[0]) < R * 0.3 && Math.abs(p[2]) < R * 0.45) top = Math.max(top, p[1]);
  if (!Number.isFinite(top)) top = Math.max(...pts.map((p) => p[1]));
  const height = top - o.neckY;
  const yA = top - height * band[1], yB = top - height * band[0];
  const xs: number[] = [], zs: number[] = [];
  for (const p of pts) if (p[1] >= yA && p[1] <= yB) { xs.push(p[0]); zs.push(p[2]); }
  if (xs.length < 4) throw new RangeError("measureHead: nothing in the band; check neckY and the pivot.");
  xs.sort((a, b) => a - b); zs.sort((a, b) => a - b);
  const x0 = pct(xs, 1 - q), x1 = pct(xs, q), z0 = pct(zs, 1 - q), z1 = pct(zs, q);
  const cx = (x0 + x1) / 2, cz = (z0 + z1) / 2, cy = (yA + yB) / 2;
  const at = (x: number, y: number, z: number): V3 => {
    const ox = pr + x, oz = pf + z;
    return [r[0] * ox + u[0] * y + f[0] * oz, r[1] * ox + u[1] * y + f[1] * oz, r[2] * ox + u[2] * y + f[2] * oz];
  };
  return {
    crown: at(cx, top, cz), center: at(cx, cy, cz),
    halfWidth: (x1 - x0) / 2, halfDepth: (z1 - z0) / 2, height,
    browY: top - height * (o.brow ?? 0.42),
    soft: o.soft ?? 0, forward: f, up: u, right: r, source: "mesh", samples: pts.length,
  };
}

/** A head anchor from bones and known sizes (no mesh): the crown over the head pivot, the band under it. */
export function headAnchorFromBones(b: { neck: V3; crown: V3; halfWidth: number; halfDepth: number; forward?: V3; up?: V3; brow?: number; soft?: number }): HeadAnchor {
  const { f, u, r } = frame(b.forward, b.up);
  const height = dot(b.crown, u) - dot(b.neck, u), k = 0.35 * height;
  return {
    crown: [...b.crown] as V3, center: [b.crown[0] - u[0] * k, b.crown[1] - u[1] * k, b.crown[2] - u[2] * k],
    halfWidth: b.halfWidth, halfDepth: b.halfDepth, height, browY: dot(b.crown, u) - height * (b.brow ?? 0.42),
    soft: b.soft ?? 0, forward: f, up: u, right: r, source: "bones",
  };
}

/** What a hat recipe declares about how it is worn (its own units: the hat as built at scale 1, metres). */
export interface HatFit {
  /** the inner opening a head goes into: half-width (across) and half-depth (front to back); it must clear the
   *  head's firm part (its extent less what its hair gives) */
  opening: { halfWidth: number; halfDepth: number };
  /** the outer shell round the band, when the hat must also hide what it is worn over (hair and all): it must cover
   *  the head's whole extent */
  cover?: { halfWidth: number; halfDepth: number };
  /** the inside of the crown over the hat's origin (where it rests on the top of the head) */
  crownInner: number;
  /** how far the inside of the crown rides over the head's crown (hair, padding), at scale 1 (default 0) */
  lift?: number;
  /** the opening's front rim, below the hat's origin (to compare with the brow line), at scale 1 */
  rimFront?: number;
  /** the tilt it is worn at (radians about the right axis; negative: front up), and the range allowed */
  tilt?: { rest: number; min?: number; max?: number };
  /** the scales it can be built at; the fit is clamped into this range */
  scale: { min: number; max: number };
  /** the least clearance between the opening and the head, each side (m at the fitted size, default 0.004) */
  margin?: number;
}

export interface HatPlacement {
  /** the scale it is built at, and the scale the head asked for before the clamp */
  scale: number; wanted: number;
  /** -1: clamped up (the head is smaller than the hat's range), 1: clamped down (bigger), 0: in range */
  clamped: -1 | 0 | 1;
  /** where the hat's origin goes (the figure's rest space), and its tilt (radians about `right`) */
  origin: V3; tilt: number;
  /** the opening's clearance round the band's firm part at this scale (m; negative: the head pokes out), and the
   *  shell's cover over the whole head, hair and all (null without a declared cover) */
  clearance: { side: number; front: number; back: number; min: number };
  cover: { side: number; front: number; min: number } | null;
  /** the front rim's height over the brow line (m; negative: the rim is below the brow, over the eyes) */
  rimOverBrow: number | null;
  layer: typeof HAT_LAYER;
  warnings: string[];
}

/**
 * Fit a hat to a head: the scale that makes the opening clear the band by the margin (both across and front to
 * back), clamped to the hat's range, then seated: the inside of its crown on the head's crown (plus the hat's lift),
 * centred over the band, at the recipe's tilt (or `opts.tilt`, clamped to the recipe's tilt range).
 */
export function fitHat(head: HeadAnchor, hat: HatFit, opts: { tilt?: number } = {}): HatPlacement {
  const m = hat.margin ?? 0.004, warnings: string[] = [];
  if (!(hat.scale.min > 0) || hat.scale.max < hat.scale.min) throw new RangeError("fitHat: the hat's scale range must be 0 < min <= max.");
  const firm = 1 - Math.min(1, Math.max(0, head.soft));
  let wanted = Math.max((head.halfWidth * firm + m) / hat.opening.halfWidth, (head.halfDepth * firm + m) / hat.opening.halfDepth);
  if (hat.cover) wanted = Math.max(wanted, (head.halfWidth + m) / hat.cover.halfWidth, (head.halfDepth + m) / hat.cover.halfDepth);
  let scale = wanted, clamped: -1 | 0 | 1 = 0;
  if (wanted < hat.scale.min) { scale = hat.scale.min; clamped = -1; }
  if (wanted > hat.scale.max) {
    scale = hat.scale.max; clamped = 1;
    warnings.push(`head ${(head.halfWidth * 2).toFixed(3)} x ${(head.halfDepth * 2).toFixed(3)} m is bigger than this hat goes (wants scale ${wanted.toFixed(2)}, max ${hat.scale.max}): it will not fully cover`);
  }
  let tilt = opts.tilt ?? hat.tilt?.rest ?? 0;
  const tMin = hat.tilt?.min ?? -Infinity, tMax = hat.tilt?.max ?? Infinity;
  if (tilt < tMin || tilt > tMax) { warnings.push(`tilt ${tilt.toFixed(2)} outside [${tMin}, ${tMax}]: clamped`); tilt = Math.min(tMax, Math.max(tMin, tilt)); }
  // seated: the hat's origin under the head's crown by the inside of its crown (less its lift), over the band's centre
  const u = head.up, drop = (hat.crownInner - (hat.lift ?? 0)) * scale;
  const cu = dot(head.crown, u), bu = dot(head.center, u);
  const origin: V3 = [head.center[0] + u[0] * (cu - drop - bu), head.center[1] + u[1] * (cu - drop - bu), head.center[2] + u[2] * (cu - drop - bu)];
  const side = hat.opening.halfWidth * scale - head.halfWidth * firm, fb = hat.opening.halfDepth * scale - head.halfDepth * firm;
  const clearance = { side, front: fb, back: fb, min: Math.min(side, fb) };
  if (clearance.min < 0) warnings.push(`the head pokes out of the opening by ${(-clearance.min * 1000).toFixed(1)} mm`);
  let cover: HatPlacement["cover"] = null;
  if (hat.cover) {
    const cs = hat.cover.halfWidth * scale - head.halfWidth, cf = hat.cover.halfDepth * scale - head.halfDepth;
    cover = { side: cs, front: cf, min: Math.min(cs, cf) };
    if (cover.min < 0) warnings.push(`hair shows past the shell by ${(-cover.min * 1000).toFixed(1)} mm`);
  }
  const rimOverBrow = hat.rimFront === undefined ? null : cu - drop - hat.rimFront * scale - head.browY;
  return { scale, wanted, clamped, origin, tilt, clearance, cover, rimOverBrow, layer: HAT_LAYER, warnings };
}
