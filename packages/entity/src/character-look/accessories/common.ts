// Accessory programs, shared kit (SYSTEM.md section 12). Every program here is a pure, deterministic function
// recipe -> item-space parts -> fit to a body model, on the jewellery geometry kit; nothing is hand-placed or baked.
// The body models are small interfaces read from the section 8 proportion record (circumferences and landmarks), with a
// stand-in builder for studio isolation. Item and body space: x lateral (+x = the viewer's right of a person facing +z),
// y up, z forward.
import { fnv1a32 } from "@keel-engine/core";
import { add, crs, dot, empty, nrm, scl, sub, type MeshArrays, type Part, type V3 } from "../jewellery/geom.ts";
import type { JewelleryFinding } from "../jewellery/diagnose.ts";

export * from "../jewellery/geom.ts";
export { finding, failed, type JewelleryFinding as Finding } from "../jewellery/diagnose.ts";

export const clamp = (v: number, a = 0, b = 1) => Math.min(b, Math.max(a, v));
export const smooth = (a: number, b: number, x: number) => { const t = clamp((x - a) / (b - a)); return t * t * (3 - 2 * t); };
export const mix = (a: number, b: number, t: number) => a + (b - a) * t;
export const IN = 0.0254;

/** The layer stack (SYSTEM.md section 9; jewellery's JEWELLERY_LAYERS with half layers for items between two). */
export const ACCESSORY_LAYER = {
  belt: 1.5, suspenders: 1.5, tie: 1.5, "bow-tie": 1.5, scarf: 2.5, "scarf-over": 4, glove: 3.5,
  beanie: 4, hat: 4, headphones: 4, earbuds: 4, bag: 4, "hair-accessory": 4, lanyard: 2.5,
} as const;
export type AccessoryKind = keyof typeof ACCESSORY_LAYER;

/** Where each rule's fix lives (every finding names its owner file and function, SYSTEM.md section 3). */
export const OWNER_AC = {
  belt: "entity/character-look/accessories/belt.ts: fitBelt",
  beltSeed: "entity/character-look/accessories/belt.ts: seedBelt",
  beanie: "entity/character-look/accessories/beanie.ts: fitBeanie",
  beanieSeed: "entity/character-look/accessories/beanie.ts: seedBeanie",
  headphones: "entity/character-look/accessories/headphones.ts: fitHeadphones",
  headphonesSeed: "entity/character-look/accessories/headphones.ts: seedHeadphones",
  bag: "entity/character-look/accessories/bag.ts: fitBag",
  glove: "entity/character-look/accessories/glove.ts: fitGlove",
  hat: "entity/character-look/accessories/hat.ts: fitHat",
  neckwear: "entity/character-look/accessories/neckwear.ts: fitNeckwear",
} as const;

// ---------------------------------------------------------------- cache key (SYSTEM.md section 6)
export const canon = (v: unknown): string => JSON.stringify(v, (_k, x) => (typeof x === "number" ? +x.toFixed(6) : x));
/** Content address: the recipe fields a stage reads + the body bands it reads + the stage's version, 64 bits as hex. */
export function fingerprint(stage: string, ...inputs: unknown[]): string {
  const s = canon([stage, inputs]);
  return fnv1a32(s).toString(16).padStart(8, "0") + fnv1a32(s + "|2").toString(16).padStart(8, "0");
}

// ---------------------------------------------------------------- body bands (section 8)
/** The measurements accessories read, in metres. In the film they come from the evaluated proportion record. */
export interface AccessoryBands {
  readonly frame: "f" | "m";
  readonly stature: number;
  readonly waist: number; readonly hip: number; readonly chest: number; readonly neck: number;
  readonly head: number; readonly headLength: number; readonly headBreadth: number;
  readonly wrist: number; readonly handBreadth: number; readonly handLength: number;
  readonly shoulderBreadth: number;
}
/** Studio stand-in means (UNVERIFIED planning values, ANSUR II order of magnitude; replaced by the proportion record
 *  when a program is wired on a body, phase B). */
