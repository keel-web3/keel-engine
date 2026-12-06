// [tattoo] The ink raster: a design's primitives become ink density in the dermis, aged, packed into one atlas per
// person (one texture), plus the tiers' cheaper forms (SCREEN_TIERS by name): hero = the atlas, mid = its 4x box
// reduction, far = one average ink tint per piece (a uniform, no texture). Pure, fixed order, no RNG outside the piece's
// own hash: the same set gives the same bytes on every engine, so atlases can be cached and shared by key.
import { fnv1a32 } from "@keel-engine/core";
import { designOf, type Design } from "./design.ts";
import { agedInk, inkAge, type InkAge } from "./ink.ts";
import type { Prim, V2 } from "./geom.ts";
import type { TattooPiece, TattooSet } from "./place.ts";

export interface InkTile {
  readonly w: number;
  readonly h: number;
  /** premultiplied linear ink colour (rgb) and density (a), w * h * 4 */
  readonly px: Float32Array;
  /** px per mm and the pad (px) round the design box */
  readonly ppm: number;
  readonly pad: number;
}

// ---------------------------------------------------------------- noise (deterministic, integer hash)

function hash2(x: number, y: number, s: number): number {
  let h = Math.imul(x | 0, 374761393) ^ Math.imul(y | 0, 668265263) ^ Math.imul(s | 0, 2246822519);
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
}
function vnoise(x: number, y: number, s: number): number {
  const xi = Math.floor(x), yi = Math.floor(y), fx = x - xi, fy = y - yi;
  const sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
  const a = hash2(xi, yi, s), b = hash2(xi + 1, yi, s), c = hash2(xi, yi + 1, s), d = hash2(xi + 1, yi + 1, s);
  return a + (b - a) * sx + (c - a) * sy + (a - b - c + d) * sx * sy;
}

// ---------------------------------------------------------------- coverage

