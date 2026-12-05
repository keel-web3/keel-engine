// Jewellery geometry kit: small, deterministic mesh builders (tubes along a path, lathes, faceted gems, rounded slabs)
// and a frame to place item-space parts on the body. Item space: +z the face of the piece (out of the body), +y up
// (against gravity when worn upright), +x the third axis. Nothing here knows a body; the programs place the parts.
import type { MeshArrays } from "../necklace.ts";

export type V3 = readonly [number, number, number];
export type { MeshArrays };
/** A part of an item in one material class (the caller maps the class to a shader and tints it from the spec). */
export type PartClass = "metal" | "stone" | "pearl" | "enamel" | "glass" | "dial" | "leather" | "rubber" | "fabric" | "screen";
export interface Part extends MeshArrays { readonly cls: PartClass; /** linear colour override (stones, dials, straps); absent: the item's metal */ readonly rgb?: V3 }
export interface Frame { readonly o: V3; readonly x: V3; readonly y: V3; readonly z: V3 }

export const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
export const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
export const scl = (a: V3, s: number): V3 => [a[0] * s, a[1] * s, a[2] * s];
export const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
export const crs = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
export const len = (a: V3) => Math.hypot(a[0], a[1], a[2]);
export const nrm = (a: V3): V3 => { const l = len(a) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
export const lerp = (a: V3, b: V3, t: number): V3 => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];

export const empty = (): MeshArrays => ({ pos: [], nor: [], ix: [] });

/** Local point to world through a frame. */
export function toWorld(f: Frame, p: V3): V3 { return [f.o[0] + f.x[0] * p[0] + f.y[0] * p[1] + f.z[0] * p[2], f.o[1] + f.x[1] * p[0] + f.y[1] * p[1] + f.z[1] * p[2], f.o[2] + f.x[2] * p[0] + f.y[2] * p[1] + f.z[2] * p[2]]; }
export function dirToWorld(f: Frame, v: V3): V3 { return [f.x[0] * v[0] + f.y[0] * v[1] + f.z[0] * v[2], f.x[1] * v[0] + f.y[1] * v[1] + f.z[1] * v[2], f.x[2] * v[0] + f.y[2] * v[1] + f.z[2] * v[2]]; }
/** A right-handed frame from an origin, the face direction z and an approximate up. */
export function frameOf(o: V3, z: V3, up: V3): Frame {
  const zz = nrm(z);
  let x = crs(up, zz);
  if (len(x) < 1e-6) x = crs([1, 0, 0], zz);
  x = nrm(x);
  return { o, x, y: crs(zz, x), z: zz };
}
export function placeMesh(m: MeshArrays, f: Frame): MeshArrays {
  const out = empty();
  for (let i = 0; i < m.pos.length; i += 3) {
    const p = toWorld(f, [m.pos[i]!, m.pos[i + 1]!, m.pos[i + 2]!]), n = dirToWorld(f, [m.nor[i]!, m.nor[i + 1]!, m.nor[i + 2]!]);
    out.pos.push(p[0], p[1], p[2]); out.nor.push(n[0], n[1], n[2]);
  }
  out.ix = m.ix.slice();
  return out;
}
export function placePart(p: Part, f: Frame): Part { return { ...placeMesh(p, f), cls: p.cls, ...(p.rgb ? { rgb: p.rgb } : {}) }; }
export function append(dst: MeshArrays, src: MeshArrays): void {
  const b = dst.pos.length / 3;
  for (const v of src.pos) dst.pos.push(v);
  for (const v of src.nor) dst.nor.push(v);
  for (const i of src.ix) dst.ix.push(i + b);
}
export function part(cls: PartClass, m: MeshArrays, rgb?: V3): Part { return rgb ? { ...m, cls, rgb } : { ...m, cls }; }
export const triangles = (parts: readonly MeshArrays[]) => parts.reduce((s, p) => s + p.ix.length / 3, 0);
export function bounds(m: MeshArrays): { lo: V3; hi: V3 } {
  const lo: [number, number, number] = [Infinity, Infinity, Infinity], hi: [number, number, number] = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < m.pos.length; i += 3) for (let c = 0; c < 3; c++) { lo[c] = Math.min(lo[c]!, m.pos[i + c]!); hi[c] = Math.max(hi[c]!, m.pos[i + c]!); }
  return { lo, hi };
}

