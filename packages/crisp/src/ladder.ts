// The quality ladder, importance-aware: when the frame rate asks for fewer pixels, the scene's scale drops
// first (that degrades everything stylized: normal and background content), then the classes least worth
// their cost lose what they cost: detail first loses the crisp layer, then its exemption; faces next; text
// keeps both to the last rung. The crisp layer itself keeps the output's rows down to a floor (1440 rows,
// or the output's own if smaller), so lettering is set at the pixels it is seen at on every rung.
//
// A piece with its own ladder (its own scale knob) maps it here with crispRungAt(scale). Deterministic:
// a rung and an output size always give the same plan.

import { IMPORTANCE_CLASSES, IMPORTANCE_RULES, importanceRank } from "./importance.ts";
import type { Importance, ImportanceRules } from "./importance.ts";
import type { RungRule } from "./route.ts";

export interface CrispRung {
  /** Dynamic resolution: multiplies the scene's rows (1 full .. 0.5). */
  readonly scale: number;
  /** The crisp layer's rows as a share of the output's (before its floor); 0: no crisp layer on this rung. */
  readonly crisp: number;
  /** The least important class the crisp layer still takes; classes below it stay in the scene. */
  readonly promote: Importance;
  /** The least important class still exempt from stylization; classes below it are stylized like the world. */
  readonly protect: Importance;
}

/** The default ladder, best first; each step costs roughly 15-25% less than the one above (SKYWAY's scales). */
export const CRISP_LADDER: readonly CrispRung[] = Object.freeze([
  Object.freeze({ scale: 1, crisp: 1, promote: "detail", protect: "detail" }),
  Object.freeze({ scale: 0.85, crisp: 1, promote: "detail", protect: "detail" }),
  Object.freeze({ scale: 0.75, crisp: 1, promote: "face", protect: "detail" }),
  Object.freeze({ scale: 0.66, crisp: 1, promote: "face", protect: "detail" }),
  Object.freeze({ scale: 0.58, crisp: 0.85, promote: "text", protect: "face" }),
  Object.freeze({ scale: 0.5, crisp: 0.75, promote: "text", protect: "face" }),
] as CrispRung[]);

/** The rung of `ladder` for a piece's own scale knob: the first whose scale is at or below it. */
export function crispRungAt(scale: number, ladder: readonly CrispRung[] = CRISP_LADDER): CrispRung {
  for (const r of ladder) if (r.scale <= scale + 1e-6) return r;
  return ladder[ladder.length - 1]!;
}

export interface PlanOptions {
  /** The look's own pixel: output pixels per scene pixel at scale 1 (1 clean, 2 hybrid, 4 pixel art). Default 1. */
  readonly pixel?: number;
  /** The classes' rules (default IMPORTANCE_RULES). */
  readonly rules?: ImportanceRules;
  /** The crisp layer's row floor: it never drops under min(output rows, this). Default 1440. */
  readonly minCrispRows?: number;
  /** Its ceiling (a 4K canvas's lettering needs no more). Default 2160. */
  readonly maxCrispRows?: number;
  /**
   * "output": the crisp layer is set on output pixels. "semi": on a coarse look (pixel 3+) it is set on a grid of
   * round(pixel / 2) output pixels and shown nearest, so lettering stays pixel art, twice as fine as the world
   * (SKYWAY's pixel look). Default "output".
   */
  readonly grid?: "output" | "semi";
}

export interface CrispPlan {
  readonly output: readonly [number, number];
  /** The scene pass's size, and output pixels per scene pixel. */
  readonly scene: readonly [number, number];
  readonly scenePx: number;
  /** The crisp layer's size (null: none this rung), output pixels per crisp pixel, and its filter. */
  readonly crisp: readonly [number, number] | null;
  readonly crispPx: number;
  readonly crispFilter: "linear" | "nearest";
  /** Each class's rule on this rung. */
  readonly rules: Readonly<Record<Importance, RungRule>>;
  /** The same, packed for CRISP_GLSL's uCrispRules: per class (rank order) route (0 stylize, 1 protect, 2 crisp), minPx, dissolvePx, layer. */
  readonly ruleData: Float32Array;
}

const ROUTE_CODE = { stylize: 0, protect: 1, crisp: 2 } as const;

/** The frame's plan for an output size on a rung. */
export function planCrisp(width: number, height: number, rung: CrispRung, options: PlanOptions = {}): CrispPlan {
  const W = Math.max(1, Math.round(width)), H = Math.max(1, Math.round(height));
  const pixel = Math.max(1, options.pixel ?? 1), base = options.rules ?? IMPORTANCE_RULES;
  const scale = Math.max(0.25, Math.min(1, rung.scale));
  const scenePx = pixel / scale;
  const scene: [number, number] = [Math.max(1, Math.round(W / scenePx)), Math.max(1, Math.round(H / scenePx))];
  let crisp: [number, number] | null = null, crispPx = 0;
  let crispFilter: "linear" | "nearest" = "linear";
  if (rung.crisp > 0) {
    const floor = Math.min(H, options.minCrispRows ?? 1440), ceil = Math.max(floor, options.maxCrispRows ?? 2160);
    const rows = Math.max(floor, Math.min(ceil, Math.round(H * Math.min(1, rung.crisp))));
    // (the semi grid follows the look's own pixel, never the adaptive scale: text keeps its grid on every rung)
    const div = options.grid === "semi" && pixel >= 3 ? Math.max(1, Math.round(pixel / 2)) : 1;
    crispPx = (H / rows) * div;
    crisp = [Math.max(1, Math.round(W / crispPx)), Math.max(1, Math.round(H / crispPx))];
    crispFilter = div > 1 ? "nearest" : "linear";
  }
  const promote = importanceRank(rung.promote), protect = importanceRank(rung.protect);
  const rules = {} as Record<Importance, RungRule>;
  const ruleData = new Float32Array(IMPORTANCE_CLASSES.length * 4);
  IMPORTANCE_CLASSES.forEach((c, i) => {
    const r = base[c];
    const route = r.route === "stylize" || i < protect ? "stylize" : r.route;
    const layer = route !== "stylize" && crisp !== null && i >= promote;
    rules[c] = Object.freeze({ route, minPx: r.minPx, dissolvePx: r.dissolvePx, layer });
    ruleData.set([ROUTE_CODE[route], r.minPx, r.dissolvePx, layer ? 1 : 0], i * 4);
  });
  return Object.freeze({ output: [W, H] as const, scene, scenePx, crisp, crispPx, crispFilter, rules: Object.freeze(rules), ruleData });
}

/**
 * keel/lod's pixel tolerance (`tau`, in output pixels) for a class on this plan: detail smaller than the pixel a
 * class is drawn at is invisible, so a stylized class tolerates a scene pixel's worth (background twice that),
 * a protected one a scene pixel, and a class the crisp layer may take only a crisp pixel. Lowering the scale so
 * coarsens the unimportant geometry first and never the lettering.
 */
export function lodTau(plan: CrispPlan, c: Importance, tau = 1): number {
  const r = plan.rules[c];
  if (r.route === "stylize") return tau * plan.scenePx * (c === "background" ? 2 : 1);
  return tau * (r.layer ? plan.crispPx : plan.scenePx);
}