/** Rasterise one primitive's coverage (0..1, max-combined inside the primitive) into `cov`; returns its pixel bbox. */
function coverage(p: Prim, cov: Float32Array, W: number, H: number, toPx: (q: V2) => V2, ppm: number): [number, number, number, number] {
  let bx0 = W, by0 = H, bx1 = -1, by1 = -1;
  const mark = (x0: number, y0: number, x1: number, y1: number) => { bx0 = Math.min(bx0, x0); by0 = Math.min(by0, y0); bx1 = Math.max(bx1, x1); by1 = Math.max(by1, y1); };
  if (p.k === "stroke" || p.k === "dots") {
    const pts = p.pts.map(toPx);
    const wAt = (i: number) => (p.k === "stroke" ? (typeof p.w === "number" ? p.w : p.w[Math.min(i, p.w.length - 1)]!) / 2 : typeof p.r === "number" ? p.r : p.r[Math.min(i, p.r.length - 1)]!) * ppm;
    const segs = p.k === "dots" ? pts.map((_, i) => [i, i] as const) : pts.slice(0, -1).map((_, i) => [i, i + 1] as const);
    if (p.k === "stroke" && p.closed && pts.length > 2) segs.push([pts.length - 1, 0] as const);
    for (const [ia, ib] of segs) {
      const a = pts[ia]!, b = pts[ib]!, ra = Math.max(0.35, wAt(ia)), rb = Math.max(0.35, wAt(ib));
      const R = Math.max(ra, rb) + 1.5;
      const x0 = Math.max(0, Math.floor(Math.min(a[0], b[0]) - R)), x1 = Math.min(W - 1, Math.ceil(Math.max(a[0], b[0]) + R));
      const y0 = Math.max(0, Math.floor(Math.min(a[1], b[1]) - R)), y1 = Math.min(H - 1, Math.ceil(Math.max(a[1], b[1]) + R));
      if (x1 < x0 || y1 < y0) continue;
      mark(x0, y0, x1, y1);
      const dx = b[0] - a[0], dy = b[1] - a[1], L2 = dx * dx + dy * dy;
      for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) {
        const px = x + 0.5 - a[0], py = y + 0.5 - a[1];
        const t = L2 > 1e-9 ? Math.max(0, Math.min(1, (px * dx + py * dy) / L2)) : 0;
        const ex = px - dx * t, ey = py - dy * t, d = Math.sqrt(ex * ex + ey * ey);
        // (a hairline thinner than a pixel keeps its ink: coverage scales with width, never vanishes)
        const r = ra + (rb - ra) * t;
        const c = r < 0.5 ? Math.max(0, Math.min(1, 1 - d + r - 0.5)) * (r * 2) : Math.max(0, Math.min(1, r - d + 0.5));
        const k = y * W + x;
        if (c > cov[k]!) cov[k] = c;
      }
    }
  } else {
    // even-odd fill, 4 sub-rows per pixel, exact horizontal span coverage
    const polys = p.polys.map((poly) => poly.map(toPx));
    let ymin = Infinity, ymax = -Infinity, xmin = Infinity, xmax = -Infinity;
    for (const poly of polys) for (const q of poly) { ymin = Math.min(ymin, q[1]); ymax = Math.max(ymax, q[1]); xmin = Math.min(xmin, q[0]); xmax = Math.max(xmax, q[0]); }
    const y0 = Math.max(0, Math.floor(ymin)), y1 = Math.min(H - 1, Math.ceil(ymax));
    const x0c = Math.max(0, Math.floor(xmin)), x1c = Math.min(W - 1, Math.ceil(xmax));
    if (y1 < y0 || x1c < x0c) return [bx0, by0, bx1, by1];
    mark(x0c, y0, x1c, y1);
    const xs: number[] = [];
    const row = new Float32Array(x1c - x0c + 2);
    for (let y = y0; y <= y1; y++) {
      row.fill(0);
      for (let s = 0; s < 4; s++) {
        const sy = y + 0.125 + s * 0.25;
        xs.length = 0;
        for (const poly of polys) for (let i = 0, n = poly.length; i < n; i++) {
          const a = poly[i]!, b = poly[(i + 1) % n]!;
          if ((a[1] <= sy && b[1] > sy) || (b[1] <= sy && a[1] > sy)) xs.push(a[0] + ((sy - a[1]) / (b[1] - a[1])) * (b[0] - a[0]));
        }
        xs.sort((p1, p2) => p1 - p2);
        for (let i = 0; i + 1 < xs.length; i += 2) {
          const xa = Math.max(x0c, xs[i]!), xb = Math.min(x1c + 1, xs[i + 1]!);
          if (xb <= xa) continue;
          const ia = Math.floor(xa), ib = Math.floor(xb);
          if (ia === ib) { row[ia - x0c]! += (xb - xa) * 0.25; continue; }
          row[ia - x0c]! += (ia + 1 - xa) * 0.25;
          for (let x = ia + 1; x < ib; x++) row[x - x0c]! += 0.25;
          if (ib <= x1c) row[ib - x0c]! += (xb - ib) * 0.25;
        }
      }
      for (let x = x0c; x <= x1c; x++) { const c = Math.min(1, row[x - x0c]!), k = y * W + x; if (c > cov[k]!) cov[k] = c; }
    }
  }
  return [bx0, by0, bx1, by1];
}

// ---------------------------------------------------------------- one design -> an aged ink tile