/** Rotation-minimising frames along a polyline (double reflection). */
export function rmf(path: readonly V3[], closed = false, up0?: V3): { t: V3; n: V3; b: V3 }[] {
  const n = path.length, out: { t: V3; n: V3; b: V3 }[] = [];
  const tan = (i: number): V3 => {
    const a = path[closed ? (i - 1 + n) % n : Math.max(0, i - 1)]!, b = path[closed ? (i + 1) % n : Math.min(n - 1, i + 1)]!;
    return nrm(sub(b, a));
  };
  const t0 = tan(0), ref: V3 = up0 ?? (Math.abs(t0[1]) < 0.9 ? [0, 1, 0] : [1, 0, 0]);
  const n0 = nrm(sub(ref, scl(t0, dot(ref, t0))));
  out.push({ t: t0, n: n0, b: crs(t0, n0) });
  for (let i = 1; i < n; i++) {
    const t1 = tan(i), p = out[i - 1]!, v = sub(t1, p.t), c = dot(v, v);
    const nr = c < 1e-14 ? p.n : sub(p.n, scl(v, (2 / c) * dot(v, p.n)));
    const nx = nrm(sub(nr, scl(t1, dot(nr, t1))));
    out.push({ t: t1, n: nx, b: crs(t1, nx) });
  }
  return out;
}

/** A tube along a path with a radius per point (an ellipse section rx across the frame's n, ry across b). */
export function tube(path: readonly V3[], radius: number | ((i: number, u: number) => number), sides = 8, o: { closed?: boolean; ry?: number; caps?: boolean; up?: V3 } = {}): MeshArrays {
  const out = empty(), m = path.length, closed = !!o.closed, F = rmf(path, closed, o.up);
  const rx = (i: number) => typeof radius === "number" ? radius : radius(i, i / Math.max(1, m - 1));
  const ryk = o.ry ?? 1;
  for (let i = 0; i < m; i++) for (let s = 0; s < sides; s++) {
    const a = (s / sides) * Math.PI * 2, c = Math.cos(a), sn = Math.sin(a), r = rx(i);
    const d = nrm(add(scl(F[i]!.n, c * ryk), scl(F[i]!.b, sn)));
    const nn = nrm(add(scl(F[i]!.n, c), scl(F[i]!.b, sn * ryk)));
    out.pos.push(...add(path[i]!, add(scl(F[i]!.n, c * r), scl(F[i]!.b, sn * r * ryk)))); out.nor.push(...(ryk === 1 ? d : nn));
  }
  const segs = closed ? m : m - 1;
  for (let i = 0; i < segs; i++) for (let s = 0; s < sides; s++) {
    const a = i * sides + s, b = i * sides + ((s + 1) % sides), c = ((i + 1) % m) * sides + s, d = ((i + 1) % m) * sides + ((s + 1) % sides);
    out.ix.push(a, c, b, b, c, d);
  }
  if (o.caps && !closed) for (const [end, flip] of [[0, true], [m - 1, false]] as const) {
    const base = out.pos.length / 3, t = F[end]!.t, sg = flip ? -1 : 1;
    out.pos.push(...path[end]!); out.nor.push(...scl(t, sg));
    for (let s = 0; s < sides; s++) { const k = end * sides + s; out.pos.push(out.pos[k * 3]!, out.pos[k * 3 + 1]!, out.pos[k * 3 + 2]!); out.nor.push(...scl(t, sg)); }
    for (let s = 0; s < sides; s++) out.ix.push(base, base + 1 + s, base + 1 + ((s + 1) % sides)), flip && out.ix.push(...out.ix.splice(-3).reverse());
  }
  return out;
}

/** A circle/arc of points: centre c, in the plane spanned by unit u, v, radius r, from angle a0 to a1. */
export function arc(c: V3, u: V3, v: V3, r: number, a0: number, a1: number, n: number): V3[] {
  const out: V3[] = [];
  for (let i = 0; i < n; i++) { const a = a0 + (a1 - a0) * (i / (n - (Math.abs(a1 - a0 - Math.PI * 2) < 1e-9 ? 0 : 1))); out.push(add(c, add(scl(u, Math.cos(a) * r), scl(v, Math.sin(a) * r)))); }
  return out;
}

