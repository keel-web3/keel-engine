// The REAL Her and Him heads for the accessory programs (SYSTEM.md section 12): a HeadModel built from the film characters' own
// head skin and from the hair grooms' guide volume, READ-ONLY, baked by skyway/src/dev/accessory-head-probe.ts (buildDriver, the head
// mesh's skin by direction about O, the strand guides of four grooms: short crop, medium, long, voluminous (mid, volume 1, curly)).
// Hair thickness = the outermost guide point over the skin plus a margin (4 mm + the curl radius + 10 mm * volume: UNVERIFIED, the
// strand shader's own curl, clump and fuzz are not in the guides). Everything is in head space about O (0, 0.03, 0.005).
import raw from "./heads.fixture.json" with { type: "json" };
import { STAND_IN_BANDS, dirOf, type EarModel, type HeadModel } from "./common.ts";

export type Who = "her" | "him";
export const GROOMS = ["short", "medium", "long", "voluminous"] as const;
export type Groom = (typeof GROOMS)[number];
interface HeadRaw { O: number[]; NA: number; NE: number; EL0: number; skin: number[]; earL: { lo: number[]; hi: number[] }; earR: { lo: number[]; hi: number[] } }
interface HairRaw { grid: number[]; margin: number; style: { cut: string; volume: number } }
const DATA = raw as unknown as Record<Who, { head: HeadRaw; hair: Record<Groom, HairRaw> }>;

