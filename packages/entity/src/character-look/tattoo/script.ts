// [tattoo] A generated pointed-pen script hand (written here, in code: no font, no traced lettering). Each lowercase
// letter is a path in an x-height-1 box (baseline 0, ascenders to 2, descenders to -1); a word is one continuous spline
// through its letters' paths (the pen lifts only for i / j dots and t / x crossings). Width follows a pointed pen:
// thin on upstrokes, swelling on downstrokes. Words are neutral English words, never names.
import type { Stream } from "@keel-engine/core";
import type { InkName } from "./ink.ts";
import { spline, type Prim, type V2 } from "./geom.ts";

type G = { readonly p: readonly V2[]; readonly adv: number; readonly extra?: readonly (readonly V2[])[]; readonly dot?: V2 };
const GL: Readonly<Record<string, G>> = {
  a: { p: [[.62, .82], [.42, 1], [.15, .85], [.05, .4], [.2, .03], [.45, .15], [.62, .7], [.64, .98], [.6, .3], [.66, .02], [.85, .15]], adv: .85 },
  b: { p: [[.1, .4], [.4, 1.6], [.38, 2.05], [.22, 1.9], [.12, 1.2], [.1, .1], [.3, .05], [.55, .45], [.48, .85], [.3, .72], [.45, .58], [.7, .7]], adv: .7 },
  c: { p: [[.55, .85], [.4, 1], [.12, .8], [.06, .35], [.25, .02], [.5, .08], [.68, .25]], adv: .7 },
  d: { p: [[.6, .82], [.4, 1], [.13, .82], [.05, .38], [.2, .03], [.45, .15], [.6, .7], [.66, 1.6], [.7, 2.0], [.62, .9], [.6, .2], [.68, .02], [.85, .15]], adv: .85 },
  e: { p: [[.05, .25], [.48, .55], [.55, .85], [.4, 1], [.15, .85], [.06, .4], [.25, .02], [.5, .05], [.7, .25]], adv: .7 },
  f: { p: [[.05, .3], [.45, 1.4], [.5, 1.95], [.35, 2.0], [.28, 1.6], [.28, 0], [.26, -.9], [.18, -.95], [.15, -.6], [.35, .05], [.6, .25]], adv: .6 },
  g: { p: [[.6, .82], [.4, 1], [.13, .82], [.05, .4], [.2, .05], [.45, .15], [.6, .7], [.64, .98], [.6, 0], [.52, -.85], [.3, -.95], [.2, -.7], [.45, -.2], [.8, .15]], adv: .8 },
  h: { p: [[.05, .3], [.35, 1.5], [.35, 2.0], [.2, 1.9], [.15, 1.3], [.1, 0], [.2, .6], [.45, .95], [.6, .8], [.58, .3], [.65, .02], [.85, .15]], adv: .85 },
  i: { p: [[.05, .2], [.3, .95], [.25, .3], [.32, .02], [.55, .15]], adv: .55, dot: [.34, 1.38] },
  j: { p: [[.05, .2], [.3, .95], [.3, 0], [.25, -.85], [.1, -.95], [.05, -.7], [.3, -.2], [.6, .15]], adv: .55, dot: [.36, 1.38] },
  k: { p: [[.05, .3], [.35, 1.5], [.35, 2.0], [.2, 1.9], [.15, 1.3], [.1, 0], [.18, .55], [.45, .95], [.58, .8], [.35, .55], [.15, .5], [.4, .4], [.5, .05], [.75, .15]], adv: .78 },
  l: { p: [[.05, .3], [.4, 1.5], [.4, 2.0], [.25, 1.95], [.18, 1.3], [.2, .2], [.35, .02], [.6, .15]], adv: .6 },
  m: { p: [[.02, .1], [.15, .8], [.18, 1], [.15, 0], [.22, .65], [.4, .98], [.5, .8], [.48, 0], [.55, .65], [.75, .98], [.85, .8], [.83, .2], [.9, .02], [1.1, .15]], adv: 1.1 },
  n: { p: [[.02, .1], [.15, .8], [.18, 1], [.15, 0], [.22, .65], [.42, .98], [.55, .8], [.53, .2], [.6, .02], [.8, .15]], adv: .8 },
  o: { p: [[.45, 1], [.15, .85], [.05, .4], [.22, .02], [.48, .1], [.58, .55], [.45, 1], [.6, .9], [.8, .85]], adv: .8 },
  p: { p: [[.02, .1], [.2, .95], [.2, -.95], [.18, .3], [.35, .9], [.6, .85], [.6, .25], [.4, .02], [.22, .15], [.5, .1], [.8, .15]], adv: .8 },
  q: { p: [[.6, .82], [.4, 1], [.13, .82], [.05, .4], [.2, .05], [.45, .15], [.6, .7], [.64, .98], [.6, 0], [.58, -.95], [.65, -.3], [.85, .15]], adv: .85 },
  r: { p: [[.02, .1], [.2, .95], [.3, .85], [.45, .95], [.4, .75], [.4, .2], [.48, .02], [.7, .15]], adv: .7 },
  s: { p: [[.02, .1], [.35, 1.0], [.3, .8], [.55, .4], [.5, .1], [.25, .02], [.15, .15], [.4, .05], [.7, .15]], adv: .7 },
  t: { p: [[.05, .2], [.35, 1.6], [.28, .4], [.32, .02], [.6, .15]], adv: .6, extra: [[[.1, 1.0], [.56, 1.06]]] },
  u: { p: [[.02, .1], [.15, .95], [.12, .25], [.25, .02], [.45, .2], [.58, .95], [.55, .25], [.62, .02], [.82, .15]], adv: .82 },
  v: { p: [[.02, .1], [.18, .95], [.25, .4], [.4, .02], [.55, .5], [.6, .95], [.5, .85], [.75, .85]], adv: .75 },
  w: { p: [[.02, .1], [.15, .95], [.18, .3], [.3, .02], [.45, .5], [.5, .85], [.55, .3], [.68, .02], [.82, .5], [.85, .95], [.75, .85], [1.0, .85]], adv: 1.0 },
  x: { p: [[.02, .1], [.2, .95], [.4, .5], [.5, .02], [.72, .15]], adv: .72, extra: [[[.15, .05], [.55, .95]]] },
  y: { p: [[.02, .1], [.15, .95], [.12, .25], [.25, .02], [.45, .2], [.58, .95], [.55, 0], [.48, -.85], [.28, -.95], [.2, -.7], [.45, -.2], [.75, .15]], adv: .75 },
  z: { p: [[.05, .85], [.3, 1.0], [.55, .9], [.15, .02], [.45, .15], [.45, -.6], [.25, -.7], [.3, -.3], [.65, .1]], adv: .7 },
};