/** A surface of revolution about +z from a profile of [radius, z] points (smooth normals from the profile's slope). */
export function lathe(profile: readonly (readonly [number, number])[], sides = 16, flat = false): MeshArrays {
  const out = empty(), m = profile.length;
  const slope = (i: number): [number, number] => {
    const a = profile[Math.max(0, i - 1)]!, b = profile[Math.min(m - 1, i + 1)]!;
    const dr = b[0] - a[0], dz = b[1] - a[1], l = Math.hypot(dr, dz) || 1;
    return [dz / l, -dr / l];   // (radial, axial) outward normal
  };
  for (let i = 0; i < m; i++) for (let s = 0; s <= sides; s++) {
    const a = (s / sides) * Math.PI * 2, c = Math.cos(a), sn = Math.sin(a), [nr, nz] = slope(i);
    out.pos.push(profile[i]![0] * c, profile[i]![0] * sn, profile[i]![1]); out.nor.push(nr * c, nr * sn, nz);
  }
  for (let i = 0; i < m - 1; i++) for (let s = 0; s < sides; s++) {
    const a = i * (sides + 1) + s, b = a + 1, c = a + sides + 1, d = c + 1;
    out.ix.push(a, b, c, b, d, c);
  }
  if (flat) return flatShade(out);
  return out;
}

/** Duplicate vertices per triangle and use the face normal: facets that catch the light one at a time. */
export function flatShade(m: MeshArrays): MeshArrays {
  const out = empty();
  for (let t = 0; t < m.ix.length; t += 3) {
    const ps = [0, 1, 2].map((k) => { const i = m.ix[t + k]! * 3; return [m.pos[i]!, m.pos[i + 1]!, m.pos[i + 2]!] as V3; }) as [V3, V3, V3];
    const n = nrm(crs(sub(ps[1], ps[0]), sub(ps[2], ps[0])));
    const b = out.pos.length / 3;
    for (const p of ps) { out.pos.push(...p); out.nor.push(...n); }
    out.ix.push(b, b + 1, b + 2);
  }
  return out;
}

export function sphere(c: V3, r: number, seg = 10, sy = 1): MeshArrays {
  const out = empty();
  for (let i = 0; i <= seg; i++) for (let j = 0; j <= seg * 2; j++) {
    const th = (i / seg) * Math.PI, ph = (j / (seg * 2)) * Math.PI * 2;
    const d: V3 = [Math.sin(th) * Math.cos(ph), Math.cos(th), Math.sin(th) * Math.sin(ph)];
    out.pos.push(c[0] + d[0] * r, c[1] + d[1] * r * sy, c[2] + d[2] * r); out.nor.push(d[0], d[1] / sy, d[2]);
  }
  const w = seg * 2 + 1;
  for (let i = 0; i < seg; i++) for (let j = 0; j < seg * 2; j++) { const a = i * w + j, b = a + 1, c2 = a + w, d = c2 + 1; out.ix.push(a, c2, b, b, c2, d); }
  return out;
}

/** An ellipsoid-ish drop: a sphere pulled to a point downward (teardrop / pear), centre c, radius r, tail length. */
export function teardrop(c: V3, r: number, tail: number, seg = 14): MeshArrays {
  const prof: [number, number][] = [];
  for (let i = 0; i <= seg; i++) {
    const th = (i / seg) * Math.PI;   // 0 top .. pi bottom
    const bulb = Math.sin(th) * r, z = Math.cos(th) * r - (th > Math.PI / 2 ? (1 - Math.cos(th)) * 0 : 0);
    const pull = th > Math.PI / 2 ? (Math.sin(th - Math.PI / 2)) ** 1.5 * tail : 0;
    prof.push([bulb * (th > Math.PI / 2 ? 1 - 0.35 * Math.sin(th - Math.PI / 2) : 1), z - pull]);
  }
  // (a lathe about z with z up: rotate to y up)
  const L = lathe(prof, 16), out = empty();
  for (let i = 0; i < L.pos.length; i += 3) { out.pos.push(c[0] + L.pos[i]!, c[1] + L.pos[i + 2]!, c[2] + L.pos[i + 1]!); out.nor.push(L.nor[i]!, L.nor[i + 2]!, L.nor[i + 1]!); }
  out.ix = L.ix.map((_, k, a) => (k % 3 === 1 ? a[k + 1]! : k % 3 === 2 ? a[k - 1]! : a[k]!));
  return out;
}