function fill(g: Float32Array, NA: number, NE: number): void {
  for (let pass = 0; pass < 12; pass++) {
    let any = false;
    const src = Float32Array.from(g);
    for (let e = 0; e < NE; e++) for (let a = 0; a < NA; a++) if (src[e * NA + a]! === 0) {
      let s = 0, n = 0;
      for (let de = -1; de <= 1; de++) for (let da = -1; da <= 1; da++) { const ee = e + de; if (ee < 0 || ee >= NE) continue; const v = src[ee * NA + ((a + da + NA) % NA)]!; if (v > 0) { s += v; n++; } }
      if (n) g[e * NA + a] = s / n; else any = true;
    }
    if (!any) break;
  }
}
function sampler(g: Float32Array, NA: number, NE: number, EL0: number): (az: number, el: number) => number {
  return (az, el) => {
    const fa = ((((az + Math.PI) / (Math.PI * 2)) * NA) % NA + NA) % NA, fe = Math.min(NE - 1.001, Math.max(0, ((el - EL0) / (Math.PI / 2 - EL0)) * (NE - 1)));
    const a0 = Math.floor(fa), e0 = Math.floor(fe), ta = fa - a0, te = fe - e0, at = (a: number, e: number) => g[e * NA + (a % NA)]!;
    return (at(a0, e0) * (1 - ta) + at(a0 + 1, e0) * ta) * (1 - te) + (at(a0, e0 + 1) * (1 - ta) + at(a0 + 1, e0 + 1) * ta) * te;
  };
}
/** A 3x3 binomial blur, periodic in azimuth (a knit drapes over a smooth shell, not over each guide's footprint). */
function blur(g: Float32Array, NA: number, NE: number, passes: number): void {
  for (let p = 0; p < passes; p++) {
    const src = Float32Array.from(g);
    for (let e = 0; e < NE; e++) for (let a = 0; a < NA; a++) {
      let s = 0, w = 0;
      for (let de = -1; de <= 1; de++) for (let da = -1; da <= 1; da++) { const ee = Math.min(NE - 1, Math.max(0, e + de)), k = (de === 0 ? 2 : 1) * (da === 0 ? 2 : 1); s += src[ee * NA + ((a + da + NA) % NA)]! * k; w += k; }
      g[e * NA + a] = s / w;
    }
  }
}
const cache = new Map<string, HeadModel>();
/** Her or Him with one of four grooms. Cached. */
export function realHead(who: Who, groom: Groom = "short"): HeadModel {
  const k = `${who}/${groom}`, hit = cache.get(k); if (hit) return hit;
  const D = DATA[who], H = D.head, { NA, NE, EL0 } = H, O = H.O as [number, number, number];
  const skinG = Float32Array.from(H.skin, (v) => v / 1e4); fill(skinG, NA, NE);
  blur(skinG, NA, NE, 2);
  const skin = sampler(skinG, NA, NE, EL0);
  // hair: guide radius -> thickness over the skin; the crown's uncovered cells (the guides are sparse at the pole) take the crown's median
  const hr = D.hair[groom], hg = Float32Array.from(hr.grid, (v) => v / 1e4), th = new Float32Array(NA * NE), crown: number[] = [];
  for (let e = 0; e < NE; e++) for (let a = 0; a < NA; a++) {
    const el = EL0 + (e / (NE - 1)) * (Math.PI / 2 - EL0), v = hg[e * NA + a]!;
    if (v > 0) { const t = Math.min(0.12, Math.max(0, v - skinG[e * NA + a]!) + hr.margin); th[e * NA + a] = t; if (el > 0.8) crown.push(t); }
  }
  crown.sort((x, y) => x - y); const med = crown.length ? crown[crown.length >> 1]! : hr.margin;
  for (let e = 0; e < NE; e++) { const el = EL0 + (e / (NE - 1)) * (Math.PI / 2 - EL0); if (el > 0.8) for (let a = 0; a < NA; a++) if (th[e * NA + a]! === 0) th[e * NA + a] = med; }
  blur(th, NA, NE, 5);
  const hairS = sampler(th, NA, NE, EL0);
  const frame = who === "her" ? "f" : "m", sb = STAND_IN_BANDS[frame];
  // bands from the real skin: the head circumference at the brow ring (the beanie's reference), length and breadth
  const yBrow = 0.017, ring: [number, number][] = [];
  for (let i = 0; i <= 180; i++) { const az = (i / 180) * Math.PI * 2; let el = 0.1; for (let j = 0; j < 8; j++) el = Math.asin(Math.max(-1, Math.min(1, yBrow / skin(az, el)))); const r = skin(az, el) * Math.cos(el); ring.push([Math.sin(az) * r, Math.cos(az) * r]); }
  let circ = 0; for (let i = 1; i < ring.length; i++) circ += Math.hypot(ring[i]![0] - ring[i - 1]![0], ring[i]![1] - ring[i - 1]![1]);
  const bands = { ...sb, head: circ, headLength: skin(0, 0) + skin(Math.PI, 0), headBreadth: skin(Math.PI / 2, 0.05) + skin(-Math.PI / 2, 0.05) };
  const ear = (s: 1 | -1): EarModel => {
    const e = s === 1 ? H.earL : H.earR, cx = (e.lo[0]! + e.hi[0]!) / 2, cy = (e.lo[1]! + e.hi[1]!) / 2 - O[1], cz = (e.lo[2]! + e.hi[2]!) / 2 - O[2];
    const az = Math.atan2(cx, cz), el = Math.asin(cy / Math.hypot(cx, cy, cz)), side = skin(az, el);
    return { p: [cx, cy, cz], n: [s * 0.96, 0.05, -0.25], w: frame === "m" ? 0.034 : 0.031, h: frame === "m" ? 0.063 : 0.058, stand: Math.max(0.008, Math.abs(e.hi[0]! + e.lo[0]!) / 2 + (e.hi[0]! - e.lo[0]!) / 2 - side) };
  };
  const m: HeadModel = { bands, O: [0, 0, 0], skin, hair: hairS, L: ear(1), R: ear(-1), lm: { brow: 0.007, earTop: 0.003, earBot: -0.06, nape: -0.07, crown: skin(0, Math.PI / 2) } };
  cache.set(k, m);
  return m;
}
/** The head-space origin the real head's maps are about (world = head frame * (O + p)). */
export const REAL_HEAD_ORIGIN: readonly [number, number, number] = [0, 0.03, 0.005];
export { dirOf };