export interface TileOpts {
  readonly ppm: number;
  readonly age: number;
  /** the piece's identity: its noise and blowout */
  readonly key: number;
}
/** Gaussian blur (separable, 3 box passes) of premultiplied rgba, sigma in px. */
function blur(px: Float32Array, W: number, H: number, sigma: number) {
  if (sigma < 0.3) return;
  const r = Math.max(1, Math.round(Math.sqrt((12 * sigma * sigma) / 3 + 1) / 2 - 0.5));
  const tmp = new Float32Array(px.length);
  for (let pass = 0; pass < 3; pass++) {
    for (let y = 0; y < H; y++) for (let ch = 0; ch < 4; ch++) {
      let acc = 0;
      for (let x = -r; x <= r; x++) acc += px[(y * W + Math.max(0, Math.min(W - 1, x))) * 4 + ch]!;
      for (let x = 0; x < W; x++) {
        tmp[(y * W + x) * 4 + ch] = acc / (2 * r + 1);
        acc += px[(y * W + Math.min(W - 1, x + r + 1)) * 4 + ch]! - px[(y * W + Math.max(0, x - r)) * 4 + ch]!;
      }
    }
    for (let x = 0; x < W; x++) for (let ch = 0; ch < 4; ch++) {
      let acc = 0;
      for (let y = -r; y <= r; y++) acc += tmp[(Math.max(0, Math.min(H - 1, y)) * W + x) * 4 + ch]!;
      for (let y = 0; y < H; y++) {
        px[(y * W + x) * 4 + ch] = acc / (2 * r + 1);
        acc += tmp[(Math.min(H - 1, y + r + 1) * W + x) * 4 + ch]! - tmp[(Math.max(0, y - r) * W + x) * 4 + ch]!;
      }
    }
  }
}