export type GemCut = "round" | "princess" | "emerald" | "cabochon" | "pear" | "marquise" | "heart";
export const GEM_CUTS: readonly GemCut[] = ["round", "princess", "emerald", "cabochon", "pear", "marquise", "heart"];
/** A faceted stone (flat shaded): table facing +z, girdle at z 0, culet behind it. r: girdle radius (half the width). */
export function gem(cut: GemCut, r: number): MeshArrays {
  if (cut === "cabochon") { const L = lathe([[0, -r * 0.18], [r * 0.9, -r * 0.18], [r, 0], [r * 0.82, r * 0.3], [r * 0.5, r * 0.46], [0, r * 0.52]], 20); return L; }
  // outline of the girdle
  const N = cut === "round" ? 16 : cut === "princess" ? 4 : cut === "emerald" ? 8 : cut === "heart" ? 20 : 20;
  const ring = (k: number): [number, number] => {
    const a = (k / N) * Math.PI * 2;
    switch (cut) {
      case "princess": { const a2 = a + Math.PI / 4; return [Math.sign(Math.cos(a2)) * r * 0.86, Math.sign(Math.sin(a2)) * r * 0.86]; }
      case "emerald": { const pts: [number, number][] = [[1, 0.7], [0.55, 1], [-0.55, 1], [-1, 0.7], [-1, -0.7], [-0.55, -1], [0.55, -1], [1, -0.7]]; return [pts[k]![0] * r * 0.72, pts[k]![1] * r * 1.0]; }
      case "pear": { const t = Math.sin(a - Math.PI / 2), w = 1 - 0.0; const x = Math.cos(a) * r * (1 - 0.32 * (Math.sin(a) < 0 ? -Math.sin(a) : 0)) * w, y = Math.sin(a) * r * (Math.sin(a) < 0 ? 1.25 : 1); void t; return [x, y]; }
      case "marquise": return [Math.cos(a) * r * 0.55 * (1 - 0.25 * Math.abs(Math.sin(a))), Math.sin(a) * r * 1.35];
      case "heart": { const t = a; return [r * 0.062 * 16 * Math.sin(t) ** 3 * 0.8, r * 0.062 * (13 * Math.cos(t) - 5 * Math.cos(2 * t) - 2 * Math.cos(3 * t) - Math.cos(4 * t)) * 0.8 + r * 0.1]; }
      default: return [Math.cos(a) * r, Math.sin(a) * r];
    }
  };
  const crownH = r * 0.3, pavD = r * 0.62, tableK = cut === "round" ? 0.56 : 0.62;
  const out = empty(), gird = Array.from({ length: N }, (_, k) => ring(k)), table = gird.map(([x, y]) => [x * tableK, y * tableK] as [number, number]);
  const quad = (a: V3, b: V3, c: V3, d: V3) => { const base = out.pos.length / 3; for (const p of [a, b, c, d]) out.pos.push(...p); out.nor.push(0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1); out.ix.push(base, base + 1, base + 2, base, base + 2, base + 3); };
  for (let k = 0; k < N; k++) {
    const k2 = (k + 1) % N;
    quad([gird[k]![0], gird[k]![1], 0], [gird[k2]![0], gird[k2]![1], 0], [table[k2]![0], table[k2]![1], crownH], [table[k]![0], table[k]![1], crownH]);
    { const base = out.pos.length / 3; out.pos.push(gird[k2]![0], gird[k2]![1], 0, gird[k]![0], gird[k]![1], 0, 0, 0, -pavD); out.nor.push(0, 0, -1, 0, 0, -1, 0, 0, -1); out.ix.push(base, base + 1, base + 2); }
  }
  // (table: a fan)
  const tb = out.pos.length / 3;
  for (const [x, y] of table) { out.pos.push(x, y, crownH); out.nor.push(0, 0, 1); }
  for (let k = 1; k < N - 1; k++) out.ix.push(tb, tb + k, tb + k + 1);
  const f = flatShade(out);
  return f;
}

