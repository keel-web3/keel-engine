// Generated from packages/shapes/src/mesh.ts by packages/shapes/tools/browser.mjs. Do not edit.
// Triangles for the catalog: a handful of builders every shape is made from (a profile turned round y, a rounded box,
// a polygon extruded and tapered, a tube swept along a curve, a parametric surface). Counter-clockwise from outside,
// normals exact where the shape's own geometry gives them. Renderer-free: plain typed arrays.

                                   

                           
                                   
                                 
                                
 

/** Sides round a full turn at each detail level, 0 (a few pixels) to 6 (filling the screen). */
export const DETAIL_SIDES = [8, 12, 16, 24, 32, 48, 64]         ;
export const MAX_DETAIL = DETAIL_SIDES.length - 1;
/**
 * How finely to mesh: a level (0 to MAX_DETAIL, see DETAIL_SIDES), or an exact number of sides round a full turn, as
 * few as 3, for a shape drawn low-poly on purpose.
 */
                                                         
export const sidesAt = (detail        )         => (typeof detail === "number"
  ? DETAIL_SIDES[Math.max(0, Math.min(MAX_DETAIL, Math.round(detail)))] 
  : Math.max(3, Math.min(256, Math.round(detail.sides))));
/** A share of the sides (a half turn's, a quarter's), never less than one step. */
export const sidesPart = (detail        , over        )         => Math.max(1, Math.round(sidesAt(detail) / over));

/** Collects vertices and triangles. */
export class MeshBuilder {
           p           = [];
           n           = [];
           i           = [];
  vert(x        , y        , z        , nx        , ny        , nz        )         {
    const l = Math.hypot(nx, ny, nz) || 1;
    this.p.push(x, y, z);
    this.n.push(nx / l, ny / l, nz / l);
    return this.p.length / 3 - 1;
  }
  tri(a        , b        , c        )       {
    if (a !== b && b !== c && a !== c) this.i.push(a, b, c);
  }
  quad(a        , b        , c        , d        )       {
    this.tri(a, b, c);
    this.tri(a, c, d);
  }
  done()           {
    return { positions: new Float32Array(this.p), normals: new Float32Array(this.n), indices: new Uint32Array(this.i) };
  }
}

// ---------------------------------------------------------------- profiles turned round y

/** A profile point: radius, height, and the outward normal in (radius, height). */
                                                                                   

/** A straight run from a to b in (r, y), its normal the run's outward side (bottom to top, the solid on the left). */
export function line(a    , b    , steps = 1)                 {
  const dr = b[0] - a[0], dy = b[1] - a[1], l = Math.hypot(dr, dy) || 1;
  const out                 = [];
  for (let s = 0; s <= steps; s += 1) out.push([a[0] + (dr * s) / steps, a[1] + (dy * s) / steps, dy / l, -dr / l]);
  return out;
}

/** An arc of a circle in (r, y) from angle a0 to a1; `inward` for a hollow (the normal toward the centre). */
export function arc(cr        , cy        , radius        , a0        , a1        , steps        , inward = false)                 {
  const out                 = [], k = inward ? -1 : 1;
  for (let s = 0; s <= steps; s += 1) {
    const a = a0 + ((a1 - a0) * s) / steps, c = Math.cos(a), sn = Math.sin(a);
    out.push([Math.max(0, cr + radius * c), cy + radius * sn, k * c, k * sn]);
  }
  return out;
}

/**
 * Turns profile segments round y with `sides` sides. Each segment is smooth inside; segments meet at hard edges. A
 * point on the axis closes to one vertex.
 */
export function revolve(b             , segments                                      , sides        )       {
  for (const seg of segments) {
    let prev                  = null;
    for (const [r, y, nr, ny] of seg) {
      const ring           = [];
      if (r < 1e-9) {
        const v = b.vert(0, y, 0, 0, ny >= 0 ? 1 : -1, 0);
        for (let k = 0; k <= sides; k += 1) ring.push(v);
      } else {
        for (let k = 0; k <= sides; k += 1) {
          const t = (k / sides) * Math.PI * 2, c = Math.cos(t), s = Math.sin(t);
          ring.push(b.vert(r * c, y, r * s, nr * c, ny, nr * s));
        }
      }
      if (prev) for (let k = 0; k < sides; k += 1) b.quad(prev[k] , ring[k] , ring[k + 1] , prev[k + 1] );
      prev = ring;
    }
  }
}

// ---------------------------------------------------------------- boxes