export const STAND_IN_BANDS: Readonly<Record<"f" | "m", AccessoryBands>> = {
  f: { frame: "f", stature: 1.62, waist: 0.76, hip: 0.97, chest: 0.89, neck: 0.32, head: 0.55, headLength: 0.185, headBreadth: 0.144, wrist: 0.154, handBreadth: 0.074, handLength: 0.18, shoulderBreadth: 0.37 },
  m: { frame: "m", stature: 1.76, waist: 0.9, hip: 1.0, chest: 1.02, neck: 0.38, head: 0.575, headLength: 0.198, headBreadth: 0.152, wrist: 0.17, handBreadth: 0.087, handLength: 0.19, shoulderBreadth: 0.43 },
};

// ---------------------------------------------------------------- superellipse sections (the trunk)
/** |x/a|^n + |(z)/b|^n = 1 about (cx, cz); z forward. n = 2 an ellipse, higher a squarer section. */
export interface Section { readonly cx: number; readonly cz: number; readonly a: number; readonly b: number; readonly n: number }
/** The point of the section at angle th (0 = front, +th toward +x). */
export function sectionPoint(s: Section, th: number): readonly [number, number] {
  const sn = Math.sin(th), cs = Math.cos(th), e = 2 / s.n;
  return [s.cx + s.a * Math.sign(sn) * Math.abs(sn) ** e, s.cz + s.b * Math.sign(cs) * Math.abs(cs) ** e];
}
export function sectionPerimeter(s: Section, N = 360): number {
  let p = 0, q = sectionPoint(s, 0);
  for (let i = 1; i <= N; i++) { const r = sectionPoint(s, (i / N) * Math.PI * 2); p += Math.hypot(r[0] - q[0], r[1] - q[1]); q = r; }
  return p;
}
/** The unit outward normal of the section at th. */
export function sectionNormal(s: Section, th: number): readonly [number, number] {
  const h = 1e-3, a = sectionPoint(s, th - h), b = sectionPoint(s, th + h), tx = b[0] - a[0], tz = b[1] - a[1], l = Math.hypot(tx, tz) || 1;
  return [-tz / l, tx / l];
}
/** A section of perimeter c with depth/width ratio k (bisection on the half-width). */
export function sectionOfCircumference(c: number, k: number, n: number, cx = 0, cz = 0): Section {
  let lo = 0.02, hi = 0.4;
  for (let i = 0; i < 44; i++) { const m = (lo + hi) / 2; if (sectionPerimeter({ cx, cz, a: m, b: m * k, n }, 180) < c) lo = m; else hi = m; }
  const a = (lo + hi) / 2;
  return { cx, cz, a, b: a * k, n };
}
/** Inflate a section by d along its normal (a garment's wall over the skin): the offset curve's section, approximately. */
export const inflate = (s: Section, d: number): Section => ({ ...s, a: s.a + d, b: s.b + d });

/** The trunk between hip and chest as stacked sections. Heights are fractions of stature (UNVERIFIED landmark fractions). */
export const TRUNK_LANDMARKS = { crotch: 0.47, hip: 0.53, waist: 0.615, chest: 0.72, shoulder: 0.82 } as const;
export interface TorsoModel {
  readonly bands: AccessoryBands;
  readonly y: { readonly hip: number; readonly waist: number; readonly chest: number; readonly shoulder: number };
  /** the skin's section at height y (hip .. chest) */
  skin(y: number): Section;
}
export function torsoFromBands(b: AccessoryBands): TorsoModel {
  const Y = { hip: b.stature * TRUNK_LANDMARKS.hip, waist: b.stature * TRUNK_LANDMARKS.waist, chest: b.stature * TRUNK_LANDMARKS.chest, shoulder: b.stature * TRUNK_LANDMARKS.shoulder };
  const hip = sectionOfCircumference(b.hip, 0.72, 2.3), waist = sectionOfCircumference(b.waist, 0.7, 2.4), chest = sectionOfCircumference(b.chest, 0.68, 2.5);
  const L = (p: Section, q: Section, t: number): Section => ({ cx: mix(p.cx, q.cx, t), cz: mix(p.cz, q.cz, t), a: mix(p.a, q.a, t), b: mix(p.b, q.b, t), n: mix(p.n, q.n, t) });
  return {
    bands: b, y: Y,
    skin(y) {
      const t = (v: number, a: number, c: number) => smooth(a, c, v);
      if (y <= Y.waist) return L(hip, waist, t(y, Y.hip, Y.waist));
      return L(waist, chest, t(y, Y.waist, Y.chest));
    },
  };
}