const BLACKISH: ReadonlySet<string> = new Set(["black", "grey"]);
export function inkTile(d: Design, o: TileOpts): InkTile {
  const age: InkAge = inkAge(o.age);
  const ppm = o.ppm;
  const sigmaMm = 0.06 + age.spread;                                         // (fresh ink already spreads a little as it heals)
  const blowout = hash2(o.key, 7, 3) < 0.22 ? 0.35 + hash2(o.key, 9, 5) * 0.5 : 0;   // (unverified: about one in five pieces has visible blowout)
  const rim = d.wrap ? 0 : d.rim ?? 0;
  const pad = d.wrap ? 0 : Math.ceil((sigmaMm * 3 + (blowout ? 1.2 : 0) + rim * 1.6 + 1) * ppm) + 1;
  const W = Math.max(2, Math.ceil(d.w * ppm) + pad * 2), H = Math.max(2, Math.ceil(d.h * ppm) + pad * 2);
  const px = new Float32Array(W * H * 4), cov = new Float32Array(W * H);
  const toPx = (q: V2): V2 => [(q[0] + d.w / 2) * ppm + pad, (d.h / 2 - q[1]) * ppm + pad];
  const inkCache = new Map<string, ReturnType<typeof agedInk>>();
  const seed = o.key | 0;
  for (const p of d.prims) {
    const [x0, y0, x1, y1] = coverage(p, cov, W, H, toPx, ppm);
    if (x1 < x0) continue;
    const ink = inkCache.get(p.ink) ?? agedInk(p.ink, age);
    inkCache.set(p.ink, ink);
    const sh = p.k === "fill" ? p.shade : undefined;
    for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) {
      const k = y * W + x, c = cov[k]!;
      if (c <= 0) continue;
      cov[k] = 0;
      const i4 = k * 4;
      if (p.ink === "skin") { const keep = 1 - c; px[i4]! *= keep; px[i4 + 1]! *= keep; px[i4 + 2]! *= keep; px[i4 + 3]! *= keep; continue; }
      const mx = (x + 0.5 - pad) / ppm - d.w / 2, my = d.h / 2 - (y + 0.5 - pad) / ppm;
      let a = c * (p.alpha ?? 1);
      if (sh) {
        const t = Math.max(0, Math.min(1, (mx * sh.dir[0] + my * sh.dir[1] - sh.d0) / ((sh.d1 - sh.d0) || 1)));
        let f = sh.a0 + (sh.a1 - sh.a0) * t;
        if (sh.stipple && sh.stipple > 0) {
          // needle dots: one per 0.42 mm cell at a jittered point, kept when the cell's draw is under the shade
          const cs = 0.42, cx = Math.floor(mx / cs), cy = Math.floor(my / cs);
          let dot = 0;
          for (let oy = -1; oy <= 1; oy++) for (let ox = -1; ox <= 1; ox++) {
            const gx = cx + ox, gy = cy + oy;
            if (hash2(gx, gy, seed + 17) >= f) continue;
            const qx = (gx + 0.2 + 0.6 * hash2(gx, gy, seed + 23)) * cs, qy = (gy + 0.2 + 0.6 * hash2(gx, gy, seed + 29)) * cs;
            const dd = Math.hypot(mx - qx, my - qy) * ppm, rr = 0.17 * ppm;
            dot = Math.max(dot, Math.max(0, Math.min(1, rr - dd + 0.5)) * (rr < 0.5 ? rr * 2 : 1));
          }
          // (packed toward solid where the shade is full: a needle's dots merge as the hand goes over the same skin again)
          f = f * (1 - sh.stipple) + (dot + (1 - dot) * f * f * f) * sh.stipple;
        }
        a *= f;
      }
      // the dermis takes ink unevenly: a low-frequency patchiness (~2 mm) and needle-scale grain
      let patch = BLACKISH.has(p.ink) ? 0.97 + 0.03 * vnoise(mx * 0.5, my * 0.5, seed) + 0.03 * (vnoise(mx * 4, my * 4, seed + 1) - 0.5) : 0.93 + 0.07 * vnoise(mx * 0.5, my * 0.5, seed) + 0.04 * (vnoise(mx * 4, my * 4, seed + 1) - 0.5);   // (carbon black packs more evenly than the colours)
      // with the years the ink drops out unevenly (soft ~3 mm patches), the light colours twice as much as black
      if (age.patchy > 0) patch *= 1 - age.patchy * (BLACKISH.has(p.ink) ? 0.5 : 1) * Math.max(0, vnoise(mx * 0.33, my * 0.33, seed + 9) * 1.5 - 0.35);
      a = Math.min(1, a * ink.density * patch);
      const keep = 1 - a;
      px[i4] = px[i4]! * keep + ink.colour[0] * a;
      px[i4 + 1] = px[i4 + 1]! * keep + ink.colour[1] * a;
      px[i4 + 2] = px[i4 + 2]! * keep + ink.colour[2] * a;
      px[i4 + 3] = px[i4 + 3]! * keep + a;
    }
  }
  if (rim > 0) {
    // the bold outer line: the inked silhouette grown by `rim` mm (a Gaussian of the coverage, thresholded), laid in
    // black under the ink but only on skin connected to the outside, so open-skin highlights inside stay open
    const A = new Float32Array(W * H);
    for (let k = 0; k < W * H; k++) A[k] = px[k * 4 + 3]!;
    const outside = new Uint8Array(W * H), stack: number[] = [];
    const seedPx = (k: number) => { if (!outside[k] && A[k]! < 0.5) { outside[k] = 1; stack.push(k); } };
    for (let x = 0; x < W; x++) { seedPx(x); seedPx((H - 1) * W + x); }
    for (let y = 0; y < H; y++) { seedPx(y * W); seedPx(y * W + W - 1); }
    while (stack.length) {
      const k = stack.pop()!, x = k % W;
      if (x > 0) seedPx(k - 1); if (x < W - 1) seedPx(k + 1); if (k >= W) seedPx(k - W); if (k < W * (H - 1)) seedPx(k + W);
    }
    // (grow the outside two pixels into the line's own soft edge, so the rim meets the outline with no light seam)
    for (let pass = 0; pass < 2; pass++) {
      const g = outside.slice();
      for (let k = 0; k < W * H; k++) if (!g[k]) { const x = k % W; if ((x > 0 && g[k - 1]) || (x < W - 1 && g[k + 1]) || (k >= W && g[k - W]) || (k < W * (H - 1) && g[k + W])) outside[k] = 1; }
    }
    const m = new Float32Array(W * H * 4);
    for (let k = 0; k < W * H; k++) m[k * 4 + 3] = A[k]! > 0.5 ? 1 : A[k]!;
    blur(m, W, H, (rim / 1.4) * ppm);
    const bk = agedInk("black", age);
    for (let k = 0; k < W * H; k++) {
      if (!outside[k]) continue;
      const v = m[k * 4 + 3]!, t = Math.max(0, Math.min(1, (v - 0.05) / 0.06)), ra = t * t * (3 - 2 * t) * bk.density;
      const i4 = k * 4, a0 = px[i4 + 3]!, add = ra * (1 - a0);
      if (add <= 0) continue;
      px[i4] = px[i4]! + bk.colour[0] * add; px[i4 + 1] = px[i4 + 1]! + bk.colour[1] * add; px[i4 + 2] = px[i4 + 2]! + bk.colour[2] * add; px[i4 + 3] = a0 + add;
    }
  }
  if (blowout > 0) {
    // blowout: ink pushed too deep spreads in a soft blue-black halo along some lines (under the line itself)
    const halo = px.slice();
    blur(halo, W, H, 0.55 * ppm);
    const hc = agedInk("black", age).colour;
    for (let k = 0; k < W * H; k++) {
      const n = vnoise((k % W) / ppm * 0.3, Math.floor(k / W) / ppm * 0.3, seed + 3);
      const h = Math.min(1, halo[k * 4 + 3]! * blowout * Math.max(0, n * 1.6 - 0.5)) * 0.45, i4 = k * 4, A = px[i4 + 3]!;
      const add = h * (1 - A);
      px[i4] = px[i4]! + hc[0] * 1.6 * add; px[i4 + 1] = px[i4 + 1]! + hc[1] * 1.8 * add; px[i4 + 2] = px[i4 + 2]! + hc[2] * 2.4 * add; px[i4 + 3] = A + add;
    }
  }
  blur(px, W, H, sigmaMm * ppm);
  if (age.spread > 0.05) {
    // migrated ink (a smooth curve: faint edges gain, solid stays solid, no shoulder): the line's soft edge fills back in, so an old line is wider as well as softer, not just blurred
    const g = 1 + 1.2 * age.spread;
    for (let k = 0; k < W * H; k++) { const i4 = k * 4, a = px[i4 + 3]!; if (a <= 1e-5) continue; const s2 = (1 - Math.pow(Math.max(0, 1 - Math.min(1, a)), g)) / a; px[i4]! *= s2; px[i4 + 1]! *= s2; px[i4 + 2]! *= s2; px[i4 + 3] = a * s2; }
  }
  return { w: W, h: H, px, ppm, pad };
}