/** A box of half sizes, its edges rounded by `round`, `steps` cells along each face's side when rounded. */
export function roundedBox(b             , hx        , hy        , hz        , round        , steps        )       {
  const r = Math.max(0, Math.min(round, hx, hy, hz));
  const n = r > 0 ? Math.max(2, steps) : 1;
  const cx = hx - r, cy = hy - r, cz = hz - r;
  // (Each face as a grid on the outer box; a grid point is pulled onto the rounded box by its nearest core point.)
  const faces                                                 = [[0, 1, 2], [0, 2, 1], [1, 0, 2], [1, 2, 0], [2, 0, 1], [2, 1, 0]];
  const half = [hx, hy, hz]         , core = [cx, cy, cz]         ;
  for (const [axis, u, v] of faces) {
    for (const sign of [1, -1]) {
      const grid           = [];
      for (let j = 0; j <= n; j += 1) {
        for (let i = 0; i <= n; i += 1) {
          const q = [0, 0, 0];
          q[axis] = sign * half[axis] ;
          q[u] = (-1 + (2 * i) / n) * half[u] ;
          q[v] = (-1 + (2 * j) / n) * half[v] ;
          const inner = q.map((c, k) => Math.max(-core[k] , Math.min(core[k] , c)));
          const d = q.map((c, k) => c - inner[k] );
          const dl = Math.hypot(d[0] , d[1] , d[2] ) || 1;
          const nrm = r > 0 ? d.map((c) => c / dl) : [0, 0, 0].map((_, k) => (k === axis ? sign : 0));
          const pos = r > 0 ? inner.map((c, k) => c + nrm[k]  * r) : q;
          grid.push(b.vert(pos[0] , pos[1] , pos[2] , nrm[0] , nrm[1] , nrm[2] ));
        }
      }
      // (u x v is +axis for an even permutation; flip the winding to keep it outward.)
      const even = (axis + 1) % 3 === u;
      const flip = (sign > 0) !== even;
      for (let j = 0; j < n; j += 1) {
        for (let i = 0; i < n; i += 1) {
          const a = grid[j * (n + 1) + i] , c = grid[j * (n + 1) + i + 1] , d = grid[(j + 1) * (n + 1) + i + 1] , e = grid[(j + 1) * (n + 1) + i] ;
          if (flip) b.quad(a, e, d, c);
          else b.quad(a, c, d, e);
        }
      }
    }
  }
}

// ---------------------------------------------------------------- polygons extruded

/** Twice the signed area of a polygon (positive counter-clockwise in its own x, y). */
export function area2(poly               )         {
  let s = 0;
  for (let i = 0, j = poly.length - 1; i < poly.length; j = i, i += 1) s += poly[j] [0] * poly[i] [1] - poly[i] [0] * poly[j] [1];
  return s;
}