// ---------------------------------------------------------------- the head (beanies, hats, headphones)
/** Direction in head space from azimuth (0 = front, +az toward +x) and elevation (up). */
export const dirOf = (az: number, el: number): V3 => [Math.sin(az) * Math.cos(el), Math.sin(el), Math.cos(az) * Math.cos(el)];
export interface EarModel {
  /** ear outer-rim plane centre (m, head space) and its outward axis */
  readonly p: V3; readonly n: V3;
  /** front-back width, height, and how far the helix stands off the skull */
  readonly w: number; readonly h: number; readonly stand: number;
}
export interface HeadModel {
  readonly bands: AccessoryBands;
  /** the head frame's origin: the cranial centre */
  readonly O: V3;
  /** skin radius from O by direction (skull + scalp skin, no ears) */
  skin(az: number, el: number): number;
  /** hair volume thickness over the skin, uncompressed (the hair engineer's groom shell minus the skin; metres) */
  hair(az: number, el: number): number;
  readonly L: EarModel; readonly R: EarModel;
  /** landmark heights above O (m): brow ridge, top of the ear, bottom of the lobe, nape (inion level) */
  readonly lm: { readonly brow: number; readonly earTop: number; readonly earBot: number; readonly nape: number; readonly crown: number };
  /** how much of its stand-off a covered ear keeps (1 free .. ~0.6 pressed flat under knit); absent: 1 */
  readonly earPress?: number;
}
export interface HairVolume { /** mean thickness (m) over the crown, 0 = shaved */ readonly crown: number; readonly sides: number; readonly back: number }
export const HAIR_PRESETS: Readonly<Record<string, HairVolume>> = {
  buzz: { crown: 0.004, sides: 0.002, back: 0.002 }, short: { crown: 0.025, sides: 0.01, back: 0.012 },
  medium: { crown: 0.035, sides: 0.022, back: 0.03 }, long: { crown: 0.03, sides: 0.028, back: 0.05 }, voluminous: { crown: 0.06, sides: 0.04, back: 0.05 },
};
/** A studio head: an ellipsoid of the head bands (UNVERIFIED shape: skull ellipsoid; the film's head is the neck/face
 *  engineers' mesh, read through the same interface in phase B). */