// ---------------------------------------------------------------- the atlas

export interface AtlasRect {
  /** texels in the atlas, design box only (pad excluded): x, y, w, h; normalised by size in the shader */
  readonly x: number; readonly y: number; readonly w: number; readonly h: number;
}
export interface InkAtlas {
  readonly key: string;
  /** texels: a power of two each way (>= 64), only as large as the packed ink (rects normalise by these) */
  readonly width: number;
  readonly height: number;
  /** RGBA8: rgb = ink colour (linear, encoded ^(1/2.2), un-premultiplied), a = density */
  readonly hero: Uint8Array;
  /** the mid tier: a 4x box reduction of the hero atlas, (width/4) x (height/4) */
  readonly mid: Uint8Array;
  readonly midWidth: number;
  readonly midHeight: number;
  readonly ppm: number;
  readonly rects: readonly AtlasRect[];
  /** the far tier: each piece's mean ink over its footprint (linear rgb premultiplied, a = mean density) */
  readonly tints: readonly (readonly [number, number, number, number])[];
  readonly bytes: number;
}
export interface AtlasOpts {
  /** the atlas edge (px): desktop 1024, phone 512 */
  readonly maxSize: number;
  /** the hero detail ceiling, px per mm */
  readonly ppmMax?: number;
}
export const ATLAS_DESKTOP: AtlasOpts = { maxSize: 1024, ppmMax: 8 };
/** (phone: SCREEN_TIERS hero is 540 px tall; the closest phone shot, a forearm filling it (~250 mm), is ~2.2 screen px
 *  per mm, so 2.5 px/mm already over-samples it; the texture shrinks to its ink) */