/** A rounded rectangular slab centred on the origin: w (x), h (y), thickness t (z), corner radius rc, in `n` segments per corner. */
export function slab(w: number, h: number, t: number, rc: number, n = 3, bevel = 0.35): MeshArrays {
  const out = empty(), r = Math.min(rc, w / 2, h / 2);
  const outline: [number, number][] = [];
  for (const [cx, cy, a0] of [[w / 2 - r, h / 2 - r, 0], [-w / 2 + r, h / 2 - r, Math.PI / 2], [-w / 2 + r, -h / 2 + r, Math.PI], [w / 2 - r, -h / 2 + r, Math.PI * 1.5]] as const)
    for (let i = 0; i <= n; i++) { const a = a0 + (i / n) * (Math.PI / 2); outline.push([cx + Math.cos(a) * r, cy + Math.sin(a) * r]); }
  const m = outline.length, tb = t * bevel;
  // rings: back edge, back rim (z -t/2 + tb), front rim, front face edge (inset)
  const rings: { k: number; z: number }[] = [{ k: 1 - tb / Math.max(1e-9, Math.min(w, h) / 2), z: -t / 2 }, { k: 1, z: -t / 2 + tb }, { k: 1, z: t / 2 - tb }, { k: 1 - tb / Math.max(1e-9, Math.min(w, h) / 2), z: t / 2 }];
  for (const { k, z } of rings) for (const [x, y] of outline) { out.pos.push(x * k, y * k, z); }
  for (let ri = 0; ri < rings.length; ri++) for (let i = 0; i < m; i++) {
    const a = outline[(i - 1 + m) % m]!, b = outline[(i + 1) % m]!, nx = b[1] - a[1], ny = -(b[0] - a[0]), l = Math.hypot(nx, ny) || 1;
    const nz = ri === 0 ? -0.7 : ri === 3 ? 0.7 : 0;
    const s = Math.hypot(nx / l, ny / l) * (nz ? 0.7 : 1);
    out.nor.push((nx / l) * s, (ny / l) * s, nz);
  }
  for (let ri = 0; ri < 3; ri++) for (let i = 0; i < m; i++) { const j = (i + 1) % m, a = ri * m + i, b = ri * m + j, c = (ri + 1) * m + i, d = (ri + 1) * m + j; out.ix.push(a, b, c, b, d, c); }
  for (const [ri, up] of [[0, false], [3, true]] as const) {
    const c0 = out.pos.length / 3;
    out.pos.push(0, 0, rings[ri]!.z); out.nor.push(0, 0, up ? 1 : -1);
    for (let i = 0; i < m; i++) { out.pos.push(out.pos[(ri * m + i) * 3]!, out.pos[(ri * m + i) * 3 + 1]!, rings[ri]!.z); out.nor.push(0, 0, up ? 1 : -1); }
    for (let i = 0; i < m; i++) { const a = c0 + 1 + i, b = c0 + 1 + ((i + 1) % m); out.ix.push(...(up ? [c0, a, b] : [c0, b, a])); }
  }
  return out;
}

/** An extruded polygon outline (x, y points, CCW) of thickness t centred on z 0: for hands, markers, links, bars. */
export function extrude(poly: readonly (readonly [number, number])[], t: number): MeshArrays {
  const out = empty(), m = poly.length;
  for (const z of [-t / 2, t / 2]) for (const [x, y] of poly) { out.pos.push(x, y, z); out.nor.push(0, 0, z < 0 ? -1 : 1); }
  for (let i = 1; i < m - 1; i++) { out.ix.push(0, i + 1, i); out.ix.push(m, m + i, m + i + 1); }
  for (let i = 0; i < m; i++) {
    const j = (i + 1) % m, a = poly[i]!, b = poly[j]!, nx = b[1] - a[1], ny = -(b[0] - a[0]), l = Math.hypot(nx, ny) || 1;
    const base = out.pos.length / 3;
    for (const [p, z] of [[a, -t / 2], [b, -t / 2], [a, t / 2], [b, t / 2]] as const) { out.pos.push(p[0], p[1], z); out.nor.push(nx / l, ny / l, 0); }
    out.ix.push(base, base + 1, base + 2, base + 1, base + 3, base + 2);
  }
  return out;
}

export function torus(c: V3, R: number, r: number, major = 40, minor = 8): MeshArrays {
  const path = arc(c, [1, 0, 0], [0, 1, 0], R, 0, Math.PI * 2, major);
  return tube(path, r, minor, { closed: true });
}