export function studioHead(b: AccessoryBands, hair: HairVolume = HAIR_PRESETS.short!): HeadModel {
  // brow-level circumference of the ellipse (a = breadth/2 .. bz = length/2) is the head band; scale to match
  const a0 = b.headBreadth / 2, z0 = b.headLength / 2;
  const per = (a: number, z: number) => Math.PI * (3 * (a + z) - Math.sqrt((3 * a + z) * (a + 3 * z)));
  const k = b.head / per(a0, z0), a = a0 * k, bz = z0 * k, c = 0.108;
  const zc = 0;   // the origin is the ellipsoid's centre
  const skin = (az: number, el: number): number => {
    const d = dirOf(az, el), q = d[0] / a, r = d[1] / c, s = (d[2]) / bz;
    return 1 / Math.sqrt(q * q + r * r + s * s);
  };
  const lm = { brow: 0.02, earTop: 0.03, earBot: -0.04, nape: -0.04, crown: c };
  // hair: a smooth cap whose lower edge (the hairline) runs high on the forehead, low over the ears and nape
  const hairAt = (az: number, el: number): number => {
    const aa = Math.abs(((az + Math.PI) % (Math.PI * 2) + Math.PI * 2) % (Math.PI * 2) - Math.PI), hl = aa < 1.35 ? mix(0.66, -0.08, smooth(0.35, 1.35, aa)) : mix(-0.08, -0.5, smooth(1.35, 2.9, aa));
    const base = mix(mix(hair.sides, hair.back, smooth(1.4, 2.8, aa)), hair.crown, smooth(0.1, 1.2, el));
    return Math.max(0, base) * smooth(hl - 0.1, hl + 0.12, el);
  };
  const ear = (s: 1 | -1): EarModel => {
    const az = s * 1.72, el = -0.04, r = skin(az, el);
    const d = dirOf(az, el);
    return { p: [d[0] * (r + 0.001), d[1] * r, d[2] * r + zc], n: nrm([s * 0.96, 0.05, -0.25]), w: b.frame === "m" ? 0.034 : 0.031, h: b.frame === "m" ? 0.063 : 0.058, stand: 0.015 };   // stand: helix off the scalp (UNVERIFIED, low end of 15-20 mm)
  };
  return { bands: b, O: [0, 0, 0], skin, hair: hairAt, L: ear(1), R: ear(-1), lm };
}

// ---------------------------------------------------------------- meshes
/** A (nu x nv) grid surface from f(u, v) -> V3, smooth normals from the grid; v wraps when `wrapV`. `side` says which way
 *  the normals face for a wrapped (tube-like) surface, relative to its own centroid: "out" (default) or "in"; triangle
 *  winding always follows the normals, so culling is right either way. */
export function surfaceGrid(nu: number, nv: number, f: (u: number, v: number) => V3, o: { wrapV?: boolean; side?: "out" | "in" } = {}): MeshArrays {
  const out = empty(), cols = o.wrapV ? nv : nv + 1;
  const P: V3[] = [];
  for (let i = 0; i <= nu; i++) for (let j = 0; j < cols; j++) P.push(f(i / nu, j / nv));
  const at = (i: number, j: number) => P[clampI(i, 0, nu) * cols + (o.wrapV ? ((j % cols) + cols) % cols : clampI(j, 0, nv))]!;
  for (let i = 0; i <= nu; i++) for (let j = 0; j < cols; j++) {
    const du = sub(at(i + 1, j), at(i - 1, j)), dv = sub(at(i, j + 1), at(i, j - 1));
    const n = nrm(crs(dv, du));
    out.pos.push(...at(i, j)); out.nor.push(n[0], n[1], n[2]);
  }
  if (o.wrapV) {
    // orient the normals against the surface's own centroid (a tube or a dome faces out unless asked)
    let cx = 0, cy = 0, cz = 0; const n = P.length;
    for (const p of P) { cx += p[0]; cy += p[1]; cz += p[2]; }
    cx /= n; cy /= n; cz /= n;
    let s = 0;
    for (let k = 0; k < n; k++) s += out.nor[k * 3]! * (P[k]![0] - cx) + out.nor[k * 3 + 1]! * (P[k]![1] - cy) + out.nor[k * 3 + 2]! * (P[k]![2] - cz);
    const want = o.side === "in" ? -1 : 1, sg = Math.sign(s || 1) === want ? 1 : -1;
    if (sg < 0) for (let k = 0; k < out.nor.length; k++) out.nor[k] = -out.nor[k]!;
  }
  for (let i = 0; i < nu; i++) for (let j = 0; j < nv; j++) {
    const j1 = o.wrapV ? (j + 1) % cols : j + 1, a = i * cols + j, b = i * cols + j1, c = (i + 1) * cols + j, d = (i + 1) * cols + j1;
    out.ix.push(a, c, b, b, c, d);
  }
  return fixWinding(out);
}
const clampI = (v: number, a: number, b: number) => Math.min(b, Math.max(a, v));

/** A flat strap along `path` (centreline), `width` across (along `side` per point) and `thick` deep (along the normal
 *  `out`): a rectangular section with the four faces and caps. `out(i)` is the outward direction (away from the body). */