export const ATLAS_PHONE: AtlasOpts = { maxSize: 512, ppmMax: 2.5 };

/** The design of a piece (fitted to its size). */
export const pieceDesign = (p: TattooPiece): Design => designOf({ style: p.style, motif: p.motif, seed: p.designSeed, palette: p.palette, line: p.line }, p.size[0], p.size[1]);

function shelfPack(sizes: readonly [number, number][], S: number): [number, number][] | null {
  const order = sizes.map((s, i) => [i, s] as const).sort((a, b) => b[1][1] - a[1][1] || a[0] - b[0]);
  const out: [number, number][] = new Array(sizes.length);
  let x = 0, y = 0, rowH = 0;
  for (const [i, [w, h]] of order) {
    if (w > S || h > S) return null;
    if (x + w > S) { x = 0; y += rowH; rowH = 0; }
    if (y + h > S) return null;
    out[i] = [x, y]; x += w; rowH = Math.max(rowH, h);
  }
  return out;
}
const enc = (v: number) => Math.max(0, Math.min(255, Math.round(Math.pow(Math.max(0, v), 1 / 2.2) * 255)));

/** Pack a person's pieces into one atlas: the detail (px/mm) is the most the budget allows, same for every piece. */
export function inkAtlas(set: TattooSet, o: AtlasOpts = ATLAS_DESKTOP): InkAtlas {
  const S0 = o.maxSize, pieces = set.pieces;
  const designs = pieces.map(pieceDesign);
  const area = designs.reduce((s, d) => s + d.w * d.h, 0);
  let ppm = Math.min(o.ppmMax ?? 8, area > 0 ? Math.sqrt((S0 * S0 * 0.7) / area) : 8);
  let tiles: InkTile[] = [], pos: [number, number][] | null = null;
  for (let attempt = 0; attempt < 24; attempt++) {
    // (sizes first, at this ppm, without rendering)
    const pad = (d: Design) => (d.wrap ? 0 : Math.ceil(((0.06 + inkAge(30).spread) * 3 + 1.2 + (d.rim ?? 0) * 1.6 + 1) * ppm) + 1);
    const sizes = designs.map((d) => [Math.ceil(d.w * ppm) + 2 * pad(d) + 2, Math.ceil(d.h * ppm) + 2 * pad(d) + 2] as [number, number]);
    pos = shelfPack(sizes, S0);
    if (pos) break;
    ppm *= 0.9;
  }
  if (!pos) throw new Error("tattoo atlas: cannot pack");
  tiles = designs.map((d, i) => inkTile(d, { ppm, age: pieces[i]!.age, key: pieces[i]!.designSeed }));
  // re-pack with the real tile sizes (pads depend on each piece's age)
  pos = shelfPack(tiles.map((t) => [t.w + 2, t.h + 2]), S0);
  while (!pos) { ppm *= 0.9; tiles = designs.map((d, i) => inkTile(d, { ppm, age: pieces[i]!.age, key: pieces[i]!.designSeed })); pos = shelfPack(tiles.map((t) => [t.w + 2, t.h + 2]), S0); }
  // the texture only as large as its ink: the smallest power of two (>= 64) each way holding every packed tile (a person
  // with one small piece uploads a few KiB, not the whole budget)
  let ex = 1, ey = 1;
  tiles.forEach((t, i) => { ex = Math.max(ex, pos![i]![0] + t.w + 2); ey = Math.max(ey, pos![i]![1] + t.h + 2); });
  let S = 64, H = 64; while (S < ex && S < S0) S *= 2; while (H < ey && H < S0) H *= 2;
  const hero = new Uint8Array(S * H * 4);
  const rects: AtlasRect[] = [], tints: [number, number, number, number][] = [];
  tiles.forEach((t, i) => {
    const [ox, oy] = pos![i]!;
    let sr = 0, sg = 0, sb = 0, sa = 0;
    for (let y = 0; y < t.h; y++) for (let x = 0; x < t.w; x++) {
      const k = (y * t.w + x) * 4, a = t.px[k + 3]!, o4 = ((oy + 1 + y) * S + (ox + 1 + x)) * 4;
      sr += t.px[k]!; sg += t.px[k + 1]!; sb += t.px[k + 2]!; sa += a;
      if (a <= 1e-4) continue;
      hero[o4] = enc(t.px[k]! / a); hero[o4 + 1] = enc(t.px[k + 1]! / a); hero[o4 + 2] = enc(t.px[k + 2]! / a); hero[o4 + 3] = Math.round(Math.min(1, a) * 255);
    }
    const n = Math.max(1, (t.w - 2 * t.pad) * (t.h - 2 * t.pad));
    tints.push([sr / n, sg / n, sb / n, Math.min(1, sa / n)]);
    rects.push({ x: ox + 1 + t.pad, y: oy + 1 + t.pad, w: t.w - 2 * t.pad, h: t.h - 2 * t.pad });
  });
  const midW = Math.max(1, S >> 2), midH = Math.max(1, H >> 2), mid = new Uint8Array(midW * midH * 4);
  for (let y = 0; y < midH; y++) for (let x = 0; x < midW; x++) {
    let r = 0, g = 0, b = 0, a = 0;
    for (let j = 0; j < 4; j++) for (let i = 0; i < 4; i++) {
      const o4 = ((y * 4 + j) * S + x * 4 + i) * 4, al = hero[o4 + 3]! / 255;
      const lin = (v: number) => Math.pow(v / 255, 2.2);
      r += lin(hero[o4]!) * al; g += lin(hero[o4 + 1]!) * al; b += lin(hero[o4 + 2]!) * al; a += al;
    }
    const o4 = (y * midW + x) * 4;
    if (a > 1e-4) { mid[o4] = enc(r / a); mid[o4 + 1] = enc(g / a); mid[o4 + 2] = enc(b / a); }
    mid[o4 + 3] = Math.round((a / 16) * 255);
  }
  const key = atlasKey(set, o);
  return { key, width: S, height: H, hero, mid, midWidth: midW, midHeight: midH, ppm: Math.round(ppm * 1000) / 1000, rects, tints, bytes: hero.length + mid.length };
}
export const atlasKey = (set: TattooSet, o: AtlasOpts): string =>
  (fnv1a32(set.pieces.map((p) => `${p.style}|${p.motif}|${p.designSeed}|${p.palette}|${p.line}|${p.size[0]}x${p.size[1]}|${p.age}`).join(";") + `@${o.maxSize}/${o.ppmMax ?? 8}`) >>> 0).toString(16).padStart(8, "0");

/** A cache of atlases by key (§6: computed once per person and tier budget; a placement change never re-rasters). */
const ATLAS_CACHE = new Map<string, InkAtlas>();
export function cachedAtlas(set: TattooSet, o: AtlasOpts = ATLAS_DESKTOP): InkAtlas {
  const k = atlasKey(set, o);
  let a = ATLAS_CACHE.get(k);
  if (!a) { a = inkAtlas(set, o); ATLAS_CACHE.set(k, a); if (ATLAS_CACHE.size > 32) ATLAS_CACHE.delete(ATLAS_CACHE.keys().next().value!); }
  return a;
}
