// Generated from packages/shapes/src/sdf.ts by packages/shapes/tools/browser.mjs. Do not edit.
// Signed distances for the catalog, every shape in its own frame: centred on its bounds' middle, y up. Negative is
// inside. Most are exact; a few are bounds (never more than the true distance, so a marcher can step by them) and the
// superquadric is an estimate. The catalog says which.

                                           

const clamp = (v        , lo        , hi        )         => (v < lo ? lo : v > hi ? hi : v);
const len2 = (x        , y        )         => Math.sqrt(x * x + y * y);

export function sdSphere(x        , y        , z        , r        )         {
  return Math.sqrt(x * x + y * y + z * z) - r;
}

/** An ellipsoid (Quilez's bound: exact on the surface, close near it). */
export function sdEllipsoid(x        , y        , z        , rx        , ry        , rz        )         {
  const k0 = Math.sqrt((x / rx) ** 2 + (y / ry) ** 2 + (z / rz) ** 2);
  const k1 = Math.sqrt((x / (rx * rx)) ** 2 + (y / (ry * ry)) ** 2 + (z / (rz * rz)) ** 2);
  return k1 === 0 ? -Math.min(rx, ry, rz) : (k0 * (k0 - 1)) / k1;
}

/** A box of half sizes hx, hy, hz, its edges rounded by `round`. */
export function sdBox(x        , y        , z        , hx        , hy        , hz        , round = 0)         {
  const qx = Math.abs(x) - hx + round, qy = Math.abs(y) - hy + round, qz = Math.abs(z) - hz + round;
  const outside = Math.sqrt(Math.max(qx, 0) ** 2 + Math.max(qy, 0) ** 2 + Math.max(qz, 0) ** 2);
  return outside + Math.min(Math.max(qx, qy, qz), 0) - round;
}

/** A 2D distance pushed through a slab of half depth h along the third axis. */
export function extrusion(d2        , w        , h        )         {
  const ax = d2, ay = Math.abs(w) - h;
  return Math.min(Math.max(ax, ay), 0) + len2(Math.max(ax, 0), Math.max(ay, 0));
}

/** A solid of revolution round y from a 2D distance in (radius, y). */
export function revolution(d2                                  , x        , y        , z        )         {
  return d2(len2(x, z), y);
}

/** A cone frustum round y: radius r0 at the bottom (y = -h), r1 at the top (y = h). Quilez's exact capped cone. */
export function sdFrustum(x        , y        , z        , h        , r0        , r1        )         {
  const qx = len2(x, z), qy = y;
  const k1x = r1, k1y = h, k2x = r1 - r0, k2y = 2 * h;
  const cax = qx - Math.min(qx, qy < 0 ? r0 : r1), cay = Math.abs(qy) - h;
  const t = clamp(((k1x - qx) * k2x + (k1y - qy) * k2y) / (k2x * k2x + k2y * k2y), 0, 1);
  const cbx = qx - k1x + k2x * t, cby = qy - k1y + k2y * t;
  const s = cbx < 0 && cay < 0 ? -1 : 1;
  return s * Math.sqrt(Math.min(cax * cax + cay * cay, cbx * cbx + cby * cby));
}

/** A cone with rounded ends round y: a ball of r0 at y = -h/2 blended to a ball of r1 at y = h/2. Quilez's exact. */
export function sdRoundCone(x        , y        , z        , r0        , r1        , h        )         {
  const qx = len2(x, z), qy = y + h / 2;
  const b = (r0 - r1) / h, a = Math.sqrt(Math.max(0, 1 - b * b));
  const k = -qx * b + qy * a;
  if (k < 0) return len2(qx, qy) - r0;
  if (k > a * h) return len2(qx, qy - h) - r1;
  return qx * a + qy * b - r0;
}

/** A capsule round y: a straight length 2h between two balls of radius r. */
export function sdCapsule(x        , y        , z        , r        , h        )         {
  return Math.sqrt(x * x + Math.max(Math.abs(y) - h, 0) ** 2 + z * z) - r;
}

/** A capsule between two points. */
export function sdSegment(x        , y        , z        , a                   , b                   , r        )         {
  const px = x - a[0] , py = y - a[1] , pz = z - a[2] , ex = b[0]  - a[0] , ey = b[1]  - a[1] , ez = b[2]  - a[2] ;
  const ee = ex * ex + ey * ey + ez * ez;
  const t = ee > 0 ? clamp((px * ex + py * ey + pz * ez) / ee, 0, 1) : 0;
  return Math.sqrt((px - ex * t) ** 2 + (py - ey * t) ** 2 + (pz - ez * t) ** 2) - r;
}