export function ribbon(path: readonly V3[], width: number, thick: number, out: (i: number) => V3, o: { closed?: boolean; caps?: boolean; widthAt?: (i: number) => number } = {}): MeshArrays {
  const m = path.length, mesh = empty(), closed = !!o.closed;
  const tan = (i: number): V3 => nrm(sub(path[closed ? (i + 1) % m : Math.min(m - 1, i + 1)]!, path[closed ? (i - 1 + m) % m : Math.max(0, i - 1)]!));
  // four corners per station (±w/2, ±t/2), duplicated per face for sharp normals
  const corner = (i: number, sx: number, sy: number): { p: V3; nSide: V3; nOut: V3 } => {
    const t = tan(i), n0 = out(i), nO = nrm(sub(n0, scl(t, dot(n0, t)))), s = crs(t, nO), w = (o.widthAt ? o.widthAt(i) : width) / 2;
    return { p: add(path[i]!, add(scl(s, sx * w), scl(nO, sy * thick / 2))), nSide: s, nOut: nO };
  };
  const faces: [number, number, number, number][] = [[-1, 1, 1, 1], [1, 1, 1, -1], [1, -1, -1, -1], [-1, -1, -1, 1]];   // (sx0,sy0 -> sx1,sy1)
  const base0 = mesh.pos.length / 3; void base0;
  for (const [x0, y0, x1, y1] of faces) {
    const b = mesh.pos.length / 3;
    for (let i = 0; i < m; i++) {
      for (const [sx, sy] of [[x0, y0], [x1, y1]] as const) {
        const c = corner(i, sx, sy);
        mesh.pos.push(...c.p);
        const nn = Math.abs(y0 - y1) < 1e-9 ? scl(c.nOut, y0) : scl(c.nSide, x0);
        mesh.nor.push(...nn);
      }
    }
    const segs = closed ? m : m - 1;
    for (let i = 0; i < segs; i++) {
      const j = (i + 1) % m, a = b + i * 2, a1 = a + 1, c = b + j * 2, c1 = c + 1;
      // orientation chosen so that normals agree with the face normal
      mesh.ix.push(a, c, a1, a1, c, c1);
    }
  }
  if (o.caps && !closed) for (const end of [0, m - 1]) {
    const b = mesh.pos.length / 3, t = tan(end), nn = scl(t, end === 0 ? -1 : 1);
    for (const [sx, sy] of [[-1, 1], [1, 1], [1, -1], [-1, -1]] as const) { mesh.pos.push(...corner(end, sx, sy).p); mesh.nor.push(...nn); }
    mesh.ix.push(b, b + 1, b + 2, b, b + 2, b + 3);
  }
  return fixWinding(mesh);
}
/** Flip triangles whose geometric normal disagrees with their vertex normals (so ribbons are outward facing whatever the path direction). */
export function fixWinding(m: MeshArrays): MeshArrays {
  for (let t = 0; t < m.ix.length; t += 3) {
    const a = m.ix[t]! * 3, b = m.ix[t + 1]! * 3, c = m.ix[t + 2]! * 3;
    const p: V3 = [m.pos[a]!, m.pos[a + 1]!, m.pos[a + 2]!], q: V3 = [m.pos[b]!, m.pos[b + 1]!, m.pos[b + 2]!], r: V3 = [m.pos[c]!, m.pos[c + 1]!, m.pos[c + 2]!];
    const g = crs(sub(q, p), sub(r, p)), n: V3 = [m.nor[a]! + m.nor[b]! + m.nor[c]!, m.nor[a + 1]! + m.nor[b + 1]! + m.nor[c + 1]!, m.nor[a + 2]! + m.nor[b + 2]! + m.nor[c + 2]!];
    if (dot(g, n) < 0) { const x = m.ix[t + 1]!; m.ix[t + 1] = m.ix[t + 2]!; m.ix[t + 2] = x; }
  }
  return m;
}