/** Ear clipping for a simple polygon given counter-clockwise: triangles as index triples. */
export function triangulate(poly               )           {
  const left = poly.map((_, k) => k), out           = [];
  const cross = (a    , b    , c    )         => (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
  const inside = (p    , a    , b    , c    )          => cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0;
  let guard = 0;
  while (left.length > 3 && guard < poly.length * poly.length) {
    guard += 1;
    for (let k = 0; k < left.length; k += 1) {
      const ia = left[(k + left.length - 1) % left.length] , ib = left[k] , ic = left[(k + 1) % left.length] ;
      const a = poly[ia] , b2 = poly[ib] , c = poly[ic] ;
      if (cross(a, b2, c) <= 1e-12) continue;
      if (left.some((m) => m !== ia && m !== ib && m !== ic && inside(poly[m] , a, b2, c))) continue;
      out.push(ia, ib, ic);
      left.splice(k, 1);
      break;
    }
  }
  if (left.length === 3) out.push(left[0] , left[1] , left[2] );
  return out;
}

/**
 * A polygon in the xz plane extruded along y from -h to h, the top scaled by `taper` (0: a point, a pyramid).
 * Flat sides; `smooth` shades the sides as one round surface instead (a many-sided prism standing in for a cylinder).
 */
export function extrude(b             , polygon               , h        , taper = 1, smooth = false)       {
  const poly = area2(polygon) < 0 ? [...polygon].reverse() : [...polygon];
  const n = poly.length;
  // (Polygon x, y is world x, -z here, so counter-clockwise in the polygon is counter-clockwise seen from +y.)
  const at = (k        , top         )                           => {
    const s = top ? taper : 1;
    return [poly[k % n] [0] * s, top ? h : -h, -poly[k % n] [1] * s];
  };
  const sideNormal = (k        )                           => {
    const a = at(k, false), c = at(k + 1, false), t = at(k, true);
    const e1 = [c[0] - a[0], c[1] - a[1], c[2] - a[2]], e2 = [t[0] - a[0], t[1] - a[1], t[2] - a[2]];
    let nx = e1[1]  * e2[2]  - e1[2]  * e2[1] , ny = e1[2]  * e2[0]  - e1[0]  * e2[2] , nz = e1[0]  * e2[1]  - e1[1]  * e2[0] ;
    if (taper === 0 || Math.hypot(nx, ny, nz) < 1e-12) {
      const o = [poly[k % n] [0] + poly[(k + 1) % n] [0], -(poly[k % n] [1] + poly[(k + 1) % n] [1])];
      [nx, ny, nz] = [o[0] , h * 0.5, o[1] ];
    }
    return [nx, ny, nz];
  };
  for (let k = 0; k < n; k += 1) {
    const a = at(k, false), c = at(k + 1, false), d = at(k + 1, true), e = at(k, true);
    const na = smooth ? avg(sideNormal(k - 1 + n), sideNormal(k)) : sideNormal(k);
    const nc = smooth ? avg(sideNormal(k), sideNormal(k + 1)) : na;
    const ia = b.vert(...a, ...na), ic = b.vert(...c, ...nc);
    if (taper === 0) {
      b.tri(ia, ic, b.vert(0, h, 0, ...avg(na, nc)));
    } else {
      b.quad(ia, ic, b.vert(...d, ...nc), b.vert(...e, ...na));
    }
  }
  const tris = triangulate(poly);
  const bottom = poly.map((_, k) => b.vert(...at(k, false), 0, -1, 0));
  for (let t = 0; t < tris.length; t += 3) b.tri(bottom[tris[t] ] , bottom[tris[t + 2] ] , bottom[tris[t + 1] ] );
  if (taper === 0) return;
  const top = poly.map((_, k) => b.vert(...at(k, true), 0, 1, 0));
  for (let t = 0; t < tris.length; t += 3) b.tri(top[tris[t] ] , top[tris[t + 1] ] , top[tris[t + 2] ] );
}

function avg(a                   , b                   )                           {
  const la = Math.hypot(a[0] , a[1] , a[2] ) || 1, lb = Math.hypot(b[0] , b[1] , b[2] ) || 1;
  return [a[0]  / la + b[0]  / lb, a[1]  / la + b[1]  / lb, a[2]  / la + b[2]  / lb];
}

// ---------------------------------------------------------------- swept tubes and parametric surfaces

/** A point on a curve and its frame: position, and two unit axes across the curve. */
                                                                                                                           

/** A round tube of radius r along a curve, its ends closed in half balls. */
export function sweep(b             , curve                       , r        , sides        )       {
  const tangent = ({ u, v }            )           => [u[1]  * v[2]  - u[2]  * v[1] , u[2]  * v[0]  - u[0]  * v[2] , u[0]  * v[1]  - u[1]  * v[0] ];
  const caps = Math.max(2, Math.round(sides / 4));
  // (Rings along the curve, with each end's half ball as rings stepping out along the tangent and closing to a point.)
  const rings                                                                                                           = [];
  const first = curve[0] , last = curve[curve.length - 1] ;
  for (let s = caps; s >= 1; s -= 1) {
    const a = (s / caps) * (Math.PI / 2), t = tangent(first).map((c) => -c);
    rings.push({ p: first.p.map((c, i) => c + t[i]  * r * Math.sin(a)), u: first.u, v: first.v, t, radius: r * Math.cos(a), lean: Math.sin(a) });
  }
  for (const c of curve) rings.push({ p: [...c.p], u: c.u, v: c.v, t: tangent(c), radius: r, lean: 0 });
  for (let s = 1; s <= caps; s += 1) {
    const a = (s / caps) * (Math.PI / 2), t = tangent(last);
    rings.push({ p: last.p.map((c, i) => c + t[i]  * r * Math.sin(a)), u: last.u, v: last.v, t, radius: r * Math.cos(a), lean: Math.sin(a) });
  }
  let prev                  = null;
  for (const { p, u, v, t, radius, lean } of rings) {
    const ring           = [];
    const pole = radius < 1e-9 ? b.vert(p[0] , p[1] , p[2] , t[0] , t[1] , t[2] ) : -1;
    for (let k = 0; k <= sides; k += 1) {
      if (pole >= 0) {
        ring.push(pole);
        continue;
      }
      const a = (k / sides) * Math.PI * 2, c = Math.cos(a), s = Math.sin(a), w = Math.sqrt(1 - lean * lean);
      const d = [u[0]  * c + v[0]  * s, u[1]  * c + v[1]  * s, u[2]  * c + v[2]  * s];
      const n = d.map((x, i) => x * w + t[i]  * lean);
      ring.push(b.vert(p[0]  + d[0]  * radius, p[1]  + d[1]  * radius, p[2]  + d[2]  * radius, n[0] , n[1] , n[2] ));
    }
    if (prev) for (let k = 0; k < sides; k += 1) b.quad(prev[k] , prev[k + 1] , ring[k + 1] , ring[k] );
    prev = ring;
  }
}

/**
 * A closed surface from latitude (-pi/2 at the bottom to pi/2) and longitude (a full turn): `at` gives the position
 * and outward normal.
 */
export function parametric(
  b             ,
  at                                                                                                ,
  rows        ,
  sides        ,
)       {
  let prev                  = null;
  for (let j = 0; j <= rows; j += 1) {
    const lat = -Math.PI / 2 + (Math.PI * j) / rows, ring           = [];
    for (let k = 0; k <= sides; k += 1) {
      const { p, n } = at(lat, (k / sides) * Math.PI * 2);
      ring.push(b.vert(p[0] , p[1] , p[2] , n[0] , n[1] , n[2] ));
    }
    if (prev) for (let k = 0; k < sides; k += 1) b.quad(prev[k] , ring[k] , ring[k + 1] , prev[k + 1] );
    prev = ring;
  }
}