/** A torus lying flat: ring radius R in the xz plane, tube radius r. */
export function sdTorus(x        , y        , z        , R        , r        )         {
  return len2(len2(x, z) - R, y) - r;
}

/** A 2D polygon's exact signed distance (Quilez), points in order either way round. */
export function sdPolygon(px        , py        , pts               )         {
  const n = pts.length;
  let d = Infinity, s = 1;
  for (let i = 0, j = n - 1; i < n; j = i, i += 1) {
    const [ax, ay] = pts[i] , [bx, by] = pts[j] ;
    const ex = bx - ax, ey = by - ay, wx = px - ax, wy = py - ay;
    const t = clamp((wx * ex + wy * ey) / (ex * ex + ey * ey || 1), 0, 1);
    d = Math.min(d, (wx - ex * t) ** 2 + (wy - ey * t) ** 2);
    const c1 = py >= ay, c2 = py < by, c3 = ex * wy > ey * wx;
    if ((c1 && c2 && c3) || (!c1 && !c2 && !c3)) s = -s;
  }
  return s * Math.sqrt(d);
}

/** A convex solid as its face planes (unit normal, offset): the largest plane distance, a bound that is exact inside. */
export function sdPlanes(x        , y        , z        , planes                                                        )         {
  let d = -Infinity;
  for (const [nx, ny, nz, o] of planes) d = Math.max(d, nx * x + ny * y + nz * z - o);
  return d;
}

/**
 * A superquadric: radii rx, ry, rz, and shape exponents e1 (top to bottom) and e2 (around): 1 is round, toward 0 boxy,
 * 2 a double cone. An estimate scaled by the smallest radius: right sign, close near the surface.
 */
export function sdSuperquadric(x        , y        , z        , rx        , ry        , rz        , e1        , e2        )         {
  const ax = Math.abs(x) / rx, ay = Math.abs(y) / ry, az = Math.abs(z) / rz;
  const around = (ax ** (2 / e2) + az ** (2 / e2)) ** (e2 / e1);
  const f = (around + ay ** (2 / e1)) ** (e1 / 2);
  return (f - 1) * Math.min(rx, ry, rz);
}

/** A helix round y: ring radius R, tube radius r, rise `pitch` per turn, `turns` turns centred on y = 0. */
export function sdHelix(x        , y        , z        , R        , r        , pitch        , turns        )         {
  const angle = Math.atan2(z, x), half = turns / 2;
  let best = Infinity;
  // (The nearest point is on the turn at about the point's own height: try that turn and its neighbours, each refined.)
  const k0 = Math.round(y / pitch - angle / (2 * Math.PI));
  for (let k = k0 - 1; k <= k0 + 1; k += 1) {
    let t = clamp(angle / (2 * Math.PI) + k, -half, half);
    for (let i = 0; i < 4; i += 1) {
      const a = t * 2 * Math.PI, cx = R * Math.cos(a), cz = R * Math.sin(a), cy = t * pitch;
      const dx = -R * Math.sin(a) * 2 * Math.PI, dz = R * Math.cos(a) * 2 * Math.PI, dy = pitch;
      t = clamp(t + ((x - cx) * dx + (y - cy) * dy + (z - cz) * dz) / (dx * dx + dy * dy + dz * dz), -half, half);
    }
    const a = t * 2 * Math.PI;
    best = Math.min(best, Math.sqrt((x - R * Math.cos(a)) ** 2 + (y - t * pitch) ** 2 + (z - R * Math.sin(a)) ** 2));
  }
  return best - r;
}

// ---------------------------------------------------------------- booleans

export const union = (a        , b        )         => Math.min(a, b);
export const cut = (a        , b        )         => Math.max(a, -b);
export const intersect = (a        , b        )         => Math.max(a, b);
/** A union whose seam is filleted over about k. */
export function smoothUnion(a        , b        , k        )         {
  if (k <= 0) return Math.min(a, b);
  const h = Math.max(k - Math.abs(a - b), 0) / k;
  return Math.min(a, b) - h * h * k * 0.25;
}