/** Neutral words (common English words; no names, no lyrics, no slogans owned by anyone). */
export const SCRIPT_WORDS = [
  "always", "breathe", "home", "onward", "wander", "still", "bloom", "brave", "enough", "gentle", "hope", "courage", "patience",
  "steady", "free", "kind", "alive", "dream", "grow", "rise", "slow", "remember", "become", "forward", "light", "tides", "wild",
  "fearless", "grateful", "within", "becoming", "unbroken", "seasons", "roots", "nightfall", "neon", "velocity", "drive",
] as const;
export const SCRIPT_PAIRS = [["stay", "kind"], ["keep", "going"], ["slow", "down"], ["be", "here"], ["let", "go"], ["one", "life"], ["day", "by day"], ["night", "drive"], ["just", "breathe"]] as const;

export interface ScriptOpts {
  /** x-height, mm */
  readonly xh: number;
  /** the thin hairline and the full swell (mm) */
  readonly thin: number;
  readonly swell: number;
  /** slant (shear x per y) */
  readonly slant: number;
  /** letter spacing (x-heights added per letter) */
  readonly track: number;
  readonly ink: InkName;
  /** a small baseline wobble per letter (x-heights), the hand's own variation */
  readonly jitter: number;
}

/** A word as stroke primitives (mm), baseline at y = 0, starting at x = 0; returns its advance width (mm). */
export function scriptWord(word: string, o: ScriptOpts, r: Stream | null = null): { prims: Prim[]; width: number } {
  const prims: Prim[] = [];
  const main: V2[] = [];
  let x = 0;
  const sh = (p: V2, dx: number, dy: number): V2 => {
    const X = (p[0] + dx) * o.xh, Y = (p[1] + dy) * o.xh;
    return [X + Y * o.slant, Y];
  };
  const pen = (pts: V2[], into: Prim[]) => {
    const sp = spline(pts, 7);
    const w: number[] = [];
    for (let i = 0; i < sp.length; i++) {
      const a = sp[Math.max(0, i - 1)]!, b = sp[Math.min(sp.length - 1, i + 1)]!;
      const dx = b[0] - a[0], dy = b[1] - a[1], l = Math.hypot(dx, dy) || 1;
      const down = Math.max(0, -dy / l);
      // (ends taper to the hairline, as a pen lifts)
      const t = i / Math.max(1, sp.length - 1), end = Math.min(1, t / 0.06, (1 - t) / 0.06);
      w.push(o.thin + (o.swell - o.thin) * down * down * (0.35 + 0.65 * end));
    }
    into.push({ k: "stroke", pts: sp, w, ink: o.ink });
  };
  // the lead-in from the baseline
  main.push(sh([-0.25, 0.05], 0, 0));
  for (const ch of word.toLowerCase()) {
    if (ch === " ") { if (main.length > 1) pen(main.splice(0), prims); x += 0.55 + o.track; main.push(sh([0, 0.1], x, 0)); continue; }
    const g = GL[ch];
    if (!g) continue;
    const dy = r ? (r.f() - 0.5) * o.jitter : 0;
    for (const p of g.p) main.push(sh(p, x, dy));
    for (const e of g.extra ?? []) pen(e.map((p) => sh(p, x, dy)), prims);
    if (g.dot) prims.push({ k: "dots", pts: [sh(g.dot, x, dy)], r: o.swell * 0.6, ink: o.ink });
    x += g.adv * 0.86 + o.track;
  }
  if (main.length > 1) pen(main, prims);
  return { prims, width: x * o.xh };
}