/** Merge parts of one class and colour into one mesh (fewer draws), appending indices with an offset. */
export function weld(parts: readonly MeshArrays[]): MeshArrays {
  const out = empty();
  for (const p of parts) { const b = out.pos.length / 3; for (let i = 0; i < p.pos.length; i++) { out.pos.push(p.pos[i]!); out.nor.push(p.nor[i]!); } for (const i of p.ix) out.ix.push(i + b); }
  return out;
}
/** Place an item-space mesh on a frame given by an origin and axes. */
export function onFrame(m: MeshArrays, o: V3, x: V3, y: V3, z: V3): MeshArrays {
  const out = empty();
  for (let i = 0; i < m.pos.length; i += 3) {
    const [px, py, pz, nx, ny, nz] = [m.pos[i]!, m.pos[i + 1]!, m.pos[i + 2]!, m.nor[i]!, m.nor[i + 1]!, m.nor[i + 2]!];
    out.pos.push(o[0] + x[0] * px + y[0] * py + z[0] * pz, o[1] + x[1] * px + y[1] * py + z[1] * pz, o[2] + x[2] * px + y[2] * py + z[2] * pz);
    out.nor.push(x[0] * nx + y[0] * ny + z[0] * nz, x[1] * nx + y[1] * ny + z[1] * nz, x[2] * nx + y[2] * ny + z[2] * nz);
  }
  for (const i of m.ix) out.ix.push(i);
  return out;
}
export const triCount = (parts: readonly { ix: readonly number[] }[]) => parts.reduce((s, p) => s + p.ix.length / 3, 0);

/** What every accessory program returns. */
export interface AccessoryBuild<S> {
  readonly spec: S;
  readonly parts: readonly Part[];
  readonly layer: number;
  readonly key: string;
  readonly findings: readonly JewelleryFinding[];
  readonly triangles: number;
}

/** Area-weighted smooth vertex normals from the triangles (for meshes built ring by ring, where the seed normals are rough). */
export function recomputeNormals(m: MeshArrays): MeshArrays {
  const n = new Float64Array(m.pos.length);
  for (let t = 0; t < m.ix.length; t += 3) {
    const a = m.ix[t]! * 3, b = m.ix[t + 1]! * 3, c = m.ix[t + 2]! * 3;
    const g = crs([m.pos[b]! - m.pos[a]!, m.pos[b + 1]! - m.pos[a + 1]!, m.pos[b + 2]! - m.pos[a + 2]!], [m.pos[c]! - m.pos[a]!, m.pos[c + 1]! - m.pos[a + 1]!, m.pos[c + 2]! - m.pos[a + 2]!]);
    for (const k of [a, b, c]) { n[k]! += g[0]; n[k + 1]! += g[1]; n[k + 2]! += g[2]; }
  }
  for (let i = 0; i < n.length; i += 3) { const l = Math.hypot(n[i]!, n[i + 1]!, n[i + 2]!) || 1; m.nor[i] = n[i]! / l; m.nor[i + 1] = n[i + 1]! / l; m.nor[i + 2] = n[i + 2]! / l; }
  return m;
}

/** Scale a mesh about the origin per axis, normals by the inverse scale (an oval cup from a round lathe). */
export function scaleMesh(m: MeshArrays, sx: number, sy: number, sz: number): MeshArrays {
  const out = empty();
  for (let i = 0; i < m.pos.length; i += 3) {
    out.pos.push(m.pos[i]! * sx, m.pos[i + 1]! * sy, m.pos[i + 2]! * sz);
    const nx = m.nor[i]! / sx, ny = m.nor[i + 1]! / sy, nz = m.nor[i + 2]! / sz, l = Math.hypot(nx, ny, nz) || 1;
    out.nor.push(nx / l, ny / l, nz / l);
  }
  for (const i of m.ix) out.ix.push(i);
  return out;
}
/** A sphere-bound probe of something worn near the ear (an earring's hoop, drop or stud) in head space: jewellery supplies them. */
export interface EarProbe { readonly side: "L" | "R"; readonly c: V3; readonly r: number; readonly site: string }
